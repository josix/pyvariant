import unittest
from variant_extension import Variant, VariantBuilder

class TestVariant(unittest.TestCase):
    def test_simple_variant(self):
        # Create a simple variant with a string value
        builder = VariantBuilder()
        builder.append_string("Hello, world!")
        variant = builder.result()
        
        # Check the type and value
        self.assertEqual(variant.get_type(), "STRING")
        self.assertEqual(variant.get_string(), "Hello, world!")
    
    def test_object_variant(self):
        # Create a variant with an object value
        json_str = '{"name": "John", "age": 30, "is_active": true}'
        variant = VariantBuilder.parse_json(json_str, False)
        
        # Check the type and fields
        self.assertEqual(variant.get_type(), "OBJECT")
        self.assertEqual(variant.object_size(), 3)
        
        # Check field values
        name_field = variant.get_field_by_key("name")
        self.assertEqual(name_field.get_string(), "John")
        
        age_field = variant.get_field_by_key("age")
        self.assertEqual(age_field.get_long(), 30)
        
        is_active_field = variant.get_field_by_key("is_active")
        self.assertTrue(is_active_field.get_boolean())
    
    def test_array_variant(self):
        # Create a variant with an array value
        json_str = '[1, 2, 3, 4, 5]'
        variant = VariantBuilder.parse_json(json_str, False)
        
        # Check the type and size
        self.assertEqual(variant.get_type(), "ARRAY")
        self.assertEqual(variant.array_size(), 5)
        
        # Check element values
        for i in range(5):
            element = variant.get_element_at_index(i)
            self.assertEqual(element.get_long(), i + 1)
    
    def test_to_json(self):
        # Create a complex variant
        json_str = '{"name": "John", "age": 30, "is_active": true, "scores": [85, 90, 95]}'
        variant = VariantBuilder.parse_json(json_str, False)
        
        # Convert back to JSON
        result_json = variant.to_json()
        
        # Parse the result JSON and check values
        result_variant = VariantBuilder.parse_json(result_json, False)
        
        self.assertEqual(result_variant.get_field_by_key("name").get_string(), "John")
        self.assertEqual(result_variant.get_field_by_key("age").get_long(), 30)
        self.assertTrue(result_variant.get_field_by_key("is_active").get_boolean())
        
        scores = result_variant.get_field_by_key("scores")
        self.assertEqual(scores.array_size(), 3)
        self.assertEqual(scores.get_element_at_index(0).get_long(), 85)
        self.assertEqual(scores.get_element_at_index(1).get_long(), 90)
        self.assertEqual(scores.get_element_at_index(2).get_long(), 95)

class TestZeroCopy(unittest.TestCase):
    def test_field_returns_correct_value(self):
        v = VariantBuilder.parse_json('{"name": "John", "age": 30}', False)
        self.assertEqual(v.get_field_by_key("name").get_string(), "John")
        self.assertEqual(v.get_field_by_key("age").get_long(), 30)

    def test_parent_delete_child_survives(self):
        v = VariantBuilder.parse_json('{"name": "John"}', False)
        child = v.get_field_by_key("name")
        del v
        self.assertEqual(child.get_string(), "John")

    def test_deep_nesting(self):
        v = VariantBuilder.parse_json('{"a": {"b": {"c": "deep"}}}', False)
        c = v.get_field_by_key("a").get_field_by_key("b").get_field_by_key("c")
        del v
        self.assertEqual(c.get_string(), "deep")

    def test_array_element_survives(self):
        v = VariantBuilder.parse_json('[1, 2, 3]', False)
        elem = v.get_element_at_index(1)
        del v
        self.assertEqual(elem.get_long(), 2)

class TestCJsonParser(unittest.TestCase):
    def test_empty_object(self):
        v = VariantBuilder.parse_json('{}', False)
        self.assertEqual(v.object_size(), 0)

    def test_empty_array(self):
        v = VariantBuilder.parse_json('[]', False)
        self.assertEqual(v.array_size(), 0)

    def test_string_escapes(self):
        v = VariantBuilder.parse_json('{"k": "hello\\nworld\\t\\"q\\""}', False)
        self.assertEqual(v.get_field_by_key("k").get_string(), 'hello\nworld\t"q"')

    def test_unicode_escape(self):
        v = VariantBuilder.parse_json('{"k": "\\u0041\\u0042"}', False)
        self.assertEqual(v.get_field_by_key("k").get_string(), "AB")

    def test_large_int(self):
        v = VariantBuilder.parse_json('{"n": 9223372036854775807}', False)
        self.assertEqual(v.get_field_by_key("n").get_long(), 9223372036854775807)

    def test_negative_number(self):
        v = VariantBuilder.parse_json('{"n": -42}', False)
        self.assertEqual(v.get_field_by_key("n").get_long(), -42)

    def test_double(self):
        v = VariantBuilder.parse_json('{"d": 3.14}', False)
        self.assertAlmostEqual(v.get_field_by_key("d").get_double(), 3.14)

    def test_scientific_notation(self):
        v = VariantBuilder.parse_json('{"d": 1.5e10}', False)
        self.assertAlmostEqual(v.get_field_by_key("d").get_double(), 1.5e10)

    def test_null_bool(self):
        v = VariantBuilder.parse_json('{"a": null, "b": true, "c": false}', False)
        self.assertEqual(v.get_field_by_key("a").get_type(), "NULL")
        self.assertTrue(v.get_field_by_key("b").get_boolean())
        self.assertFalse(v.get_field_by_key("c").get_boolean())

    def test_nested_complex(self):
        j = '{"a": [1, {"b": [2, 3]}, "c"], "d": null}'
        v = VariantBuilder.parse_json(j, False)
        arr = v.get_field_by_key("a")
        self.assertEqual(arr.array_size(), 3)
        self.assertEqual(arr.get_element_at_index(0).get_long(), 1)
        inner = arr.get_element_at_index(1)
        self.assertEqual(inner.get_field_by_key("b").get_element_at_index(0).get_long(), 2)

    def test_roundtrip(self):
        j = '{"age":30,"name":"John","scores":[85,90,95]}'
        v = VariantBuilder.parse_json(j, False)
        result_json = v.to_json()
        v2 = VariantBuilder.parse_json(result_json, False)
        self.assertEqual(v2.get_field_by_key("name").get_string(), "John")
        self.assertEqual(v2.get_field_by_key("age").get_long(), 30)

class TestErrorHandling(unittest.TestCase):
    def test_invalid_json(self):
        with self.assertRaises((ValueError, Exception)):
            VariantBuilder.parse_json("{invalid}", False)

    def test_empty_string(self):
        with self.assertRaises((ValueError, Exception)):
            VariantBuilder.parse_json("", False)

if __name__ == '__main__':
    unittest.main()
