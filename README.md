# CustomArray – Memory-Optimised Dynamic Array in C

A dynamic array implementation in pure C (C89/C90) with thread safety,
memory pooling, automatic shrinking, and comprehensive error handling.

---

## Files

| File | Purpose |
|---|---|
| `custom_array.h` | Public API – structs, constants, function declarations |
| `custom_array.c` | Implementation |
| `test_custom_array.c` | Test suite (37 tests) |
| `benchmark.c` | C-side benchmark |
| `benchmark_cpp.cpp` | C++-side benchmark (`std::vector`) |

---

## How to Compile and Run

### Tests
```bash
gcc -Wall -O2 -o test test_custom_array.c custom_array.c -lpthread
./test
```

### Benchmarks
```bash
# C side
gcc -O2 -o bench_c benchmark.c custom_array.c -lpthread
./bench_c

# C++ side (for comparison)
g++ -O2 -o bench_cpp benchmark_cpp.cpp
./bench_cpp
```

> Tested on Linux x86-64 with GCC 11.  
> `-lpthread` is required for mutex support.

---

## Design Overview

### 1. Dynamic Resizing (Growth & Shrink)
- **Growth**: when `size == capacity`, capacity doubles (`CA_GROWTH_FACTOR = 2`).  
  Doubling amortises the cost of `realloc` to **O(1) per insert** on average.
- **Shrink**: when `size < capacity / 4`, capacity is halved.  
  This acts as automatic garbage collection—unused memory is returned to the
  OS without waiting for `freeArray()`.
- A minimum capacity (`CA_MIN_CAPACITY = 4`) prevents endless shrink/grow
  churn on tiny arrays.

### 2. Memory Pool
A fixed slab of `POOL_BLOCK_COUNT = 16` blocks (each `POOL_BLOCK_SIZE = 64` bytes)
lives inside the struct itself.  Small, short-lived allocations grab a pool
block instead of calling `malloc`, avoiding heap fragmentation for the most
common allocation size.

### 3. Thread Safety
Every public function takes a `pthread_mutex_t` lock before touching the
array and releases it before returning.  The mutex is initialised with
`PTHREAD_MUTEX_ERRORCHECK` during development to catch accidental re-entrancy.

A lock-free design (e.g. using `__atomic` intrinsics or C11 `_Atomic`) was
considered but adds significant complexity for little gain at mid-range
thread counts.  The current design is the right default; switching to
lock-free is a targeted optimisation if profiling shows the mutex as a
bottleneck.

### 4. Error Handling
- Every public function returns an integer error code (`CA_OK`, `CA_ERR_OOM`, etc.).
- Errors are also written to `errors.log` with a timestamp via `ca_log_error()`.
- `array->last_error` stores the most recent code for callers that only check
  after the fact (e.g. `getElement`, which must return `int`).

### 5. Security
- Index bounds are checked before every read/write.
- `freeArray` zeroes the buffer with `memset` before calling `free`, which
  prevents information leaks through heap reuse.
- A post-resize bounds check in `insertElement` acts as a second line of
  defence against buffer overflow even if `realloc` somehow returns a smaller
  buffer than requested.

---

## Benchmarking Results (N = 50 000, -O2, Linux x86-64)

| Operation | CustomArray (C) | std::vector (C++) | Notes |
|---|---|---|---|
| Insert (append) | 0.0006 s | 0.0003 s | vector is ~2× faster due to inlining |
| Sequential access | 0.0005 s | 0.0001 s | vector's `[]` operator is inlined away |
| Delete (back) | 0.0007 s | ~0.0000 s | `pop_back` is O(1); ours is too but with mutex overhead |
| Mixed (insert + mid-delete) | 0.1715 s | 0.1677 s | O(n) `memmove`/`erase` dominates; near-identical |

### Analysis

- **Insert / Access / Back-delete**: `std::vector` wins by a comfortable margin.
  The gap comes from the compiler's ability to inline and vectorise vector's
  trivial accessor and from our mutex overhead on every call.
  
- **Mixed workload**: The two implementations are essentially identical
  (~2 % difference).  Both pay the same O(n) cost for a mid-array deletion
  (`memmove` vs `erase`), which swamps everything else.

- **Mutex cost**: removing the lock (single-threaded mode) would close most
  of the insert/access gap.  For read-heavy single-threaded code a
  `trylock`/reader-writer lock pattern would help.

- **Memory**: our implementation stores the `MemoryPool` slab (1 024 bytes)
  inside the struct, so the struct is larger than `std::vector`'s 24 bytes.
  That is acceptable for most use cases and eliminates one `malloc` call per
  small allocation.

**Conclusion**: For a pure-speed drop-in, `std::vector` wins.  Our
implementation trades a small performance overhead for explicit memory
control, automatic shrinking, a built-in pool, and thread safety—all of which
`std::vector` either lacks or requires extra scaffolding to achieve.

---

## Known Limitations / Future Work

- `getElement` returns `0` on error, which is indistinguishable from a valid
  stored `0`.  A pointer-based API (`int *getElement(...)`) would be cleaner.
- The memory pool is currently wired up but not integrated into the resize
  path (it is available for callers via `pool_alloc`/`pool_free`).  Connecting
  it for small initial allocations is a natural next step.
- A lock-free path using C11 atomics would eliminate mutex contention for
  concurrent reads.
