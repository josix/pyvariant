#include "variant.h"
#include "variant_util.h"
#include <structmember.h>
// #include <decimal.h>
// #include <uuid.h>

// Define the Variant type object
PyTypeObject VariantType = {
    PyVarObject_HEAD_INIT(NULL, 0)
    .tp_name = "variant_extension.Variant",
    .tp_doc = "Variant object",
    .tp_basicsize = sizeof(VariantObject),
    .tp_itemsize = 0,
    .tp_flags = Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE,
    .tp_new = Variant_new,
    .tp_init = (initproc)Variant_init,
    .tp_dealloc = (destructor)Variant_dealloc,
    .tp_methods = NULL,  // Will be set later
};

// Method definitions for Variant
static PyMethodDef Variant_methods[] = {
    {"get_value", (PyCFunction)Variant_get_value, METH_NOARGS, "Get the value bytes"},
    {"get_metadata", (PyCFunction)Variant_get_metadata, METH_NOARGS, "Get the metadata bytes"},
    {"get_boolean", (PyCFunction)Variant_get_boolean, METH_NOARGS, "Get boolean value"},
    {"get_long", (PyCFunction)Variant_get_long, METH_NOARGS, "Get long value"},
    {"get_double", (PyCFunction)Variant_get_double, METH_NOARGS, "Get double value"},
    {"get_decimal", (PyCFunction)Variant_get_decimal, METH_NOARGS, "Get decimal value"},
    {"get_float", (PyCFunction)Variant_get_float, METH_NOARGS, "Get float value"},
    {"get_binary", (PyCFunction)Variant_get_binary, METH_NOARGS, "Get binary value"},
    {"get_string", (PyCFunction)Variant_get_string, METH_NOARGS, "Get string value"},
    {"get_type_info", (PyCFunction)Variant_get_type_info, METH_NOARGS, "Get type info"},
    {"get_type", (PyCFunction)Variant_get_type, METH_NOARGS, "Get type"},
    {"get_uuid", (PyCFunction)Variant_get_uuid, METH_NOARGS, "Get UUID value"},
    {"object_size", (PyCFunction)Variant_object_size, METH_NOARGS, "Get object size"},
    {"get_field_by_key", (PyCFunction)Variant_get_field_by_key, METH_O, "Get field by key"},
    {"get_field_at_index", (PyCFunction)Variant_get_field_at_index, METH_VARARGS, "Get field at index"},
    {"array_size", (PyCFunction)Variant_array_size, METH_NOARGS, "Get array size"},
    {"get_element_at_index", (PyCFunction)Variant_get_element_at_index, METH_VARARGS, "Get element at index"},
    {"to_json", (PyCFunction)Variant_to_json, METH_VARARGS | METH_KEYWORDS, "Convert to JSON"},
    {NULL}  /* Sentinel */
};

// Internal constructor for zero-copy child variants
static VariantObject *Variant_new_from_parent(VariantObject *parent, int pos) {
    VariantObject *self = (VariantObject *)VariantType.tp_alloc(&VariantType, 0);
    if (!self) return NULL;
    self->value = parent->value;
    self->metadata = parent->metadata;
    self->value_size = parent->value_size;
    self->metadata_size = parent->metadata_size;
    self->pos = pos;
    self->cache.valid = 0;
    // Reference root, not chain
    self->parent_ref = parent->parent_ref ? parent->parent_ref : (PyObject *)parent;
    Py_INCREF(self->parent_ref);
    return self;
}

// Create a new Variant object
PyObject *Variant_new(PyTypeObject *type, PyObject *args, PyObject *kwds) {
    VariantObject *self;
    self = (VariantObject *)type->tp_alloc(type, 0);
    if (self != NULL) {
        self->value = NULL;
        self->metadata = NULL;
        self->value_size = 0;
        self->metadata_size = 0;
        self->pos = 0;
        self->parent_ref = NULL;
        self->cache.valid = 0;
    }
    return (PyObject *)self;
}

