#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <math.h>
#include <stdint.h>
#include <time.h>
#include <unistd.h>
#include <pthread.h>
#include <ctype.h>
#include <wchar.h>
#include <inttypes.h>
#include <sys/time.h>
#include <sys/utsname.h>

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

#define MT_MAX 64

typedef void (*op_fn)(void);
static op_fn mt_op;
static _Alignas(64) int mt_stop;
static _Alignas(64) uint64_t mt_counts[MT_MAX];
static _Alignas(64) pthread_mutex_t mt_mutex = PTHREAD_MUTEX_INITIALIZER;
static _Alignas(64) pthread_spinlock_t mt_spin;
static _Alignas(64) uint64_t mt_shared[8];

static void *mt_worker(void *arg) {
    uint64_t n = 0;
    while (!__atomic_load_n(&mt_stop, __ATOMIC_RELAXED)) {
        for (int i = 0; i < 64; i++)
            mt_op();
        n += 64;
    }
    mt_counts[(size_t)arg] = n;
    return NULL;
}

static void mt_bench(const char *name, op_fn op, int threads) {
    if (threads > MT_MAX) {
        fprintf(stderr, "too many threads\n");
        exit(1);
    }
    pthread_t th[MT_MAX];
    mt_op = op;
    mt_stop = 0;
    double t0 = now_ns();
    for (int i = 0; i < threads; i++)
        if (pthread_create(&th[i], NULL, mt_worker, (void *)(size_t)i)) {
            perror("pthread_create");
            exit(1);
        }
    struct timespec ts = {0, (long)budget_ns};
    nanosleep(&ts, NULL);
    __atomic_store_n(&mt_stop, 1, __ATOMIC_RELAXED);
    uint64_t total = 0;
    for (int i = 0; i < threads; i++) {
        pthread_join(th[i], NULL);
        total += mt_counts[i];
    }
    printf("%s_%dt %.2f\n", name, threads, (now_ns() - t0) / total);
    fflush(stdout);
}

static void op_mutex(void) {
    pthread_mutex_lock(&mt_mutex);
    mt_shared[0]++;
    pthread_mutex_unlock(&mt_mutex);
}

static void op_spin(void) {
    pthread_spin_lock(&mt_spin);
    mt_shared[0]++;
    pthread_spin_unlock(&mt_spin);
}

static void op_atomic(void) {
    __atomic_fetch_add(&mt_shared[0], 1, __ATOMIC_SEQ_CST);
}

static void op_malloc(void) {
    free(escape(malloc(64)));
}

static void op_malloc_churn(void) {
    static __thread void *slots[256];
    static __thread unsigned k;
    unsigned j = k++ & 255;
    free(slots[j]);
    slots[j] = escape(malloc(16 + (size_t)((k * 7) & 31) * 16));
}

#define CP_N 100000
static pthread_mutex_t cp_m = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t cp_c = PTHREAD_COND_INITIALIZER;
static int cp_turn;

static void *cp_worker(void *arg) {
    int me = (int)(size_t)arg;
    for (int i = 0; i < CP_N; i++) {
        pthread_mutex_lock(&cp_m);
        while (cp_turn != me)
            pthread_cond_wait(&cp_c, &cp_m);
        cp_turn = !me;
        pthread_cond_signal(&cp_c);
        pthread_mutex_unlock(&cp_m);
    }
    return NULL;
}

static void *noop(void *arg) {
    return arg;
}

static void threads_bench(void) {
    static const int counts[] = {1, 4, 12};
    pthread_spin_init(&mt_spin, PTHREAD_PROCESS_PRIVATE);
    for (int k = 0; k < 3; k++) {
        mt_bench("atomic", op_atomic, counts[k]);
        mt_bench("mutex", op_mutex, counts[k]);
        mt_bench("spin", op_spin, counts[k]);
        mt_bench("malloc_mt", op_malloc, counts[k]);
        mt_bench("malloc_churn", op_malloc_churn, counts[k]);
    }

    pthread_t a, b;
    double t0 = now_ns();
    pthread_create(&a, NULL, cp_worker, (void *)0);
    pthread_create(&b, NULL, cp_worker, (void *)1);
    pthread_join(a, NULL);
    pthread_join(b, NULL);
    printf("cond_pingpong %.2f\n", (now_ns() - t0) / (2.0 * CP_N));

    pthread_t t;
    BENCH("thread_create", (pthread_create(&t, NULL, noop, NULL), pthread_join(t, NULL), 0));

    char buf[128];
    char nums[] = "123456 -789 42";
    int x, y, z;
    BENCH("snprintf_int", snprintf(E(buf), sizeof(buf), "%d %d %d", i, i * 7, -i));
    BENCH("snprintf_double", snprintf(E(buf), sizeof(buf), "%.6f %g", i * 0.001, i * 1.5e-7));
    BENCH("sscanf_int", sscanf(E(nums), "%d %d %d", &x, &y, &z));
    FILE *devnull = fopen("/dev/null", "w");
    if (!devnull) {
        perror("/dev/null");
        exit(1);
    }
    BENCH("fputc", fputc('x', (FILE *)escape(devnull)));
    fclose(devnull);

    BENCH("exp", (sink_f64 += exp(i * 1e-3), 0));
    BENCH("log", (sink_f64 += log(1.0 + i), 0));
    BENCH("pow", (sink_f64 += pow(1.0001 + i * 1e-4, 1.5 + i * 1e-3), 0));
}

