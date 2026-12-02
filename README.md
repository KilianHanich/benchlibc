# benchlibc

glibc vs musl vs zig musl vs llvm-libc,string.h,malloc,qsort,strtod,sin

## run

```fish
./run.fish        # build all 4 and print one table
./collect.fish    # 3 runs of each into results/raw
nix-shell -p 'python3.withPackages (p: [p.matplotlib])' --run 'python3 results/plot.py'
```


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
