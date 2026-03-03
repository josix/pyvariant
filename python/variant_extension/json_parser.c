#include "json_parser.h"
#include "variant_util.h"
#include <Python.h>
#include <string.h>
#include <stdlib.h>
#include <ctype.h>
#include <errno.h>
#include <limits.h>

// Maximum JSON nesting depth
#define MAX_JSON_DEPTH 100

// Forward declarations
static int skip_whitespace(const char *json, int len, int pos);
static int parse_value(const char *json, int len, int *pos, VariantBuilderObject *builder, int depth);
static int parse_string_raw(const char *json, int len, int *pos, char **out_str, int *out_len);
static int parse_number(const char *json, int len, int *pos, VariantBuilderObject *builder);
static int parse_object(const char *json, int len, int *pos, VariantBuilderObject *builder, int depth);
static int parse_array(const char *json, int len, int *pos, VariantBuilderObject *builder, int depth);

// Field entry for object parsing
typedef struct {
    const char *key;   // pointer (may be into JSON buffer or malloc'd)
    int key_len;
    int id;
    int offset;
    int key_owned;     // 1 if key was malloc'd and needs free
} FieldEntry;

// Comparison function for qsort (length-aware, no null-terminator needed)
static int field_entry_compare(const void *a, const void *b) {
    const FieldEntry *fa = (const FieldEntry *)a;
    const FieldEntry *fb = (const FieldEntry *)b;
    int min_len = fa->key_len < fb->key_len ? fa->key_len : fb->key_len;
    int cmp = memcmp(fa->key, fb->key, min_len);
    if (cmp != 0) return cmp;
    return fa->key_len - fb->key_len;
}

static void free_field_entries(FieldEntry *fields, int count) {
    for (int i = 0; i < count; i++) {
        if (fields[i].key_owned) free((char *)fields[i].key);
    }
    free(fields);
}

// Skip whitespace
static int skip_whitespace(const char *json, int len, int pos) {
    while (pos < len && (json[pos] == ' ' || json[pos] == '\n' || json[pos] == '\r' || json[pos] == '\t')) {
        pos++;
    }
    return pos;
}

// Add key to dict and return ID
static int add_key_to_dict(VariantBuilderObject *builder, const char *key, int key_len) {
    // Create Python string for key
    PyObject *key_obj = PyUnicode_FromStringAndSize(key, key_len);
    if (!key_obj) return -1;

    // Check if key exists
    PyObject *id_obj = PyDict_GetItem(builder->dictionary, key_obj);
    if (id_obj) {
        int id = PyLong_AsLong(id_obj);
        Py_DECREF(key_obj);
        return id;
    }

    // Add new key
    Py_ssize_t id = PyList_Size(builder->dictionary_keys);
    id_obj = PyLong_FromLong(id);
    if (!id_obj) {
        Py_DECREF(key_obj);
        return -1;
    }

    if (PyDict_SetItem(builder->dictionary, key_obj, id_obj) < 0) {
        Py_DECREF(key_obj);
        Py_DECREF(id_obj);
        return -1;
    }

    PyObject *key_bytes = PyBytes_FromStringAndSize(key, key_len);
    if (!key_bytes) {
        Py_DECREF(key_obj);
        Py_DECREF(id_obj);
        return -1;
    }

    if (PyList_Append(builder->dictionary_keys, key_bytes) < 0) {
        Py_DECREF(key_obj);
        Py_DECREF(id_obj);
        Py_DECREF(key_bytes);
        return -1;
    }

    Py_DECREF(key_obj);
    Py_DECREF(id_obj);
    Py_DECREF(key_bytes);

    return (int)id;
}

// Convert UTF-16 surrogate pair to UTF-8
static int surrogate_pair_to_utf8(uint16_t high, uint16_t low, char *out) {
    uint32_t codepoint = 0x10000 + ((high & 0x3FF) << 10) + (low & 0x3FF);
    out[0] = 0xF0 | (codepoint >> 18);
    out[1] = 0x80 | ((codepoint >> 12) & 0x3F);
    out[2] = 0x80 | ((codepoint >> 6) & 0x3F);
    out[3] = 0x80 | (codepoint & 0x3F);
    return 4;
}

