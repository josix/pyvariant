from setuptools import setup, Extension
import os

# Define the extension module
variant_module = Extension(
    'variant_extension',
    sources=[
        'variant_module.c',
        'variant.c',
        'variant_builder.c',
        'variant_util.c',
        'variant_schema.c',
        'json_parser.c',
        # 'shredding_utils.c'
    ],
    include_dirs=['.'],
    extra_compile_args=['-std=c99', '-Wall', '-Wextra', '-O2']
)

# Setup the extension
setup(
    name='variant_extension',
    version='1.0',
    description='C extension for Variant data type',
    ext_modules=[variant_module],
)
