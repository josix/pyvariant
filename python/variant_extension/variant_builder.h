#ifndef VARIANT_BUILDER_H
#define VARIANT_BUILDER_H

#include <Python.h>
#include <stdint.h>
#include <stdbool.h>
#include "variant.h"

typedef struct {
    PyObject_HEAD;
    uint8_t *write_buffer;
    int write_pos;
    int buffer_capacity;
    PyObject *dictionary;  // Dictionary mapping keys to IDs
    PyObject *dictionary_keys;  // List of key bytes
    bool allow_duplicate_keys;
} VariantBuilderObject;

// Type declaration
extern PyTypeObject VariantBuilderType;

// Create a new VariantBuilder object
PyObject *VariantBuilder_new(PyTypeObject *type, PyObject *args, PyObject *kwds);

// Initialize a VariantBuilder object
int VariantBuilder_init(VariantBuilderObject *self, PyObject *args, PyObject *kwds);

// Deallocate a VariantBuilder object
void VariantBuilder_dealloc(VariantBuilderObject *self);

// Parse JSON string
PyObject *VariantBuilder_parse_json(PyObject *cls, PyObject *args, PyObject *kwds);

// Get the result variant
PyObject *VariantBuilder_result(VariantBuilderObject *self, PyObject *Py_UNUSED(ignored));

// Append a string
PyObject *VariantBuilder_append_string(VariantBuilderObject *self, PyObject *args);

// Append null
PyObject *VariantBuilder_append_null(VariantBuilderObject *self, PyObject *Py_UNUSED(ignored));

// Append a boolean
PyObject *VariantBuilder_append_boolean(VariantBuilderObject *self, PyObject *args);

// Append a long
PyObject *VariantBuilder_append_long(VariantBuilderObject *self, PyObject *args);

// Append a double
PyObject *VariantBuilder_append_double(VariantBuilderObject *self, PyObject *args);

// Append a decimal
PyObject *VariantBuilder_append_decimal(VariantBuilderObject *self, PyObject *args);

// Append a date
PyObject *VariantBuilder_append_date(VariantBuilderObject *self, PyObject *args);

// Append a timestamp
PyObject *VariantBuilder_append_timestamp(VariantBuilderObject *self, PyObject *args);

// Append a timestamp_ntz
PyObject *VariantBuilder_append_timestamp_ntz(VariantBuilderObject *self, PyObject *args);

// Append a float
PyObject *VariantBuilder_append_float(VariantBuilderObject *self, PyObject *args);

// Append binary data
PyObject *VariantBuilder_append_binary(VariantBuilderObject *self, PyObject *args);

// Append a UUID
PyObject *VariantBuilder_append_uuid(VariantBuilderObject *self, PyObject *args);

// Add a key to the dictionary
PyObject *VariantBuilder_add_key(VariantBuilderObject *self, PyObject *args);

// Get the current write position
PyObject *VariantBuilder_get_write_pos(VariantBuilderObject *self, PyObject *Py_UNUSED(ignored));

// Finish writing an object
PyObject *VariantBuilder_finish_writing_object(VariantBuilderObject *self, PyObject *args);

// Finish writing an array
PyObject *VariantBuilder_finish_writing_array(VariantBuilderObject *self, PyObject *args);

// Append a variant
PyObject *VariantBuilder_append_variant(VariantBuilderObject *self, PyObject *args);

// Shallow append a variant
PyObject *VariantBuilder_shallow_append_variant(VariantBuilderObject *self, PyObject *args);

// Build from JSON data
PyObject *VariantBuilder_build_json(VariantBuilderObject *self, PyObject *args);

// Initialize the VariantBuilder type
void init_variant_builder_type(void);

// Expose check_capacity for json_parser.c
int check_capacity(VariantBuilderObject *self, int additional);

#endif /* VARIANT_BUILDER_H */
