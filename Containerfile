FROM fedora:latest
RUN dnf update -y && dnf install -y gcc musl-gcc cargo rust git cmake ninja-build lld clang++ clang python3 python3-yaml python3-matplotlib
RUN git clone --depth=1 --branch release/23.x https://github.com/llvm/llvm-project.git /app/llvm
RUN cmake -G Ninja -S /app/llvm/runtimes -B /app/llvm/build -DLLVM_ENABLE_RUNTIMES="libc;compiler-rt" \
    -DLLVM_LIBC_FULL_BUILD=ON \
    -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_C_COMPILER=clang \
    -DCMAKE_CXX_COMPILER=clang++ \
    -DLLVM_LIBC_INCLUDE_SCUDO=OFF && cmake --build /app/llvm/build --parallel

COPY libc_bench.c /app/libc_bench.c
COPY folly_vs_glibc.c /app/folly_vs_glibc.c
COPY thr_memcpy.c /app/thr_memcpy.c
COPY folly /app/folly
COPY rust_bench /app/rust_bench
COPY zig_bench.zig /app/zig_bench.zig

COPY run.sh /app/run.sh
RUN chmod +x /app/run.sh

VOLUME ["/app/zig"]
VOLUME ["/app/results"]
WORKDIR ["/app"]
ENTRYPOINT ["/app/run.sh"]
