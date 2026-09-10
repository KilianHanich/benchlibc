/*
 * libc_bench.c  glibc vs musl
 *
 * build
 *   zig cc -O2 -target x86_64-linux-gnu  libc_bench.c -lm -o bench_glibc
 *   zig cc -O2 -target x86_64-linux-musl libc_bench.c -lm -o bench_musl
 *
 * Run:
 *   ./bench_glibc
 *   ./bench_musl
 *
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <stdint.h>
#include <time.h>

static double now_ns(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec * 1e9 + (double)ts.tv_nsec;
}

static volatile uint64_t sink_u64 = 0;
static volatile double sink_f64 = 0.0;

static inline void *escape(void *p) {
    __asm__ __volatile__("" : "+r"(p) : : "memory");
    return p;
}

#define BUFSZ (64 * 1024)
#define ITERS 200000

static int cmp_int(const void *a, const void *b) {
    int x = *(const int *)a, y = *(const int *)b;
    return (x > y) - (x < y);
}

int main(void) {
    char *src = malloc(BUFSZ);
    char *dst = malloc(BUFSZ);
    char *hay = malloc(BUFSZ + 1);
    if (!src || !dst || !hay) {
        perror("malloc");
        return 1;
    }

    for (int i = 0; i < BUFSZ; i++)
        src[i] = (char)(i * 131 + 7);
    memset(hay, 'a', BUFSZ);
    hay[BUFSZ] = '\0';
    memcpy(hay + BUFSZ - 8, "needle77", 8);
    const char *needle = "needle77";

    char *sa = malloc(4096), *sb = malloc(4096);
    memset(sa, 'x', 4095);
    sa[4095] = '\0';
    memset(sb, 'x', 4095);
    sb[4095] = '\0';
    sb[4094] = 'y';

    int *arr = malloc(sizeof(int) * 4096);
    int *tmp = malloc(sizeof(int) * 4096);
    for (int i = 0; i < 4096; i++)
        arr[i] = (i * 2654435761u) & 0xffffff;

    double t0, t1;

    /* ---------- memcpy ---------- */
    t0 = now_ns();
    for (int i = 0; i < ITERS; i++) {
        memcpy(dst, src, BUFSZ);
        sink_u64 += (uint64_t)dst[i & (BUFSZ - 1)];
    }
    t1 = now_ns();
    printf("%-14s %8.2f ns/op\n", "memcpy", (t1 - t0) / ITERS);

    /* ---------- memmove ---------- */
    t0 = now_ns();
    for (int i = 0; i < ITERS; i++) {
        memmove(src + 1, src, BUFSZ - 1);
        sink_u64 += (uint64_t)src[i & (BUFSZ - 1)];
    }
    t1 = now_ns();
    printf("%-14s %8.2f ns/op\n", "memmove", (t1 - t0) / ITERS);

    /* ---------- memcmp ---------- */
    memcpy(dst, src, BUFSZ);
    t0 = now_ns();
    for (int i = 0; i < ITERS; i++) {
        sink_u64 += (uint64_t)memcmp(escape(src), escape(dst), BUFSZ);
    }
    t1 = now_ns();
    printf("%-14s %8.2f ns/op\n", "memcmp", (t1 - t0) / ITERS);

    /* ---------- strlen ---------- */
    t0 = now_ns();
    for (int i = 0; i < ITERS; i++) {
        sink_u64 += strlen((char *)escape(hay));
    }
    t1 = now_ns();
    printf("%-14s %8.2f ns/op\n", "strlen", (t1 - t0) / ITERS);

    /* ---------- strchr  ---------- */
    t0 = now_ns();
    for (int i = 0; i < ITERS; i++) {
        sink_u64 += (uint64_t)(uintptr_t)strchr((char *)escape(hay), 'Z');
    }
    t1 = now_ns();
    printf("%-14s %8.2f ns/op\n", "strchr", (t1 - t0) / ITERS);

    /* ---------- strstr ---------- */
    t0 = now_ns();
    for (int i = 0; i < ITERS; i++) {
        sink_u64 += (uint64_t)(uintptr_t)strstr((char *)escape(hay), needle);
    }
    t1 = now_ns();
    printf("%-14s %8.2f ns/op\n", "strstr", (t1 - t0) / ITERS);

    /* ---------- strncmp ---------- */
    t0 = now_ns();
    for (int i = 0; i < ITERS; i++) {
        sink_u64 += (uint64_t)strncmp((char *)escape(sa), (char *)escape(sb), 4095);
    }
    t1 = now_ns();
    printf("%-14s %8.2f ns/op\n", "strncmp", (t1 - t0) / ITERS);

    /* ---------- strtod  ---------- */
    const char *num = "3.14159265358979e-12";
    t0 = now_ns();
    for (int i = 0; i < ITERS; i++) {
        char *end;
        sink_f64 += strtod(num, &end);
    }
    t1 = now_ns();
    printf("%-14s %8.2f ns/op\n", "strtod", (t1 - t0) / ITERS);

    /* ---------- sin ---------- */
    t0 = now_ns();
    for (int i = 0; i < ITERS; i++) {
        double x = (double)i * 0.0001;
        sink_f64 += sin(x) + sin(x + 355.0);
    }
    t1 = now_ns();
    printf("%-14s %8.2f ns/op\n", "sin", (t1 - t0) / ITERS);

    /* ---------- qsort ---------- */
    t0 = now_ns();
    for (int i = 0; i < ITERS; i++) {
        memcpy(tmp, arr, sizeof(int) * 4096);
        qsort(tmp, 4096, sizeof(int), cmp_int);
        sink_u64 += (uint64_t)tmp[0];
    }
    t1 = now_ns();
    printf("%-14s %8.2f ns/op\n", "qsort_4096", (t1 - t0) / ITERS);

    fprintf(stderr, "(sinks: %llu %f)\n",
            (unsigned long long)sink_u64, (double)sink_f64);
    return 0;
}
