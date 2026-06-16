#ifndef CUSTOM_ARRAY_H
#define CUSTOM_ARRAY_H

#include <stddef.h>
#include <pthread.h>

/* -----------------------------------------------------------------------
 * Error codes
 * ----------------------------------------------------------------------- */
#define CA_OK               0
#define CA_ERR_OOM          1   /* out of memory                */
#define CA_ERR_OUT_OF_RANGE 2   /* index out of bounds          */
#define CA_ERR_EMPTY        3   /* operation on empty array     */
#define CA_ERR_NULL         4   /* NULL pointer passed in       */

/* -----------------------------------------------------------------------
 * Growth factor: when we need more room we double the capacity.
 * Shrink threshold: if size < capacity/4 we halve the capacity.
 * These are compile-time constants so they are easy to tweak.
 * ----------------------------------------------------------------------- */
#define CA_GROWTH_FACTOR  2
#define CA_SHRINK_FACTOR  4
#define CA_MIN_CAPACITY   4     /* never shrink below this      */

/* -----------------------------------------------------------------------
 * Memory pool
 *
 * We keep a tiny slab of pre-allocated blocks for small/frequent
 * allocations.  Each block is POOL_BLOCK_SIZE bytes.
 * When a block is not in use, 'used' is 0.
 * ----------------------------------------------------------------------- */
#define POOL_BLOCK_SIZE  64
#define POOL_BLOCK_COUNT 16

typedef struct {
    char  data[POOL_BLOCK_SIZE];
    int   used;
} PoolBlock;

typedef struct {
    PoolBlock blocks[POOL_BLOCK_COUNT];
} MemoryPool;

/* -----------------------------------------------------------------------
 * Main container struct
 * ----------------------------------------------------------------------- */
typedef struct {
    int            *data;
    size_t          size;       /* number of elements currently stored   */
    size_t          capacity;   /* allocated slots                       */
    pthread_mutex_t lock;       /* protects all fields for thread safety */
    MemoryPool      pool;       /* small-allocation pool                 */
    int             last_error; /* last error code (CA_OK = no error)    */
} CustomArray;

/* -----------------------------------------------------------------------
 * Public API
 * ----------------------------------------------------------------------- */

/* Initialise the array.  Must be called before any other function.
 * Returns CA_OK on success, CA_ERR_OOM if initial allocation fails. */
int  initArray(CustomArray *array, size_t initial_capacity);

/* Append 'element' at the end.  Grows the buffer when needed.
 * Returns CA_OK or CA_ERR_OOM. */
int  insertElement(CustomArray *array, int element);

/* Remove the element at 'index', shifting later elements left.
 * Shrinks the buffer when the array is very sparse.
 * Returns CA_OK, CA_ERR_EMPTY, or CA_ERR_OUT_OF_RANGE. */
int  deleteElement(CustomArray *array, size_t index);

/* Return the element at 'index'.  On error, sets array->last_error and
 * returns 0 (caller should check last_error). */
int  getElement(CustomArray *array, size_t index);

/* Release all resources.  Safe to call on a zeroed struct. */
void freeArray(CustomArray *array);

/* Helper: human-readable description for an error code. */
const char *ca_strerror(int err);

/* Log an error to "errors.log" with a timestamp.
 * Called internally; exposed so test code can use it too. */
void ca_log_error(int err, const char *context);

#endif /* CUSTOM_ARRAY_H */
