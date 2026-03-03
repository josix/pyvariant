#ifndef VARIANT_H
#define VARIANT_H

#include <Python.h>
#include <stdint.h>
#include <stdbool.h>
#include "variant_util.h"

// Cached object header for fast repeated field access
typedef struct {
    int size;
    int id_size;
    int offset_size;
    int id_start;
    int offset_start;
    int data_start;
    int meta_offset_size;
    int meta_dict_size;
    int meta_string_start;
    int valid;
} FieldLookupCache;

typedef struct {
    PyObject_HEAD;
    uint8_t *value;
    uint8_t *metadata;
    int value_size;
    int metadata_size;
    int pos;
    PyObject *parent_ref;  // Reference to parent (NULL if root owns buffers)
    FieldLookupCache cache;
} VariantObject;

// Type declaration
extern PyTypeObject VariantType;

// Create a new Variant object
PyObject *Variant_new(PyTypeObject *type, PyObject *args, PyObject *kwds);

// Initialize a Variant object
int Variant_init(VariantObject *self, PyObject *args, PyObject *kwds);

// Deallocate a Variant object
void Variant_dealloc(VariantObject *self);

// Get value bytes
PyObject *Variant_get_value(VariantObject *self, PyObject *Py_UNUSED(ignored));

// Get metadata bytes
PyObject *Variant_get_metadata(VariantObject *self, PyObject *Py_UNUSED(ignored));

// Get boolean value
PyObject *Variant_get_boolean(VariantObject *self, PyObject *Py_UNUSED(ignored));

// Get long value
PyObject *Variant_get_long(VariantObject *self, PyObject *Py_UNUSED(ignored));

// Get double value
PyObject *Variant_get_double(VariantObject *self, PyObject *Py_UNUSED(ignored));

// Get decimal value
PyObject *Variant_get_decimal(VariantObject *self, PyObject *Py_UNUSED(ignored));

// Get float value
PyObject *Variant_get_float(VariantObject *self, PyObject *Py_UNUSED(ignored));

// Get binary value
PyObject *Variant_get_binary(VariantObject *self, PyObject *Py_UNUSED(ignored));

// Get string value
PyObject *Variant_get_string(VariantObject *self, PyObject *Py_UNUSED(ignored));

// Get type info
PyObject *Variant_get_type_info(VariantObject *self, PyObject *Py_UNUSED(ignored));

// Get type
PyObject *Variant_get_type(VariantObject *self, PyObject *Py_UNUSED(ignored));

// Get UUID value
PyObject *Variant_get_uuid(VariantObject *self, PyObject *Py_UNUSED(ignored));

// Get object size
PyObject *Variant_object_size(VariantObject *self, PyObject *Py_UNUSED(ignored));

// Get field by key
PyObject *Variant_get_field_by_key(VariantObject *self, PyObject *key_obj);

// Get field at index
PyObject *Variant_get_field_at_index(VariantObject *self, PyObject *args);

// Get array size
PyObject *Variant_array_size(VariantObject *self, PyObject *Py_UNUSED(ignored));

// Get element at index
PyObject *Variant_get_element_at_index(VariantObject *self, PyObject *args);

// Convert to JSON
PyObject *Variant_to_json(VariantObject *self, PyObject *args, PyObject *kwds);

// Initialize the Variant type
void init_variant_type(void);

#endif /* VARIANT_H */
