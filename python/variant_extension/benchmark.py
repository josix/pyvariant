"""
Variant Encoding Benchmark
===========================
Demonstrates where variant binary encoding outperforms json.loads:

1. Simulated Parquet reads (pre-encoded binary, zero parse cost)
2. Partial field projection (large objects, few fields needed)
3. Multi-row batch processing (N rows, extract specific fields)
4. Memory footprint comparison
5. Deep nesting traversal (access leaf without creating intermediate dicts)
"""
import json
import time
import sys
import tracemalloc
import gc

sys.path.insert(0, '.')
from variant_extension import Variant, VariantBuilder


# ---------------------------------------------------------------------------
# Helpers
# ---------------------------------------------------------------------------

def bench(label, func, iterations=50000, warmup=1000):
    """Run func `iterations` times and report us/op."""
    for _ in range(warmup):
        func()
    gc.disable()
    start = time.perf_counter()
    for _ in range(iterations):
        func()
    elapsed = time.perf_counter() - start
    gc.enable()
    per_op = elapsed / iterations * 1_000_000
    print(f"  {label}: {per_op:.2f} us/op  ({iterations} iters, {elapsed:.3f}s)")
    return per_op


def ratio_line(label_a, t_a, label_b, t_b):
    if t_a < t_b:
        print(f"  => {label_a} is {t_b / t_a:.1f}x faster")
    else:
        print(f"  => {label_b} is {t_a / t_b:.1f}x faster")


def section(title):
    print(f"\n{'=' * 70}")
    print(f"  {title}")
    print(f"{'=' * 70}")


# ---------------------------------------------------------------------------
# Test data
# ---------------------------------------------------------------------------

def make_row(i):
    """Simulate a realistic row: mix of types, some fields rarely queried."""
    return {
        "id": i,
        "name": f"user_{i}",
        "email": f"user_{i}@example.com",
        "active": i % 3 != 0,
        "score": 95.5 + (i % 100) * 0.1,
        "department": ["engineering", "marketing", "sales", "support"][i % 4],
        "tags": [f"tag_{j}" for j in range(5)],
        "address": {
            "street": f"{100 + i} Main St",
            "city": ["NYC", "SF", "LA", "CHI", "SEA"][i % 5],
            "zip": f"{10000 + i}"
        },
        # Bulk fields rarely queried (simulates wide schema)
        **{f"attr_{j}": f"val_{j}_{i}" for j in range(20)}
    }


SMALL_JSON = '{"name": "John", "age": 30, "city": "NYC"}'

# 30 fields per row, realistic structure
ROW_JSON = json.dumps(make_row(0))

# Wide object: 200 fields
WIDE_JSON = json.dumps({f"col_{i}": f"value_{i}" for i in range(200)})

# Deep nesting: 6 levels
DEEP_JSON = json.dumps({
    "l1": {"l2": {"l3": {"l4": {"l5": {"l6": {"value": 42}}}}}}
})

NUM_ROWS = 1000


# ---------------------------------------------------------------------------
# Benchmark 1: Simulated Parquet read (pre-encoded binary)
# ---------------------------------------------------------------------------

