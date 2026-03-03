#include "variant_util.h"
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <math.h>
#include <limits.h>

// Thread-local error message storage
__thread const char *variant_last_error = NULL;

// Forward declarations
int handle_object(const uint8_t *value, int pos, int *size, int *id_size, int *offset_size,
                  int *id_start, int *offset_start, int *data_start);
int handle_array(const uint8_t *value, int pos, int *size, int *offset_size,
                 int *offset_start, int *data_start);
int metadata_key_equals(const uint8_t *metadata, int id, const char *key, int key_len);
int metadata_key_compare(const uint8_t *metadata, int id, const char *key, int key_len, int *out_cmp);

// Write a long value to bytes in little-endian
void write_long(uint8_t *bytes, int pos, int64_t value, int num_bytes) {
    for (int i = 0; i < num_bytes; ++i) {
        bytes[pos + i] = (uint8_t)((value >> (8 * i)) & 0xFF);
    }
}

// Create a primitive header
uint8_t primitive_header(int type) {
    return (uint8_t)((type << 2) | PRIMITIVE);
}

// Create a short string header
uint8_t short_str_header(int size) {
    return (uint8_t)((size << 2) | SHORT_STR);
}

// Create an object header
uint8_t object_header(bool large_size, int id_size, int offset_size) {
    return (uint8_t)(((large_size ? 1 : 0) << (BASIC_TYPE_BITS + 4)) |
                     ((id_size - 1) << (BASIC_TYPE_BITS + 2)) |
                     ((offset_size - 1) << BASIC_TYPE_BITS) | OBJECT);
}

// Create an array header
uint8_t array_header(bool large_size, int offset_size) {
    return (uint8_t)(((large_size ? 1 : 0) << (BASIC_TYPE_BITS + 2)) |
                     ((offset_size - 1) << BASIC_TYPE_BITS) | ARRAY);
}

// Check if an index is valid
int check_index(int pos, int length) {
    if (pos < 0 || pos >= length) {
        variant_last_error = "Index out of bounds";
        return -1;
    }
    return 0;
}

// Read a signed long value from bytes in little-endian
int64_t read_long(const uint8_t *bytes, int pos, int num_bytes, int *error) {
    if (check_index(pos, INT_MAX) < 0) {
        *error = -1;
        return 0;
    }
    if (check_index(pos + num_bytes - 1, INT_MAX) < 0) {
        *error = -1;
        return 0;
    }

    int64_t result = 0;
    for (int i = 0; i < num_bytes - 1; ++i) {
        int64_t unsigned_byte_value = bytes[pos + i] & 0xFF;
        result |= unsigned_byte_value << (8 * i);
    }

    // Sign-extend the last byte
    int8_t signed_byte_value = (int8_t)bytes[pos + num_bytes - 1];
    result |= ((int64_t)signed_byte_value) << (8 * (num_bytes - 1));

    *error = 0;
    return result;
}

// Read an unsigned int value from bytes in little-endian
int read_unsigned(const uint8_t *bytes, int pos, int num_bytes, int *error) {
    if (check_index(pos, INT_MAX) < 0) {
        *error = -1;
        return 0;
    }
    if (check_index(pos + num_bytes - 1, INT_MAX) < 0) {
        *error = -1;
        return 0;
    }

    int result = 0;
    for (int i = 0; i < num_bytes; ++i) {
        int unsigned_byte_value = bytes[pos + i] & 0xFF;
        result |= unsigned_byte_value << (8 * i);
    }

    if (result < 0) {
        variant_last_error = "Unsigned value overflow";
        *error = -1;
        return 0;
    }

    *error = 0;
    return result;
}

// Get the type info from a variant value
int get_type_info(const uint8_t *value, int pos) {
    if (check_index(pos, INT_MAX) < 0) {
        return -1;
    }
    return (value[pos] >> BASIC_TYPE_BITS) & TYPE_INFO_MASK;
}

