#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <time.h>

extern void *__folly_memcpy(void *dst, const void *src, size_t n);
typedef void *(*copy_fn)(void *, const void *, size_t);
static volatile copy_fn g_memcpy = memcpy;
static volatile copy_fn f_memcpy = __folly_memcpy;
static volatile uint64_t sink = 0;

static double now_ns(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec * 1e9 + (double)ts.tv_nsec;
}
static void *xalloc(size_t n) {
    void *p = NULL;
    if (posix_memalign(&p, 64, n) != 0) { perror("alloc"); exit(1); }
    return p;
}

static const size_t sizes[] = { 512, 768, 1024, 1280, 1536, 2048, 3072, 4096, 6144, 8192, 12288, 16384, 24576, 32768 };
#define NSIZES (sizeof(sizes)/sizeof(sizes[0]))
#define MAXSZ 32768
#define TARGET (4ULL*1024*1024*1024)
#define REPS 9

static double bench(copy_fn fn, char *d, const char *s, size_t n, uint64_t it) {
    double best = 1e300;
    for (int r = 0; r < REPS; r++) {
        double t0 = now_ns();
        for (uint64_t i = 0; i < it; i++) { fn(d, s, n); sink += (unsigned char)d[i & (n-1)]; }
        double t1 = now_ns();
        double per = (t1 - t0) / (double)it;
        if (per < best) best = per;
    }
    return best;
}

int main(int argc, char **argv) {
    const char *tag = argc > 1 ? argv[1] : "?";
    char *src = xalloc(MAXSZ), *dst = xalloc(MAXSZ);
    for (size_t i = 0; i < MAXSZ; i++) src[i] = (char)(i*131+7);
    for (size_t k = 0; k < NSIZES; k++) {
        size_t n = sizes[k];
        uint64_t it = TARGET / n; if (it < 4000) it = 4000;
        double cg = bench(g_memcpy, dst, src, n, it);
        double cf = bench(f_memcpy, dst, src, n, it);
        printf("thr=%-6s size=%-6zu glibc=%7.2f folly=%7.2f x=%.2f\n", tag, n, cg, cf, cg/cf);
    }
    fprintf(stderr, "(sink %llu)\n", (unsigned long long)sink);
    return 0;
}
