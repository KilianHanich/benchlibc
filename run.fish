#!/usr/bin/env fish
cd (dirname (status filename))
set -l cflags -O2 -fno-builtin -pthread

gcc $cflags libc_bench.c -lm -o bench_glibc; or exit 1
nix-shell -p musl --run "musl-gcc $cflags -static libc_bench.c -lm -o bench_musl"; or exit 1
set -q ZIG; or set ZIG zig-0.17.1
$ZIG cc $cflags -target x86_64-linux-musl libc_bench.c -lm -o bench_zigmusl; or exit 1
set -l llvmlibc (nix --extra-experimental-features 'nix-command flakes' build --no-link --print-out-paths github:NixOS/nixpkgs/c555305170f8bdcc9d420912c04cdf3d6d61d08c#llvmPackages_23.libc-overlay)/lib/libllvmlibc.a; or exit 1
gcc $cflags libc_bench.c $llvmlibc -lm -o bench_llvmlibc; or exit 1
$ZIG build-exe -O ReleaseFast -target x86_64-linux zig_bench.zig -femit-bin=bench_zigstd; or exit 1
cargo build --release --manifest-path rust_bench/Cargo.toml; or exit 1
cp (cargo metadata --format-version 1 --no-deps --manifest-path rust_bench/Cargo.toml | python3 -c "import json,sys;print(json.load(sys.stdin)['target_directory'])")/release/rust_bench bench_ruststd; or exit 1
gcc -O2 -mavx2 folly_vs_glibc.c folly/memcpy.S folly/memset.S -o bench_folly; or exit 1
gcc -O2 -mavx2 -pthread thr_memcpy.c folly/memcpy.S -o thr_memcpy; or exit 1

printf '%-16s %10s %10s %10s %10s   (ns/op)\n' func glibc musl zig-musl llvm-libc
paste (./bench_glibc | psub) (./bench_musl | psub) (./bench_zigmusl | psub) (./bench_llvmlibc | psub) \
    | awk '{ printf "%-16s %10s %10s %10s %10s\n", $1, $2, $4, $6, $8 }'