// Parse hex digit
static int parse_hex_digit(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

// Parse JSON string and return C string (caller must free)
static int parse_string_raw(const char *json, int len, int *pos, char **out_str, int *out_len) {
    int p = *pos;
    if (p >= len || json[p] != '"') {
        PyErr_SetString(PyExc_ValueError, "Expected '\"'");
        return -1;
    }
    p++;

    int start = p;
    int cap = 64;
    char *buf = malloc(cap);
    if (!buf) {
        PyErr_SetString(PyExc_MemoryError, "Failed to allocate string buffer");
        return -1;
    }
    int buf_len = 0;

    while (p < len && json[p] != '"') {
        if (json[p] == '\\') {
            p++;
            if (p >= len) {
                free(buf);
                PyErr_SetString(PyExc_ValueError, "Unterminated escape");
                return -1;
            }
            switch (json[p]) {
                case '"':
                case '\\':
                case '/':
                case 'b':
                case 'f':
                case 'n':
                case 'r':
                case 't': {
                    // Check capacity for 1 byte
                    if (buf_len + 1 > cap) {
                        if (cap > INT_MAX / 2) {
                            free(buf);
                            PyErr_SetString(PyExc_OverflowError, "String too large");
                            return -1;
                        }
                        cap *= 2;
                        char *new_buf = realloc(buf, cap);
                        if (!new_buf) {
                            free(buf);
                            PyErr_SetString(PyExc_MemoryError, "Failed to allocate string buffer");
                            return -1;
                        }
                        buf = new_buf;
                    }
                    switch (json[p]) {
                        case '"': buf[buf_len++] = '"'; break;
                        case '\\': buf[buf_len++] = '\\'; break;
                        case '/': buf[buf_len++] = '/'; break;
                        case 'b': buf[buf_len++] = '\b'; break;
                        case 'f': buf[buf_len++] = '\f'; break;
                        case 'n': buf[buf_len++] = '\n'; break;
                        case 'r': buf[buf_len++] = '\r'; break;
                        case 't': buf[buf_len++] = '\t'; break;
                    }
                    p++;
                    break;
                }
                case 'u': {
                    p++;
                    if (p + 4 > len) {
                        free(buf);
                        PyErr_SetString(PyExc_ValueError, "Invalid \\uXXXX escape");
                        return -1;
                    }
                    int val = 0;
                    for (int i = 0; i < 4; i++) {
                        int digit = parse_hex_digit(json[p + i]);
                        if (digit < 0) {
                            free(buf);
                            PyErr_SetString(PyExc_ValueError, "Invalid \\uXXXX escape");
                            return -1;
                        }
                        val = (val << 4) | digit;
                    }
                    p += 4;

                    // Check for UTF-16 surrogate pair
                    if (val >= 0xD800 && val <= 0xDBFF) {
                        if (p + 6 <= len && json[p] == '\\' && json[p+1] == 'u') {
                            p += 2;
                            int low = 0;
                            for (int i = 0; i < 4; i++) {
                                int digit = parse_hex_digit(json[p + i]);
                                if (digit < 0) {
                                    free(buf);
                                    PyErr_SetString(PyExc_ValueError, "Invalid \\uXXXX escape");
                                    return -1;
                                }
                                low = (low << 4) | digit;
                            }
                            p += 4;
                            if (low >= 0xDC00 && low <= 0xDFFF) {
                                // Check capacity for surrogate pair (4 bytes)
                                if (buf_len + 4 > cap) {
                                    if (cap > INT_MAX / 2) {
                                        free(buf);
                                        PyErr_SetString(PyExc_OverflowError, "String too large");
                                        return -1;
                                    }
                                    cap *= 2;
                                    char *new_buf = realloc(buf, cap);
                                    if (!new_buf) {
                                        free(buf);
                                        PyErr_SetString(PyExc_MemoryError, "Failed to allocate string buffer");
                                        return -1;
                                    }
                                    buf = new_buf;
                                }
                                buf_len += surrogate_pair_to_utf8(val, low, buf + buf_len);
                            } else {
                                free(buf);
                                PyErr_SetString(PyExc_ValueError, "Invalid UTF-16 surrogate pair");
                                return -1;
                            }
                        } else {
                            free(buf);
                            PyErr_SetString(PyExc_ValueError, "Unpaired high surrogate");
                            return -1;
                        }
                    } else if (val < 0x80) {
                        // Check capacity for 1 byte
                        if (buf_len + 1 > cap) {
                            if (cap > INT_MAX / 2) {
                                free(buf);
                                PyErr_SetString(PyExc_OverflowError, "String too large");
                                return -1;
                            }
                            cap *= 2;
                            char *new_buf = realloc(buf, cap);
                            if (!new_buf) {
                                free(buf);
                                PyErr_SetString(PyExc_MemoryError, "Failed to allocate string buffer");
                                return -1;
                            }
                            buf = new_buf;
                        }
                        buf[buf_len++] = (char)val;
                    } else if (val < 0x800) {
                        // Check capacity for 2 bytes
                        if (buf_len + 2 > cap) {
                            if (cap > INT_MAX / 2) {
                                free(buf);
                                PyErr_SetString(PyExc_OverflowError, "String too large");
                                return -1;
                            }
                            cap *= 2;
                            char *new_buf = realloc(buf, cap);
                            if (!new_buf) {
                                free(buf);
                                PyErr_SetString(PyExc_MemoryError, "Failed to allocate string buffer");
                                return -1;
                            }
                            buf = new_buf;
                        }
                        buf[buf_len++] = 0xC0 | (val >> 6);
                        buf[buf_len++] = 0x80 | (val & 0x3F);
                    } else {
                        // Check capacity for 3 bytes
                        if (buf_len + 3 > cap) {
                            if (cap > INT_MAX / 2) {
                                free(buf);
                                PyErr_SetString(PyExc_OverflowError, "String too large");
                                return -1;
                            }
                            cap *= 2;
                            char *new_buf = realloc(buf, cap);
                            if (!new_buf) {
                                free(buf);
                                PyErr_SetString(PyExc_MemoryError, "Failed to allocate string buffer");
                                return -1;
                            }
                            buf = new_buf;
                        }
                        buf[buf_len++] = 0xE0 | (val >> 12);
                        buf[buf_len++] = 0x80 | ((val >> 6) & 0x3F);
                        buf[buf_len++] = 0x80 | (val & 0x3F);
                    }
                    break;
                }
                default:
                    free(buf);
                    PyErr_SetString(PyExc_ValueError, "Invalid escape sequence");
                    return -1;
            }
        } else {
            // Check capacity for normal character
            if (buf_len + 1 > cap) {
                if (cap > INT_MAX / 2) {
                    free(buf);
                    PyErr_SetString(PyExc_OverflowError, "String too large");
                    return -1;
                }
                cap *= 2;
                char *new_buf = realloc(buf, cap);
                if (!new_buf) {
                    free(buf);
                    PyErr_SetString(PyExc_MemoryError, "Failed to allocate string buffer");
                    return -1;
                }
                buf = new_buf;
            }
            buf[buf_len++] = json[p++];
        }
    }

    if (p >= len || json[p] != '"') {
        free(buf);
        PyErr_SetString(PyExc_ValueError, "Unterminated string");
        return -1;
    }
    p++;

    *pos = p;
    *out_str = buf;
    *out_len = buf_len;
    return 0;
}

// Write variant string
static int write_variant_string(VariantBuilderObject *builder, const char *str, int len) {
    bool long_str = len > MAX_SHORT_STR_SIZE;
    int additional_size = (long_str ? 1 + U32_SIZE : 1) + len;

    if (check_capacity(builder, additional_size) < 0)
        return -1;

    if (long_str) {
        builder->write_buffer[builder->write_pos++] = primitive_header(LONG_STR);
        write_long(builder->write_buffer, builder->write_pos, len, U32_SIZE);
        builder->write_pos += U32_SIZE;
    } else {
        builder->write_buffer[builder->write_pos++] = short_str_header(len);
    }

    memcpy(builder->write_buffer + builder->write_pos, str, len);
    builder->write_pos += len;

    return 0;
}

// Parse number
static int parse_number(const char *json, int len, int *pos, VariantBuilderObject *builder) {
    int p = *pos;
    int start = p;

    // Skip sign
    if (p < len && json[p] == '-') p++;

    // Parse integer part
    if (p >= len || !isdigit(json[p])) {
        PyErr_SetString(PyExc_ValueError, "Invalid number");
        return -1;
    }

    if (json[p] == '0') {
        p++;
    } else {
        while (p < len && isdigit(json[p])) p++;
    }

    // Check for decimal or exponent
    bool is_float = false;
    if (p < len && json[p] == '.') {
        is_float = true;
        p++;
        if (p >= len || !isdigit(json[p])) {
            PyErr_SetString(PyExc_ValueError, "Invalid number");
            return -1;
        }
        while (p < len && isdigit(json[p])) p++;
    }

    if (p < len && (json[p] == 'e' || json[p] == 'E')) {
        is_float = true;
        p++;
        if (p < len && (json[p] == '+' || json[p] == '-')) p++;
        if (p >= len || !isdigit(json[p])) {
            PyErr_SetString(PyExc_ValueError, "Invalid number");
            return -1;
        }
        while (p < len && isdigit(json[p])) p++;
    }

    // Parse the number
    char num_buf[64];
    int num_len = p - start;
    if (num_len >= 64) {
        PyErr_SetString(PyExc_ValueError, "Number too long");
        return -1;
    }
    memcpy(num_buf, json + start, num_len);
    num_buf[num_len] = '\0';

    if (is_float) {
        // Parse as double
        char *endptr;
        errno = 0;
        double val = strtod(num_buf, &endptr);
        if (errno != 0 || endptr != num_buf + num_len) {
            PyErr_SetString(PyExc_ValueError, "Invalid number");
            return -1;
        }

        if (check_capacity(builder, 1 + 8) < 0)
            return -1;

        builder->write_buffer[builder->write_pos++] = primitive_header(DOUBLE);
        int64_t bits;
        memcpy(&bits, &val, sizeof(double));
        write_long(builder->write_buffer, builder->write_pos, bits, 8);
        builder->write_pos += 8;
    } else {
        // Parse as long
        char *endptr;
        errno = 0;
        long long val = strtoll(num_buf, &endptr, 10);
        if (errno != 0 || endptr != num_buf + num_len) {
            PyErr_SetString(PyExc_ValueError, "Invalid number");
            return -1;
        }

        if (check_capacity(builder, 1 + 8) < 0)
            return -1;

        if (val == (int8_t)val) {
            builder->write_buffer[builder->write_pos++] = primitive_header(INT1);
            write_long(builder->write_buffer, builder->write_pos, val, 1);
            builder->write_pos += 1;
        } else if (val == (int16_t)val) {
            builder->write_buffer[builder->write_pos++] = primitive_header(INT2);
            write_long(builder->write_buffer, builder->write_pos, val, 2);
            builder->write_pos += 2;
        } else if (val == (int32_t)val) {
            builder->write_buffer[builder->write_pos++] = primitive_header(INT4);
            write_long(builder->write_buffer, builder->write_pos, val, 4);
            builder->write_pos += 4;
        } else {
            builder->write_buffer[builder->write_pos++] = primitive_header(INT8);
            write_long(builder->write_buffer, builder->write_pos, val, 8);
            builder->write_pos += 8;
        }
    }

    *pos = p;
    return 0;
}

// Finish object (C-level)
static int finish_object_c(VariantBuilderObject *builder, int start, FieldEntry *fields, int num_fields) {
    // Sort fields
    qsort(fields, num_fields, sizeof(FieldEntry), field_entry_compare);

    // Check for duplicates if needed
    if (!builder->allow_duplicate_keys) {
        for (int i = 1; i < num_fields; i++) {
            if (fields[i-1].key_len == fields[i].key_len &&
                memcmp(fields[i-1].key, fields[i].key, fields[i].key_len) == 0) {
                PyErr_SetString(PyExc_ValueError, "Duplicate keys in variant object");
                return -1;
            }
        }
    }

    // Calculate sizes
    int data_size = builder->write_pos - start;
    int max_id = 0;
    for (int i = 0; i < num_fields; i++) {
        if (fields[i].id > max_id) max_id = fields[i].id;
    }

    bool large_size = num_fields > U8_MAX;
    int size_bytes = large_size ? U32_SIZE : 1;
    int id_size = 1;
    if (max_id > U8_MAX) {
        id_size = 2;
        if (max_id > U16_MAX) {
            id_size = 3;
        }
    }

    int offset_size = 1;
    if (data_size > U8_MAX) {
        offset_size = 2;
        if (data_size > U16_MAX) {
            offset_size = 3;
            if (data_size > U24_MAX) {
                offset_size = 4;
            }
        }
    }

    int header_size = 1 + size_bytes + num_fields * id_size + (num_fields + 1) * offset_size;

    if (check_capacity(builder, header_size) < 0)
        return -1;

    // Shift data
    memmove(builder->write_buffer + start + header_size, builder->write_buffer + start, data_size);
    builder->write_pos += header_size;

    // Write header
    builder->write_buffer[start] = object_header(large_size, id_size, offset_size);
    write_long(builder->write_buffer, start + 1, num_fields, size_bytes);

    int id_start = start + 1 + size_bytes;
    int offset_start = id_start + num_fields * id_size;

    for (int i = 0; i < num_fields; i++) {
        write_long(builder->write_buffer, id_start + i * id_size, fields[i].id, id_size);
        write_long(builder->write_buffer, offset_start + i * offset_size, fields[i].offset, offset_size);
    }

    write_long(builder->write_buffer, offset_start + num_fields * offset_size, data_size, offset_size);

    return 0;
}

// Finish array (C-level)
static int finish_array_c(VariantBuilderObject *builder, int start, int *offsets, int num_offsets) {
    int data_size = builder->write_pos - start;

    bool large_size = num_offsets > U8_MAX;
    int size_bytes = large_size ? U32_SIZE : 1;

    int offset_size = 1;
    if (data_size > U8_MAX) {
        offset_size = 2;
        if (data_size > U16_MAX) {
            offset_size = 3;
            if (data_size > U24_MAX) {
                offset_size = 4;
            }
        }
    }

    int header_size = 1 + size_bytes + (num_offsets + 1) * offset_size;

    if (check_capacity(builder, header_size) < 0)
        return -1;

    // Shift data
    memmove(builder->write_buffer + start + header_size, builder->write_buffer + start, data_size);
    builder->write_pos += header_size;

    // Write header
    builder->write_buffer[start] = array_header(large_size, offset_size);
    write_long(builder->write_buffer, start + 1, num_offsets, size_bytes);

    int offset_start = start + 1 + size_bytes;

    for (int i = 0; i < num_offsets; i++) {
        write_long(builder->write_buffer, offset_start + i * offset_size, offsets[i], offset_size);
    }

    write_long(builder->write_buffer, offset_start + num_offsets * offset_size, data_size, offset_size);

    return 0;
}

// Parse object
static int parse_object(const char *json, int len, int *pos, VariantBuilderObject *builder, int depth) {
    if (depth > MAX_JSON_DEPTH) {
        PyErr_SetString(PyExc_ValueError, "JSON nesting depth exceeds limit");
        return -1;
    }

    int p = *pos;
    if (p >= len || json[p] != '{') {
        PyErr_SetString(PyExc_ValueError, "Expected '{'");
        return -1;
    }
    p++;

    int start = builder->write_pos;
    int cap = 16;
    FieldEntry *fields = calloc(cap, sizeof(FieldEntry));
    if (!fields) {
        PyErr_SetString(PyExc_MemoryError, "Failed to allocate fields");
        return -1;
    }
    int num_fields = 0;

    p = skip_whitespace(json, len, p);

    if (p < len && json[p] == '}') {
        p++;
        *pos = p;
        free(fields);
        return finish_object_c(builder, start, NULL, 0);
    }

    while (p < len) {
        if (num_fields >= cap) {
            if (cap > INT_MAX / 2) {
                free_field_entries(fields, num_fields);
                PyErr_SetString(PyExc_OverflowError, "Object too large");
                return -1;
            }
            int new_cap = cap * 2;
            FieldEntry *new_fields = realloc(fields, new_cap * sizeof(FieldEntry));
            if (!new_fields) {
                free_field_entries(fields, num_fields);
                PyErr_SetString(PyExc_MemoryError, "Failed to allocate fields");
                return -1;
            }
            fields = new_fields;
            memset(fields + cap, 0, (new_cap - cap) * sizeof(FieldEntry));
            cap = new_cap;
        }

        // Parse key - fast path for simple keys (no escapes)
        const char *key_str;
        int key_len;
        int key_owned = 0;
        {
            int scan = p + 1;
            while (scan < len && json[scan] != '"' && json[scan] != '\\') {
                scan++;
            }
            if (scan < len && json[scan] == '"') {
                // Simple key - zero-copy pointer into JSON buffer
                key_str = json + p + 1;
                key_len = scan - p - 1;
                p = scan + 1;
            } else {
                char *alloc_str;
                if (parse_string_raw(json, len, &p, &alloc_str, &key_len) < 0) {
                    free_field_entries(fields, num_fields);
                    return -1;
                }
                key_str = alloc_str;
                key_owned = 1;
            }
        }

        p = skip_whitespace(json, len, p);
        if (p >= len || json[p] != ':') {
            if (key_owned) free((char *)key_str);
            free_field_entries(fields, num_fields);
            PyErr_SetString(PyExc_ValueError, "Expected ':'");
            return -1;
        }
        p++;
        p = skip_whitespace(json, len, p);

        // Add key to dictionary
        int id = add_key_to_dict(builder, key_str, key_len);
        if (id < 0) {
            if (key_owned) free((char *)key_str);
            free_field_entries(fields, num_fields);
            return -1;
        }

        // Store field entry (zero-copy: key points into JSON buffer for simple keys)
        fields[num_fields].key = key_str;
        fields[num_fields].key_len = key_len;
        fields[num_fields].id = id;
        fields[num_fields].offset = builder->write_pos - start;
        fields[num_fields].key_owned = key_owned;
        num_fields++;

        // Parse value
        if (parse_value(json, len, &p, builder, depth + 1) < 0) {
            free_field_entries(fields, num_fields);
            return -1;
        }

        p = skip_whitespace(json, len, p);

        if (p >= len) {
            free_field_entries(fields, num_fields);
            PyErr_SetString(PyExc_ValueError, "Unterminated object");
            return -1;
        }

        if (json[p] == '}') {
            p++;
            break;
        } else if (json[p] == ',') {
            p++;
            p = skip_whitespace(json, len, p);
        } else {
            free_field_entries(fields, num_fields);
            PyErr_SetString(PyExc_ValueError, "Expected ',' or '}'");
            return -1;
        }
    }

    *pos = p;
    int result = finish_object_c(builder, start, fields, num_fields);
    free_field_entries(fields, num_fields);
    return result;
}

// Parse array
static int parse_array(const char *json, int len, int *pos, VariantBuilderObject *builder, int depth) {
    if (depth > MAX_JSON_DEPTH) {
        PyErr_SetString(PyExc_ValueError, "JSON nesting depth exceeds limit");
        return -1;
    }

    int p = *pos;
    if (p >= len || json[p] != '[') {
        PyErr_SetString(PyExc_ValueError, "Expected '['");
        return -1;
    }
    p++;

    int start = builder->write_pos;
    int cap = 16;
    int *offsets = malloc(cap * sizeof(int));
    if (!offsets) {
        PyErr_SetString(PyExc_MemoryError, "Failed to allocate offsets");
        return -1;
    }
    int num_offsets = 0;

    p = skip_whitespace(json, len, p);

    if (p < len && json[p] == ']') {
        p++;
        *pos = p;
        free(offsets);
        return finish_array_c(builder, start, NULL, 0);
    }

    while (p < len) {
        if (num_offsets >= cap) {
            cap *= 2;
            int *new_offsets = realloc(offsets, cap * sizeof(int));
            if (!new_offsets) {
                free(offsets);
                PyErr_SetString(PyExc_MemoryError, "Failed to allocate offsets");
                return -1;
            }
            offsets = new_offsets;
        }

        offsets[num_offsets++] = builder->write_pos - start;

        if (parse_value(json, len, &p, builder, depth + 1) < 0) {
            free(offsets);
            return -1;
        }

        p = skip_whitespace(json, len, p);

        if (p >= len) {
            free(offsets);
            PyErr_SetString(PyExc_ValueError, "Unterminated array");
            return -1;
        }

        if (json[p] == ']') {
            p++;
            break;
        } else if (json[p] == ',') {
            p++;
            p = skip_whitespace(json, len, p);
        } else {
            free(offsets);
            PyErr_SetString(PyExc_ValueError, "Expected ',' or ']'");
            return -1;
        }
    }

    *pos = p;
    int result = finish_array_c(builder, start, offsets, num_offsets);
    free(offsets);
    return result;
}

// Parse value
static int parse_value(const char *json, int len, int *pos, VariantBuilderObject *builder, int depth) {
    if (depth > MAX_JSON_DEPTH) {
        PyErr_SetString(PyExc_ValueError, "JSON nesting depth exceeds limit");
        return -1;
    }

    int p = skip_whitespace(json, len, *pos);

    if (p >= len) {
        PyErr_SetString(PyExc_ValueError, "Unexpected end of JSON");
        return -1;
    }

    char c = json[p];

    if (c == 'n') {
        if (p + 4 <= len && memcmp(json + p, "null", 4) == 0) {
            *pos = p + 4;
            if (check_capacity(builder, 1) < 0) return -1;
            builder->write_buffer[builder->write_pos++] = primitive_header(NULL_TYPE);
            return 0;
        }
        PyErr_SetString(PyExc_ValueError, "Invalid literal");
        return -1;
    } else if (c == 't') {
        if (p + 4 <= len && memcmp(json + p, "true", 4) == 0) {
            *pos = p + 4;
            if (check_capacity(builder, 1) < 0) return -1;
            builder->write_buffer[builder->write_pos++] = primitive_header(TRUE_TYPE);
            return 0;
        }
        PyErr_SetString(PyExc_ValueError, "Invalid literal");
        return -1;
    } else if (c == 'f') {
        if (p + 5 <= len && memcmp(json + p, "false", 5) == 0) {
            *pos = p + 5;
            if (check_capacity(builder, 1) < 0) return -1;
            builder->write_buffer[builder->write_pos++] = primitive_header(FALSE_TYPE);
            return 0;
        }
        PyErr_SetString(PyExc_ValueError, "Invalid literal");
        return -1;
    } else if (c == '"') {
        // Fast path: scan for simple strings (no escapes) and write directly
        int scan = p + 1;
        while (scan < len && json[scan] != '"' && json[scan] != '\\') {
            scan++;
        }
        if (scan < len && json[scan] == '"') {
            // Simple string with no escapes - write directly, no malloc needed
            const char *str = json + p + 1;
            int str_len = scan - p - 1;
            *pos = scan + 1;
            return write_variant_string(builder, str, str_len);
        }
        // Fall through to full parser for strings with escapes
        char *str;
        int str_len;
        if (parse_string_raw(json, len, &p, &str, &str_len) < 0) {
            return -1;
        }
        *pos = p;
        int result = write_variant_string(builder, str, str_len);
        free(str);
        return result;
    } else if (c == '{') {
        return parse_object(json, len, pos, builder, depth);
    } else if (c == '[') {
        return parse_array(json, len, pos, builder, depth);
    } else if (c == '-' || isdigit(c)) {
        return parse_number(json, len, pos, builder);
    } else {
        PyErr_SetString(PyExc_ValueError, "Unexpected character");
        return -1;
    }
}

// Main entry point
int json_parse_to_variant(const char *json_str, int json_len, VariantBuilderObject *builder) {
    int pos = 0;
    return parse_value(json_str, json_len, &pos, builder, 0);
}
