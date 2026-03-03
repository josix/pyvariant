#include "variant_builder.h"
#include "variant_util.h"
#include "json_parser.h"
#include <structmember.h>

// Define the VariantBuilder type object
PyTypeObject VariantBuilderType = {
    PyVarObject_HEAD_INIT(NULL, 0)
    .tp_name = "variant_extension.VariantBuilder",
    .tp_doc = "VariantBuilder object",
    .tp_basicsize = sizeof(VariantBuilderObject),
    .tp_itemsize = 0,
    .tp_flags = Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE,
    .tp_new = VariantBuilder_new,
    .tp_init = (initproc)VariantBuilder_init,
    .tp_dealloc = (destructor)VariantBuilder_dealloc,
    .tp_methods = NULL,  // Will be set later
};

// Method definitions for VariantBuilder
static PyMethodDef VariantBuilder_methods[] = {
    {"parse_json", (PyCFunction)VariantBuilder_parse_json, METH_CLASS | METH_VARARGS | METH_KEYWORDS, "Parse JSON string"},
    {"result", (PyCFunction)VariantBuilder_result, METH_NOARGS, "Get the result variant"},
    {"append_string", (PyCFunction)VariantBuilder_append_string, METH_VARARGS, "Append a string"},
    {"append_null", (PyCFunction)VariantBuilder_append_null, METH_NOARGS, "Append null"},
    {"append_boolean", (PyCFunction)VariantBuilder_append_boolean, METH_VARARGS, "Append a boolean"},
    {"append_long", (PyCFunction)VariantBuilder_append_long, METH_VARARGS, "Append a long"},
    {"append_double", (PyCFunction)VariantBuilder_append_double, METH_VARARGS, "Append a double"},
    {"append_decimal", (PyCFunction)VariantBuilder_append_decimal, METH_VARARGS, "Append a decimal"},
    {"append_date", (PyCFunction)VariantBuilder_append_date, METH_VARARGS, "Append a date"},
    {"append_timestamp", (PyCFunction)VariantBuilder_append_timestamp, METH_VARARGS, "Append a timestamp"},
    {"append_timestamp_ntz", (PyCFunction)VariantBuilder_append_timestamp_ntz, METH_VARARGS, "Append a timestamp_ntz"},
    {"append_float", (PyCFunction)VariantBuilder_append_float, METH_VARARGS, "Append a float"},
    {"append_binary", (PyCFunction)VariantBuilder_append_binary, METH_VARARGS, "Append binary data"},
    {"append_uuid", (PyCFunction)VariantBuilder_append_uuid, METH_VARARGS, "Append a UUID"},
    {"add_key", (PyCFunction)VariantBuilder_add_key, METH_VARARGS, "Add a key to the dictionary"},
    {"get_write_pos", (PyCFunction)VariantBuilder_get_write_pos, METH_NOARGS, "Get the current write position"},
    {"finish_writing_object", (PyCFunction)VariantBuilder_finish_writing_object, METH_VARARGS, "Finish writing an object"},
    {"finish_writing_array", (PyCFunction)VariantBuilder_finish_writing_array, METH_VARARGS, "Finish writing an array"},
    {"append_variant", (PyCFunction)VariantBuilder_append_variant, METH_VARARGS, "Append a variant"},
    {"shallow_append_variant", (PyCFunction)VariantBuilder_shallow_append_variant, METH_VARARGS, "Shallow append a variant"},
    {"build_json", (PyCFunction)VariantBuilder_build_json, METH_VARARGS, "Build from JSON data"},
    {NULL}  /* Sentinel */
};

// Create a new VariantBuilder object
PyObject *VariantBuilder_new(PyTypeObject *type, PyObject *args, PyObject *kwds) {
    VariantBuilderObject *self;
    self = (VariantBuilderObject *)type->tp_alloc(type, 0);
    if (self != NULL) {
        self->write_buffer = NULL;
        self->write_pos = 0;
        self->buffer_capacity = 0;
        self->dictionary = NULL;
        self->dictionary_keys = NULL;
        self->allow_duplicate_keys = false;
    }
    return (PyObject *)self;
}

// Initialize a VariantBuilder object
int VariantBuilder_init(VariantBuilderObject *self, PyObject *args, PyObject *kwds) {
    static char *kwlist[] = {"allow_duplicate_keys", NULL};
    PyObject *allow_duplicate_keys = NULL;

    if (!PyArg_ParseTupleAndKeywords(args, kwds, "|O", kwlist, &allow_duplicate_keys))
        return -1;

    // Set allow_duplicate_keys
    if (allow_duplicate_keys != NULL) {
        self->allow_duplicate_keys = PyObject_IsTrue(allow_duplicate_keys);
    }

    // Initialize buffer
    self->buffer_capacity = 128;
    self->write_buffer = (uint8_t *)malloc(self->buffer_capacity);
    if (self->write_buffer == NULL) {
        PyErr_SetString(PyExc_MemoryError, "Failed to allocate memory for write buffer");
        return -1;
    }
    self->write_pos = 0;

    // Initialize dictionary
    self->dictionary = PyDict_New();
    if (self->dictionary == NULL) {
        free(self->write_buffer);
        self->write_buffer = NULL;
        return -1;
    }

    // Initialize dictionary_keys
    self->dictionary_keys = PyList_New(0);
    if (self->dictionary_keys == NULL) {
        Py_DECREF(self->dictionary);
        self->dictionary = NULL;
        free(self->write_buffer);
        self->write_buffer = NULL;
        return -1;
    }

    return 0;
}

