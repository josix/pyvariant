#define PY_SSIZE_T_CLEAN
#include <Python.h>
#include "variant.h"
#include "variant_builder.h"
#include "variant_schema.h"
#include "shredding_utils.h"

// Module initialization function
static PyModuleDef variant_module = {
    PyModuleDef_HEAD_INIT,
    .m_name = "variant_extension",
    .m_doc = "C extension for Variant data type",
    .m_size = -1,
};

// Module initialization
PyMODINIT_FUNC PyInit_variant_extension(void) {
    PyObject *m;
    
    // Initialize the module
    m = PyModule_Create(&variant_module);
    if (m == NULL)
        return NULL;
    
    // Initialize types
    init_variant_type();
    init_variant_builder_type();
    init_variant_schema_type();
    // init_shredding_utils();  // Will be enabled later
    
    // Add types to the module
    if (PyType_Ready(&VariantType) < 0)
        return NULL;
    Py_INCREF(&VariantType);
    PyModule_AddObject(m, "Variant", (PyObject *)&VariantType);
    
    if (PyType_Ready(&VariantBuilderType) < 0)
        return NULL;
    Py_INCREF(&VariantBuilderType);
    PyModule_AddObject(m, "VariantBuilder", (PyObject *)&VariantBuilderType);
    
    if (PyType_Ready(&VariantSchemaType) < 0)
        return NULL;
    Py_INCREF(&VariantSchemaType);
    PyModule_AddObject(m, "VariantSchema", (PyObject *)&VariantSchemaType);
    
    // Add constants
    PyModule_AddIntConstant(m, "BASIC_TYPE_BITS", BASIC_TYPE_BITS);
    PyModule_AddIntConstant(m, "BASIC_TYPE_MASK", BASIC_TYPE_MASK);
    PyModule_AddIntConstant(m, "TYPE_INFO_MASK", TYPE_INFO_MASK);
    PyModule_AddIntConstant(m, "MAX_SHORT_STR_SIZE", MAX_SHORT_STR_SIZE);
    
    PyModule_AddIntConstant(m, "PRIMITIVE", PRIMITIVE);
    PyModule_AddIntConstant(m, "SHORT_STR", SHORT_STR);
    PyModule_AddIntConstant(m, "OBJECT", OBJECT);
    PyModule_AddIntConstant(m, "ARRAY", ARRAY);
    
    PyModule_AddIntConstant(m, "NULL_TYPE", NULL_TYPE);
    PyModule_AddIntConstant(m, "TRUE_TYPE", TRUE_TYPE);
    PyModule_AddIntConstant(m, "FALSE_TYPE", FALSE_TYPE);
    PyModule_AddIntConstant(m, "INT1", INT1);
    PyModule_AddIntConstant(m, "INT2", INT2);
    PyModule_AddIntConstant(m, "INT4", INT4);
    PyModule_AddIntConstant(m, "INT8", INT8);
    PyModule_AddIntConstant(m, "DOUBLE", DOUBLE);
    PyModule_AddIntConstant(m, "DECIMAL4", DECIMAL4);
    PyModule_AddIntConstant(m, "DECIMAL8", DECIMAL8);
    PyModule_AddIntConstant(m, "DECIMAL16", DECIMAL16);
    PyModule_AddIntConstant(m, "DATE", DATE);
    PyModule_AddIntConstant(m, "TIMESTAMP", TIMESTAMP);
    PyModule_AddIntConstant(m, "TIMESTAMP_NTZ", TIMESTAMP_NTZ);
    PyModule_AddIntConstant(m, "FLOAT", FLOAT);
    PyModule_AddIntConstant(m, "BINARY", BINARY);
    PyModule_AddIntConstant(m, "LONG_STR", LONG_STR);
    PyModule_AddIntConstant(m, "UUID", UUID);
    
    PyModule_AddIntConstant(m, "VERSION", VERSION);
    PyModule_AddIntConstant(m, "VERSION_MASK", VERSION_MASK);
    
    PyModule_AddIntConstant(m, "U8_MAX", U8_MAX);
    PyModule_AddIntConstant(m, "U16_MAX", U16_MAX);
    PyModule_AddIntConstant(m, "U24_MAX", U24_MAX);
    PyModule_AddIntConstant(m, "U24_SIZE", U24_SIZE);
    PyModule_AddIntConstant(m, "U32_SIZE", U32_SIZE);
    
    PyModule_AddIntConstant(m, "SIZE_LIMIT", SIZE_LIMIT);
    
    PyModule_AddIntConstant(m, "MAX_DECIMAL4_PRECISION", MAX_DECIMAL4_PRECISION);
    PyModule_AddIntConstant(m, "MAX_DECIMAL8_PRECISION", MAX_DECIMAL8_PRECISION);
    PyModule_AddIntConstant(m, "MAX_DECIMAL16_PRECISION", MAX_DECIMAL16_PRECISION);
    
    return m;
}