// Initialize a Variant object
int Variant_init(VariantObject *self, PyObject *args, PyObject *kwds) {
    static char *kwlist[] = {"value", "metadata", "pos", NULL};
    PyObject *value_obj = NULL;
    PyObject *metadata_obj = NULL;
    int pos = 0;

    if (!PyArg_ParseTupleAndKeywords(args, kwds, "OO|i", kwlist,
                                     &value_obj, &metadata_obj, &pos))
        return -1;

    // Extract value bytes
    if (!PyBytes_Check(value_obj)) {
        PyErr_SetString(PyExc_TypeError, "value must be bytes");
        return -1;
    }
    
    // Extract metadata bytes
    if (!PyBytes_Check(metadata_obj)) {
        PyErr_SetString(PyExc_TypeError, "metadata must be bytes");
        return -1;
    }

    // Get the size of value and metadata
    self->value_size = PyBytes_Size(value_obj);
    self->metadata_size = PyBytes_Size(metadata_obj);

    // Check size limits
    if (self->value_size > SIZE_LIMIT || self->metadata_size > SIZE_LIMIT) {
        PyErr_SetString(PyExc_ValueError, "Variant size limit exceeded");
        return -1;
    }

    // Check metadata version
    uint8_t *metadata_ptr = (uint8_t *)PyBytes_AsString(metadata_obj);
    if (self->metadata_size < 1 || (metadata_ptr[0] & VERSION_MASK) != VERSION) {
        PyErr_SetString(PyExc_ValueError, "Malformed variant metadata");
        return -1;
    }

    // Allocate and copy value
    self->value = (uint8_t *)malloc(self->value_size);
    if (self->value == NULL) {
        PyErr_SetString(PyExc_MemoryError, "Failed to allocate memory for value");
        return -1;
    }
    memcpy(self->value, PyBytes_AsString(value_obj), self->value_size);

    // Allocate and copy metadata
    self->metadata = (uint8_t *)malloc(self->metadata_size);
    if (self->metadata == NULL) {
        free(self->value);
        self->value = NULL;
        PyErr_SetString(PyExc_MemoryError, "Failed to allocate memory for metadata");
        return -1;
    }
    memcpy(self->metadata, PyBytes_AsString(metadata_obj), self->metadata_size);

    // Set position
    self->pos = pos;

    // Root variant owns the buffers
    self->parent_ref = NULL;

    return 0;
}