// Get the type of a variant value
VariantValueType get_type(const uint8_t *value, int pos, int *error) {
    if (check_index(pos, INT_MAX) < 0) {
        *error = -1;
        return TYPE_NULL;
    }
    int basic_type = value[pos] & BASIC_TYPE_MASK;
    int type_info = (value[pos] >> BASIC_TYPE_BITS) & TYPE_INFO_MASK;

    switch (basic_type) {
        case SHORT_STR:
            *error = 0;
            return TYPE_STRING;
        case OBJECT:
            *error = 0;
            return TYPE_OBJECT;
        case ARRAY:
            *error = 0;
            return TYPE_ARRAY;
        default:
            switch (type_info) {
                case NULL_TYPE:
                    *error = 0;
                    return TYPE_NULL;
                case TRUE_TYPE:
                case FALSE_TYPE:
                    *error = 0;
                    return TYPE_BOOLEAN;
                case INT1:
                case INT2:
                case INT4:
                case INT8:
                    *error = 0;
                    return TYPE_LONG;
                case DOUBLE:
                    *error = 0;
                    return TYPE_DOUBLE;
                case DECIMAL4:
                case DECIMAL8:
                case DECIMAL16:
                    *error = 0;
                    return TYPE_DECIMAL;
                case DATE:
                    *error = 0;
                    return TYPE_DATE;
                case TIMESTAMP:
                    *error = 0;
                    return TYPE_TIMESTAMP;
                case TIMESTAMP_NTZ:
                    *error = 0;
                    return TYPE_TIMESTAMP_NTZ;
                case FLOAT:
                    *error = 0;
                    return TYPE_FLOAT;
                case BINARY:
                    *error = 0;
                    return TYPE_BINARY;
                case LONG_STR:
                    *error = 0;
                    return TYPE_STRING;
                case UUID:
                    *error = 0;
                    return TYPE_UUID;
                default:
                    variant_last_error = "Unknown primitive type";
                    *error = -1;
                    return TYPE_NULL;
            }
    }
}

// Compute the size of a variant value
int value_size(const uint8_t *value, int pos) {
    if (check_index(pos, INT_MAX) < 0) {
        return -1;
    }
    int basic_type = value[pos] & BASIC_TYPE_MASK;
    int type_info = (value[pos] >> BASIC_TYPE_BITS) & TYPE_INFO_MASK;

    switch (basic_type) {
        case SHORT_STR:
            return 1 + type_info;
        case OBJECT: {
            int size, id_size, offset_size, id_start, offset_start, data_start;
            if (handle_object(value, pos, &size, &id_size, &offset_size, &id_start, &offset_start, &data_start) < 0) {
                return -1;
            }
            int error = 0;
            int last_offset = read_unsigned(value, offset_start + size * offset_size, offset_size, &error);
            if (error) {
                return -1;
            }
            return data_start - pos + last_offset;
        }
        case ARRAY: {
            int size, offset_size, offset_start, data_start;
            if (handle_array(value, pos, &size, &offset_size, &offset_start, &data_start) < 0) {
                return -1;
            }
            int error = 0;
            int last_offset = read_unsigned(value, offset_start + size * offset_size, offset_size, &error);
            if (error) {
                return -1;
            }
            return data_start - pos + last_offset;
        }
        default:
            switch (type_info) {
                case NULL_TYPE:
                case TRUE_TYPE:
                case FALSE_TYPE:
                    return 1;
                case INT1:
                    return 2;
                case INT2:
                    return 3;
                case INT4:
                case DATE:
                case FLOAT:
                    return 5;
                case INT8:
                case DOUBLE:
                case TIMESTAMP:
                case TIMESTAMP_NTZ:
                    return 9;
                case DECIMAL4:
                    return 6;
                case DECIMAL8:
                    return 10;
                case DECIMAL16:
                    return 18;
                case BINARY:
                case LONG_STR: {
                    int error = 0;
                    int str_size = read_unsigned(value, pos + 1, U32_SIZE, &error);
                    if (error) {
                        return -1;
                    }
                    return 1 + U32_SIZE + str_size;
                }
                case UUID:
                    return 17;
                default:
                    variant_last_error = "Unknown primitive type";
                    return -1;
            }
    }
}

