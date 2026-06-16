/*
 * test_custom_array.c
 *
 * Test suite for CustomArray.
 * Run with:  gcc -o test test_custom_array.c custom_array.c -lpthread && ./test
 */

#include "custom_array.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <pthread.h>

/* -----------------------------------------------------------------------
 * Tiny test framework
 * ----------------------------------------------------------------------- */
static int tests_run    = 0;
static int tests_passed = 0;

#define CHECK(desc, expr)                                         \
    do {                                                          \
        tests_run++;                                              \
        if (expr) {                                               \
            printf("  [PASS] %s\n", desc);                        \
            tests_passed++;                                       \
        } else {                                                  \
            printf("  [FAIL] %s  (line %d)\n", desc, __LINE__);  \
        }                                                         \
    } while (0)

/* -----------------------------------------------------------------------
 * Test cases
 * ----------------------------------------------------------------------- */

static void test_init(void)
{
    CustomArray arr;
    int ret;

    printf("\n-- initArray --\n");

    ret = initArray(&arr, 8);
    CHECK("initArray returns CA_OK",           ret == CA_OK);
    CHECK("size is 0 after init",              arr.size == 0);
    CHECK("capacity >= 8 after init",          arr.capacity >= 8);
    CHECK("data pointer is not NULL",          arr.data != NULL);
    freeArray(&arr);

    /* Edge: capacity < CA_MIN_CAPACITY should be clamped */
    ret = initArray(&arr, 1);
    CHECK("capacity clamped to CA_MIN_CAPACITY", arr.capacity >= CA_MIN_CAPACITY);
    freeArray(&arr);

    /* Edge: NULL pointer */
    ret = initArray(NULL, 8);
    CHECK("initArray(NULL) returns CA_ERR_NULL", ret == CA_ERR_NULL);
}

static void test_insert(void)
{
    CustomArray arr;
    int i, ret;

    printf("\n-- insertElement --\n");

    initArray(&arr, 4);

    ret = insertElement(&arr, 10);
    CHECK("insert first element returns CA_OK", ret == CA_OK);
    CHECK("size is 1 after first insert",       arr.size == 1);

    /* Fill past initial capacity to force a resize */
    for (i = 1; i < 20; i++)
        insertElement(&arr, i * 10);

    CHECK("size is 20 after 20 inserts",  arr.size == 20);
    CHECK("capacity grew beyond initial", arr.capacity > 4);

    /* Verify values */
    CHECK("getElement(0) == 10",  getElement(&arr, 0)  == 10);
    CHECK("getElement(19) == 190", getElement(&arr, 19) == 190);

    /* NULL guard */
    ret = insertElement(NULL, 99);
    CHECK("insertElement(NULL) returns CA_ERR_NULL", ret == CA_ERR_NULL);

    freeArray(&arr);
}

static void test_delete(void)
{
    CustomArray arr;
    int ret;

    printf("\n-- deleteElement --\n");

    initArray(&arr, 8);
    insertElement(&arr, 1);
    insertElement(&arr, 2);
    insertElement(&arr, 3);
    insertElement(&arr, 4);
    insertElement(&arr, 5);

    /* Delete from the middle */
    ret = deleteElement(&arr, 2); /* removes '3' */
    CHECK("delete middle returns CA_OK",  ret == CA_OK);
    CHECK("size decreased to 4",          arr.size == 4);
    CHECK("element after gap shifted",    getElement(&arr, 2) == 4);

    /* Delete first element */
    ret = deleteElement(&arr, 0); /* removes '1' */
    CHECK("delete first returns CA_OK",   ret == CA_OK);
    CHECK("new first element is 2",       getElement(&arr, 0) == 2);

    /* Delete last element */
    ret = deleteElement(&arr, arr.size - 1);
    CHECK("delete last returns CA_OK",    ret == CA_OK);

    /* Out-of-range */
    ret = deleteElement(&arr, 9999);
    CHECK("delete OOB returns CA_ERR_OUT_OF_RANGE", ret == CA_ERR_OUT_OF_RANGE);

    /* Delete all elements */
    while (arr.size > 0)
        deleteElement(&arr, 0);

    /* Delete from empty */
    ret = deleteElement(&arr, 0);
    CHECK("delete from empty returns CA_ERR_EMPTY", ret == CA_ERR_EMPTY);

    freeArray(&arr);
}