def bench_parquet_simulation():
    section("1. SIMULATED PARQUET READ (pre-encoded binary)")
    print("  Scenario: data is stored as variant binary in Parquet.")
    print("  Variant reads raw bytes (zero parse); JSON must json.loads().\n")

    # Pre-encode rows as variant binary (simulates what's stored in Parquet)
    variant_rows = []
    json_rows = []
    for i in range(NUM_ROWS):
        row = make_row(i)
        json_str = json.dumps(row)
        json_rows.append(json_str)
        v = VariantBuilder.parse_json(json_str, False)
        variant_rows.append((v.get_value(), v.get_metadata()))

    print(f"  Dataset: {NUM_ROWS} rows, {len(ROW_JSON)} bytes/row JSON, "
          f"{len(variant_rows[0][0]) + len(variant_rows[0][1])} bytes/row variant\n")

    # --- Access single field ("name") from each row ---
    print("  [Read 'name' from all rows]")

    def json_read_name():
        for s in json_rows:
            _ = json.loads(s)["name"]

    def variant_read_name():
        for val, meta in variant_rows:
            v = Variant(val, meta)
            _ = v.get_field_by_key("name")

    t1 = bench("json.loads + dict[key]", json_read_name, iterations=200)
    t2 = bench("variant (from bytes) + get_field", variant_read_name, iterations=200)
    ratio_line("variant", t2, "json.loads", t1)

    # --- Access 2 fields ("name", "email") from each row ---
    print("\n  [Read 'name' + 'email' from all rows]")

    def json_read_2():
        for s in json_rows:
            d = json.loads(s)
            _ = d["name"]
            _ = d["email"]

    def variant_read_2():
        for val, meta in variant_rows:
            v = Variant(val, meta)
            _ = v.get_field_by_key("name")
            _ = v.get_field_by_key("email")

    t1 = bench("json.loads + 2 fields", json_read_2, iterations=200)
    t2 = bench("variant + 2 fields", variant_read_2, iterations=200)
    ratio_line("variant", t2, "json.loads", t1)

    # --- Access nested field address.city ---
    print("\n  [Read 'address' -> 'city' from all rows]")

    def json_read_nested():
        for s in json_rows:
            _ = json.loads(s)["address"]["city"]

    def variant_read_nested():
        for val, meta in variant_rows:
            v = Variant(val, meta)
            addr = v.get_field_by_key("address")
            _ = addr.get_field_by_key("city")

    t1 = bench("json.loads + nested access", json_read_nested, iterations=200)
    t2 = bench("variant + nested access", variant_read_nested, iterations=200)
    ratio_line("variant", t2, "json.loads", t1)


# ---------------------------------------------------------------------------
# Benchmark 2: Partial projection on wide objects
# ---------------------------------------------------------------------------

def bench_partial_projection():
    section("2. PARTIAL PROJECTION (wide objects, few fields needed)")
    print("  Scenario: 200-field object, but query only needs 1-3 fields.")
    print("  json.loads creates ALL 200 Python string/value pairs.\n")

    wide_json = WIDE_JSON

    # Pre-encode
    v_wide = VariantBuilder.parse_json(wide_json, False)
    wide_value = v_wide.get_value()
    wide_meta = v_wide.get_metadata()

    print(f"  Object: 200 fields, {len(wide_json)} bytes JSON, "
          f"{len(wide_value) + len(wide_meta)} bytes variant\n")

    # --- Access 1 field ---
    print("  [Access 1 of 200 fields]")

    def json_1_of_200():
        return json.loads(wide_json)["col_100"]

    def variant_1_of_200():
        v = Variant(wide_value, wide_meta)
        return v.get_field_by_key("col_100")

    t1 = bench("json.loads (creates 200 objs) + 1 lookup", json_1_of_200, iterations=10000)
    t2 = bench("variant (from bytes) + 1 lookup", variant_1_of_200, iterations=10000)
    ratio_line("variant", t2, "json.loads", t1)

    # --- Access 3 fields ---
    print("\n  [Access 3 of 200 fields]")

    def json_3_of_200():
        d = json.loads(wide_json)
        return d["col_0"], d["col_100"], d["col_199"]

    def variant_3_of_200():
        v = Variant(wide_value, wide_meta)
        return (v.get_field_by_key("col_0"),
                v.get_field_by_key("col_100"),
                v.get_field_by_key("col_199"))

    t1 = bench("json.loads (creates 200 objs) + 3 lookups", json_3_of_200, iterations=10000)
    t2 = bench("variant (from bytes) + 3 lookups", variant_3_of_200, iterations=10000)
    ratio_line("variant", t2, "json.loads", t1)


# ---------------------------------------------------------------------------
# Benchmark 3: Deep nesting traversal
# ---------------------------------------------------------------------------