// Get a boolean value from a variant
bool get_boolean(const uint8_t *value, int pos, int *error) {
    if (check_index(pos, INT_MAX) < 0) {
        *error = -1;
        return false;
    }
    int basic_type = value[pos] & BASIC_TYPE_MASK;
    int type_info = (value[pos] >> BASIC_TYPE_BITS) & TYPE_INFO_MASK;

    if (basic_type != PRIMITIVE || (type_info != TRUE_TYPE && type_info != FALSE_TYPE)) {
        variant_last_error = "Expected boolean type";
        *error = -1;
        return false;
    }

    *error = 0;
    return type_info == TRUE_TYPE;
}

// Get a long value from a variant
int64_t get_long(const uint8_t *value, int pos, int *error) {
    if (check_index(pos, INT_MAX) < 0) {
        *error = -1;
        return 0;
    }
    int basic_type = value[pos] & BASIC_TYPE_MASK;
    int type_info = (value[pos] >> BASIC_TYPE_BITS) & TYPE_INFO_MASK;

    if (basic_type != PRIMITIVE) {
        variant_last_error = "Expected primitive type";
        *error = -1;
        return 0;
    }

    int read_error = 0;
    int64_t result;

    switch (type_info) {
        case INT1:
            result = read_long(value, pos + 1, 1, &read_error);
            break;
        case INT2:
            result = read_long(value, pos + 1, 2, &read_error);
            break;
        case INT4:
        case DATE:
            result = read_long(value, pos + 1, 4, &read_error);
            break;
        case INT8:
        case TIMESTAMP:
        case TIMESTAMP_NTZ:
            result = read_long(value, pos + 1, 8, &read_error);
            break;
        default:
            variant_last_error = "Expected long type";
            *error = -1;
            return 0;
    }

    if (read_error) {
        *error = -1;
        return 0;
    }

    *error = 0;
    return result;
}

// Get a double value from a variant
double get_double(const uint8_t *value, int pos, int *error) {
    if (check_index(pos, INT_MAX) < 0) {
        *error = -1;
        return 0.0;
    }
    int basic_type = value[pos] & BASIC_TYPE_MASK;
    int type_info = (value[pos] >> BASIC_TYPE_BITS) & TYPE_INFO_MASK;

    if (basic_type != PRIMITIVE || type_info != DOUBLE) {
        variant_last_error = "Expected double type";
        *error = -1;
        return 0.0;
    }

    int read_error = 0;
    int64_t bits = read_long(value, pos + 1, 8, &read_error);
    if (read_error) {
        *error = -1;
        return 0.0;
    }

    *error = 0;
    double result;
    memcpy(&result, &bits, sizeof(double));
    return result;
}

// Get a decimal value as a string from a variant
int get_decimal_str(const uint8_t *value, int pos, char *result, int result_size) {
    if (check_index(pos, INT_MAX) < 0) {
        return -1;
    }
    int basic_type = value[pos] & BASIC_TYPE_MASK;
    int type_info = (value[pos] >> BASIC_TYPE_BITS) & TYPE_INFO_MASK;

    if (basic_type != PRIMITIVE) {
        variant_last_error = "Expected primitive type";
        return -1;
    }

    int scale = value[pos + 1] & 0xFF;
    int64_t unscaled_value;
    int read_error = 0;

    switch (type_info) {
        case DECIMAL4:
            unscaled_value = read_long(value, pos + 2, 4, &read_error);
            break;
        case DECIMAL8:
            unscaled_value = read_long(value, pos + 2, 8, &read_error);
            break;
        case DECIMAL16:
            // This is a simplified implementation for DECIMAL16
            // In a real implementation, this would handle arbitrary precision
            unscaled_value = read_long(value, pos + 2, 8, &read_error);
            break;
        default:
            variant_last_error = "Expected decimal type";
            return -1;
    }

    if (read_error) {
        return -1;
    }

    // Format the decimal value as a string
    if (scale == 0) {
        snprintf(result, result_size, "%lld", (long long)unscaled_value);
    } else {
        char format[20];
        snprintf(format, sizeof(format), "%%lld.%%0%dd", scale);

        int64_t whole = unscaled_value / (int64_t)pow(10, scale);
        int64_t frac = llabs(unscaled_value) % (int64_t)pow(10, scale);

        snprintf(result, result_size, format, (long long)whole, (int)frac);
    }

    return 0;
}

