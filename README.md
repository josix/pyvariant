# Variant Encoding for Python

A Python implementation of the [Apache Parquet Variant Encoding spec](https://github.com/apache/parquet-format/blob/master/VariantEncoding.md) — a binary format for semi-structured data (JSON) that enables efficient storage, partial reads, and columnar shredding in analytical workloads.

## The Problem

Modern data pipelines frequently store JSON in columnar formats like Parquet. The standard approach has significant costs:

1. **Full-parse overhead**: Every query must `json.loads()` entire JSON strings, even when only 1-2 fields are needed
2. **Memory bloat**: Parsed Python dicts use 5-10x more memory than the raw JSON string
3. **No columnar statistics**: JSON stored as strings cannot leverage Parquet's min/max stats for predicate pushdown
4. **Schema rigidity**: Adding new JSON fields requires schema migrations or storing everything as opaque strings

## How Variant Encoding Solves These Problems

### 1. Zero-Parse Reads from Parquet

Variant encoding stores JSON as compact binary. When data is pre-encoded in Parquet, reading a field requires **zero parsing** — just pointer arithmetic over raw bytes.

```
Traditional:  Parquet -> JSON string -> json.loads() -> Python dict -> dict["name"]
Variant:      Parquet -> raw bytes   -> binary offset lookup -> value
```

**Benchmark result**: 5-10x faster than `json.loads` for reading fields from stored data.

### 2. Partial Projection (Skip What You Don't Need)

With a 200-field JSON object, `json.loads` must create all 200 Python string keys and value objects. Variant binary uses offset-based lookup — accessing 1 field costs the same regardless of object size.

**Benchmark result**: Up to 80x faster when projecting 1 field from a 200-field object.

### 3. Memory Efficiency

Variant binary is a compact byte representation. Holding 5,000 rows as variant bytes uses ~5x less memory than the equivalent Python dicts.

| Storage | Memory per row |
|---------|---------------|
| Python dicts | ~3,500 bytes |
| Variant binary | ~700 bytes |

### 4. Columnar Shredding

Variant values can be "shredded" into typed Parquet columns while preserving the ability to reconstruct the original JSON. This enables:

- **Predicate pushdown**: `WHERE price > 100` uses Parquet column statistics
- **Column pruning**: Only read columns for projected fields
- **Typed aggregation**: `SUM(price)` operates on native int64 column, not parsed strings

### 5. Schema Evolution

New fields appear automatically in the variant binary without schema changes. Old fields remain accessible. No `ALTER TABLE` needed.

## Quick Start

### Build the C Extension

```bash
cd python/variant_extension
uv run python setup.py build_ext --inplace
```

### Run Tests

```bash
cd python/variant_extension
uv run python -m pytest test_variant.py -v
```

### Run Benchmarks

```bash
cd python/variant_extension
uv run python benchmark.py
```

### Basic Usage

```python
from variant_extension import Variant, VariantBuilder

# Encode JSON to variant binary
v = VariantBuilder.parse_json('{"name": "Alice", "age": 30}', False)

# Access fields without parsing JSON
name = v.get_field_by_key("name")
print(name.get_string())  # "Alice"

# Store as bytes for Parquet
value_bytes = v.get_value()
metadata_bytes = v.get_metadata()

# Reconstruct from stored bytes (zero parse cost)
v2 = Variant(value_bytes, metadata_bytes)
print(v2.get_field_by_key("age").get_long())  # 30

# Convert back to JSON
print(v2.to_json())  # {"name":"Alice","age":30}
```

## C Extension Performance Optimizations

The C extension includes several optimizations for field access:

- **Zero-copy metadata comparison**: Key lookups use `memcmp` directly against the metadata buffer — no malloc/free per comparison
- **Cached object headers**: `FieldLookupCache` parses the object header once and reuses it for subsequent field accesses on the same object
- **METH_O calling convention**: Avoids Python tuple unpacking overhead for `get_field_by_key`
- **Fast-path JSON parsing**: Simple strings (no escape sequences) are written directly to the variant buffer without intermediate allocation
- **Zero-copy key storage**: During JSON parsing, field keys point directly into the input buffer when possible

## Benchmark Summary

Run `benchmark.py` to see results on your hardware. Typical results:

| Scenario | Variant vs json.loads |
|----------|----------------------|
| Parquet read (1 field, 1000 rows) | **5-10x faster** |
| Partial projection (1 of 200 fields) | **50-80x faster** |
| Deep nesting (6 levels) | **2-3x faster** |
| End-to-end query (filter + project) | **5-8x faster** |
| Memory (5000 rows) | **5x less** |
| Encoding throughput | 1.5-2x slower (expected) |
| Pre-parsed dict lookup | 2-6x slower (expected) |

The encoding throughput tradeoff is acceptable because encoding happens once at write time, while reads happen many times. Python's `json.loads` is a 15-year-old optimized C implementation — the goal is not to beat it at parsing, but to avoid parsing entirely.

## License

Apache 2.0
