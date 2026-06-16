/*
 * benchmark.c
 *
 * Compares CustomArray (C) performance against std::vector (C++).
 *
 * Because std::vector lives in C++, this file drives the C side only.
 * The C++ side is in benchmark_cpp.cpp.  Both write their results to
 * stdout in the same format so the shell script bench_run.sh can collect
 * and compare them.
 *
 * Compile & run:
 *   gcc  -O2 -o bench_c   benchmark.c   custom_array.c -lpthread
 *   g++  -O2 -o bench_cpp benchmark_cpp.cpp
 *   ./bench_run.sh          (or run both manually and compare)
 */

#include "custom_array.h"

#include <stdio.h>
#include <stdlib.h>
#include <time.h>

#define BENCH_N 500000  /* number of elements per benchmark */

/* Return seconds as a double. */
static double now_sec(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec + (double)ts.tv_nsec * 1e-9;
}

/* -----------------------------------------------------------------------
 * Individual benchmarks
 * ----------------------------------------------------------------------- */

static void bench_insert(void)
{
    CustomArray arr;
    int i;
    double t0, t1;

    initArray(&arr, 16);
    t0 = now_sec();
    for (i = 0; i < BENCH_N; i++)
        insertElement(&arr, i);
    t1 = now_sec();

    printf("INSERT   %d elements: %.4f s\n", BENCH_N, t1 - t0);
    freeArray(&arr);
}

static void bench_access(void)
{
    CustomArray arr;
    int i;
    volatile int sink = 0; /* prevent dead-code elimination */
    double t0, t1;

    initArray(&arr, BENCH_N);
    for (i = 0; i < BENCH_N; i++)
        insertElement(&arr, i);

    t0 = now_sec();
    for (i = 0; i < BENCH_N; i++)
        sink += getElement(&arr, (size_t)i);
    t1 = now_sec();

    printf("ACCESS   %d elements: %.4f s  (sink=%d)\n", BENCH_N, t1 - t0, sink);
    freeArray(&arr);
}

static void bench_delete(void)
{
    CustomArray arr;
    int i;
    double t0, t1;

    initArray(&arr, BENCH_N);
    for (i = 0; i < BENCH_N; i++)
        insertElement(&arr, i);

    /*
     * Delete from the front each time – this is the worst case for our
     * implementation because memmove must shift all remaining elements.
     * std::vector has the same O(n) behaviour.
     */
    t0 = now_sec();
    for (i = 0; i < BENCH_N; i++)
        deleteElement(&arr, 0);
    t1 = now_sec();

    printf("DELETE   %d elements (front): %.4f s\n", BENCH_N, t1 - t0);
    freeArray(&arr);
}

static void bench_mixed(void)
{
    CustomArray arr;
    int i;
    double t0, t1;

    initArray(&arr, 16);

    t0 = now_sec();
    for (i = 0; i < BENCH_N; i++) {
        insertElement(&arr, i);
        if (i % 3 == 0 && arr.size > 0)
            deleteElement(&arr, arr.size / 2);
    }
    t1 = now_sec();

    printf("MIXED    %d ops (insert + mid-delete): %.4f s\n", BENCH_N, t1 - t0);
    freeArray(&arr);
}

/* -----------------------------------------------------------------------
 * main
 * ----------------------------------------------------------------------- */
int main(void)
{
    printf("=== CustomArray (C) Benchmark  [N=%d] ===\n", BENCH_N);
    bench_insert();
    bench_access();
    bench_delete();
    bench_mixed();
    printf("==========================================\n");
    return 0;
}
