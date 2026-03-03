#include "shredding_utils.h"
#include "variant_builder.h"
#include <structmember.h>

// Define the ShreddedRow type object
PyTypeObject ShreddedRowType = {
    PyVarObject_HEAD_INIT(NULL, 0)
    .tp_name = "variant_extension.ShreddedRow",
    .tp_doc = "ShreddedRow interface",
    .tp_basicsize = sizeof(ShreddedRowObject),
    .tp_itemsize = 0,
    .tp_flags = Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE,
};

// Method definitions for ShreddingUtils
static PyMethodDef ShreddingUtils_methods[] = {
    {"rebuild", (PyCFunction)ShreddingUtils_rebuild, METH_VARARGS, "Rebuild a variant from a shredded row"},
    {NULL}  /* Sentinel */
};

// Rebuild a variant from a shredded row
PyObject *ShreddingUtils_rebuild(PyObject *self, PyObject *args) {
    PyObject *row;
    PyObject *schema;
    
    if (!PyArg_ParseTuple(args, "OO", &row, &schema))
        return NULL;
    
    // Check if schema is a VariantSchema
    if (!PyObject_IsInstance(schema, (PyObject *)&VariantSchemaType)) {
        PyErr_SetString(PyExc_TypeError, "Expected VariantSchema object");
        return NULL;
    }
    
    VariantSchemaObject *schema_obj = (VariantSchemaObject *)schema;
    
    // Check if metadata exists
    if (schema_obj->top_level_metadata_idx < 0) {
        PyErr_SetString(PyExc_ValueError, "Malformed variant: missing metadata");
        return NULL;
    }
    
    // Get is_null_at method from row
    PyObject *is_null_at = PyObject_GetAttrString(row, "is_null_at");
    if (is_null_at == NULL)
        return NULL;
    
    // Check if metadata is null
    PyObject *is_metadata_null = PyObject_CallFunctionObjArgs(is_null_at, PyLong_FromLong(schema_obj->top_level_metadata_idx), NULL);
    if (is_metadata_null == NULL) {
        Py_DECREF(is_null_at);
        return NULL;
    }
    
    if (PyObject_IsTrue(is_metadata_null)) {
        Py_DECREF(is_null_at);
        Py_DECREF(is_metadata_null);
        PyErr_SetString(PyExc_ValueError, "Malformed variant: null metadata");
        return NULL;
    }
    
    Py_DECREF(is_metadata_null);
    
    // Get get_binary method from row
    PyObject *get_binary = PyObject_GetAttrString(row, "get_binary");
    if (get_binary == NULL) {
        Py_DECREF(is_null_at);
        return NULL;
    }
    
    // Get metadata
    PyObject *metadata = PyObject_CallFunctionObjArgs(get_binary, PyLong_FromLong(schema_obj->top_level_metadata_idx), NULL);
    if (metadata == NULL) {
        Py_DECREF(is_null_at);
        Py_DECREF(get_binary);
        return NULL;
    }
    
    // Check if schema is unshredded
    PyObject *is_unshredded = VariantSchema_is_unshredded(schema_obj, NULL);
    if (is_unshredded == NULL) {
        Py_DECREF(is_null_at);
        Py_DECREF(get_binary);
        Py_DECREF(metadata);
        return NULL;
    }
    
    if (PyObject_IsTrue(is_unshredded)) {
        // Unshredded variant
        Py_DECREF(is_unshredded);
        
        // Check if value is null
        PyObject *is_value_null = PyObject_CallFunctionObjArgs(is_null_at, PyLong_FromLong(schema_obj->variant_idx), NULL);
        if (is_value_null == NULL) {
            Py_DECREF(is_null_at);
            Py_DECREF(get_binary);
            Py_DECREF(metadata);
            return NULL;
        }
        
        if (PyObject_IsTrue(is_value_null)) {
            Py_DECREF(is_null_at);
            Py_DECREF(get_binary);
            Py_DECREF(metadata);
            Py_DECREF(is_value_null);
            PyErr_SetString(PyExc_ValueError, "Malformed variant: null value");
            return NULL;
        }
        
        Py_DECREF(is_value_null);
        
        // Get value
        PyObject *value = PyObject_CallFunctionObjArgs(get_binary, PyLong_FromLong(schema_obj->variant_idx), NULL);
        if (value == NULL) {
            Py_DECREF(is_null_at);
            Py_DECREF(get_binary);
            Py_DECREF(metadata);
            return NULL;
        }
        
        // Create variant
        PyObject *variant_args = PyTuple_New(2);
        if (variant_args == NULL) {
            Py_DECREF(is_null_at);
            Py_DECREF(get_binary);
            Py_DECREF(metadata);
            Py_DECREF(value);
            return NULL;
        }
        
        PyTuple_SET_ITEM(variant_args, 0, value);
        PyTuple_SET_ITEM(variant_args, 1, metadata);
        
        PyObject *variant = PyObject_CallObject((PyObject *)&VariantType, variant_args);
        Py_DECREF(variant_args);
        Py_DECREF(is_null_at);
        Py_DECREF(get_binary);
        
        return variant;
    }
    
    Py_DECREF(is_unshredded);
    
    // Create variant builder
    PyObject *builder_args = PyTuple_New(1);
    if (builder_args == NULL) {
        Py_DECREF(is_null_at);
        Py_DECREF(get_binary);
        Py_DECREF(metadata);
        return NULL;
    }
    
    PyTuple_SET_ITEM(builder_args, 0, PyBool_FromLong(0));  // allow_duplicate_keys = False
    
    PyObject *builder = PyObject_CallObject((PyObject *)&VariantBuilderType, builder_args);
    Py_DECREF(builder_args);
    
    if (builder == NULL) {
        Py_DECREF(is_null_at);
        Py_DECREF(get_binary);
        Py_DECREF(metadata);
        return NULL;
    }
    
    // Rebuild variant
    PyObject *rebuild_result = PyObject_CallMethod(builder, "result", NULL);
    if (rebuild_result == NULL) {
        Py_DECREF(is_null_at);
        Py_DECREF(get_binary);
        Py_DECREF(metadata);
        Py_DECREF(builder);
        return NULL;
    }
    
    Py_DECREF(is_null_at);
    Py_DECREF(get_binary);
    Py_DECREF(builder);
    
    // Create variant
    PyObject *variant_args = PyTuple_New(2);
    if (variant_args == NULL) {
        Py_DECREF(metadata);
        Py_DECREF(rebuild_result);
        return NULL;
    }
    
    PyObject *value = PyObject_GetAttrString(rebuild_result, "value");
    Py_DECREF(rebuild_result);
    if (value == NULL) {
        Py_DECREF(metadata);
        Py_DECREF(variant_args);
        return NULL;
    }
    
    PyTuple_SET_ITEM(variant_args, 0, value);
    PyTuple_SET_ITEM(variant_args, 1, metadata);
    
    PyObject *variant = PyObject_CallObject((PyObject *)&VariantType, variant_args);
    Py_DECREF(variant_args);
    
    return variant;
}

// Initialize the ShreddingUtils module
void init_shredding_utils(void) {
    // Initialize ShreddedRow type
    if (PyType_Ready(&ShreddedRowType) < 0)
        return;
}
