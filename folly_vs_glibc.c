#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <time.h>

extern void *__folly_memcpy(void *dst, const void *src, size_t n);
extern void *__folly_memset(void *s, int c, size_t n);

typedef void *(*copy_fn)(void *, const void *, size_t);
typedef void *(*set_fn)(void *, int, size_t);

static volatile copy_fn g_memcpy = memcpy;
static volatile copy_fn g_memmove = memmove;
static volatile set_fn g_memset = memset;
static volatile copy_fn f_memcpy = __folly_memcpy;
static volatile set_fn f_memset = __folly_memset;

static volatile uint64_t sink = 0;

static double now_ns(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec * 1e9 + (double)ts.tv_nsec;
}

static void *xalloc(size_t n) {
    void *p = NULL;
    if (posix_memalign(&p, 64, n) != 0) {
        perror("alloc");
        exit(1);
    }
    return p;
}

static const size_t sizes[] = {
    8, 16, 24, 32, 48, 64, 96, 128, 192, 256, 384, 512, 768,
    1024, 1536, 2048, 4096, 8192, 16384, 65536, 262144, 1048576};
#define NSIZES (sizeof(sizes) / sizeof(sizes[0]))
#define MAXSZ 1048576
#define TARGET_BYTES (4ULL * 1024 * 1024 * 1024)
#define REPS 7

static double bench_copy(copy_fn fn, char *dst, const char *src, size_t n, uint64_t iters) {
    double best = 1e300;
    for (int r = 0; r < REPS; r++) {
        double t0 = now_ns();
        for (uint64_t i = 0; i < iters; i++) {
            fn(dst, src, n);
            sink += (uint64_t)(unsigned char)dst[i & (n - 1)];
        }
        double t1 = now_ns();
        double per = (t1 - t0) / (double)iters;
        if (per < best)
            best = per;
    }
    return best;
}

static double bench_set(set_fn fn, char *dst, size_t n, uint64_t iters) {
    double best = 1e300;
    for (int r = 0; r < REPS; r++) {
        double t0 = now_ns();
        for (uint64_t i = 0; i < iters; i++) {
            fn(dst, (int)(i & 0xff), n);
            sink += (uint64_t)(unsigned char)dst[i & (n - 1)];
        }
        double t1 = now_ns();
        double per = (t1 - t0) / (double)iters;
        if (per < best)
            best = per;
    }
    return best;
}

static int verify(void) {
    char *a = xalloc(MAXSZ), *b = xalloc(MAXSZ), *s = xalloc(MAXSZ);
    for (size_t i = 0; i < MAXSZ; i++)
        s[i] = (char)(i * 131 + 7);
    for (size_t k = 0; k < NSIZES; k++) {
        size_t n = sizes[k];
        memset(a, 0, MAXSZ);
        memset(b, 0, MAXSZ);
        memcpy(a, s, n);
        __folly_memcpy(b, s, n);
        if (memcmp(a, b, n) != 0) {
            printf("MISMATCH memcpy n=%zu\n", n);
            return 1;
        }
        memset(a, 0x5a, MAXSZ);
        __folly_memset(b, 0x5a, n);
        if (memcmp(a, b, n) != 0) {
            printf("MISMATCH memset n=%zu\n", n);
            return 1;
        }
    }
    free(a);
    free(b);
    free(s);
    return 0;
}

int main(void) {
    if (verify())
        return 1;
    printf("correctness OK (folly matches glibc on all sizes)\n\n");

    char *src = xalloc(MAXSZ + 128);
    char *dst = xalloc(MAXSZ + 128);
    for (size_t i = 0; i < MAXSZ; i++)
        src[i] = (char)(i * 131 + 7);

    printf("%8s | %10s %10s %7s | %10s %10s %7s | %10s %10s %7s\n",
           "size",
           "cpy glibc", "cpy folly", "x",
           "set glibc", "set folly", "x",
           "mov glibc", "mov folly", "x");
    printf("---------+----------------------------------+----------------------------------+--------------------------------\n");

    for (size_t k = 0; k < NSIZES; k++) {
        size_t n = sizes[k];
        uint64_t iters = TARGET_BYTES / n;
        if (iters < 2000)
            iters = 2000;

        double cg = bench_copy(g_memcpy, dst, src, n, iters);
        double cf = bench_copy(f_memcpy, dst, src, n, iters);
        double sg = bench_set(g_memset, dst, n, iters);
        double sf = bench_set(f_memset, dst, n, iters);
        double mg = bench_copy(g_memmove, dst + 1, dst, n, iters);
        double mf = bench_copy(f_memcpy, dst + 1, dst, n, iters);

        printf("%8zu | %8.2fns %8.2fns %6.2f | %8.2fns %8.2fns %6.2f | %8.2fns %8.2fns %6.2f\n",
               n, cg, cf, cg / cf, sg, sf, sg / sf, mg, mf, mg / mf);
    }

    fprintf(stderr, "(sink %llu)\n", (unsigned long long)sink);
    return 0;
}
