#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <math.h>
#include <stdint.h>
#include <time.h>
#include <unistd.h>

static double now_ns(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec * 1e9 + (double)ts.tv_nsec;
}

static volatile uint64_t sink_u64 = 0;
static volatile double sink_f64 = 0.0;
static double budget_ns = 2e8;

static inline void *escape(void *p) {
    __asm__ __volatile__("" : "+r"(p) : : "memory");
    return p;
}

#define BUFSZ (64 * 1024)
#define BATCH 16

#define E(p) ((char *)escape(p))

#define BENCH(name, expr)                                              \
    do {                                                               \
        double bt0_ = now_ns(), bt1_;                                  \
        long bn_ = 0;                                                  \
        do {                                                           \
            for (int i = 0; i < BATCH; i++)                            \
                sink_u64 += (uint64_t)(uintptr_t)(expr);               \
            bn_ += BATCH;                                              \
            bt1_ = now_ns();                                           \
        } while (bt1_ - bt0_ < budget_ns);                             \
        printf("%s %.2f\n", name, (bt1_ - bt0_) / bn_);                \
        fflush(stdout);                                                \
    } while (0)

static int cmp_int(const void *a, const void *b) {
    int x = *(const int *)a, y = *(const int *)b;
    return (x > y) - (x < y);
}

static size_t realloc_grow(void) {
    char *p = malloc(16);
    for (size_t n = 32; n <= BUFSZ; n *= 2)
        p = realloc(escape(p), n);
    free(p);
    return (size_t)(uintptr_t)p;
}

static size_t many_small(void) {
    static void *ps[1000];
    for (int i = 0; i < 1000; i++)
        ps[i] = escape(malloc(16 + (i & 7) * 8));
    for (int i = 0; i < 1000; i++)
        free(ps[i]);
    return (size_t)(uintptr_t)ps[0];
}

static double rss_mb(void) {
    long size, resident;
    FILE *f = fopen("/proc/self/statm", "r");
    if (!f || fscanf(f, "%ld %ld", &size, &resident) != 2) {
        perror("statm");
        exit(1);
    }
    fclose(f);
    return (double)resident * sysconf(_SC_PAGESIZE) / (1 << 20);
}

#define RSS_N (1 << 20)
static void *rss_ps[RSS_N];

static void rss_test(void) {
    memset(rss_ps, 0, sizeof(rss_ps));
    double base = rss_mb();
    size_t asked = 0;
    for (int i = 0; i < RSS_N; i++) {
        size_t n = 16 + (size_t)(i & 7) * 16;
        rss_ps[i] = malloc(n);
        memset(rss_ps[i], 1, n);
        asked += n;
    }
    double peak = rss_mb();
    for (int i = 0; i < RSS_N; i++)
        free(rss_ps[i]);
    double after = rss_mb();
    printf("rss_asked_mb %.2f\n", (double)asked / (1 << 20));
    printf("rss_peak_mb %.2f\n", peak - base);
    printf("rss_freed_mb %.2f\n", after - base);
}

#define SW_MAX (1 << 20)
#define POOL 1024
#define SLOT 320

#define SW(fn, sz, expr)                                               \
    do {                                                               \
        snprintf(name, sizeof(name), "%s_%s", fn, sz);                 \
        BENCH(name, expr);                                             \
    } while (0)