def bench_deep_nesting():
    section("3. DEEP NESTING TRAVERSAL")
    print("  Scenario: 6-level nested object, access leaf value.")
    print("  json.loads creates all 6 intermediate dicts.\n")

    deep_json = DEEP_JSON

    v_deep = VariantBuilder.parse_json(deep_json, False)
    deep_value = v_deep.get_value()
    deep_meta = v_deep.get_metadata()

    print("  [Traverse 6 levels to reach leaf]")

    def json_deep():
        return json.loads(deep_json)["l1"]["l2"]["l3"]["l4"]["l5"]["l6"]["value"]

    def variant_deep():
        v = Variant(deep_value, deep_meta)
        v = v.get_field_by_key("l1")
        v = v.get_field_by_key("l2")
        v = v.get_field_by_key("l3")
        v = v.get_field_by_key("l4")
        v = v.get_field_by_key("l5")
        v = v.get_field_by_key("l6")
        return v.get_field_by_key("value")

    t1 = bench("json.loads + 6-level traversal", json_deep, iterations=50000)
    t2 = bench("variant (from bytes) + 6-level traversal", variant_deep, iterations=50000)
    ratio_line("variant", t2, "json.loads", t1)


# ---------------------------------------------------------------------------
# Benchmark 4: Pre-parsed repeated access (amortized)
# ---------------------------------------------------------------------------

def bench_preparsed_repeated():
    section("4. PRE-PARSED REPEATED ACCESS (amortized cost)")
    print("  Scenario: parse once, access same field many times.")
    print("  Both sides have pre-parsed data; measures pure lookup speed.\n")

    for name, data, key in [
        ("small (3 fields)", SMALL_JSON, "name"),
        ("row (30 fields)", ROW_JSON, "name"),
        ("wide (200 fields)", WIDE_JSON, "col_100"),
    ]:
        print(f"  [{name}, key='{key}']")

        parsed_dict = json.loads(data)
        parsed_variant = VariantBuilder.parse_json(data, False)

        t1 = bench("dict[key]",
                    lambda d=parsed_dict, k=key: d[k], iterations=500000)
        t2 = bench("variant.get_field_by_key",
                    lambda v=parsed_variant, k=key: v.get_field_by_key(k), iterations=500000)
        ratio_line("dict", t1, "variant", t2)
        print()


# ---------------------------------------------------------------------------
# Benchmark 5: Memory footprint
# ---------------------------------------------------------------------------

def bench_memory():
    section("5. MEMORY FOOTPRINT")
    print("  Scenario: hold N rows in memory for batch processing.\n")

    n_rows = 5000
    rows_json = [json.dumps(make_row(i)) for i in range(n_rows)]

    # --- Measure Python dict memory ---
    gc.collect()
    tracemalloc.start()
    snap1 = tracemalloc.take_snapshot()

    dicts = [json.loads(s) for s in rows_json]

    snap2 = tracemalloc.take_snapshot()
    dict_stats = snap2.compare_to(snap1, 'lineno')
    dict_mem = sum(s.size for s in dict_stats)
    tracemalloc.stop()

    # --- Measure variant binary memory ---
    gc.collect()
    tracemalloc.start()
    snap1 = tracemalloc.take_snapshot()

    variants = []
    for s in rows_json:
        v = VariantBuilder.parse_json(s, False)
        variants.append((v.get_value(), v.get_metadata()))

    snap2 = tracemalloc.take_snapshot()
    variant_stats = snap2.compare_to(snap1, 'lineno')
    variant_mem = sum(s.size for s in variant_stats)
    tracemalloc.stop()

    print(f"  {n_rows} rows of {len(ROW_JSON)}-byte JSON ({len(rows_json[0])} chars/row)")
    print(f"  Python dicts in memory:  {dict_mem / 1024 / 1024:.1f} MB  ({dict_mem / n_rows:.0f} bytes/row)")
    print(f"  Variant binary (bytes):  {variant_mem / 1024 / 1024:.1f} MB  ({variant_mem / n_rows:.0f} bytes/row)")
    if dict_mem > variant_mem:
        print(f"  => Variant uses {dict_mem / variant_mem:.1f}x less memory")
    else:
        print(f"  => Dict uses {variant_mem / dict_mem:.1f}x less memory")

    # Show raw binary sizes
    val_size = len(variants[0][0])
    meta_size = len(variants[0][1])
    print(f"\n  Raw variant binary: {val_size} bytes value + {meta_size} bytes metadata = {val_size + meta_size} bytes total")
    print(f"  JSON string:        {len(rows_json[0])} bytes")
    print(f"  => Variant binary is {len(rows_json[0]) / (val_size + meta_size):.1f}x more compact than JSON string")

    # Cleanup for GC
    del dicts, variants


