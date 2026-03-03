#include "variant_schema.h"
#include <structmember.h>

// Define the VariantSchema type object
PyTypeObject VariantSchemaType = {
    PyVarObject_HEAD_INIT(NULL, 0)
    .tp_name = "variant_extension.VariantSchema",
    .tp_doc = "VariantSchema object",
    .tp_basicsize = sizeof(VariantSchemaObject),
    .tp_itemsize = 0,
    .tp_flags = Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE,
    .tp_new = VariantSchema_new,
    .tp_init = (initproc)VariantSchema_init,
    .tp_dealloc = (destructor)VariantSchema_dealloc,
    .tp_str = (reprfunc)VariantSchema_str,
    .tp_methods = NULL,  // Will be set later
};

// Method definitions for VariantSchema
static PyMethodDef VariantSchema_methods[] = {
    {"is_unshredded", (PyCFunction)VariantSchema_is_unshredded, METH_NOARGS, "Check if the schema is unshredded"},
    {NULL}  /* Sentinel */
};

// Member definitions for VariantSchema
static PyMemberDef VariantSchema_members[] = {
    {"typed_idx", T_INT, offsetof(VariantSchemaObject, typed_idx), 0, "typed_idx"},
    {"variant_idx", T_INT, offsetof(VariantSchemaObject, variant_idx), 0, "variant_idx"},
    {"top_level_metadata_idx", T_INT, offsetof(VariantSchemaObject, top_level_metadata_idx), 0, "top_level_metadata_idx"},
    {"num_fields", T_INT, offsetof(VariantSchemaObject, num_fields), 0, "num_fields"},
    {"scalar_schema", T_OBJECT, offsetof(VariantSchemaObject, scalar_schema), 0, "scalar_schema"},
    {"object_schema", T_OBJECT, offsetof(VariantSchemaObject, object_schema), 0, "object_schema"},
    {"object_schema_map", T_OBJECT, offsetof(VariantSchemaObject, object_schema_map), 0, "object_schema_map"},
    {"array_schema", T_OBJECT, offsetof(VariantSchemaObject, array_schema), 0, "array_schema"},
    {NULL}  /* Sentinel */
};

// Create a new VariantSchema object
PyObject *VariantSchema_new(PyTypeObject *type, PyObject *args, PyObject *kwds) {
    VariantSchemaObject *self;
    self = (VariantSchemaObject *)type->tp_alloc(type, 0);
    if (self != NULL) {
        self->typed_idx = -1;
        self->variant_idx = -1;
        self->top_level_metadata_idx = -1;
        self->num_fields = 0;
        self->scalar_schema = Py_None;
        Py_INCREF(Py_None);
        self->object_schema = Py_None;
        Py_INCREF(Py_None);
        self->object_schema_map = Py_None;
        Py_INCREF(Py_None);
        self->array_schema = Py_None;
        Py_INCREF(Py_None);
    }
    return (PyObject *)self;
}

// Initialize a VariantSchema object
int VariantSchema_init(VariantSchemaObject *self, PyObject *args, PyObject *kwds) {
    static char *kwlist[] = {"typed_idx", "variant_idx", "top_level_metadata_idx", "num_fields",
                            "scalar_schema", "object_schema", "array_schema", NULL};
    PyObject *scalar_schema = NULL;
    PyObject *object_schema = NULL;
    PyObject *array_schema = NULL;
    int typed_idx = -1;
    int variant_idx = -1;
    int top_level_metadata_idx = -1;
    int num_fields = 0;

    if (!PyArg_ParseTupleAndKeywords(args, kwds, "iiii|OOO", kwlist,
                                     &typed_idx, &variant_idx, &top_level_metadata_idx, &num_fields,
                                     &scalar_schema, &object_schema, &array_schema))
        return -1;

    self->typed_idx = typed_idx;
    self->variant_idx = variant_idx;
    self->top_level_metadata_idx = top_level_metadata_idx;
    self->num_fields = num_fields;

    if (scalar_schema) {
        Py_DECREF(self->scalar_schema);
        Py_INCREF(scalar_schema);
        self->scalar_schema = scalar_schema;
    }

    if (object_schema) {
        Py_DECREF(self->object_schema);
        Py_INCREF(object_schema);
        self->object_schema = object_schema;

        // Create object_schema_map
        if (object_schema != Py_None) {
            Py_DECREF(self->object_schema_map);
            self->object_schema_map = PyDict_New();
            if (self->object_schema_map == NULL)
                return -1;

            // Populate object_schema_map
            Py_ssize_t size = PyList_Size(object_schema);
            for (Py_ssize_t i = 0; i < size; i++) {
                PyObject *field = PyList_GetItem(object_schema, i);
                PyObject *field_name = PyObject_GetAttrString(field, "fieldName");
                if (field_name == NULL)
                    return -1;

                PyObject *index = PyLong_FromLong(i);
                if (index == NULL) {
                    Py_DECREF(field_name);
                    return -1;
                }

                if (PyDict_SetItem(self->object_schema_map, field_name, index) < 0) {
                    Py_DECREF(field_name);
                    Py_DECREF(index);
                    return -1;
                }

                Py_DECREF(field_name);
                Py_DECREF(index);
            }
        }
    }

    if (array_schema) {
        Py_DECREF(self->array_schema);
        Py_INCREF(array_schema);
        self->array_schema = array_schema;
    }

    return 0;
}

// Deallocate a VariantSchema object
void VariantSchema_dealloc(VariantSchemaObject *self) {
    Py_XDECREF(self->scalar_schema);
    Py_XDECREF(self->object_schema);
    Py_XDECREF(self->object_schema_map);
    Py_XDECREF(self->array_schema);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

// Check if the schema is unshredded
PyObject *VariantSchema_is_unshredded(VariantSchemaObject *self, PyObject *Py_UNUSED(ignored)) {
    bool is_unshredded = (self->top_level_metadata_idx >= 0 && 
                          self->variant_idx >= 0 && 
                          self->typed_idx < 0);
    return PyBool_FromLong(is_unshredded);
}

// String representation
PyObject *VariantSchema_str(VariantSchemaObject *self) {
    return PyUnicode_FromFormat(
        "VariantSchema{typedIdx=%d, variantIdx=%d, topLevelMetadataIdx=%d, numFields=%d, "
        "scalarSchema=%R, objectSchema=%R, arraySchema=%R}",
        self->typed_idx, self->variant_idx, self->top_level_metadata_idx, self->num_fields,
        self->scalar_schema, self->object_schema, self->array_schema);
}

// Initialize the VariantSchema type
void init_variant_schema_type(void) {
    VariantSchemaType.tp_methods = VariantSchema_methods;
    VariantSchemaType.tp_members = VariantSchema_members;
}
