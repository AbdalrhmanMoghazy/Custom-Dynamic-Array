# CustomArray – Memory-Optimised Dynamic Array in C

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

---


## Design Overview
 
### 1. Dynamic Resizing (Growth & Shrink)
 
I wanted the array to manage its own size without the caller having to think about it.
 
- **Growth**: when the array is full (`size == capacity`), I double the capacity. Doubling means i don't call `realloc` on every single insert — on average it's O(1) per insert.
- **Shrink**: when the array is less than 25% full (`size < capacity / 4`), I halve the capacity. This gives unused memory back automatically without waiting for `freeArray()`.
- **Minimum capacity** (`CA_MIN_CAPACITY = 4`): the array never shrinks below 4 slots. Without this floor, a nearly empty array could keep bouncing between shrinking and growing on every operation.
### 2. Memory Pool
 
The idea here was to avoid calling `malloc` for small arrays that don't need heap allocation at all.
 
I pre-allocated 16 blocks of 64 bytes each directly inside the struct. When a new array is initialised with a small capacity (one that fits in 64 bytes), `pool_alloc()` just hands out one of those blocks — no `malloc`, no heap fragmentation.
 
Two functions handle this:
- `pool_alloc()` — scans the 16 blocks and returns the first free one. If all blocks are taken or the requested size is too large, it returns `NULL` and i fall back to `malloc`.
- `pool_free()` — checks if a pointer belongs to the pool by comparing addresses. If it matches, it marks that block as free again. If it doesn't match, it returns 0 so the caller knows to use `free()` instead.
One thing I had to be careful about: you can't pass a pool pointer to `realloc`. So in `resize()`, I check with `pool_free()` first — if the current buffer came from the pool, I `malloc` a new buffer and `memcpy` the data across instead.
 
### 3. Thread Safety
 
Every public function locks a `pthread_mutex_t` at the start and unlocks it before returning — including all early error returns. This means two threads can never modify the array at the same time.
 
I used `PTHREAD_MUTEX_ERRORCHECK` instead of the default mutex type. It's slightly slower but catches bugs like accidentally locking the same mutex twice, which is useful during development.
 
I looked at doing a lock-free version using C11 `_Atomic` but decided against it for now. A mutex is easier to reason about and works well at normal thread counts. Lock-free makes sense as a future optimisation if profiling shows the mutex is actually the bottleneck.
 
### 4. Error Handling
 
Every public function returns an integer error code. I defined five codes in the header:
 
```c
CA_OK               // no error
CA_ERR_OOM          // malloc/realloc returned NULL
CA_ERR_OUT_OF_RANGE // index >= size
CA_ERR_EMPTY        // operation on empty array
CA_ERR_NULL         // NULL pointer passed in
```
 
Every error also gets written to `errors.log` with a timestamp and a context message, so you can see exactly where and when something went wrong.
 
`getElement` is a special case — it has to return `int`, so it can't return an error code directly. Instead it sets `array->last_error` and returns 0. The caller can check `last_error` if they need to distinguish between a real 0 and an error.
 
### 5. Security
 
A few things I added specifically to prevent common C mistakes:
 
- **Bounds check before every access**: both `getElement` and `deleteElement` check `index >= size` before touching memory.
- **NULL check at the top of every function**: passing NULL doesn't crash, it returns `CA_ERR_NULL`.
- **Buffer zeroed before free**: in `freeArray()` I call `memset` on the buffer before `free()`. This prevents stale data from leaking through heap reuse.
- **Double bounds check in insertElement**: after resizing I check again that `size < capacity` before writing. It's a safety net in case `realloc` behaves unexpectedly.
---
 
## Benchmarking Results (With number of elements = 50 000)
 
| Operation | CustomArray (C) | std::vector (C++) | Notes |
|---|---|---|---|
| Insert (append) | 0.0006 s | 0.0003 s | vector is ~2x faster due to inlining |
| Sequential access | 0.0005 s | 0.0001 s | vector's `[]` gets inlined away by the compiler |
| Delete (back) | 0.0007 s | ~0.0000 s | both are O(1) but i pay mutex overhead |
| Mixed (insert + mid-delete) | 0.1715 s | 0.1677 s | meanly the same  |
 
### Analysis
 
**Insert / Access / Back-delete**: `std::vector` is faster here. The main reasons are that the compiler can inline and optimise vector's simple accessor, and our mutex adds overhead on every single call even when there's no contention.
 
**Mixed workload**: both implementations are within 2% of each other. Once you're doing mid-array deletions, the O(n) cost of shifting elements (`memmove` on our side, `erase` on the vector side) completely dominates and the mutex overhead stops mattering.
 
**The honest tradeoff**: `std::vector` is faster for pure single-threaded speed. Our implementation is slower but gives you thread safety, automatic shrinking, and a built-in pool out of the box — things you'd have to add yourself on top of `std::vector`.
 
---