// Deallocate a Variant object
void Variant_dealloc(VariantObject *self) {
    if (self->parent_ref == NULL) {
        // Root variant owns the buffers
        if (self->value) {
            free(self->value);
            self->value = NULL;
        }
        if (self->metadata) {
            free(self->metadata);
            self->metadata = NULL;
        }
    }
    Py_XDECREF(self->parent_ref);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

// Get value bytes
PyObject *Variant_get_value(VariantObject *self, PyObject *Py_UNUSED(ignored)) {
    if (self->pos == 0) {
        return PyBytes_FromStringAndSize((char *)self->value, self->value_size);
    } else {
        int size = value_size(self->value, self->pos);
        if (size < 0) {
            PyErr_SetString(PyExc_ValueError, variant_last_error ? variant_last_error : "Malformed variant");
            return NULL;
        }
        if (self->pos + size > self->value_size) {
            PyErr_SetString(PyExc_ValueError, "Malformed variant");
            return NULL;
        }
        return PyBytes_FromStringAndSize((char *)(self->value + self->pos), size);
    }
}

// Get metadata bytes
PyObject *Variant_get_metadata(VariantObject *self, PyObject *Py_UNUSED(ignored)) {
    return PyBytes_FromStringAndSize((char *)self->metadata, self->metadata_size);
}

// Get boolean value
PyObject *Variant_get_boolean(VariantObject *self, PyObject *Py_UNUSED(ignored)) {
    int error = 0;
    bool result = get_boolean(self->value, self->pos, &error);
    if (error) {
        PyErr_SetString(PyExc_ValueError, variant_last_error ? variant_last_error : "Malformed variant");
        return NULL;
    }
    return PyBool_FromLong(result);
}

// Get long value
PyObject *Variant_get_long(VariantObject *self, PyObject *Py_UNUSED(ignored)) {
    int error = 0;
    int64_t result = get_long(self->value, self->pos, &error);
    if (error) {
        PyErr_SetString(PyExc_ValueError, variant_last_error ? variant_last_error : "Malformed variant");
        return NULL;
    }
    return PyLong_FromLongLong(result);
}

// Get double value
PyObject *Variant_get_double(VariantObject *self, PyObject *Py_UNUSED(ignored)) {
    int error = 0;
    double result = get_double(self->value, self->pos, &error);
    if (error) {
        PyErr_SetString(PyExc_ValueError, variant_last_error ? variant_last_error : "Malformed variant");
        return NULL;
    }
    return PyFloat_FromDouble(result);
}

// Get decimal value
PyObject *Variant_get_decimal(VariantObject *self, PyObject *Py_UNUSED(ignored)) {
    // Import decimal module
    PyObject *decimal_module = PyImport_ImportModule("decimal");
    if (decimal_module == NULL) {
        return NULL;
    }

    // Get Decimal class
    PyObject *decimal_class = PyObject_GetAttrString(decimal_module, "Decimal");
    Py_DECREF(decimal_module);
    if (decimal_class == NULL) {
        return NULL;
    }

    // Get decimal value as string
    char decimal_str[100];
    if (get_decimal_str(self->value, self->pos, decimal_str, sizeof(decimal_str)) < 0) {
        Py_DECREF(decimal_class);
        PyErr_SetString(PyExc_ValueError, variant_last_error ? variant_last_error : "Malformed variant");
        return NULL;
    }

    // Create Python Decimal object
    PyObject *decimal_str_obj = PyUnicode_FromString(decimal_str);
    if (decimal_str_obj == NULL) {
        Py_DECREF(decimal_class);
        return NULL;
    }

    PyObject *decimal_obj = PyObject_CallFunctionObjArgs(decimal_class, decimal_str_obj, NULL);
    Py_DECREF(decimal_str_obj);
    Py_DECREF(decimal_class);

    return decimal_obj;
}

// Get float value
PyObject *Variant_get_float(VariantObject *self, PyObject *Py_UNUSED(ignored)) {
    int error = 0;
    float result = get_float(self->value, self->pos, &error);
    if (error) {
        PyErr_SetString(PyExc_ValueError, variant_last_error ? variant_last_error : "Malformed variant");
        return NULL;
    }
    return PyFloat_FromDouble(result);
}

// Get binary value
PyObject *Variant_get_binary(VariantObject *self, PyObject *Py_UNUSED(ignored)) {
    uint8_t *binary;
    int size;
    if (get_binary(self->value, self->pos, &binary, &size) < 0) {
        PyErr_SetString(PyExc_ValueError, variant_last_error ? variant_last_error : "Malformed variant");
        return NULL;
    }

    PyObject *result = PyBytes_FromStringAndSize((char *)binary, size);
    free(binary);
    return result;
}

// Get string value
PyObject *Variant_get_string(VariantObject *self, PyObject *Py_UNUSED(ignored)) {
    char *str;
    int size;
    if (get_string(self->value, self->pos, &str, &size) < 0) {
        PyErr_SetString(PyExc_ValueError, variant_last_error ? variant_last_error : "Malformed variant");
        return NULL;
    }

    PyObject *result = PyUnicode_FromStringAndSize(str, size);
    free(str);
    return result;
}

// Get type info
PyObject *Variant_get_type_info(VariantObject *self, PyObject *Py_UNUSED(ignored)) {
    int type_info = get_type_info(self->value, self->pos);
    return PyLong_FromLong(type_info);
}

// Get type
PyObject *Variant_get_type(VariantObject *self, PyObject *Py_UNUSED(ignored)) {
    int error = 0;
    VariantValueType type = get_type(self->value, self->pos, &error);
    if (error) {
        PyErr_SetString(PyExc_ValueError, variant_last_error ? variant_last_error : "Malformed variant");
        return NULL;
    }

    const char *type_str;

    switch (type) {
        case TYPE_OBJECT: type_str = "OBJECT"; break;
        case TYPE_ARRAY: type_str = "ARRAY"; break;
        case TYPE_NULL: type_str = "NULL"; break;
        case TYPE_BOOLEAN: type_str = "BOOLEAN"; break;
        case TYPE_LONG: type_str = "LONG"; break;
        case TYPE_STRING: type_str = "STRING"; break;
        case TYPE_DOUBLE: type_str = "DOUBLE"; break;
        case TYPE_DECIMAL: type_str = "DECIMAL"; break;
        case TYPE_DATE: type_str = "DATE"; break;
        case TYPE_TIMESTAMP: type_str = "TIMESTAMP"; break;
        case TYPE_TIMESTAMP_NTZ: type_str = "TIMESTAMP_NTZ"; break;
        case TYPE_FLOAT: type_str = "FLOAT"; break;
        case TYPE_BINARY: type_str = "BINARY"; break;
        case TYPE_UUID: type_str = "UUID"; break;
        default: type_str = "UNKNOWN"; break;
    }

    return PyUnicode_FromString(type_str);
}

// Get UUID value
PyObject *Variant_get_uuid(VariantObject *self, PyObject *Py_UNUSED(ignored)) {
    // Import uuid module
    PyObject *uuid_module = PyImport_ImportModule("uuid");
    if (uuid_module == NULL) {
        return NULL;
    }

    // Get UUID class
    PyObject *uuid_class = PyObject_GetAttrString(uuid_module, "UUID");
    Py_DECREF(uuid_module);
    if (uuid_class == NULL) {
        return NULL;
    }

    // Get UUID bytes
    uint8_t uuid_bytes[16];
    if (get_uuid_bytes(self->value, self->pos, uuid_bytes) < 0) {
        Py_DECREF(uuid_class);
        PyErr_SetString(PyExc_ValueError, variant_last_error ? variant_last_error : "Malformed variant");
        return NULL;
    }

    // Create Python UUID object
    PyObject *bytes_obj = PyBytes_FromStringAndSize((char *)uuid_bytes, 16);
    if (bytes_obj == NULL) {
        Py_DECREF(uuid_class);
        return NULL;
    }

    PyObject *kwargs = PyDict_New();
    if (kwargs == NULL) {
        Py_DECREF(bytes_obj);
        Py_DECREF(uuid_class);
        return NULL;
    }

    if (PyDict_SetItemString(kwargs, "bytes", bytes_obj) < 0) {
        Py_DECREF(bytes_obj);
        Py_DECREF(kwargs);
        Py_DECREF(uuid_class);
        return NULL;
    }

    PyObject *uuid_obj = PyObject_Call(uuid_class, PyTuple_New(0), kwargs);

    Py_DECREF(bytes_obj);
    Py_DECREF(kwargs);
    Py_DECREF(uuid_class);

    return uuid_obj;
}

// Get object size
PyObject *Variant_object_size(VariantObject *self, PyObject *Py_UNUSED(ignored)) {
    int size = object_size(self->value, self->pos);
    if (size < 0) {
        PyErr_SetString(PyExc_ValueError, variant_last_error ? variant_last_error : "Malformed variant");
        return NULL;
    }
    return PyLong_FromLong(size);
}

// Populate the field lookup cache (object header + metadata header)
static int ensure_cache(VariantObject *self) {
    if (self->cache.valid) return 0;

    if (handle_object(self->value, self->pos,
                      &self->cache.size, &self->cache.id_size, &self->cache.offset_size,
                      &self->cache.id_start, &self->cache.offset_start, &self->cache.data_start) < 0) {
        return -1;
    }

    // Cache metadata header
    self->cache.meta_offset_size = ((self->metadata[0] >> 6) & 0x3) + 1;
    int error = 0;
    self->cache.meta_dict_size = read_unsigned(self->metadata, 1, self->cache.meta_offset_size, &error);
    if (error) return -1;
    self->cache.meta_string_start = 1 + (self->cache.meta_dict_size + 2) * self->cache.meta_offset_size;

    self->cache.valid = 1;
    return 0;
}

// Fast cached field lookup - inlines metadata key comparison
static int cached_field_lookup(VariantObject *self, const char *key, int key_len) {
    FieldLookupCache *c = &self->cache;
    int error = 0;

    // Linear search for small objects
    if (c->size < 32) {
        for (int i = 0; i < c->size; ++i) {
            int id;
            if (c->id_size == 1) {
                id = self->value[c->id_start + i];
            } else {
                id = read_unsigned(self->value, c->id_start + c->id_size * i, c->id_size, &error);
                if (error) return -2;
            }

            if (id >= c->meta_dict_size) return -2;

            // Inline metadata key comparison (zero-copy)
            int mos = c->meta_offset_size;
            int off = read_unsigned(self->metadata, 1 + (id + 1) * mos, mos, &error);
            if (error) return -2;
            int next_off = read_unsigned(self->metadata, 1 + (id + 2) * mos, mos, &error);
            if (error) return -2;

            int meta_key_len = next_off - off;
            if (meta_key_len == key_len &&
                memcmp(self->metadata + c->meta_string_start + off, key, key_len) == 0) {
                // Match! Read offset
                int offset;
                if (c->offset_size == 1) {
                    offset = self->value[c->offset_start + i];
                } else {
                    offset = read_unsigned(self->value, c->offset_start + c->offset_size * i, c->offset_size, &error);
                    if (error) return -2;
                }
                return c->data_start + offset;
            }
        }
    } else {
        // Binary search for larger objects
        int low = 0, high = c->size - 1;
        while (low <= high) {
            int mid = (low + high) >> 1;
            int id;
            if (c->id_size == 1) {
                id = self->value[c->id_start + mid];
            } else {
                id = read_unsigned(self->value, c->id_start + c->id_size * mid, c->id_size, &error);
                if (error) return -2;
            }

            if (id >= c->meta_dict_size) return -2;

            int mos = c->meta_offset_size;
            int off = read_unsigned(self->metadata, 1 + (id + 1) * mos, mos, &error);
            if (error) return -2;
            int next_off = read_unsigned(self->metadata, 1 + (id + 2) * mos, mos, &error);
            if (error) return -2;

            int meta_key_len = next_off - off;
            const char *meta_key = (const char *)(self->metadata + c->meta_string_start + off);

            int min_len = meta_key_len < key_len ? meta_key_len : key_len;
            int cmp = memcmp(meta_key, key, min_len);
            if (cmp == 0) cmp = meta_key_len - key_len;

            if (cmp < 0) {
                low = mid + 1;
            } else if (cmp > 0) {
                high = mid - 1;
            } else {
                int offset;
                if (c->offset_size == 1) {
                    offset = self->value[c->offset_start + mid];
                } else {
                    offset = read_unsigned(self->value, c->offset_start + c->offset_size * mid, c->offset_size, &error);
                    if (error) return -2;
                }
                return c->data_start + offset;
            }
        }
    }

    return -1;  // Not found
}

// Get field by key (METH_O - takes single PyObject* key, avoids tuple unpacking)
PyObject *Variant_get_field_by_key(VariantObject *self, PyObject *key_obj) {
    if (!PyUnicode_Check(key_obj)) {
        PyErr_SetString(PyExc_TypeError, "key must be a string");
        return NULL;
    }

    Py_ssize_t key_len;
    const char *key = PyUnicode_AsUTF8AndSize(key_obj, &key_len);
    if (!key) return NULL;

    // Ensure cache is populated
    if (ensure_cache(self) < 0) {
        PyErr_SetString(PyExc_ValueError, variant_last_error ? variant_last_error : "Malformed variant");
        return NULL;
    }

    int field_pos = cached_field_lookup(self, key, (int)key_len);
    if (field_pos == -2) {
        PyErr_SetString(PyExc_ValueError, variant_last_error ? variant_last_error : "Malformed variant");
        return NULL;
    }
    if (field_pos < 0) {
        Py_RETURN_NONE;
    }

    // Create zero-copy child variant
    VariantObject *child = Variant_new_from_parent(self, field_pos);
    if (!child) return NULL;
    return (PyObject *)child;
}

// ObjectField class for get_field_at_index
typedef struct {
    PyObject_HEAD;
    PyObject *key;
    PyObject *value;
} ObjectFieldObject;

static void
ObjectField_dealloc(ObjectFieldObject *self)
{
    Py_XDECREF(self->key);
    Py_XDECREF(self->value);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyMemberDef ObjectField_members[] = {
    {"key", T_OBJECT_EX, offsetof(ObjectFieldObject, key), 0, "field key"},
    {"value", T_OBJECT_EX, offsetof(ObjectFieldObject, value), 0, "field value"},
    {NULL}  /* Sentinel */
};

static PyTypeObject ObjectFieldType = {
    PyVarObject_HEAD_INIT(NULL, 0)
    .tp_name = "variant_extension.ObjectField",
    .tp_doc = "Object field",
    .tp_basicsize = sizeof(ObjectFieldObject),
    .tp_itemsize = 0,
    .tp_flags = Py_TPFLAGS_DEFAULT,
    .tp_dealloc = (destructor)ObjectField_dealloc,
    .tp_members = ObjectField_members,
};

// Get field at index
PyObject *Variant_get_field_at_index(VariantObject *self, PyObject *args) {
    int index;
    if (!PyArg_ParseTuple(args, "i", &index)) {
        return NULL;
    }
    
    char *key;
    int field_pos;
    if (!get_field_at_index(self->value, self->metadata, self->pos, index, &key, &field_pos)) {
        Py_RETURN_NONE;
    }
    
    // Create ObjectField object
    ObjectFieldObject *obj = (ObjectFieldObject *)PyObject_CallObject((PyObject *)&ObjectFieldType, NULL);
    if (obj == NULL) {
        free(key);
        return NULL;
    }
    
    // Set key
    obj->key = PyUnicode_FromString(key);
    free(key);
    
    if (obj->key == NULL) {
        Py_DECREF(obj);
        return NULL;
    }
    
    // Create zero-copy child variant for value
    VariantObject *child = Variant_new_from_parent(self, field_pos);
    if (!child) {
        Py_DECREF(obj);
        return NULL;
    }
    obj->value = (PyObject *)child;

    return (PyObject *)obj;
}

// Get array size
PyObject *Variant_array_size(VariantObject *self, PyObject *Py_UNUSED(ignored)) {
    int size = array_size(self->value, self->pos);
    if (size < 0) {
        PyErr_SetString(PyExc_ValueError, variant_last_error ? variant_last_error : "Malformed variant");
        return NULL;
    }
    return PyLong_FromLong(size);
}

// Get element at index
PyObject *Variant_get_element_at_index(VariantObject *self, PyObject *args) {
    int index;
    if (!PyArg_ParseTuple(args, "i", &index)) {
        return NULL;
    }

    int element_pos = get_element_at_index(self->value, self->pos, index);
    if (element_pos < 0) {
        Py_RETURN_NONE;
    }

    // Create zero-copy child variant
    VariantObject *child = Variant_new_from_parent(self, element_pos);
    if (!child) return NULL;
    return (PyObject *)child;
}

// Convert to JSON
PyObject *Variant_to_json(VariantObject *self, PyObject *args, PyObject *kwds) {
    static char *kwlist[] = {"zone_id", NULL};
    PyObject *zone_id_obj = Py_None;

    if (!PyArg_ParseTupleAndKeywords(args, kwds, "|O", kwlist, &zone_id_obj))
        return NULL;

    const char *zone_id = NULL;
    if (zone_id_obj != Py_None) {
        if (!PyUnicode_Check(zone_id_obj)) {
            PyErr_SetString(PyExc_TypeError, "zone_id must be a string");
            return NULL;
        }
        zone_id = PyUnicode_AsUTF8(zone_id_obj);
    }

    char *json_str = to_json(self->value, self->metadata, self->pos, zone_id);
    if (json_str == NULL) {
        PyErr_SetString(PyExc_ValueError, variant_last_error ? variant_last_error : "Failed to convert variant to JSON");
        return NULL;
    }

    PyObject *result = PyUnicode_FromString(json_str);
    free(json_str);
    return result;
}

// Set the methods for the Variant type
void init_variant_type(void) {
    VariantType.tp_methods = Variant_methods;
    
    // Initialize ObjectField type
    if (PyType_Ready(&ObjectFieldType) < 0)
        return;
}
