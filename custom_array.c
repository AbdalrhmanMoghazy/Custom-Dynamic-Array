#include "custom_array.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

/*
 * @parameter: err     - the error code to log (e.g. CA_ERR_OOM)
 * @parameter: context - a string describing where the error happened
 * @return:    void
 * @description: Writes a timestamped error line to "errors.log". If the file cannot be opened, the function does nothing.
 */
void ca_log_error(int err, const char *context)
{
    FILE  *f;
    time_t now;
    char   time_buf[64];

    now = time(NULL);
    strftime(time_buf, sizeof(time_buf), "%Y-%m-%d %H:%M:%S", localtime(&now));

    f = fopen("errors.log", "a");
    if (f == NULL)
        return; /* can't log */

    fprintf(f, "[%s] ERROR %d (%s) – %s\n",
            time_buf, err, ca_strerror(err), context ? context : "");
    fclose(f);
}

/*
 * @parameter: err - the error code (e.g. CA_ERR_OOM)
 * @return:    a constant string describing the error in English
 * @description: Converts an error code into a string.
 *               Returns "unknown error" for any unrecognised code.
 */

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

/*
 * @parameter: pool - pointer to the MemoryPool inside the CustomArray struct
 * @return:    pointer to a free 64-byte block, or NULL if all blocks are taken
 * @description: Scans the pool for the first free block, marks it as used,
 *               and returns it. Falls back to NULL if the pool is exhausted.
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
    return NULL; /* pool Not available */
}

/*
 * @parameter: pool - pointer to the MemoryPool inside the CustomArray struct
 * @parameter: ptr  - the pointer we want to return to the pool
 * @return:    1 if the pointer belonged to the pool and was freed, 0 if not
 * @description: Checks if ptr came from the pool by comparing addresses.
 *               If it matches, marks that block as free so it can be reused.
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

/*
 * @parameter: array   - pointer to the CustomArray to resize
 * @parameter: new_cap - the new capacity to resize to
 * @return:    CA_OK on success, CA_ERR_OOM if allocation fails
 * @description: Resizes the internal buffer to new_cap slots.
 *               Handles both pool pointers and heap pointers correctly.
 */

static int resize(CustomArray *array, size_t new_cap)
{
    int *tmp;
    int  from_pool;
 
    if (new_cap < CA_MIN_CAPACITY)
        new_cap = CA_MIN_CAPACITY;
 
    from_pool = pool_free(&array->pool, array->data);
 
    if (from_pool) {
        /* Pool pointer: allocate fresh heap memory and copy data across. */
        tmp = (int *)malloc(new_cap * sizeof(int));
        if (tmp == NULL) {
            ca_log_error(CA_ERR_OOM, "resize: malloc failed after pool release");
            array->data = NULL; /* block already released; avoid dangling ptr */
            return CA_ERR_OOM;
        }
        memcpy(tmp, array->data, array->size * sizeof(int));
    } else {
        /* Normal heap pointer — realloc handles both grow and shrink. */
        tmp = (int *)realloc(array->data, new_cap * sizeof(int));
        if (tmp == NULL) {
            ca_log_error(CA_ERR_OOM, "resize: realloc failed");
            return CA_ERR_OOM;
        }
    }
 
    array->data     = tmp;
    array->capacity = new_cap;
    return CA_OK;
}


/*
 * @parameter: array            - pointer to an uninitialised CustomArray struct
 * @parameter: initial_capacity - how many elements to allocate room for upfront
 * @return:    CA_OK on success, CA_ERR_NULL if array is NULL, CA_ERR_OOM if allocation fails
 * @description: Sets up the array, allocates the initial buffer, and initialises
 *               the mutex. Must be called before any other function.
 */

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
 
    /* if the requested allocation fits inside one pool block, grab it from the pool instead of calling malloc. 
     *This avoids heap overhead for small arrays that never grow beyond POOL_BLOCK_SIZE bytes.
     */
    if (initial_capacity * sizeof(int) <= POOL_BLOCK_SIZE) {
        array->data = (int *)pool_alloc(&array->pool);
    }
 
    /* Fall back to malloc if pool is full or allocation is too large. */
    if (array->data == NULL) {
        array->data = (int *)malloc(initial_capacity * sizeof(int));
    }
 
    if (array->data == NULL) {
        ca_log_error(CA_ERR_OOM, "initArray: initial malloc failed");
        array->last_error = CA_ERR_OOM;
        return CA_ERR_OOM;
    }
 
    array->size       = 0;
    array->capacity   = initial_capacity;
    array->last_error = CA_OK;
 
    /* PTHREAD_MUTEX_ERRORCHECK helps catch double-lock bugs during development */
    {
        pthread_mutexattr_t attr;
        pthread_mutexattr_init(&attr);
        pthread_mutexattr_settype(&attr, PTHREAD_MUTEX_ERRORCHECK);
        pthread_mutex_init(&array->lock, &attr);
        pthread_mutexattr_destroy(&attr);
    }
 
    return CA_OK;
}

/*
 * @parameter: array   - pointer to an initialised CustomArray
 * @parameter: element - the integer value to add
 * @return:    CA_OK on success, CA_ERR_NULL if array is NULL, CA_ERR_OOM if resize fails
 * @description: Appends element to the end of the array, growing the buffer
 *               if needed. Thread-safe.
 */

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

/*
 * @parameter: array - pointer to an initialised CustomArray
 * @parameter: index - position of the element to remove (0-based)
 * @return:    CA_OK on success, CA_ERR_NULL, CA_ERR_EMPTY, or CA_ERR_OUT_OF_RANGE on failure
 * @description: Removes the element at index and shifts all elements after it
 *               one position left. Shrinks the buffer automatically if needed.
 */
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

    memmove(&array->data[index],
            &array->data[index + 1],
            (array->size - index - 1) * sizeof(int));

    array->size--;

    if (array->size > 0 && array->size < array->capacity / CA_SHRINK_FACTOR) {
        size_t new_cap = array->capacity / CA_GROWTH_FACTOR;
        err = resize(array, new_cap);
        if (err != CA_OK) {

            ca_log_error(err, "deleteElement: shrink resize failed (non-fatal)");
            err = CA_OK;
        }
    }

    array->last_error = err;
    pthread_mutex_unlock(&array->lock);
    return err;
}

/*
 * @parameter: array - pointer to an initialised CustomArray
 * @parameter: index - position of the element to read 
 * @return:    the integer value at index, or 0 on error (check array->last_error)
 * @description: Returns the element at the given index without removing it.
 *               Sets array->last_error to CA_ERR_OUT_OF_RANGE if index is invalid.
 */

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

/* 
 * @parameter: array - pointer to an initialised CustomArray
 * @return:    void
 * @description: Frees all memory held by the array and destroys the mutex.
 *               Safe to call on a NULL pointer or an already-freed array.
 */

void freeArray(CustomArray *array)
{
    if (array == NULL)
        return;
 
    pthread_mutex_lock(&array->lock);
 
    if (array->data != NULL) {
        /* Clear the buffer before freeing */
        memset(array->data, 0, array->capacity * sizeof(int));
 
        /* Return to pool if it came from there, otherwise free normally. */
        if (!pool_free(&array->pool, array->data)) {
            free(array->data);
        }
 
        array->data = NULL;
    }
 
    array->size     = 0;
    array->capacity = 0;
 
    pthread_mutex_unlock(&array->lock);
    pthread_mutex_destroy(&array->lock);
}