// Deallocate a VariantBuilder object
void VariantBuilder_dealloc(VariantBuilderObject *self) {
    if (self->write_buffer) {
        free(self->write_buffer);
        self->write_buffer = NULL;
    }
    Py_XDECREF(self->dictionary);
    Py_XDECREF(self->dictionary_keys);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

// Check and expand buffer capacity
int check_capacity(VariantBuilderObject *self, int additional) {
    int required = self->write_pos + additional;
    if (required > self->buffer_capacity) {
        // Allocate a new buffer with a capacity of the next power of 2 of `required`
        int new_capacity = 1;
        while (new_capacity < required) {
            new_capacity *= 2;
        }
        
        if (new_capacity > SIZE_LIMIT) {
            PyErr_SetString(PyExc_ValueError, "Variant size limit exceeded");
            return -1;
        }
        
        uint8_t *new_buffer = (uint8_t *)realloc(self->write_buffer, new_capacity);
        if (new_buffer == NULL) {
            PyErr_SetString(PyExc_MemoryError, "Failed to allocate memory for write buffer");
            return -1;
        }
        
        self->write_buffer = new_buffer;
        self->buffer_capacity = new_capacity;
    }
    
    return 0;
}

// Parse JSON string
PyObject *VariantBuilder_parse_json(PyObject *cls, PyObject *args, PyObject *kwds) {
    static char *kwlist[] = {"json_str", "allow_duplicate_keys", NULL};
    const char *json_str;
    Py_ssize_t json_len;
    PyObject *allow_duplicate_keys = NULL;

    if (!PyArg_ParseTupleAndKeywords(args, kwds, "s#|O", kwlist, &json_str, &json_len, &allow_duplicate_keys))
        return NULL;

    // Create a new VariantBuilder
    PyObject *builder = NULL;

    if (allow_duplicate_keys != NULL) {
        PyObject *builder_kwargs = PyDict_New();
        if (builder_kwargs == NULL) {
            return NULL;
        }

        if (PyDict_SetItemString(builder_kwargs, "allow_duplicate_keys", allow_duplicate_keys) < 0) {
            Py_DECREF(builder_kwargs);
            return NULL;
        }

        builder = PyObject_Call(cls, PyTuple_New(0), builder_kwargs);
        Py_DECREF(builder_kwargs);
    } else {
        builder = PyObject_CallObject(cls, NULL);
    }

    if (builder == NULL) {
        return NULL;
    }

    // Use C JSON parser
    if (json_parse_to_variant(json_str, (int)json_len, (VariantBuilderObject *)builder) < 0) {
        Py_DECREF(builder);
        return NULL;
    }

    // Get the result variant
    PyObject *result = PyObject_CallMethod(builder, "result", NULL);
    Py_DECREF(builder);

    return result;
}

// Get the result variant
PyObject *VariantBuilder_result(VariantBuilderObject *self, PyObject *Py_UNUSED(ignored)) {
    // Get the number of keys
    Py_ssize_t num_keys = PyList_Size(self->dictionary_keys);
    
    // Calculate dictionary string size
    long dictionary_string_size = 0;
    for (Py_ssize_t i = 0; i < num_keys; ++i) {
        PyObject *key_bytes = PyList_GetItem(self->dictionary_keys, i);
        dictionary_string_size += PyBytes_Size(key_bytes);
    }
    
    // Determine the number of bytes required per offset entry
    long max_size = (dictionary_string_size > num_keys) ? dictionary_string_size : num_keys;
    if (max_size > SIZE_LIMIT) {
        PyErr_SetString(PyExc_ValueError, "Variant size limit exceeded");
        return NULL;
    }
    
    int offset_size = 1;
    if (max_size > U8_MAX) {
        offset_size = 2;
        if (max_size > U16_MAX) {
            offset_size = 3;
            if (max_size > U24_MAX) {
                offset_size = 4;
            }
        }
    }
    
    int offset_start = 1 + offset_size;
    int string_start = offset_start + (num_keys + 1) * offset_size;
    long metadata_size = string_start + dictionary_string_size;
    
    if (metadata_size > SIZE_LIMIT) {
        PyErr_SetString(PyExc_ValueError, "Variant size limit exceeded");
        return NULL;
    }
    
    // Create metadata
    uint8_t *metadata = (uint8_t *)malloc(metadata_size);
    if (metadata == NULL) {
        PyErr_SetString(PyExc_MemoryError, "Failed to allocate memory for metadata");
        return NULL;
    }
    
    int header_byte = VERSION | ((offset_size - 1) << 6);
    write_long(metadata, 0, header_byte, 1);
    write_long(metadata, 1, num_keys, offset_size);
    
    int current_offset = 0;
    for (Py_ssize_t i = 0; i < num_keys; ++i) {
        write_long(metadata, offset_start + i * offset_size, current_offset, offset_size);
        
        PyObject *key_bytes = PyList_GetItem(self->dictionary_keys, i);
        Py_ssize_t key_size;
        char *key_data;
        PyBytes_AsStringAndSize(key_bytes, &key_data, &key_size);
        
        memcpy(metadata + string_start + current_offset, key_data, key_size);
        current_offset += key_size;
    }
    
    write_long(metadata, offset_start + num_keys * offset_size, current_offset, offset_size);
    
    // Create value
    PyObject *value_bytes = PyBytes_FromStringAndSize((char *)self->write_buffer, self->write_pos);
    if (value_bytes == NULL) {
        free(metadata);
        return NULL;
    }
    
    // Create metadata bytes
    PyObject *metadata_bytes = PyBytes_FromStringAndSize((char *)metadata, metadata_size);
    free(metadata);
    if (metadata_bytes == NULL) {
        Py_DECREF(value_bytes);
        return NULL;
    }
    
    // Create Variant object
    PyObject *variant_args = PyTuple_New(2);
    if (variant_args == NULL) {
        Py_DECREF(value_bytes);
        Py_DECREF(metadata_bytes);
        return NULL;
    }
    
    PyTuple_SET_ITEM(variant_args, 0, value_bytes);
    PyTuple_SET_ITEM(variant_args, 1, metadata_bytes);
    
    PyObject *variant = PyObject_CallObject((PyObject *)&VariantType, variant_args);
    Py_DECREF(variant_args);
    
    return variant;
}

// Append a string
PyObject *VariantBuilder_append_string(VariantBuilderObject *self, PyObject *args) {
    const char *str;
    Py_ssize_t str_len;
    
    if (!PyArg_ParseTuple(args, "s#", &str, &str_len))
        return NULL;
    
    bool long_str = str_len > MAX_SHORT_STR_SIZE;
    int additional_size = (long_str ? 1 + U32_SIZE : 1) + str_len;
    
    if (check_capacity(self, additional_size) < 0)
        return NULL;
    
    if (long_str) {
        self->write_buffer[self->write_pos++] = primitive_header(LONG_STR);
        write_long(self->write_buffer, self->write_pos, str_len, U32_SIZE);
        self->write_pos += U32_SIZE;
    } else {
        self->write_buffer[self->write_pos++] = short_str_header(str_len);
    }
    
    memcpy(self->write_buffer + self->write_pos, str, str_len);
    self->write_pos += str_len;
    
    Py_RETURN_NONE;
}

// Append null
PyObject *VariantBuilder_append_null(VariantBuilderObject *self, PyObject *Py_UNUSED(ignored)) {
    if (check_capacity(self, 1) < 0)
        return NULL;
    
    self->write_buffer[self->write_pos++] = primitive_header(NULL_TYPE);
    
    Py_RETURN_NONE;
}

// Append a boolean
PyObject *VariantBuilder_append_boolean(VariantBuilderObject *self, PyObject *args) {
    int b;
    
    if (!PyArg_ParseTuple(args, "p", &b))
        return NULL;
    
    if (check_capacity(self, 1) < 0)
        return NULL;
    
    self->write_buffer[self->write_pos++] = primitive_header(b ? TRUE_TYPE : FALSE_TYPE);
    
    Py_RETURN_NONE;
}

// Append a long
PyObject *VariantBuilder_append_long(VariantBuilderObject *self, PyObject *args) {
    long long l;
    
    if (!PyArg_ParseTuple(args, "L", &l))
        return NULL;
    
    if (check_capacity(self, 1 + 8) < 0)
        return NULL;
    
    if (l == (int8_t)l) {
        self->write_buffer[self->write_pos++] = primitive_header(INT1);
        write_long(self->write_buffer, self->write_pos, l, 1);
        self->write_pos += 1;
    } else if (l == (int16_t)l) {
        self->write_buffer[self->write_pos++] = primitive_header(INT2);
        write_long(self->write_buffer, self->write_pos, l, 2);
        self->write_pos += 2;
    } else if (l == (int32_t)l) {
        self->write_buffer[self->write_pos++] = primitive_header(INT4);
        write_long(self->write_buffer, self->write_pos, l, 4);
        self->write_pos += 4;
    } else {
        self->write_buffer[self->write_pos++] = primitive_header(INT8);
        write_long(self->write_buffer, self->write_pos, l, 8);
        self->write_pos += 8;
    }
    
    Py_RETURN_NONE;
}

// Append a double
PyObject *VariantBuilder_append_double(VariantBuilderObject *self, PyObject *args) {
    double d;
    
    if (!PyArg_ParseTuple(args, "d", &d))
        return NULL;
    
    if (check_capacity(self, 1 + 8) < 0)
        return NULL;
    
    self->write_buffer[self->write_pos++] = primitive_header(DOUBLE);
    
    // Convert double to int64_t bits
    int64_t bits;
    memcpy(&bits, &d, sizeof(double));
    
    write_long(self->write_buffer, self->write_pos, bits, 8);
    self->write_pos += 8;
    
    Py_RETURN_NONE;
}

// Append a decimal
PyObject *VariantBuilder_append_decimal(VariantBuilderObject *self, PyObject *args) {
    PyObject *decimal_obj;
    
    if (!PyArg_ParseTuple(args, "O", &decimal_obj))
        return NULL;
    
    // Get scale and unscaled value
    PyObject *scale_obj = PyObject_CallMethod(decimal_obj, "as_tuple", NULL);
    if (scale_obj == NULL)
        return NULL;
    
    PyObject *exponent_obj = PyObject_GetAttrString(scale_obj, "exponent");
    if (exponent_obj == NULL) {
        Py_DECREF(scale_obj);
        return NULL;
    }
    
    int scale = -PyLong_AsLong(exponent_obj);
    Py_DECREF(exponent_obj);
    
    if (scale < 0 || scale > MAX_DECIMAL16_PRECISION) {
        Py_DECREF(scale_obj);
        PyErr_SetString(PyExc_ValueError, "Decimal scale out of range");
        return NULL;
    }
    
    // Get unscaled value
    PyObject *digits_obj = PyObject_GetAttrString(scale_obj, "digits");
    Py_DECREF(scale_obj);
    if (digits_obj == NULL)
        return NULL;
    
    // Convert digits to unscaled value
    PyObject *unscaled_obj = PyLong_FromLong(0);
    if (unscaled_obj == NULL) {
        Py_DECREF(digits_obj);
        return NULL;
    }
    
    Py_ssize_t num_digits = PySequence_Size(digits_obj);
    for (Py_ssize_t i = 0; i < num_digits; ++i) {
        PyObject *digit = PySequence_GetItem(digits_obj, i);
        if (digit == NULL) {
            Py_DECREF(digits_obj);
            Py_DECREF(unscaled_obj);
            return NULL;
        }
        
        // unscaled = unscaled * 10 + digit
        PyObject *temp = PyNumber_Multiply(unscaled_obj, PyLong_FromLong(10));
        Py_DECREF(unscaled_obj);
        if (temp == NULL) {
            Py_DECREF(digit);
            Py_DECREF(digits_obj);
            return NULL;
        }
        unscaled_obj = temp;
        
        temp = PyNumber_Add(unscaled_obj, digit);
        Py_DECREF(unscaled_obj);
        Py_DECREF(digit);
        if (temp == NULL) {
            Py_DECREF(digits_obj);
            return NULL;
        }
        unscaled_obj = temp;
    }
    
    Py_DECREF(digits_obj);
    
    // Check sign
    PyObject *sign_obj = PyObject_GetAttrString(decimal_obj, "is_signed");
    if (sign_obj == NULL) {
        Py_DECREF(unscaled_obj);
        return NULL;
    }
    
    int is_signed = PyObject_IsTrue(sign_obj);
    Py_DECREF(sign_obj);
    
    if (is_signed) {
        PyObject *temp = PyNumber_Negative(unscaled_obj);
        Py_DECREF(unscaled_obj);
        if (temp == NULL)
            return NULL;
        unscaled_obj = temp;
    }
    
    // Get precision
    PyObject *precision_obj = PyObject_CallMethod(decimal_obj, "as_tuple", NULL);
    if (precision_obj == NULL) {
        Py_DECREF(unscaled_obj);
        return NULL;
    }
    
    PyObject *digits_obj2 = PyObject_GetAttrString(precision_obj, "digits");
    Py_DECREF(precision_obj);
    if (digits_obj2 == NULL) {
        Py_DECREF(unscaled_obj);
        return NULL;
    }
    
    int precision = PySequence_Size(digits_obj2);
    Py_DECREF(digits_obj2);
    
    // Determine decimal type based on precision
    int type;
    int size;
    
    if (precision <= MAX_DECIMAL4_PRECISION && scale <= MAX_DECIMAL4_PRECISION) {
        type = DECIMAL4;
        size = 4;
    } else if (precision <= MAX_DECIMAL8_PRECISION && scale <= MAX_DECIMAL8_PRECISION) {
        type = DECIMAL8;
        size = 8;
    } else if (precision <= MAX_DECIMAL16_PRECISION && scale <= MAX_DECIMAL16_PRECISION) {
        type = DECIMAL16;
        size = 16;
    } else {
        Py_DECREF(unscaled_obj);
        PyErr_SetString(PyExc_ValueError, "Decimal precision out of range");
        return NULL;
    }
    
    if (check_capacity(self, 2 + size) < 0) {
        Py_DECREF(unscaled_obj);
        return NULL;
    }
    
    self->write_buffer[self->write_pos++] = primitive_header(type);
    self->write_buffer[self->write_pos++] = (uint8_t)scale;
    
    // Write unscaled value
    int64_t unscaled_value = PyLong_AsLongLong(unscaled_obj);
    Py_DECREF(unscaled_obj);
    
    write_long(self->write_buffer, self->write_pos, unscaled_value, size);
    self->write_pos += size;
    
    Py_RETURN_NONE;
}

// Append a date
PyObject *VariantBuilder_append_date(VariantBuilderObject *self, PyObject *args) {
    int days_since_epoch;
    
    if (!PyArg_ParseTuple(args, "i", &days_since_epoch))
        return NULL;
    
    if (check_capacity(self, 1 + 4) < 0)
        return NULL;
    
    self->write_buffer[self->write_pos++] = primitive_header(DATE);
    write_long(self->write_buffer, self->write_pos, days_since_epoch, 4);
    self->write_pos += 4;
    
    Py_RETURN_NONE;
}

// Append a timestamp
PyObject *VariantBuilder_append_timestamp(VariantBuilderObject *self, PyObject *args) {
    long long micros_since_epoch;
    
    if (!PyArg_ParseTuple(args, "L", &micros_since_epoch))
        return NULL;
    
    if (check_capacity(self, 1 + 8) < 0)
        return NULL;
    
    self->write_buffer[self->write_pos++] = primitive_header(TIMESTAMP);
    write_long(self->write_buffer, self->write_pos, micros_since_epoch, 8);
    self->write_pos += 8;
    
    Py_RETURN_NONE;
}

// Append a timestamp_ntz
PyObject *VariantBuilder_append_timestamp_ntz(VariantBuilderObject *self, PyObject *args) {
    long long micros_since_epoch;
    
    if (!PyArg_ParseTuple(args, "L", &micros_since_epoch))
        return NULL;
    
    if (check_capacity(self, 1 + 8) < 0)
        return NULL;
    
    self->write_buffer[self->write_pos++] = primitive_header(TIMESTAMP_NTZ);
    write_long(self->write_buffer, self->write_pos, micros_since_epoch, 8);
    self->write_pos += 8;
    
    Py_RETURN_NONE;
}

// Append a float
PyObject *VariantBuilder_append_float(VariantBuilderObject *self, PyObject *args) {
    float f;
    
    if (!PyArg_ParseTuple(args, "f", &f))
        return NULL;
    
    if (check_capacity(self, 1 + 4) < 0)
        return NULL;
    
    self->write_buffer[self->write_pos++] = primitive_header(FLOAT);
    
    // Convert float to int32_t bits
    int32_t bits;
    memcpy(&bits, &f, sizeof(float));
    
    write_long(self->write_buffer, self->write_pos, bits, 4);
    self->write_pos += 4;
    
    Py_RETURN_NONE;
}

// Append binary data
PyObject *VariantBuilder_append_binary(VariantBuilderObject *self, PyObject *args) {
    const char *binary;
    Py_ssize_t binary_len;
    
    if (!PyArg_ParseTuple(args, "y#", &binary, &binary_len))
        return NULL;
    
    if (check_capacity(self, 1 + U32_SIZE + binary_len) < 0)
        return NULL;
    
    self->write_buffer[self->write_pos++] = primitive_header(BINARY);
    write_long(self->write_buffer, self->write_pos, binary_len, U32_SIZE);
    self->write_pos += U32_SIZE;
    
    memcpy(self->write_buffer + self->write_pos, binary, binary_len);
    self->write_pos += binary_len;
    
    Py_RETURN_NONE;
}

// Append a UUID
PyObject *VariantBuilder_append_uuid(VariantBuilderObject *self, PyObject *args) {
    PyObject *uuid_obj;
    
    if (!PyArg_ParseTuple(args, "O", &uuid_obj))
        return NULL;
    
    // Get UUID bytes
    PyObject *bytes_obj = PyObject_CallMethod(uuid_obj, "bytes", NULL);
    if (bytes_obj == NULL)
        return NULL;
    
    const char *uuid_bytes;
    Py_ssize_t uuid_bytes_len;
    
    if (PyBytes_AsStringAndSize(bytes_obj, (char **)&uuid_bytes, &uuid_bytes_len) < 0) {
        Py_DECREF(bytes_obj);
        return NULL;
    }
    
    if (uuid_bytes_len != 16) {
        Py_DECREF(bytes_obj);
        PyErr_SetString(PyExc_ValueError, "UUID must be 16 bytes");
        return NULL;
    }
    
    if (check_capacity(self, 1 + 16) < 0) {
        Py_DECREF(bytes_obj);
        return NULL;
    }
    
    self->write_buffer[self->write_pos++] = primitive_header(UUID);
    
    // UUID is stored big-endian
    memcpy(self->write_buffer + self->write_pos, uuid_bytes, 16);
    self->write_pos += 16;
    
    Py_DECREF(bytes_obj);
    
    Py_RETURN_NONE;
}

// Add a key to the dictionary
PyObject *VariantBuilder_add_key(VariantBuilderObject *self, PyObject *args) {
    const char *key;
    
    if (!PyArg_ParseTuple(args, "s", &key))
        return NULL;
    
    // Check if key already exists in dictionary
    PyObject *key_obj = PyUnicode_FromString(key);
    if (key_obj == NULL)
        return NULL;
    
    PyObject *id_obj = PyDict_GetItem(self->dictionary, key_obj);
    if (id_obj != NULL) {
        // Key already exists
        Py_INCREF(id_obj);
        Py_DECREF(key_obj);
        return id_obj;
    }
    
    // Add key to dictionary
    Py_ssize_t id = PyList_Size(self->dictionary_keys);
    id_obj = PyLong_FromLong(id);
    if (id_obj == NULL) {
        Py_DECREF(key_obj);
        return NULL;
    }
    
    if (PyDict_SetItem(self->dictionary, key_obj, id_obj) < 0) {
        Py_DECREF(key_obj);
        Py_DECREF(id_obj);
        return NULL;
    }
    
    // Add key bytes to dictionary_keys
    PyObject *key_bytes = PyBytes_FromString(key);
    if (key_bytes == NULL) {
        Py_DECREF(key_obj);
        Py_DECREF(id_obj);
        return NULL;
    }
    
    if (PyList_Append(self->dictionary_keys, key_bytes) < 0) {
        Py_DECREF(key_obj);
        Py_DECREF(id_obj);
        Py_DECREF(key_bytes);
        return NULL;
    }
    
    Py_DECREF(key_obj);
    Py_DECREF(key_bytes);
    
    return id_obj;
}

// Get the current write position
PyObject *VariantBuilder_get_write_pos(VariantBuilderObject *self, PyObject *Py_UNUSED(ignored)) {
    return PyLong_FromLong(self->write_pos);
}

// FieldEntry class for finish_writing_object
typedef struct {
    PyObject_HEAD;
    PyObject *key;
    int id;
    int offset;
} FieldEntryObject;

static void
FieldEntry_dealloc(FieldEntryObject *self)
{
    Py_XDECREF(self->key);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyMemberDef FieldEntry_members[] = {
    {"key", T_OBJECT_EX, offsetof(FieldEntryObject, key), 0, "field key"},
    {"id", T_INT, offsetof(FieldEntryObject, id), 0, "field id"},
    {"offset", T_INT, offsetof(FieldEntryObject, offset), 0, "field offset"},
    {NULL}  /* Sentinel */
};

static PyTypeObject FieldEntryType = {
    PyVarObject_HEAD_INIT(NULL, 0)
    .tp_name = "variant_extension.FieldEntry",
    .tp_doc = "Field entry",
    .tp_basicsize = sizeof(FieldEntryObject),
    .tp_itemsize = 0,
    .tp_flags = Py_TPFLAGS_DEFAULT,
    .tp_new = PyType_GenericNew,
    .tp_dealloc = (destructor)FieldEntry_dealloc,
    .tp_members = FieldEntry_members,
};

// Finish writing an object
PyObject *VariantBuilder_finish_writing_object(VariantBuilderObject *self, PyObject *args) {
    int start;
    PyObject *fields_obj;
    
    if (!PyArg_ParseTuple(args, "iO", &start, &fields_obj))
        return NULL;
    
    if (!PyList_Check(fields_obj)) {
        PyErr_SetString(PyExc_TypeError, "fields must be a list");
        return NULL;
    }
    
    Py_ssize_t size = PyList_Size(fields_obj);
    
    // Sort fields by key using operator.attrgetter("key")
    PyObject *sorted_fields = PyObject_CallMethod(fields_obj, "copy", NULL);
    if (sorted_fields == NULL)
        return NULL;

    PyObject *operator_module = PyImport_ImportModule("operator");
    if (operator_module == NULL) {
        Py_DECREF(sorted_fields);
        return NULL;
    }

    PyObject *attrgetter = PyObject_GetAttrString(operator_module, "attrgetter");
    Py_DECREF(operator_module);
    if (attrgetter == NULL) {
        Py_DECREF(sorted_fields);
        return NULL;
    }

    PyObject *key_func = PyObject_CallFunction(attrgetter, "s", "key");
    Py_DECREF(attrgetter);
    if (key_func == NULL) {
        Py_DECREF(sorted_fields);
        return NULL;
    }

    PyObject *sort_kwargs = PyDict_New();
    if (sort_kwargs == NULL) {
        Py_DECREF(sorted_fields);
        Py_DECREF(key_func);
        return NULL;
    }

    if (PyDict_SetItemString(sort_kwargs, "key", key_func) < 0) {
        Py_DECREF(sorted_fields);
        Py_DECREF(key_func);
        Py_DECREF(sort_kwargs);
        return NULL;
    }
    Py_DECREF(key_func);

    PyObject *sort_method = PyObject_GetAttrString(sorted_fields, "sort");
    if (sort_method == NULL) {
        Py_DECREF(sorted_fields);
        Py_DECREF(sort_kwargs);
        return NULL;
    }

    PyObject *sort_result = PyObject_Call(sort_method, PyTuple_New(0), sort_kwargs);
    Py_DECREF(sort_method);
    Py_DECREF(sort_kwargs);
    
    if (sort_result == NULL) {
        Py_DECREF(sorted_fields);
        return NULL;
    }
    Py_DECREF(sort_result);
    
    // Handle duplicate keys
    if (self->allow_duplicate_keys) {
        // TODO: Implement duplicate key handling
        // This is a complex operation that would require significant code
        // For now, we'll just use the sorted fields as is
    } else {
        // Check for duplicate keys
        for (Py_ssize_t i = 1; i < size; ++i) {
            PyObject *prev_field = PyList_GetItem(sorted_fields, i - 1);
            PyObject *curr_field = PyList_GetItem(sorted_fields, i);
            
            PyObject *prev_key = PyObject_GetAttrString(prev_field, "key");
            PyObject *curr_key = PyObject_GetAttrString(curr_field, "key");
            
            if (prev_key == NULL || curr_key == NULL) {
                Py_XDECREF(prev_key);
                Py_XDECREF(curr_key);
                Py_DECREF(sorted_fields);
                return NULL;
            }
            
            int cmp = PyUnicode_Compare(prev_key, curr_key);
            Py_DECREF(prev_key);
            Py_DECREF(curr_key);
            
            if (cmp == 0) {
                Py_DECREF(sorted_fields);
                PyErr_SetString(PyExc_ValueError, "Duplicate keys in variant object");
                return NULL;
            }
        }
    }
    
    // Calculate data size and find max id
    int data_size = self->write_pos - start;
    int max_id = 0;
    
    for (Py_ssize_t i = 0; i < size; ++i) {
        PyObject *field = PyList_GetItem(sorted_fields, i);
        int id = PyLong_AsLong(PyObject_GetAttrString(field, "id"));
        max_id = (id > max_id) ? id : max_id;
    }
    
    // Calculate header size
    bool large_size = size > U8_MAX;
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
    
    int header_size = 1 + size_bytes + size * id_size + (size + 1) * offset_size;
    
    if (check_capacity(self, header_size) < 0) {
        Py_DECREF(sorted_fields);
        return NULL;
    }
    
    // Shift data to make room for header
    memmove(self->write_buffer + start + header_size, self->write_buffer + start, data_size);
    self->write_pos += header_size;
    
    // Write header
    self->write_buffer[start] = object_header(large_size, id_size, offset_size);
    write_long(self->write_buffer, start + 1, size, size_bytes);
    
    int id_start = start + 1 + size_bytes;
    int offset_start = id_start + size * id_size;
    
    for (Py_ssize_t i = 0; i < size; ++i) {
        PyObject *field = PyList_GetItem(sorted_fields, i);
        int id = PyLong_AsLong(PyObject_GetAttrString(field, "id"));
        int offset = PyLong_AsLong(PyObject_GetAttrString(field, "offset"));
        
        write_long(self->write_buffer, id_start + i * id_size, id, id_size);
        write_long(self->write_buffer, offset_start + i * offset_size, offset, offset_size);
    }
    
    write_long(self->write_buffer, offset_start + size * offset_size, data_size, offset_size);
    
    Py_DECREF(sorted_fields);
    
    Py_RETURN_NONE;
}

// Finish writing an array
PyObject *VariantBuilder_finish_writing_array(VariantBuilderObject *self, PyObject *args) {
    int start;
    PyObject *offsets_obj;
    
    if (!PyArg_ParseTuple(args, "iO", &start, &offsets_obj))
        return NULL;
    
    if (!PyList_Check(offsets_obj)) {
        PyErr_SetString(PyExc_TypeError, "offsets must be a list");
        return NULL;
    }
    
    Py_ssize_t size = PyList_Size(offsets_obj);
    int data_size = self->write_pos - start;
    
    // Calculate header size
    bool large_size = size > U8_MAX;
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
    
    int header_size = 1 + size_bytes + (size + 1) * offset_size;
    
    if (check_capacity(self, header_size) < 0)
        return NULL;
    
    // Shift data to make room for header
    memmove(self->write_buffer + start + header_size, self->write_buffer + start, data_size);
    self->write_pos += header_size;
    
    // Write header
    self->write_buffer[start] = array_header(large_size, offset_size);
    write_long(self->write_buffer, start + 1, size, size_bytes);
    
    int offset_start = start + 1 + size_bytes;
    
    for (Py_ssize_t i = 0; i < size; ++i) {
        PyObject *offset_obj = PyList_GetItem(offsets_obj, i);
        int offset = PyLong_AsLong(offset_obj);
        
        write_long(self->write_buffer, offset_start + i * offset_size, offset, offset_size);
    }
    
    write_long(self->write_buffer, offset_start + size * offset_size, data_size, offset_size);
    
    Py_RETURN_NONE;
}

// Append a variant
PyObject *VariantBuilder_append_variant(VariantBuilderObject *self, PyObject *args) {
    PyObject *variant_obj;
    
    if (!PyArg_ParseTuple(args, "O", &variant_obj))
        return NULL;
    
    if (!PyObject_IsInstance(variant_obj, (PyObject *)&VariantType)) {
        PyErr_SetString(PyExc_TypeError, "Expected Variant object");
        return NULL;
    }
    
    VariantObject *variant = (VariantObject *)variant_obj;

    // Get variant type
    int error = 0;
    VariantValueType type = get_type(variant->value, variant->pos, &error);
    if (error) {
        PyErr_SetString(PyExc_ValueError, variant_last_error ? variant_last_error : "Malformed variant");
        return NULL;
    }

    if (type == TYPE_OBJECT) {
        // Handle object
        int size = object_size(variant->value, variant->pos);
        if (size < 0) {
            PyErr_SetString(PyExc_ValueError, variant_last_error ? variant_last_error : "Malformed variant");
            return NULL;
        }
        int start = self->write_pos;
        
        // Create fields list
        PyObject *fields = PyList_New(0);
        if (fields == NULL)
            return NULL;
        
        for (int i = 0; i < size; ++i) {
            char *key;
            int field_pos;
            
            if (!get_field_at_index(variant->value, variant->metadata, variant->pos, i, &key, &field_pos)) {
                Py_DECREF(fields);
                return NULL;
            }
            
            // Add key to dictionary and create key_obj for FieldEntry
            PyObject *key_obj = PyUnicode_FromString(key);
            PyObject *add_key_args = Py_BuildValue("(s)", key);
            free(key);

            if (key_obj == NULL || add_key_args == NULL) {
                Py_XDECREF(key_obj);
                Py_XDECREF(add_key_args);
                Py_DECREF(fields);
                return NULL;
            }

            PyObject *id_obj = VariantBuilder_add_key(self, add_key_args);
            Py_DECREF(add_key_args);

            if (id_obj == NULL) {
                Py_DECREF(key_obj);
                Py_DECREF(fields);
                return NULL;
            }

            int id = PyLong_AsLong(id_obj);
            Py_DECREF(id_obj);

            // Create field entry
            PyObject *field_entry = PyObject_CallObject((PyObject *)&FieldEntryType, NULL);
            if (field_entry == NULL) {
                Py_DECREF(key_obj);
                Py_DECREF(fields);
                return NULL;
            }

            ((FieldEntryObject *)field_entry)->key = key_obj;
            ((FieldEntryObject *)field_entry)->id = id;
            ((FieldEntryObject *)field_entry)->offset = self->write_pos - start;
            
            // Append field to fields list
            if (PyList_Append(fields, field_entry) < 0) {
                Py_DECREF(field_entry);
                Py_DECREF(fields);
                return NULL;
            }
            
            Py_DECREF(field_entry);
            
            // Create a new Variant for the field
            PyObject *val_bytes = PyBytes_FromStringAndSize((char *)variant->value, variant->value_size);
            PyObject *meta_bytes = PyBytes_FromStringAndSize((char *)variant->metadata, variant->metadata_size);
            if (!val_bytes || !meta_bytes) {
                Py_XDECREF(val_bytes);
                Py_XDECREF(meta_bytes);
                Py_DECREF(fields);
                return NULL;
            }
            PyObject *field_variant_args = Py_BuildValue("OOi", val_bytes, meta_bytes, field_pos);
            Py_DECREF(val_bytes);
            Py_DECREF(meta_bytes);
            if (!field_variant_args) {
                Py_DECREF(fields);
                return NULL;
            }
            PyObject *field_variant = PyObject_CallObject((PyObject *)&VariantType, field_variant_args);
            Py_DECREF(field_variant_args);
            
            if (field_variant == NULL) {
                Py_DECREF(fields);
                return NULL;
            }
            
            // Append field variant
            PyObject *result = VariantBuilder_append_variant(self, Py_BuildValue("(O)", field_variant));
            Py_DECREF(field_variant);
            
            if (result == NULL) {
                Py_DECREF(fields);
                return NULL;
            }
            Py_DECREF(result);
        }
        
        // Finish writing object
        PyObject *result = VariantBuilder_finish_writing_object(self, Py_BuildValue("iO", start, fields));
        Py_DECREF(fields);
        
        return result;
    } else if (type == TYPE_ARRAY) {
        // Handle array
        int size = array_size(variant->value, variant->pos);
        if (size < 0) {
            PyErr_SetString(PyExc_ValueError, variant_last_error ? variant_last_error : "Malformed variant");
            return NULL;
        }
        int start = self->write_pos;
        
        // Create offsets list
        PyObject *offsets = PyList_New(0);
        if (offsets == NULL)
            return NULL;
        
        for (int i = 0; i < size; ++i) {
            int element_pos = get_element_at_index(variant->value, variant->pos, i);
            
            if (element_pos < 0) {
                Py_DECREF(offsets);
                return NULL;
            }
            
            // Add offset to offsets list
            PyObject *offset_obj = PyLong_FromLong(self->write_pos - start);
            if (PyList_Append(offsets, offset_obj) < 0) {
                Py_DECREF(offset_obj);
                Py_DECREF(offsets);
                return NULL;
            }
            Py_DECREF(offset_obj);
            
            // Create a new Variant for the element
            PyObject *val_bytes = PyBytes_FromStringAndSize((char *)variant->value, variant->value_size);
            PyObject *meta_bytes = PyBytes_FromStringAndSize((char *)variant->metadata, variant->metadata_size);
            if (!val_bytes || !meta_bytes) {
                Py_XDECREF(val_bytes);
                Py_XDECREF(meta_bytes);
                Py_DECREF(offsets);
                return NULL;
            }
            PyObject *element_variant_args = Py_BuildValue("OOi", val_bytes, meta_bytes, element_pos);
            Py_DECREF(val_bytes);
            Py_DECREF(meta_bytes);
            if (!element_variant_args) {
                Py_DECREF(offsets);
                return NULL;
            }
            PyObject *element_variant = PyObject_CallObject((PyObject *)&VariantType, element_variant_args);
            Py_DECREF(element_variant_args);
            
            if (element_variant == NULL) {
                Py_DECREF(offsets);
                return NULL;
            }
            
            // Append element variant
            PyObject *result = VariantBuilder_append_variant(self, Py_BuildValue("(O)", element_variant));
            Py_DECREF(element_variant);
            
            if (result == NULL) {
                Py_DECREF(offsets);
                return NULL;
            }
            Py_DECREF(result);
        }
        
        // Finish writing array
        PyObject *result = VariantBuilder_finish_writing_array(self, Py_BuildValue("iO", start, offsets));
        Py_DECREF(offsets);
        
        return result;
    } else {
        // Handle scalar
        return VariantBuilder_shallow_append_variant(self, args);
    }
}

// Shallow append a variant
PyObject *VariantBuilder_shallow_append_variant(VariantBuilderObject *self, PyObject *args) {
    PyObject *variant_obj;
    
    if (!PyArg_ParseTuple(args, "O", &variant_obj))
        return NULL;
    
    if (!PyObject_IsInstance(variant_obj, (PyObject *)&VariantType)) {
        PyErr_SetString(PyExc_TypeError, "Expected Variant object");
        return NULL;
    }
    
    VariantObject *variant = (VariantObject *)variant_obj;

    int size = value_size(variant->value, variant->pos);
    if (size < 0) {
        PyErr_SetString(PyExc_ValueError, variant_last_error ? variant_last_error : "Malformed variant");
        return NULL;
    }

    if (check_capacity(self, size) < 0)
        return NULL;

    memcpy(self->write_buffer + self->write_pos, variant->value + variant->pos, size);
    self->write_pos += size;

    Py_RETURN_NONE;
}

// Build from JSON data
PyObject *VariantBuilder_build_json(VariantBuilderObject *self, PyObject *args) {
    PyObject *json_obj;

    if (!PyArg_ParseTuple(args, "O", &json_obj))
        return NULL;

    PyObject *json_data = json_obj;
    Py_INCREF(json_data);

    // Build from parsed JSON data (dict, list, str, int, float, bool, None)
    PyObject *result = NULL;

    if (PyDict_Check(json_data)) {
        // Handle object
        int start = self->write_pos;
        PyObject *fields = PyList_New(0);
        if (fields == NULL) {
            Py_DECREF(json_data);
            return NULL;
        }
        
        PyObject *key, *value;
        Py_ssize_t pos = 0;
        
        while (PyDict_Next(json_data, &pos, &key, &value)) {
            // Add key to dictionary
            PyObject *key_str = PyObject_Str(key);
            if (key_str == NULL) {
                Py_DECREF(fields);
                Py_DECREF(json_data);
                return NULL;
            }
            
            // add_key expects a C string
            const char *key_cstr = PyUnicode_AsUTF8(key_str);
            if (key_cstr == NULL) {
                Py_DECREF(key_str);
                Py_DECREF(fields);
                Py_DECREF(json_data);
                return NULL;
            }

            PyObject *add_key_args = Py_BuildValue("(s)", key_cstr);
            if (add_key_args == NULL) {
                Py_DECREF(key_str);
                Py_DECREF(fields);
                Py_DECREF(json_data);
                return NULL;
            }

            PyObject *id_obj = VariantBuilder_add_key(self, add_key_args);
            Py_DECREF(add_key_args);
            if (id_obj == NULL) {
                Py_DECREF(key_str);
                Py_DECREF(fields);
                Py_DECREF(json_data);
                return NULL;
            }

            int id = PyLong_AsLong(id_obj);
            Py_DECREF(id_obj);
            
            // Create field entry
            PyObject *field_entry = PyObject_CallObject((PyObject *)&FieldEntryType, NULL);
            if (field_entry == NULL) {
                Py_DECREF(key_str);
                Py_DECREF(fields);
                Py_DECREF(json_data);
                return NULL;
            }
            
            ((FieldEntryObject *)field_entry)->key = key_str;
            ((FieldEntryObject *)field_entry)->id = id;
            ((FieldEntryObject *)field_entry)->offset = self->write_pos - start;
            
            // Append field to fields list
            if (PyList_Append(fields, field_entry) < 0) {
                Py_DECREF(field_entry);
                Py_DECREF(fields);
                Py_DECREF(json_data);
                return NULL;
            }
            
            Py_DECREF(field_entry);
            
            // Build field value
            PyObject *build_args = Py_BuildValue("(O)", value);
            if (build_args == NULL) {
                Py_DECREF(fields);
                Py_DECREF(json_data);
                return NULL;
            }

            PyObject *build_result = VariantBuilder_build_json(self, build_args);
            Py_DECREF(build_args);
            if (build_result == NULL) {
                Py_DECREF(fields);
                Py_DECREF(json_data);
                return NULL;
            }
            Py_DECREF(build_result);
        }
        
        // Finish writing object
        result = VariantBuilder_finish_writing_object(self, Py_BuildValue("iO", start, fields));
        Py_DECREF(fields);
    } else if (PyList_Check(json_data)) {
        // Handle array
        int start = self->write_pos;
        PyObject *offsets = PyList_New(0);
        if (offsets == NULL) {
            Py_DECREF(json_data);
            return NULL;
        }
        
        Py_ssize_t size = PyList_Size(json_data);
        for (Py_ssize_t i = 0; i < size; ++i) {
            PyObject *element = PyList_GetItem(json_data, i);
            
            // Add offset to offsets list
            PyObject *offset_obj = PyLong_FromLong(self->write_pos - start);
            if (PyList_Append(offsets, offset_obj) < 0) {
                Py_DECREF(offset_obj);
                Py_DECREF(offsets);
                Py_DECREF(json_data);
                return NULL;
            }
            Py_DECREF(offset_obj);
            
            // Build element value
            PyObject *build_args = Py_BuildValue("(O)", element);
            if (build_args == NULL) {
                Py_DECREF(offsets);
                Py_DECREF(json_data);
                return NULL;
            }

            PyObject *build_result = VariantBuilder_build_json(self, build_args);
            Py_DECREF(build_args);
            if (build_result == NULL) {
                Py_DECREF(offsets);
                Py_DECREF(json_data);
                return NULL;
            }
            Py_DECREF(build_result);
        }
        
        // Finish writing array
        result = VariantBuilder_finish_writing_array(self, Py_BuildValue("iO", start, offsets));
        Py_DECREF(offsets);
    } else if (json_data == Py_None) {
        // Handle null
        result = VariantBuilder_append_null(self, NULL);
    } else if (PyBool_Check(json_data)) {
        // Handle boolean
        int bool_val = PyObject_IsTrue(json_data);
        PyObject *bool_args = Py_BuildValue("(i)", bool_val);
        if (bool_args == NULL) {
            Py_DECREF(json_data);
            return NULL;
        }
        result = VariantBuilder_append_boolean(self, bool_args);
        Py_DECREF(bool_args);
    } else if (PyLong_Check(json_data)) {
        // Handle integer
        long long long_val = PyLong_AsLongLong(json_data);
        if (long_val == -1 && PyErr_Occurred()) {
            Py_DECREF(json_data);
            return NULL;
        }
        PyObject *long_args = Py_BuildValue("(L)", long_val);
        if (long_args == NULL) {
            Py_DECREF(json_data);
            return NULL;
        }
        result = VariantBuilder_append_long(self, long_args);
        Py_DECREF(long_args);
    } else if (PyFloat_Check(json_data)) {
        // Handle float
        double double_val = PyFloat_AsDouble(json_data);
        if (double_val == -1.0 && PyErr_Occurred()) {
            Py_DECREF(json_data);
            return NULL;
        }
        PyObject *double_args = Py_BuildValue("(d)", double_val);
        if (double_args == NULL) {
            Py_DECREF(json_data);
            return NULL;
        }
        result = VariantBuilder_append_double(self, double_args);
        Py_DECREF(double_args);
    } else if (PyUnicode_Check(json_data)) {
        // Handle string
        Py_ssize_t str_len;
        const char *str_val = PyUnicode_AsUTF8AndSize(json_data, &str_len);
        if (str_val == NULL) {
            Py_DECREF(json_data);
            return NULL;
        }
        PyObject *str_args = Py_BuildValue("(s#)", str_val, str_len);
        if (str_args == NULL) {
            Py_DECREF(json_data);
            return NULL;
        }
        result = VariantBuilder_append_string(self, str_args);
        Py_DECREF(str_args);
    } else {
        // Unsupported type
        PyErr_SetString(PyExc_TypeError, "Unsupported JSON type");
    }
    
    Py_DECREF(json_data);
    return result;
}

// Initialize the VariantBuilder type
void init_variant_builder_type(void) {
    VariantBuilderType.tp_methods = VariantBuilder_methods;
    
    // Initialize FieldEntry type
    if (PyType_Ready(&FieldEntryType) < 0)
        return;
}
