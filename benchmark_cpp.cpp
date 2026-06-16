/*
 * benchmark_cpp.cpp
 *
 * std::vector side of the benchmark.
 * Mirrors benchmark.c exactly so the numbers are directly comparable.
 *
 * Compile:  g++ -O2 -o bench_cpp benchmark_cpp.cpp
 */

#include <vector>
#include <cstdio>
#include <ctime>

#define BENCH_N 500000

static double now_sec()
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec + (double)ts.tv_nsec * 1e-9;
}

static void bench_insert()
{
    double t0, t1;
    std::vector<int> v;
    t0 = now_sec();
    for (int i = 0; i < BENCH_N; i++)
        v.push_back(i);
    t1 = now_sec();
    printf("INSERT   %d elements: %.4f s\n", BENCH_N, t1 - t0);
}

static void bench_access()
{
    std::vector<int> v;
    v.reserve(BENCH_N);
    for (int i = 0; i < BENCH_N; i++)
        v.push_back(i);

    volatile int sink = 0;
    double t0 = now_sec();
    for (int i = 0; i < BENCH_N; i++)
        sink += v[i];
    double t1 = now_sec();
    printf("ACCESS   %d elements: %.4f s  (sink=%d)\n", BENCH_N, t1 - t0, (int)sink);
}

static void bench_delete()
{
    std::vector<int> v;
    v.reserve(BENCH_N);
    for (int i = 0; i < BENCH_N; i++)
        v.push_back(i);

    double t0 = now_sec();
    for (int i = 0; i < BENCH_N; i++)
        v.erase(v.begin()); /* front deletion – same worst case as our C version */
    double t1 = now_sec();
    printf("DELETE   %d elements (front): %.4f s\n", BENCH_N, t1 - t0);
}

static void bench_mixed()
{
    std::vector<int> v;
    double t0 = now_sec();
    for (int i = 0; i < BENCH_N; i++) {
        v.push_back(i);
        if (i % 3 == 0 && !v.empty())
            v.erase(v.begin() + v.size() / 2);
    }
    double t1 = now_sec();
    printf("MIXED    %d ops (insert + mid-delete): %.4f s\n", BENCH_N, t1 - t0);
}

int main()
{
    printf("=== std::vector (C++) Benchmark  [N=%d] ===\n", BENCH_N);
    bench_insert();
    bench_access();
    bench_delete();
    bench_mixed();
    printf("============================================\n");
    return 0;
}
