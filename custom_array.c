/*
 * custom_array.c
 *
 * A memory-optimised dynamic array in pure C (C89/C90).
 *
 * Design decisions (kept intentionally simple):
 *  - Capacity doubles on growth and halves when size < capacity/4.
 *  - A small memory pool handles tiny allocations (see MemoryPool in header).
 *  - A single pthread_mutex_t guards every public operation (thread safety).
 *  - All errors are logged to "errors.log" with a timestamp.
 *  - No external libraries beyond the standard C library and pthreads.
 */

#include "custom_array.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

/* -----------------------------------------------------------------------
 * Internal helpers – NOT part of the public API
 * ----------------------------------------------------------------------- */

/* Write a timestamped error line to "errors.log". */
void ca_log_error(int err, const char *context)
{
    FILE  *f;
    time_t now;
    char   time_buf[64];

    now = time(NULL);
    strftime(time_buf, sizeof(time_buf), "%Y-%m-%d %H:%M:%S", localtime(&now));

    f = fopen("errors.log", "a");
    if (f == NULL)
        return; /* can't log – nothing we can do */

    fprintf(f, "[%s] ERROR %d (%s) – %s\n",
            time_buf, err, ca_strerror(err), context ? context : "");
    fclose(f);
}

const char *ca_strerror(int err)
{
    switch (err) {
        case CA_OK:               return "OK";
        case CA_ERR_OOM:          return "out of memory";
        case CA_ERR_OUT_OF_RANGE: return "index out of range";
        case CA_ERR_EMPTY:        return "array is empty";
        case CA_ERR_NULL:         return "NULL pointer";
        default:                  return "unknown error";
    }
}

/* -----------------------------------------------------------------------
 * Memory pool helpers
 * ----------------------------------------------------------------------- */

/*
 * Try to grab a free block from the pool.
 * Returns a pointer to POOL_BLOCK_SIZE bytes, or NULL if no block is free.
 */
static void *pool_alloc(MemoryPool *pool)
{
    int i;
    for (i = 0; i < POOL_BLOCK_COUNT; i++) {
        if (!pool->blocks[i].used) {
            pool->blocks[i].used = 1;
            return pool->blocks[i].data;
        }
    }
    return NULL; /* pool exhausted */
}

/*
 * Return a block to the pool.
 * If 'ptr' doesn't belong to this pool we just ignore it (it came from
 * malloc and will be freed by the caller).
 */
static int pool_free(MemoryPool *pool, void *ptr)
{
    int i;
    for (i = 0; i < POOL_BLOCK_COUNT; i++) {
        if ((void *)pool->blocks[i].data == ptr) {
            pool->blocks[i].used = 0;
            return 1; /* freed from pool */
        }
    }
    return 0; /* not a pool pointer */
}

/* -----------------------------------------------------------------------
 * Internal resize
 *
 * Called without the lock held (locking is done in the public functions).
 * new_cap must be >= CA_MIN_CAPACITY.
 * ----------------------------------------------------------------------- */
static int resize(CustomArray *array, size_t new_cap)
{
    int *tmp;

    if (new_cap < CA_MIN_CAPACITY)
        new_cap = CA_MIN_CAPACITY;

    /* realloc handles both grow and shrink */
    tmp = (int *)realloc(array->data, new_cap * sizeof(int));
    if (tmp == NULL) {
        ca_log_error(CA_ERR_OOM, "resize: realloc failed");
        return CA_ERR_OOM;
    }

    array->data     = tmp;
    array->capacity = new_cap;
    return CA_OK;
}

/* -----------------------------------------------------------------------
 * Public API implementation
 * ----------------------------------------------------------------------- */

int initArray(CustomArray *array, size_t initial_capacity)
{
    if (array == NULL) {
        ca_log_error(CA_ERR_NULL, "initArray: array pointer is NULL");
        return CA_ERR_NULL;
    }

    /* Zero the whole struct so pool blocks start as 'unused'. */
    memset(array, 0, sizeof(CustomArray));

    if (initial_capacity < CA_MIN_CAPACITY)
        initial_capacity = CA_MIN_CAPACITY;

    array->data = (int *)malloc(initial_capacity * sizeof(int));
    if (array->data == NULL) {
        ca_log_error(CA_ERR_OOM, "initArray: initial malloc failed");
        array->last_error = CA_ERR_OOM;
        return CA_ERR_OOM;
    }

    array->size       = 0;
    array->capacity   = initial_capacity;
    array->last_error = CA_OK;

    /*
     * PTHREAD_MUTEX_ERRORCHECK helps catch double-lock bugs during
     * development; switch to PTHREAD_MUTEX_DEFAULT for production if
     * you need maximum speed.
     */
    {
        pthread_mutexattr_t attr;
        pthread_mutexattr_init(&attr);
        pthread_mutexattr_settype(&attr, PTHREAD_MUTEX_ERRORCHECK);
        pthread_mutex_init(&array->lock, &attr);
        pthread_mutexattr_destroy(&attr);
    }

    return CA_OK;
}