static void size_sweep(void) {
    static const size_t sizes[] = {8,    16,   32,    64,    128,  256,
                                   1024, 4096, 16384, 65536, SW_MAX};
    char *s = malloc(SW_MAX + 64), *d = malloc(SW_MAX + 64), *t = malloc(SW_MAX + 64);
    char *u = malloc(SW_MAX + 64), *h = malloc(SW_MAX + 64), *e = malloc(SW_MAX + 64);
    if (!s || !d || !t || !u || !h || !e) {
        perror("malloc");
        exit(1);
    }
    const char *needle = "needle77";
    char name[64], sz[24], *save, *sp;
    budget_ns = 3e7;

    for (size_t k = 0; k < sizeof(sizes) / sizeof(sizes[0]); k++) {
        size_t n = sizes[k];
        memset(s, 'x', n);
        s[n] = '\0';
        memcpy(e, s, n + 1);
        memcpy(t, s, n + 1);
        t[n - 1] = 'y';
        memset(u, 'X', n);
        u[n] = '\0';
        memset(h, 'a', n);
        memcpy(h + n - 8, needle, 8);
        h[n] = '\0';
        snprintf(sz, sizeof(sz), "%zu", n);

        SW("memcpy", sz, memcpy(E(d), E(s), n));
        SW("memmove", sz, memmove(E(s) + 1, E(s), n - 1));
        SW("mempcpy", sz, mempcpy(E(d), E(s), n));
        SW("memccpy", sz, memccpy(E(d), E(s), 'Z', n));
        SW("memset", sz, memset(E(d), 'x', n));
        SW("bzero", sz, (bzero(E(d), n), 0));
        SW("explicit_bzero", sz, (explicit_bzero(E(d), n), 0));

        SW("memcmp", sz, memcmp(E(s), E(e), n));
        SW("bcmp", sz, bcmp(E(s), E(e), n));
        SW("strcmp", sz, strcmp(E(s), E(t)));
        SW("strncmp", sz, strncmp(E(s), E(t), n));
        SW("strcasecmp", sz, strcasecmp(E(s), E(u)));
        SW("strncasecmp", sz, strncasecmp(E(s), E(u), n));
        SW("strcoll", sz, strcoll(E(s), E(t)));
        SW("strverscmp", sz, strverscmp(E(s), E(t)));

        SW("memchr", sz, memchr(E(s), 'Z', n));
        SW("memrchr", sz, memrchr(E(s), 'Z', n));
        SW("memmem", sz, memmem(E(h), n, needle, 8));
        SW("strlen", sz, strlen(E(s)));
        SW("strnlen", sz, strnlen(E(s), n + 1));
        SW("strchr", sz, strchr(E(s), 'Z'));
        SW("strrchr", sz, strrchr(E(s), 'Z'));
        SW("strchrnul", sz, strchrnul(E(s), 'Z'));
        SW("strstr", sz, strstr(E(h), needle));
        SW("strcasestr", sz, strcasestr(E(h), needle));
        SW("strspn", sz, strspn(E(s), "x"));
        SW("strcspn", sz, strcspn(E(s), "yz"));
        SW("strpbrk", sz, strpbrk(E(s), "yz"));

        SW("strcpy", sz, strcpy(E(d), E(s)));
        SW("stpcpy", sz, stpcpy(E(d), E(s)));
        SW("strncpy", sz, strncpy(E(d), E(s), n + 1));
        SW("stpncpy", sz, stpncpy(E(d), E(s), n + 1));
        SW("strlcpy", sz, strlcpy(E(d), E(s), n + 1));
        SW("strcat", sz, (d[0] = 0, strcat(E(d), E(s))));
        SW("strncat", sz, (d[0] = 0, strncat(E(d), E(s), n + 1)));
        SW("strlcat", sz, (d[0] = 0, strlcat(E(d), E(s), n + 1)));
        SW("strxfrm", sz, strxfrm(E(d), E(s), n + 1));
        SW("strdup", sz, (free(strdup(E(s))), 0));
        SW("strndup", sz, (free(strndup(E(s), n + 1)), 0));

        SW("strtok", sz, strtok(E(s), ","));
        SW("strtok_r", sz, strtok_r(E(s), ",", &save));
        SW("strsep", sz, (sp = E(s), strsep(&sp, ",")));

        SW("malloc", sz, (free(escape(malloc(n))), 0));
        SW("calloc", sz, (free(escape(calloc(1, n))), 0));
    }

    memset(s, 'x', SW_MAX);
    static const size_t offs[] = {1, 64, 2048};
    for (size_t k = 7; k < 10; k++) {
        size_t n = sizes[k];
        for (size_t m = 0; m < 3; m++) {
            size_t off = offs[m];
            snprintf(sz, sizeof(sz), "%zu+%zu", n, off);
            SW("memcpy", sz, memcpy(E(d) + off, E(s), n));
        }
    }

    size_t len[POOL];
    uint32_t rnd = 12345;
    memset(s, 'x', POOL * SLOT);
    for (size_t j = 0; j < POOL; j++) {
        rnd = rnd * 1103515245 + 12345;
        len[j] = 2 + (rnd >> 16) % 256;
        s[j * SLOT + len[j]] = '\0';
    }
    memcpy(d, s, POOL * SLOT);
    memcpy(t, s, POOL * SLOT);
    for (size_t j = 0; j < POOL; j++)
        t[j * SLOT + len[j] - 1] = 'y';

    size_t c = 0, j, o;
#define R (j = c++ & (POOL - 1), o = j * SLOT)
    SW("memcpy", "rand", (R, memcpy(E(d) + o, E(s) + o, len[j])));
    SW("memmove", "rand", (R, memmove(E(s) + o + 1, E(s) + o, len[j] - 1)));
    SW("memset", "rand", (R, memset(E(d) + o, 'x', len[j])));
    SW("memcmp", "rand", (R, memcmp(E(s) + o, E(d) + o, len[j])));
    SW("memchr", "rand", (R, memchr(E(s) + o, 'Z', len[j])));
    SW("strlen", "rand", (R, strlen(E(s) + o)));
    SW("strchr", "rand", (R, strchr(E(s) + o, 'Z')));
    SW("strcmp", "rand", (R, strcmp(E(s) + o, E(t) + o)));
    SW("strcpy", "rand", (R, strcpy(E(d) + o, E(s) + o)));
#undef R

    budget_ns = 2e8;
    free(s);
    free(d);
    free(t);
    free(u);
    free(h);
    free(e);
}

int main(void) {
    rss_test();

    int *arr = malloc(sizeof(int) * 4096);
    int *tmp = malloc(sizeof(int) * 4096);
    if (!arr || !tmp) {
        perror("malloc");
        return 1;
    }
    for (int i = 0; i < 4096; i++)
        arr[i] = (i * 2654435761u) & 0xffffff;

    BENCH("realloc_grow", realloc_grow());
    BENCH("malloc_1000x", many_small());

    const char *num = "3.14159265358979e-12";
    char *end;
    BENCH("strtod", (sink_f64 += strtod(E((char *)num), &end), 0));

    BENCH("sin", (sink_f64 += sin(i * 0.0001) + sin(i * 0.0001 + 355.0), 0));

    BENCH("qsort_4096", (memcpy(tmp, arr, sizeof(int) * 4096),
                         qsort(tmp, 4096, sizeof(int), cmp_int), tmp[0]));

    size_sweep();

    fprintf(stderr, "(sinks: %llu %f)\n",
            (unsigned long long)sink_u64, (double)sink_f64);
    return 0;
}