static void common_bench(void) {
    static char text[1024];
    for (int k = 0; k < 1024; k++)
        text[k] = (char)(32 + (k * 37) % 95);
    unsigned c = 0;
    BENCH("isalpha", (isalpha)(text[c++ & 1023]));
    BENCH("isdigit", (isdigit)(text[c++ & 1023]));
    BENCH("isspace", (isspace)(text[c++ & 1023]));
    BENCH("tolower", (tolower)(text[c++ & 1023]));
    BENCH("toupper", (toupper)(text[c++ & 1023]));

    char num[] = "123456789";
    char *end;
    BENCH("atoi", atoi(E(num)));
    BENCH("strtol", strtol(E(num), &end, 10));
    BENCH("strtoul", strtoul(E(num), &end, 10));
    BENCH("strtoll", strtoll(E(num), &end, 10));
    BENCH("strtoimax", strtoimax(E(num), &end, 10));

    unsigned seed = 1;
    srand(1);
    srand48(1);
    BENCH("rand", rand());
    BENCH("rand_r", rand_r(&seed));
    BENCH("drand48", (sink_f64 += drand48(), 0));

    static int sorted[4096];
    for (int k = 0; k < 4096; k++)
        sorted[k] = k * 3;
    int key;
    BENCH("bsearch", (key = sorted[(c += 2654435761u) & 4095],
                      bsearch(&key, sorted, 4096, sizeof(int), cmp_int)));

    struct utsname un;
    BENCH("getpid", getpid());
    BENCH("uname", uname(&un));

    BENCH("hypot", (sink_f64 += hypot(1.0 + i, 3.0), 0));
    BENCH("cbrt", (sink_f64 += cbrt(2.0 + i), 0));
    BENCH("tanh", (sink_f64 += tanh(0.1 * i), 0));
    BENCH("log1p", (sink_f64 += log1p(0.01 * i), 0));
    BENCH("lround", lround(0.7 * i));

    struct timespec ts;
    struct timeval tv;
    BENCH("pthread_self", (uintptr_t)pthread_self());
    BENCH("clock_gettime_mono", (clock_gettime(CLOCK_MONOTONIC, &ts), ts.tv_nsec));
    BENCH("clock_gettime_real", (clock_gettime(CLOCK_REALTIME, &ts), ts.tv_nsec));
    BENCH("gettimeofday", (gettimeofday(&tv, NULL), tv.tv_usec));
    BENCH("time", time(NULL));
}

static void size_sweep(void) {
    static const size_t sizes[] = {8,    16,   32,    64,    128,  256,
                                   1024, 4096, 16384, 65536, SW_MAX};
    char *s = malloc(SW_MAX + 64), *d = malloc(SW_MAX + 64), *t = malloc(SW_MAX + 64);
    char *u = malloc(SW_MAX + 64), *h = malloc(SW_MAX + 64), *e = malloc(SW_MAX + 64);
    size_t wn = SW_MAX / sizeof(wchar_t) + 16;
    wchar_t *ws = malloc(wn * sizeof(wchar_t)), *wt = malloc(wn * sizeof(wchar_t));
    wchar_t *we = malloc(wn * sizeof(wchar_t)), *wd = malloc(wn * sizeof(wchar_t));
    if (!s || !d || !t || !u || !h || !e || !ws || !wt || !we || !wd) {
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

        size_t m = n / sizeof(wchar_t);
        wmemset(ws, L'x', m);
        ws[m] = 0;
        wmemcpy(we, ws, m + 1);
        wmemcpy(wt, ws, m + 1);
        wt[m - 1] = L'y';
        SW("wcslen", sz, wcslen((wchar_t *)escape(ws)));
        SW("wcscmp", sz, wcscmp((wchar_t *)escape(ws), (wchar_t *)escape(wt)));
        SW("wcscpy", sz, wcscpy((wchar_t *)escape(wd), (wchar_t *)escape(ws)));
        SW("wcschr", sz, wcschr((wchar_t *)escape(ws), L'Z'));
        SW("wmemcpy", sz, wmemcpy((wchar_t *)escape(wd), (wchar_t *)escape(ws), m));
        SW("wmemset", sz, wmemset((wchar_t *)escape(wd), L'x', m));
        SW("wmemcmp", sz, wmemcmp((wchar_t *)escape(ws), (wchar_t *)escape(we), m));
        SW("wmemchr", sz, wmemchr((wchar_t *)escape(ws), L'Z', m));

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
    free(ws);
    free(wt);
    free(we);
    free(wd);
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

    common_bench();
    threads_bench();
    size_sweep();

    fprintf(stderr, "(sinks: %llu %f)\n",
            (unsigned long long)sink_u64, (double)sink_f64);
    return 0;
}
