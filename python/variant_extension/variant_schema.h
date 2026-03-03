#ifndef VARIANT_SCHEMA_H
#define VARIANT_SCHEMA_H

#include <Python.h>
#include <stdint.h>
#include <stdbool.h>

typedef struct {
    PyObject_HEAD;
    int typed_idx;
    int variant_idx;
    int top_level_metadata_idx;
    int num_fields;
    PyObject *scalar_schema;
    PyObject *object_schema;
    PyObject *object_schema_map;
    PyObject *array_schema;
} VariantSchemaObject;

// Type declaration
extern PyTypeObject VariantSchemaType;

// Create a new VariantSchema object
PyObject *VariantSchema_new(PyTypeObject *type, PyObject *args, PyObject *kwds);

// Initialize a VariantSchema object
int VariantSchema_init(VariantSchemaObject *self, PyObject *args, PyObject *kwds);

// Deallocate a VariantSchema object
void VariantSchema_dealloc(VariantSchemaObject *self);

// Check if the schema is unshredded
PyObject *VariantSchema_is_unshredded(VariantSchemaObject *self, PyObject *Py_UNUSED(ignored));

// String representation
PyObject *VariantSchema_str(VariantSchemaObject *self);

// Initialize the VariantSchema type
void init_variant_schema_type(void);

#endif /* VARIANT_SCHEMA_H */