// Get a float value from a variant
float get_float(const uint8_t *value, int pos, int *error) {
    if (check_index(pos, INT_MAX) < 0) {
        *error = -1;
        return 0.0f;
    }
    int basic_type = value[pos] & BASIC_TYPE_MASK;
    int type_info = (value[pos] >> BASIC_TYPE_BITS) & TYPE_INFO_MASK;

    if (basic_type != PRIMITIVE || type_info != FLOAT) {
        variant_last_error = "Expected float type";
        *error = -1;
        return 0.0f;
    }

    int read_error = 0;
    int32_t bits = (int32_t)read_long(value, pos + 1, 4, &read_error);
    if (read_error) {
        *error = -1;
        return 0.0f;
    }

    *error = 0;
    float result;
    memcpy(&result, &bits, sizeof(float));
    return result;
}

// Get a binary value from a variant
int get_binary(const uint8_t *value, int pos, uint8_t **result, int *size) {
    if (check_index(pos, INT_MAX) < 0) {
        return -1;
    }
    int basic_type = value[pos] & BASIC_TYPE_MASK;
    int type_info = (value[pos] >> BASIC_TYPE_BITS) & TYPE_INFO_MASK;

    if (basic_type != PRIMITIVE || type_info != BINARY) {
        variant_last_error = "Expected binary type";
        return -1;
    }

    int error = 0;
    *size = read_unsigned(value, pos + 1, U32_SIZE, &error);
    if (error) {
        return -1;
    }

    int start = pos + 1 + U32_SIZE;
    if (check_index(start + *size - 1, INT_MAX) < 0) {
        return -1;
    }

    *result = (uint8_t *)malloc(*size);
    if (*result == NULL) {
        variant_last_error = "Memory allocation failed";
        return -1;
    }

    memcpy(*result, value + start, *size);
    return 0;
}

// Get a string value from a variant
int get_string(const uint8_t *value, int pos, char **result, int *size) {
    if (check_index(pos, INT_MAX) < 0) {
        return -1;
    }
    int basic_type = value[pos] & BASIC_TYPE_MASK;
    int type_info = (value[pos] >> BASIC_TYPE_BITS) & TYPE_INFO_MASK;

    int start;

    if (basic_type == SHORT_STR) {
        start = pos + 1;
        *size = type_info;
    } else if (basic_type == PRIMITIVE && type_info == LONG_STR) {
        start = pos + 1 + U32_SIZE;
        int error = 0;
        *size = read_unsigned(value, pos + 1, U32_SIZE, &error);
        if (error) {
            return -1;
        }
    } else {
        variant_last_error = "Expected string type";
        return -1;
    }

    if (check_index(start + *size - 1, INT_MAX) < 0) {
        return -1;
    }

    *result = (char *)malloc(*size + 1);
    if (*result == NULL) {
        variant_last_error = "Memory allocation failed";
        return -1;
    }

    memcpy(*result, value + start, *size);
    (*result)[*size] = '\0';
    return 0;
}

// Get UUID bytes from a variant
int get_uuid_bytes(const uint8_t *value, int pos, uint8_t *uuid_bytes) {
    if (check_index(pos, INT_MAX) < 0) {
        return -1;
    }
    int basic_type = value[pos] & BASIC_TYPE_MASK;
    int type_info = (value[pos] >> BASIC_TYPE_BITS) & TYPE_INFO_MASK;

    if (basic_type != PRIMITIVE || type_info != UUID) {
        variant_last_error = "Expected UUID type";
        return -1;
    }

    int start = pos + 1;
    if (check_index(start + 15, INT_MAX) < 0) {
        return -1;
    }

    memcpy(uuid_bytes, value + start, 16);
    return 0;
}

