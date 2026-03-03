#ifndef JSON_PARSER_H
#define JSON_PARSER_H
#include "variant_builder.h"

int json_parse_to_variant(const char *json_str, int json_len, VariantBuilderObject *builder);

#endif
