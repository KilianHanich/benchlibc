#!/usr/bin/env fish
cd (dirname (status filename))
mkdir -p results/raw
for r in 1 2 3
    for b in glibc musl zigmusl llvmlibc zigstd ruststd
        ./bench_$b >results/raw/$b.$r.txt 2>/dev/null; or exit 1
    end
end
