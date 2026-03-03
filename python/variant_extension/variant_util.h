#ifndef VARIANT_UTIL_H
#define VARIANT_UTIL_H

#include <stdint.h>
#include <stdbool.h>

// Thread-local error message storage
extern __thread const char *variant_last_error;

// Constants
#define BASIC_TYPE_BITS 2
#define BASIC_TYPE_MASK 0x3
#define TYPE_INFO_MASK 0x3F
#define MAX_SHORT_STR_SIZE 0x3F

// Basic types
#define PRIMITIVE 0
#define SHORT_STR 1
#define OBJECT 2
#define ARRAY 3

// Primitive types
#define NULL_TYPE 0
#define TRUE_TYPE 1
#define FALSE_TYPE 2
#define INT1 3
#define INT2 4
#define INT4 5
#define INT8 6
#define DOUBLE 7
#define DECIMAL4 8
#define DECIMAL8 9
#define DECIMAL16 10
#define DATE 11
#define TIMESTAMP 12
#define TIMESTAMP_NTZ 13
#define FLOAT 14
#define BINARY 15
#define LONG_STR 16
#define UUID 20

// Version
#define VERSION 1
#define VERSION_MASK 0x0F

// Size limits
#define U8_MAX 0xFF
#define U16_MAX 0xFFFF
#define U24_MAX 0xFFFFFF
#define U24_SIZE 3
#define U32_SIZE 4
#define SIZE_LIMIT (U24_MAX + 1)

// Decimal precision limits
#define MAX_DECIMAL4_PRECISION 9
#define MAX_DECIMAL8_PRECISION 18
#define MAX_DECIMAL16_PRECISION 38

// Variant types
typedef enum {
    TYPE_OBJECT,
    TYPE_ARRAY,
    TYPE_NULL,
    TYPE_BOOLEAN,
    TYPE_LONG,
    TYPE_STRING,
    TYPE_DOUBLE,
    TYPE_DECIMAL,
    TYPE_DATE,
    TYPE_TIMESTAMP,
    TYPE_TIMESTAMP_NTZ,
    TYPE_FLOAT,
    TYPE_BINARY,
    TYPE_UUID
} VariantValueType;

// Utility functions
void write_long(uint8_t *bytes, int pos, int64_t value, int num_bytes);
uint8_t primitive_header(int type);
uint8_t short_str_header(int size);
uint8_t object_header(bool large_size, int id_size, int offset_size);
uint8_t array_header(bool large_size, int offset_size);
int check_index(int pos, int length);
int64_t read_long(const uint8_t *bytes, int pos, int num_bytes, int *error);
int read_unsigned(const uint8_t *bytes, int pos, int num_bytes, int *error);
int get_type_info(const uint8_t *value, int pos);
VariantValueType get_type(const uint8_t *value, int pos, int *error);
int value_size(const uint8_t *value, int pos);
bool get_boolean(const uint8_t *value, int pos, int *error);
int64_t get_long(const uint8_t *value, int pos, int *error);
double get_double(const uint8_t *value, int pos, int *error);
int get_decimal_str(const uint8_t *value, int pos, char *result, int result_size);
float get_float(const uint8_t *value, int pos, int *error);
int get_binary(const uint8_t *value, int pos, uint8_t **result, int *size);
int get_string(const uint8_t *value, int pos, char **result, int *size);
int get_uuid_bytes(const uint8_t *value, int pos, uint8_t *uuid_bytes);
int handle_object(const uint8_t *value, int pos, int *size, int *id_size, int *offset_size,
                  int *id_start, int *offset_start, int *data_start);
int object_size(const uint8_t *value, int pos);
int get_field_by_key(const uint8_t *value, const uint8_t *metadata, int pos, const char *key);
int get_field_by_key_len(const uint8_t *value, const uint8_t *metadata, int pos, const char *key, int key_len);
bool get_field_at_index(const uint8_t *value, const uint8_t *metadata, int pos, int index, char **key, int *field_pos);
int array_size(const uint8_t *value, int pos);
int get_element_at_index(const uint8_t *value, int pos, int index);
char *to_json(const uint8_t *value, const uint8_t *metadata, int pos, const char *zone_id);
char *get_metadata_key(const uint8_t *metadata, int id);
int get_metadata_key_ptr(const uint8_t *metadata, int id, const char **out_ptr, int *out_len);
int metadata_key_equals(const uint8_t *metadata, int id, const char *key, int key_len);
int metadata_key_compare(const uint8_t *metadata, int id, const char *key, int key_len, int *out_cmp);

#endif /* VARIANT_UTIL_H */