// Helper function to handle object structure
int handle_object(const uint8_t *value, int pos, int *size, int *id_size, int *offset_size,
                  int *id_start, int *offset_start, int *data_start) {
    if (check_index(pos, INT_MAX) < 0) {
        return -1;
    }
    int basic_type = value[pos] & BASIC_TYPE_MASK;
    int type_info = (value[pos] >> BASIC_TYPE_BITS) & TYPE_INFO_MASK;

    if (basic_type != OBJECT) {
        variant_last_error = "Expected object type";
        return -1;
    }

    bool large_size = ((type_info >> 4) & 0x1) != 0;
    int size_bytes = (large_size ? U32_SIZE : 1);
    int error = 0;
    *size = read_unsigned(value, pos + 1, size_bytes, &error);
    if (error) {
        return -1;
    }

    *id_size = ((type_info >> 2) & 0x3) + 1;
    *offset_size = (type_info & 0x3) + 1;

    *id_start = pos + 1 + size_bytes;
    *offset_start = *id_start + (*size) * (*id_size);
    *data_start = *offset_start + ((*size) + 1) * (*offset_size);

    return 0;
}

// Helper function to handle array structure
int handle_array(const uint8_t *value, int pos, int *size, int *offset_size,
                 int *offset_start, int *data_start) {
    if (check_index(pos, INT_MAX) < 0) {
        return -1;
    }
    int basic_type = value[pos] & BASIC_TYPE_MASK;
    int type_info = (value[pos] >> BASIC_TYPE_BITS) & TYPE_INFO_MASK;

    if (basic_type != ARRAY) {
        variant_last_error = "Expected array type";
        return -1;
    }

    bool large_size = ((type_info >> 2) & 0x1) != 0;
    int size_bytes = (large_size ? U32_SIZE : 1);
    int error = 0;
    *size = read_unsigned(value, pos + 1, size_bytes, &error);
    if (error) {
        return -1;
    }

    *offset_size = (type_info & 0x3) + 1;

    *offset_start = pos + 1 + size_bytes;
    *data_start = *offset_start + ((*size) + 1) * (*offset_size);

    return 0;
}

// Get the number of fields in an object
int object_size(const uint8_t *value, int pos) {
    int size, id_size, offset_size, id_start, offset_start, data_start;
    if (handle_object(value, pos, &size, &id_size, &offset_size, &id_start, &offset_start, &data_start) < 0) {
        return -1;
    }
    return size;
}

// Get the position of a field by key
int get_field_by_key(const uint8_t *value, const uint8_t *metadata, int pos, const char *key) {
    return get_field_by_key_len(value, metadata, pos, key, strlen(key));
}

// Inline fast-path for read_unsigned with 1-byte size (most common case)
static inline int read_unsigned_fast(const uint8_t *value, int pos, int num_bytes, int *error) {
    if (num_bytes == 1) {
        return value[pos];
    }
    return read_unsigned(value, pos, num_bytes, error);
}

// Get the position of a field by key (key_len avoids redundant strlen)
int get_field_by_key_len(const uint8_t *value, const uint8_t *metadata, int pos, const char *key, int key_len) {
    int size, id_size, offset_size, id_start, offset_start, data_start;
    if (handle_object(value, pos, &size, &id_size, &offset_size, &id_start, &offset_start, &data_start) < 0) {
        return -2;  // Error
    }

    int error = 0;

    // Linear search for small objects (zero-copy comparison)
    const int BINARY_SEARCH_THRESHOLD = 32;
    if (size < BINARY_SEARCH_THRESHOLD) {
        for (int i = 0; i < size; ++i) {
            int id = read_unsigned_fast(value, id_start + id_size * i, id_size, &error);
            if (error) {
                return -2;
            }

            int match = metadata_key_equals(metadata, id, key, key_len);
            if (match < 0) {
                return -2;  // error
            }

            if (match) {
                int offset = read_unsigned_fast(value, offset_start + offset_size * i, offset_size, &error);
                if (error) {
                    return -2;
                }
                return data_start + offset;
            }
        }
    } else {
        // Binary search for larger objects (zero-copy comparison)
        int low = 0;
        int high = size - 1;

        while (low <= high) {
            int mid = (low + high) >> 1;
            int id = read_unsigned_fast(value, id_start + id_size * mid, id_size, &error);
            if (error) {
                return -2;
            }

            int cmp;
            if (metadata_key_compare(metadata, id, key, key_len, &cmp) < 0) {
                return -2;  // error
            }

            if (cmp < 0) {
                low = mid + 1;
            } else if (cmp > 0) {
                high = mid - 1;
            } else {
                int offset = read_unsigned_fast(value, offset_start + offset_size * mid, offset_size, &error);
                if (error) {
                    return -2;
                }
                return data_start + offset;
            }
        }
    }

    return -1;  // Field not found
}

