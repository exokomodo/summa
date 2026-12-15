# hash_set / hash_map: open-addressing implementation

## Current Design

`SummaHashSet` (`include/summa/hash_set/hash_set.h`) and `SummaHashMap`
(`include/summa/hash_map/hash_map.h`) are open-addressing hash tables with linear
probing and tombstones.

Key properties:

- **Power-of-two bucket arrays**: Initialized at 16 buckets (or sized up front in
  `make` / `make_with_capacity`), indexed by `hash & (capacity - 1)`.
- **Byte-verified key equality**: Each occupied slot stores the key's `SummaHashCode`,
  exact byte `key_size`, and the key bytes themselves. Lookups compare `(hash, key_size)`
  first and verify exact equality with `memcmp` before declaring a match, so hash
  collisions never alias or overwrite distinct keys.
- **Small-key optimization + variable-length keys**: Keys up to 16 bytes live inline
  inside the slot (zero extra heap allocations for integers, pointers, and short
  identifiers); longer keys are heap-allocated and released on remove/clear/free. Both
  fixed-size calls (`add` / `put` / `get` / `contains` / `remove`) and explicit-length
  calls (`*_n`) share the same table.
- **Load factor maintenance and tombstone purging**: Table occupancy
  `(length + tombstones) / capacity` is capped at 0.7. Rehash doubles capacity when
  live occupancy is high, or rehashes at the same capacity to purge tombstones when live
  occupancy is below 0.5.
- **Iteration**: `summa_hash_set_for_each` and `summa_hash_map_for_each` allow
  walking live entries without exposing internal slot layouts.