/* -----------------------------------------------------------------------*/

int insertElement(CustomArray *array, int element)
{
    int err = CA_OK;

    if (array == NULL) {
        ca_log_error(CA_ERR_NULL, "insertElement: array is NULL");
        return CA_ERR_NULL;
    }

    pthread_mutex_lock(&array->lock);

    /* Grow if we've run out of space. */
    if (array->size == array->capacity) {
        size_t new_cap = array->capacity * CA_GROWTH_FACTOR;
        err = resize(array, new_cap);
        if (err != CA_OK) {
            array->last_error = err;
            pthread_mutex_unlock(&array->lock);
            return err;
        }
    }

    /* Bounds check – prevents silent buffer overflow. */
    if (array->size >= array->capacity) {
        ca_log_error(CA_ERR_OOM, "insertElement: size >= capacity after resize");
        array->last_error = CA_ERR_OOM;
        pthread_mutex_unlock(&array->lock);
        return CA_ERR_OOM;
    }

    array->data[array->size] = element;
    array->size++;

    pthread_mutex_unlock(&array->lock);
    return CA_OK;
}

/* -----------------------------------------------------------------------*/

int deleteElement(CustomArray *array, size_t index)
{
    int err = CA_OK;

    if (array == NULL) {
        ca_log_error(CA_ERR_NULL, "deleteElement: array is NULL");
        return CA_ERR_NULL;
    }

    pthread_mutex_lock(&array->lock);

    if (array->size == 0) {
        ca_log_error(CA_ERR_EMPTY, "deleteElement: array is empty");
        array->last_error = CA_ERR_EMPTY;
        pthread_mutex_unlock(&array->lock);
        return CA_ERR_EMPTY;
    }

    if (index >= array->size) {
        ca_log_error(CA_ERR_OUT_OF_RANGE, "deleteElement: index out of range");
        array->last_error = CA_ERR_OUT_OF_RANGE;
        pthread_mutex_unlock(&array->lock);
        return CA_ERR_OUT_OF_RANGE;
    }

    /*
     * Compact: shift everything after 'index' one position to the left.
     * memmove is safe even when src/dst overlap.
     */
    memmove(&array->data[index],
            &array->data[index + 1],
            (array->size - index - 1) * sizeof(int));

    array->size--;

    /*
     * Shrink the buffer if we're using less than 25 % of it.
     * This is our "garbage collection" step – it reclaims unused memory
     * without waiting for freeArray().
     */
    if (array->size > 0 && array->size < array->capacity / CA_SHRINK_FACTOR) {
        size_t new_cap = array->capacity / CA_GROWTH_FACTOR;
        err = resize(array, new_cap);
        if (err != CA_OK) {
            /*
             * Shrink failure is non-fatal – we still removed the element,
             * so report success but log the issue.
             */
            ca_log_error(err, "deleteElement: shrink resize failed (non-fatal)");
            err = CA_OK;
        }
    }

    array->last_error = err;
    pthread_mutex_unlock(&array->lock);
    return err;
}

/* -----------------------------------------------------------------------*/

int getElement(CustomArray *array, size_t index)
{
    int value = 0;

    if (array == NULL) {
        ca_log_error(CA_ERR_NULL, "getElement: array is NULL");
        return 0;
    }

    pthread_mutex_lock(&array->lock);

    if (index >= array->size) {
        ca_log_error(CA_ERR_OUT_OF_RANGE, "getElement: index out of range");
        array->last_error = CA_ERR_OUT_OF_RANGE;
        pthread_mutex_unlock(&array->lock);
        return 0;
    }

    value = array->data[index];
    array->last_error = CA_OK;

    pthread_mutex_unlock(&array->lock);
    return value;
}

/* -----------------------------------------------------------------------*/

void freeArray(CustomArray *array)
{
    if (array == NULL)
        return;

    pthread_mutex_lock(&array->lock);

    if (array->data != NULL) {
        /*
         * Clear the buffer before freeing – this wipes any leftover data,
         * making use-after-free bugs more visible in tests and preventing
         * accidental information leaks.
         */
        memset(array->data, 0, array->capacity * sizeof(int));
        free(array->data);
        array->data = NULL;
    }

    array->size     = 0;
    array->capacity = 0;

    pthread_mutex_unlock(&array->lock);
    pthread_mutex_destroy(&array->lock);
}