# ---------------------------------------------------------------------------
# Benchmark 6: Encoding throughput (JSON -> variant binary)
# ---------------------------------------------------------------------------

def bench_encoding():
    section("6. ENCODING THROUGHPUT (JSON -> variant binary for storage)")
    print("  Scenario: ingest JSON data, encode to variant binary for Parquet.\n")

    for name, data in [
        ("small (3 fields, 42B)", SMALL_JSON),
        ("row (30 fields, ~700B)", ROW_JSON),
        ("wide (200 fields, ~5KB)", WIDE_JSON),
    ]:
        print(f"  [{name}]")
        iters = 50000 if len(data) < 500 else (10000 if len(data) < 2000 else 2000)

        t1 = bench("json.loads (baseline parse)",
                    lambda d=data: json.loads(d), iterations=iters)
        t2 = bench("C parse_json (to variant binary)",
                    lambda d=data: VariantBuilder.parse_json(d, False), iterations=iters)
        ratio_line("json.loads", t1, "parse_json", t2)
        print()


# ---------------------------------------------------------------------------
# Benchmark 7: End-to-end query simulation
# ---------------------------------------------------------------------------

def bench_query_simulation():
    section("7. END-TO-END QUERY: SELECT name, city FROM rows WHERE active = true")
    print("  Scenario: scan N rows, filter by 'active', project 'name' + 'address.city'.")
    print("  Variant rows are pre-encoded (simulates Parquet storage).\n")

    n = NUM_ROWS
    json_rows = [json.dumps(make_row(i)) for i in range(n)]

    # Pre-encode to variant binary
    variant_rows = []
    for s in json_rows:
        v = VariantBuilder.parse_json(s, False)
        variant_rows.append((v.get_value(), v.get_metadata()))

    def json_query():
        results = []
        for s in json_rows:
            row = json.loads(s)
            if row["active"]:
                results.append((row["name"], row["address"]["city"]))
        return results

    def variant_query():
        results = []
        for val, meta in variant_rows:
            v = Variant(val, meta)
            active = v.get_field_by_key("active")
            if active.get_boolean():
                name = v.get_field_by_key("name")
                addr = v.get_field_by_key("address")
                city = addr.get_field_by_key("city")
                results.append((name.get_string(), city.get_string()))
        return results

    # Verify correctness
    jr = json_query()
    vr = variant_query()
    assert len(jr) == len(vr), f"Result count mismatch: {len(jr)} vs {len(vr)}"
    assert jr == vr, "Result content mismatch"
    print(f"  {n} rows, {len(jr)} matched (active=true)\n")

    t1 = bench(f"json.loads scan ({n} rows)", json_query, iterations=50)
    t2 = bench(f"variant scan ({n} rows, pre-encoded)", variant_query, iterations=50)
    ratio_line("variant", t2, "json.loads", t1)


# ---------------------------------------------------------------------------
# Main
# ---------------------------------------------------------------------------

def main():
    print("=" * 70)
    print("  VARIANT ENCODING BENCHMARK")
    print("  Demonstrating real-world advantages of binary variant format")
    print("=" * 70)

    bench_parquet_simulation()
    bench_partial_projection()
    bench_deep_nesting()
    bench_preparsed_repeated()
    bench_memory()
    bench_encoding()
    bench_query_simulation()

    section("SUMMARY")
    print("""
  Variant encoding's value is NOT in beating json.loads at parsing.
  Python's json module is a 15-year-old optimized C implementation.

  Variant encoding wins when:
  1. Data is PRE-ENCODED in Parquet (zero parse cost on read)
  2. You need PARTIAL PROJECTION (1-3 fields from 200-field objects)
  3. You process MANY ROWS with selective field access
  4. MEMORY matters (variant binary is 5-10x more compact than dicts)
  5. You want COLUMNAR SHREDDING (typed columns, predicate pushdown)
  6. You need SCHEMA EVOLUTION (no ALTER TABLE for new fields)

  The binary format is language-agnostic (Parquet spec) - data encoded
  in Java/Spark can be read in Python without re-parsing.
""")


if __name__ == "__main__":
    main()
