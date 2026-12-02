# benchlibc

glibc vs musl vs zig musl vs llvm-libc vs zig std without libc vs rust std,string.h,wchar.h,ctype,malloc,threads and locks,time,stdio,math,qsort

## run

```fish
./run.fish        # build all 4 and print one table
./collect.fish    # 3 runs of each into results/raw
nix-shell -p 'python3.withPackages (p: [p.matplotlib])' --run 'python3 results/plot.py'
```


## zig-std

`zig_bench.zig` is a separate zig program built with `-O ReleaseFast -target x86_64-linux`,no libc,own `_start`,baseline x86-64,same output format,so it is the 5th column where a row exists

- it can't be an object linked into the c bench,vdso lookup needs the auxv pointer that only zig `_start` sets and std.Thread without libc needs tls set up by `_start`,with libc std.Thread is just pthread
- `thread_create` is std.Thread.spawn+join,`clock_gettime_*` is std.os.linux.clock_gettime straight to vdso,`io_clock_*` is std.Io.Clock.now,`mutex_*` is std.Io.Mutex,malloc rows and rss use std.heap.smp_allocator
- `strtol` is std.fmt.parseInt,`snprintf_*` is std.fmt.bufPrint,`exp`,`log` are `@exp`,`@log`,`pow` is std.math.pow
- `sort_4096` is std.mem.sortUnstable,compare is inlined there while qsort calls it by pointer,so it is not the same thing as qsort
- size rows: memcpy is `@memcpy`,memset `@memset`,memcmp std.mem.order,memchr std.mem.findScalar,strlen std.mem.len,malloc smp_allocator alloc+free

## rust-std

`rust_bench` is a cargo project,`--release`,default target x86_64-unknown-linux-gnu so it runs on the same glibc,baseline x86-64

- only rows where rust std has its own code or a thin wrapper: `std::sync::Mutex` (own futex lock,not pthread),`sort_unstable`,`str::parse`,`write!` through fmt::Write into a fixed array,`slice::contains` (own memchr in core,word at a time,real code that needs speed uses the memchr crate with simd)
- `thread_create` is thread::spawn+join over pthread,`clock_gettime_*` is Instant::now and SystemTime::now over glibc clock_gettime,so these show the cost of the wrapper
- memcpy,memcmp,malloc,exp and log in rust call glibc directly,so they are not measured again

## how it measures

- every function runs on sizes 8 bytes to 1 MB,~30 ms per size,other rows ~200 ms,prints ns per call
- numbers are the median of 3 runs
- warm cache,same buffers every call
- `_rand` rows use 1024 strings of random length 2-257 at different addresses,closest to real code
- `memcpy_N+off` moves dst by off bytes from src page offset
- `rss_*` rows are MB after 1M mallocs of 16-128 bytes and after freeing all of them
- musl small memcpy sometimes takes 114 ns instead of 16 for a whole run,looks like it depends on buffer addresses,median hides it

one chart per function in results/charts,y is log

## copy and set

![memcpy](results/charts/memcpy.png)

![memmove](results/charts/memmove.png)

![mempcpy](results/charts/mempcpy.png)

![memccpy](results/charts/memccpy.png)

![memset](results/charts/memset.png)

![bzero](results/charts/bzero.png)

![explicit_bzero](results/charts/explicit_bzero.png)

## compare

![memcmp](results/charts/memcmp.png)

![bcmp](results/charts/bcmp.png)

![strcmp](results/charts/strcmp.png)

![strncmp](results/charts/strncmp.png)

![strcasecmp](results/charts/strcasecmp.png)

![strncasecmp](results/charts/strncasecmp.png)

![strcoll](results/charts/strcoll.png)

![strverscmp](results/charts/strverscmp.png)

## search

![memchr](results/charts/memchr.png)

![memrchr](results/charts/memrchr.png)

![memmem](results/charts/memmem.png)

![strlen](results/charts/strlen.png)

![strnlen](results/charts/strnlen.png)

![strchr](results/charts/strchr.png)

![strrchr](results/charts/strrchr.png)

![strchrnul](results/charts/strchrnul.png)

![strstr](results/charts/strstr.png)

![strcasestr](results/charts/strcasestr.png)

![strspn](results/charts/strspn.png)

![strcspn](results/charts/strcspn.png)

![strpbrk](results/charts/strpbrk.png)

## string copy

![strcpy](results/charts/strcpy.png)

![stpcpy](results/charts/stpcpy.png)

![strncpy](results/charts/strncpy.png)

![stpncpy](results/charts/stpncpy.png)

![strlcpy](results/charts/strlcpy.png)

![strcat](results/charts/strcat.png)

![strncat](results/charts/strncat.png)

![strlcat](results/charts/strlcat.png)

![strxfrm](results/charts/strxfrm.png)

![strdup](results/charts/strdup.png)

![strndup](results/charts/strndup.png)

## wide strings

size is in bytes,so 4096 is 1024 wchar_t

![wcslen](results/charts/wcslen.png)

![wcscmp](results/charts/wcscmp.png)

![wcscpy](results/charts/wcscpy.png)

![wcschr](results/charts/wcschr.png)

![wmemcpy](results/charts/wmemcpy.png)

![wmemset](results/charts/wmemset.png)

![wmemcmp](results/charts/wmemcmp.png)

![wmemchr](results/charts/wmemchr.png)

## tokens and alloc

llvm-libc has no malloc so its malloc and calloc bars are glibc malloc

![strtok](results/charts/strtok.png)

![strtok_r](results/charts/strtok_r.png)

![strsep](results/charts/strsep.png)

![malloc](results/charts/malloc.png)

![calloc](results/charts/calloc.png)

