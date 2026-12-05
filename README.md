# benchlibc

glibc vs musl vs zig musl vs llvm-libc vs zig std without libc vs rust std,string.h,wchar.h,ctype,malloc,threads and locks,time,stdio,math,qsort

Based upon NikoMalik's benchlibc project but removed nix and fish as a dependency in favour of podman and reorganised a few things.

## run

```sh
# creates an image called benchlibc
podman build --tag benchlibc .
# PATH_TO_ZIG is the path to your Zig installation
# :Z is only necessary on SELinux systems
podman run --rm -v $PATH_TO_ZIG:/app/zig:Z -v ./results:/app/results:Z benchlibc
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
