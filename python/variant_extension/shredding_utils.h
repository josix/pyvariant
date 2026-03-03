#ifndef SHREDDING_UTILS_H
#define SHREDDING_UTILS_H

#include <Python.h>
#include "variant.h"
#include "variant_schema.h"

// ShreddedRow interface
typedef struct {
    PyObject_HEAD;
    PyObject *is_null_at;
    PyObject *get_boolean;
    PyObject *get_byte;
    PyObject *get_short;
    PyObject *get_int;
    PyObject *get_long;
    PyObject *get_float;
    PyObject *get_double;
    PyObject *get_decimal;
    PyObject *get_string;
    PyObject *get_binary;
    PyObject *get_uuid;
    PyObject *get_struct;
    PyObject *get_array;
    PyObject *num_elements;
} ShreddedRowObject;

// ShreddedRow type declaration
extern PyTypeObject ShreddedRowType;

// Rebuild a variant from a shredded row
PyObject *ShreddingUtils_rebuild(PyObject *self, PyObject *args);

// Initialize the ShreddingUtils module
void init_shredding_utils(void);

#endif /* SHREDDING_UTILS_H */