## random size 2-257

![rand](results/rand.png)

## memory

zig uses std.heap.SmpAllocator,small blocks never go back to the os

![rss](results/rss.png)

## common calls

mostly things zig 0.17.1 replaces in musl: ctype,number parsing,rand,bsearch,getpid,uname,some math

- `pthread_self` and time calls are not replaced by zig,its vdso.zig is only for zig programs,`zig cc` uses musl clock_gettime that also goes through vdso,so zig-musl there is plain musl
- llvm-libc has no rand_r,drand48,tanh,pthread_self and time calls,those are glibc
- ctype is called as `(isalpha)(c)` so it is a real call and not the header macro

![isalpha](results/charts/isalpha.png)

![isdigit](results/charts/isdigit.png)

![isspace](results/charts/isspace.png)

![tolower](results/charts/tolower.png)

![toupper](results/charts/toupper.png)

![atoi](results/charts/atoi.png)

![strtol](results/charts/strtol.png)

![strtoul](results/charts/strtoul.png)

![strtoll](results/charts/strtoll.png)

![strtoimax](results/charts/strtoimax.png)

![rand](results/charts/rand.png)

![rand_r](results/charts/rand_r.png)

![drand48](results/charts/drand48.png)

![bsearch](results/charts/bsearch.png)

![getpid](results/charts/getpid.png)

![uname](results/charts/uname.png)

![hypot](results/charts/hypot.png)

![cbrt](results/charts/cbrt.png)

![tanh](results/charts/tanh.png)

![log1p](results/charts/log1p.png)

![lround](results/charts/lround.png)

![pthread_self](results/charts/pthread_self.png)

![clock_gettime_mono](results/charts/clock_gettime_mono.png)

![clock_gettime_real](results/charts/clock_gettime_real.png)

![gettimeofday](results/charts/gettimeofday.png)

![time](results/charts/time.png)

## threads and locks

N threads hammer the same thing for ~200 ms,number is wall time divided by all ops of all threads,so lower than 1 thread means it scales

- `atomic` is a lock-free counter,it is a cpu instruction and not libc,so all 4 must match,it is the control row
- `mutex`,`spin` lock one shared mutex or spinlock around a counter
- `malloc_mt` is malloc+free of 64 bytes in every thread,`malloc_churn` keeps 256 live blocks per thread and replaces one each op
- `cond_pingpong` is 2 threads passing a turn with a condvar,ns per handoff
- llvm-libc has no pthread and no malloc in overlay mode so those rows are glibc,zig has its own spinlock and malloc,the rest is musl
- every shared variable sits in its own cache line,without it the same glibc mutex was 153 vs 113 ns in two binaries just because of layout
- `spin_12t` is 12 threads on 6 cores fighting for a spinlock,it jumps up to 30% between runs,same glibc code gave 77-116 ns

![atomic](results/charts/atomic.png)

![mutex](results/charts/mutex.png)

![spin](results/charts/spin.png)

![malloc_mt](results/charts/malloc_mt.png)

![malloc_churn](results/charts/malloc_churn.png)

![cond_pingpong](results/charts/cond_pingpong.png)

![thread_create](results/charts/thread_create.png)

## stdio and math

llvm-libc has its own snprintf,sscanf,exp,log,pow,fputc is glibc,zig uses musl for all of these

![snprintf_int](results/charts/snprintf_int.png)

![snprintf_double](results/charts/snprintf_double.png)

![sscanf_int](results/charts/sscanf_int.png)

![fputc](results/charts/fputc.png)

![exp](results/charts/exp.png)

![log](results/charts/log.png)

![pow](results/charts/pow.png)

## time and sort

![clock](results/charts/clock.png)

![sort](results/charts/sort.png)

## other

![realloc_grow](results/charts/realloc_grow.png)

![malloc_1000x](results/charts/malloc_1000x.png)

![strtod](results/charts/strtod.png)

![sin](results/charts/sin.png)

![qsort_4096](results/charts/qsort_4096.png)

ns per call

| func | glibc | musl | zig-musl | llvm-libc |
|---|---:|---:|---:|---:|
| realloc_grow | 159.13 | 64637.46 | 27266.27 | 153.46 |
| malloc_1000x | 25731.46 | 81223.92 | 26357.87 | 25120.54 |
| strtod | 110.70 | 331.67 | 592.61 | 78.81 |
| sin | 15.25 | 25.22 | 23.38 | 40.21 |
| qsort_4096 | 167425.47 | 3857295.78 | 369582.85 | 137234.74 |

## memcpy with dst moved

![memcpy_offset](results/charts/memcpy_offset.png)

| func | glibc | musl | zig-musl | llvm-libc |
|---|---:|---:|---:|---:|
| memcpy_4096+1 | 49.76 | 416.62 | 153.94 | 156.54 |
| memcpy_4096+64 | 30.20 | 144.31 | 139.14 | 141.28 |
| memcpy_4096+2048 | 38.85 | 54.72 | 96.12 | 93.20 |
| memcpy_16384+1 | 152.84 | 1540.45 | 610.50 | 608.43 |
| memcpy_16384+64 | 113.26 | 550.10 | 552.80 | 553.95 |
| memcpy_16384+2048 | 140.97 | 203.58 | 375.86 | 359.79 |
| memcpy_65536+1 | 1847.79 | 6450.18 | 3019.77 | 2801.91 |
| memcpy_65536+64 | 1818.46 | 2658.67 | 2867.55 | 2650.81 |
| memcpy_65536+2048 | 1741.97 | 2497.97 | 2095.31 | 2017.45 |

## full table

all 510 rows are in [results/table.md](results/table.md)