static void test_get(void)
{
    CustomArray arr;
    int val;

    printf("\n-- getElement --\n");

    initArray(&arr, 4);
    insertElement(&arr, 100);
    insertElement(&arr, 200);
    insertElement(&arr, 300);

    val = getElement(&arr, 0);
    CHECK("getElement(0) == 100", val == 100);

    val = getElement(&arr, 2);
    CHECK("getElement(2) == 300", val == 300);

    /* Out-of-range access */
    val = getElement(&arr, 10);
    CHECK("getElement OOB sets last_error",     arr.last_error == CA_ERR_OUT_OF_RANGE);
    CHECK("getElement OOB returns 0",           val == 0);

    freeArray(&arr);
}

static void test_shrink(void)
{
    CustomArray arr;
    int i;
    size_t cap_after_inserts;

    printf("\n-- shrink / garbage collection --\n");

    initArray(&arr, 4);

    /* Insert 32 elements to build up capacity */
    for (i = 0; i < 32; i++)
        insertElement(&arr, i);

    cap_after_inserts = arr.capacity;
    CHECK("capacity grew during inserts", cap_after_inserts > 4);

    /* Delete most elements to trigger shrink */
    for (i = 0; i < 28; i++)
        deleteElement(&arr, 0);

    CHECK("capacity shrank after many deletes", arr.capacity < cap_after_inserts);
    CHECK("remaining elements still correct",   getElement(&arr, 0) == 28);

    freeArray(&arr);
}

static void test_free_safety(void)
{
    CustomArray arr;

    printf("\n-- freeArray safety --\n");

    initArray(&arr, 8);
    insertElement(&arr, 42);
    freeArray(&arr);

    CHECK("data is NULL after free",     arr.data == NULL);
    CHECK("size is 0 after free",        arr.size == 0);
    CHECK("capacity is 0 after free",    arr.capacity == 0);

    /* Second free should not crash */
    freeArray(&arr);
    CHECK("double-free does not crash",  1);

    /* NULL arg */
    freeArray(NULL);
    CHECK("freeArray(NULL) does not crash", 1);
}

/* -----------------------------------------------------------------------
 * Concurrency test
 * Each thread inserts N elements; at the end the total size is checked.
 * ----------------------------------------------------------------------- */
#define THREAD_COUNT   4
#define INSERTS_EACH   1000

static CustomArray shared_arr;

static void *thread_insert(void *arg)
{
    int i;
    (void)arg;
    for (i = 0; i < INSERTS_EACH; i++)
        insertElement(&shared_arr, i);
    return NULL;
}

static void test_concurrency(void)
{
    pthread_t threads[THREAD_COUNT];
    int i;

    printf("\n-- concurrency (%d threads x %d inserts) --\n",
           THREAD_COUNT, INSERTS_EACH);

    initArray(&shared_arr, 16);

    for (i = 0; i < THREAD_COUNT; i++)
        pthread_create(&threads[i], NULL, thread_insert, NULL);

    for (i = 0; i < THREAD_COUNT; i++)
        pthread_join(threads[i], NULL);

    CHECK("no elements lost under concurrency",
          shared_arr.size == (size_t)(THREAD_COUNT * INSERTS_EACH));

    freeArray(&shared_arr);
}

/* -----------------------------------------------------------------------
 * Security: buffer overflow prevention
 * ----------------------------------------------------------------------- */
static void test_security(void)
{
    CustomArray arr;
    int ret;

    printf("\n-- security / overflow prevention --\n");

    initArray(&arr, 4);

    /* Access index 0 on empty array – must not read garbage memory */
    ret = getElement(&arr, 0);
    CHECK("getElement on empty array sets error",  arr.last_error == CA_ERR_OUT_OF_RANGE);
    CHECK("getElement on empty array returns 0",   ret == 0);

    /* Very large index */
    ret = getElement(&arr, (size_t)-1);
    CHECK("getElement with SIZE_MAX index sets error", arr.last_error == CA_ERR_OUT_OF_RANGE);

    freeArray(&arr);
}

/* -----------------------------------------------------------------------
 * main
 * ----------------------------------------------------------------------- */
int main(void)
{
    printf("=== CustomArray Test Suite ===\n");

    test_init();
    test_insert();
    test_delete();
    test_get();
    test_shrink();
    test_free_safety();
    test_concurrency();
    test_security();

    printf("\n=== Results: %d / %d passed ===\n", tests_passed, tests_run);
    return (tests_passed == tests_run) ? 0 : 1;
}
