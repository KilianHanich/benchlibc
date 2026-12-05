#!/bin/sh

set -e

echo building benchmarks
cd /app
CFLAGS="-O2 -fno-builtin -pthread"

gcc $CFLAGS -lm libc_bench.c -o bench_glibc
musl-gcc $CFLAGS -lm -static libc_bench.c -o bench_musl
/app/zig/bin/zig cc $CFLAGS -lm -target x86_64-linux-musl libc_bench.c -o bench_zigmusl
gcc $CFLAGS /app/llvm/build/libc/lib/libc.a -lm libc_bench.c -o bench_llvmlibc
/app/zig/bin/zig build-exe -O fast -target x86_64-linux zig_bench.zig -femit-bin=bench_zigstd
cargo build --release --manifest-path rust_bench/Cargo.toml
cp "$(cargo metadata --format-version 1 --no-deps --manifest-path rust_bench/Cargo.toml | python3 -c "import json,sys;print(json.load(sys.stdin)['target_directory'])")"/release/rust_bench bench_ruststd
#gcc -O2 -mavx2 folly_vs_glibc.c folly/memcpy.S folly/memset.S -o bench_folly
#gcc -O2 -mavx2 -pthread thr_memcpy.c folly/memcpy.S -o thr_memcpy

echo collecting results
rm -rf results/raw
mkdir results/raw
for r in 1 2 3;
do
    echo "starting runs $r"
    for b in glibc musl zigmusl llvmlibc zigstd ruststd
    do
        echo "starting run $r for $b"
        ./bench_$b >results/raw/$b.$r.txt 2>/dev/null
    done
done

echo generating plots
python3 results/plot.py