// Get a field at index
bool get_field_at_index(const uint8_t *value, const uint8_t *metadata, int pos, int index,
                       char **key, int *field_pos) {
    int size, id_size, offset_size, id_start, offset_start, data_start;
    if (handle_object(value, pos, &size, &id_size, &offset_size, &id_start, &offset_start, &data_start) < 0) {
        return false;
    }

    if (index < 0 || index >= size) {
        return false;
    }

    int error = 0;
    int id = read_unsigned(value, id_start + id_size * index, id_size, &error);
    if (error) {
        return false;
    }

    int offset = read_unsigned(value, offset_start + offset_size * index, offset_size, &error);
    if (error) {
        return false;
    }

    *key = get_metadata_key(metadata, id);
    if (*key == NULL) {
        return false;
    }

    *field_pos = data_start + offset;

    return true;
}

// Get the number of elements in an array
int array_size(const uint8_t *value, int pos) {
    int size, offset_size, offset_start, data_start;
    if (handle_array(value, pos, &size, &offset_size, &offset_start, &data_start) < 0) {
        return -1;
    }
    return size;
}

// Get the position of an element at index
int get_element_at_index(const uint8_t *value, int pos, int index) {
    int size, offset_size, offset_start, data_start;
    if (handle_array(value, pos, &size, &offset_size, &offset_start, &data_start) < 0) {
        return -1;
    }

    if (index < 0 || index >= size) {
        return -1;
    }

    int error = 0;
    int offset = read_unsigned(value, offset_start + offset_size * index, offset_size, &error);
    if (error) {
        return -1;
    }

    return data_start + offset;
}

// Convert a variant to JSON
char *to_json(const uint8_t *value, const uint8_t *metadata, int pos, const char *zone_id) {
    // This is a simplified implementation
    // In a real implementation, this would handle all variant types and formatting

    int error = 0;
    VariantValueType type = get_type(value, pos, &error);
    if (error) {
        return NULL;
    }

    char *result = NULL;

    switch (type) {
        case TYPE_NULL:
            result = strdup("null");
            break;
        case TYPE_BOOLEAN: {
            bool b = get_boolean(value, pos, &error);
            if (error) {
                return NULL;
            }
            result = strdup(b ? "true" : "false");
            break;
        }
        case TYPE_LONG: {
            int64_t val = get_long(value, pos, &error);
            if (error) {
                return NULL;
            }
            result = (char *)malloc(32);
            if (result == NULL) {
                variant_last_error = "Memory allocation failed";
                return NULL;
            }
            snprintf(result, 32, "%lld", (long long)val);
            break;
        }
        case TYPE_STRING: {
            char *str;
            int size;
            if (get_string(value, pos, &str, &size) < 0) {
                return NULL;
            }

            // Simple JSON escaping (not complete)
            result = (char *)malloc(size * 2 + 3);
            if (result == NULL) {
                free(str);
                variant_last_error = "Memory allocation failed";
                return NULL;
            }
            result[0] = '"';

            int j = 1;
            for (int i = 0; i < size; ++i) {
                if (str[i] == '"' || str[i] == '\\') {
                    result[j++] = '\\';
                }
                result[j++] = str[i];
            }

            result[j++] = '"';
            result[j] = '\0';

            free(str);
            break;
        }
        case TYPE_DOUBLE: {
            double val = get_double(value, pos, &error);
            if (error) {
                return NULL;
            }
            result = (char *)malloc(32);
            if (result == NULL) {
                variant_last_error = "Memory allocation failed";
                return NULL;
            }
            snprintf(result, 32, "%g", val);
            break;
        }
        case TYPE_DECIMAL: {
            char decimal_str[100];
            if (get_decimal_str(value, pos, decimal_str, sizeof(decimal_str)) < 0) {
                return NULL;
            }
            result = strdup(decimal_str);
            break;
        }
        case TYPE_FLOAT: {
            float val = get_float(value, pos, &error);
            if (error) {
                return NULL;
            }
            result = (char *)malloc(32);
            if (result == NULL) {
                variant_last_error = "Memory allocation failed";
                return NULL;
            }
            snprintf(result, 32, "%g", val);
            break;
        }
        case TYPE_OBJECT: {
            int size, id_size, offset_size, id_start, offset_start, data_start;
            if (handle_object(value, pos, &size, &id_size, &offset_size, &id_start, &offset_start, &data_start) < 0) {
                return NULL;
            }

            // Estimate initial buffer size
            int buffer_size = 1024;
            result = (char *)malloc(buffer_size);
            if (result == NULL) {
                variant_last_error = "Memory allocation failed";
                return NULL;
            }
            int result_len = 0;

            result[result_len++] = '{';

            for (int i = 0; i < size; ++i) {
                int id = read_unsigned(value, id_start + id_size * i, id_size, &error);
                if (error) {
                    free(result);
                    return NULL;
                }

                int offset = read_unsigned(value, offset_start + offset_size * i, offset_size, &error);
                if (error) {
                    free(result);
                    return NULL;
                }

                int element_pos = data_start + offset;

                if (i > 0) {
                    result[result_len++] = ',';
                }

                // Add key
                char *key = get_metadata_key(metadata, id);
                if (key == NULL) {
                    free(result);
                    return NULL;
                }

                // Simple JSON escaping for key
                result[result_len++] = '"';
                for (int j = 0; key[j]; ++j) {
                    if (key[j] == '"' || key[j] == '\\') {
                        result[result_len++] = '\\';
                    }
                    result[result_len++] = key[j];
                }
                result[result_len++] = '"';
                result[result_len++] = ':';

                free(key);

                // Add value
                char *value_json = to_json(value, metadata, element_pos, zone_id);
                if (value_json == NULL) {
                    free(result);
                    return NULL;
                }

                // Ensure buffer is large enough
                int value_len = strlen(value_json);
                if (result_len + value_len + 2 > buffer_size) {
                    buffer_size = (result_len + value_len + 2) * 2;
                    char *new_result = (char *)realloc(result, buffer_size);
                    if (new_result == NULL) {
                        free(result);
                        free(value_json);
                        variant_last_error = "Memory allocation failed";
                        return NULL;
                    }
                    result = new_result;
                }

                strcpy(result + result_len, value_json);
                result_len += value_len;

                free(value_json);
            }

            result[result_len++] = '}';
            result[result_len] = '\0';
            break;
        }
        case TYPE_ARRAY: {
            int size, offset_size, offset_start, data_start;
            if (handle_array(value, pos, &size, &offset_size, &offset_start, &data_start) < 0) {
                return NULL;
            }

            // Estimate initial buffer size
            int buffer_size = 1024;
            result = (char *)malloc(buffer_size);
            if (result == NULL) {
                variant_last_error = "Memory allocation failed";
                return NULL;
            }
            int result_len = 0;

            result[result_len++] = '[';

            for (int i = 0; i < size; ++i) {
                int offset = read_unsigned(value, offset_start + offset_size * i, offset_size, &error);
                if (error) {
                    free(result);
                    return NULL;
                }

                int element_pos = data_start + offset;

                if (i > 0) {
                    result[result_len++] = ',';
                }

                // Add element
                char *element_json = to_json(value, metadata, element_pos, zone_id);
                if (element_json == NULL) {
                    free(result);
                    return NULL;
                }

                // Ensure buffer is large enough
                int element_len = strlen(element_json);
                if (result_len + element_len + 2 > buffer_size) {
                    buffer_size = (result_len + element_len + 2) * 2;
                    char *new_result = (char *)realloc(result, buffer_size);
                    if (new_result == NULL) {
                        free(result);
                        free(element_json);
                        variant_last_error = "Memory allocation failed";
                        return NULL;
                    }
                    result = new_result;
                }

                strcpy(result + result_len, element_json);
                result_len += element_len;

                free(element_json);
            }

            result[result_len++] = ']';
            result[result_len] = '\0';
            break;
        }
        default:
            result = strdup("null");
            break;
    }

    return result;
}

// Get a key from metadata by id
char *get_metadata_key(const uint8_t *metadata, int id) {
    int offset_size = ((metadata[0] >> 6) & 0x3) + 1;
    int error = 0;
    int dict_size = read_unsigned(metadata, 1, offset_size, &error);
    if (error) {
        return NULL;
    }

    if (id >= dict_size) {
        variant_last_error = "Invalid metadata key id";
        return NULL;
    }

    int string_start = 1 + (dict_size + 2) * offset_size;
    int offset = read_unsigned(metadata, 1 + (id + 1) * offset_size, offset_size, &error);
    if (error) {
        return NULL;
    }

    int next_offset = read_unsigned(metadata, 1 + (id + 2) * offset_size, offset_size, &error);
    if (error) {
        return NULL;
    }

    if (offset > next_offset) {
        variant_last_error = "Invalid metadata offsets";
        return NULL;
    }

    if (check_index(string_start + next_offset - 1, INT_MAX) < 0) {
        return NULL;
    }

    int size = next_offset - offset;
    char *result = (char *)malloc(size + 1);
    if (result == NULL) {
        variant_last_error = "Memory allocation failed";
        return NULL;
    }

    memcpy(result, metadata + string_start + offset, size);
    result[size] = '\0';

    return result;
}

// Zero-copy: get pointer and length for metadata key (no allocation)
int get_metadata_key_ptr(const uint8_t *metadata, int id, const char **out_ptr, int *out_len) {
    int offset_size = ((metadata[0] >> 6) & 0x3) + 1;
    int error = 0;
    int dict_size = read_unsigned(metadata, 1, offset_size, &error);
    if (error) return -1;

    if (id >= dict_size) {
        variant_last_error = "Invalid metadata key id";
        return -1;
    }

    int string_start = 1 + (dict_size + 2) * offset_size;
    int offset = read_unsigned(metadata, 1 + (id + 1) * offset_size, offset_size, &error);
    if (error) return -1;

    int next_offset = read_unsigned(metadata, 1 + (id + 2) * offset_size, offset_size, &error);
    if (error) return -1;

    if (offset > next_offset) {
        variant_last_error = "Invalid metadata offsets";
        return -1;
    }

    *out_ptr = (const char *)(metadata + string_start + offset);
    *out_len = next_offset - offset;
    return 0;
}

// Zero-copy comparison: compare metadata key with a C string without allocation
int metadata_key_equals(const uint8_t *metadata, int id, const char *key, int key_len) {
    const char *meta_key;
    int meta_key_len;
    if (get_metadata_key_ptr(metadata, id, &meta_key, &meta_key_len) < 0) {
        return -1;  // error
    }
    if (meta_key_len != key_len) return 0;
    return memcmp(meta_key, key, key_len) == 0 ? 1 : 0;
}

// Zero-copy strcmp-like comparison for binary search
// Returns 0 on success, -1 on error. Comparison result stored in *out_cmp.
int metadata_key_compare(const uint8_t *metadata, int id, const char *key, int key_len, int *out_cmp) {
    const char *meta_key;
    int meta_key_len;
    if (get_metadata_key_ptr(metadata, id, &meta_key, &meta_key_len) < 0) {
        return -1;
    }
    int min_len = meta_key_len < key_len ? meta_key_len : key_len;
    int cmp = memcmp(meta_key, key, min_len);
    if (cmp != 0) {
        *out_cmp = cmp;
    } else {
        *out_cmp = meta_key_len - key_len;
    }
    return 0;
}
