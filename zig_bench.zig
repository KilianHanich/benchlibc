const std = @import("std");
const linux = std.os.linux;
const Io = std.Io;

const batch = 16;
const sizes = [_]usize{ 8, 16, 32, 64, 128, 256, 1024, 4096, 16384, 65536, 1 << 20 };
const sw_max = 1 << 20;
const mt_max = 64;

var budget_ns: i64 = 200_000_000;
var out: *Io.Writer = undefined;
var io: Io = undefined;
const gpa = std.heap.smp_allocator;

fn now() i64 {
    var ts: linux.timespec = undefined;
    _ = linux.clock_gettime(.MONOTONIC, &ts);
    return @as(i64, ts.sec) * 1_000_000_000 + ts.nsec;
}

fn emit(name: []const u8, v: f64) void {
    out.print("{s} {d:.2}\n", .{ name, v }) catch @panic("stdout");
    out.flush() catch @panic("stdout");
}

fn bench(name: []const u8, comptime f: anytype, args: anytype) void {
    const t0 = now();
    var t1 = t0;
    var n: u64 = 0;
    while (t1 - t0 < budget_ns) {
        for (0..batch) |_| {
            const r = @call(.never_inline, f, args);
            std.mem.doNotOptimizeAway(r);
        }
        n += batch;
        t1 = now();
    }
    emit(name, @as(f64, @floatFromInt(t1 - t0)) / @as(f64, @floatFromInt(n)));
}

fn rssMb() f64 {
    const fd = linux.open("/proc/self/statm", .{ .ACCMODE = .RDONLY }, 0);
    if (linux.errno(fd) != .SUCCESS) @panic("statm");
    defer _ = linux.close(@intCast(fd));
    var buf: [128]u8 = undefined;
    const n = linux.read(@intCast(fd), &buf, buf.len);
    if (linux.errno(n) != .SUCCESS) @panic("statm");
    var it = std.mem.tokenizeScalar(u8, buf[0..n], ' ');
    _ = it.next();
    const resident = std.fmt.parseInt(u64, it.next().?, 10) catch @panic("statm");
    return @as(f64, @floatFromInt(resident * 4096)) / (1 << 20);
}

const rss_n = 1 << 20;
var rss_ps: [rss_n][]u8 = undefined;

fn rssTest() void {
    @memset(std.mem.sliceAsBytes(&rss_ps), 0);
    const base = rssMb();
    var asked: usize = 0;
    for (&rss_ps, 0..) |*p, i| {
        const n = 16 + (i & 7) * 16;
        p.* = gpa.alloc(u8, n) catch @panic("oom");
        @memset(p.*, 1);
        asked += n;
    }
    const peak = rssMb();
    for (&rss_ps) |p| gpa.free(p);
    const after = rssMb();
    emit("rss_asked_mb", @as(f64, @floatFromInt(asked)) / (1 << 20));
    emit("rss_peak_mb", peak - base);
    emit("rss_freed_mb", after - base);
}

var mt_stop: u32 align(64) = 0;
var mt_counts: [mt_max]u64 align(64) = undefined;
var mt_mutex: Io.Mutex align(64) = .init;
var mt_shared: [8]u64 align(64) = @splat(0);

fn opAtomic() void {
    _ = @atomicRmw(u64, &mt_shared[0], .Add, 1, .seq_cst);
}

fn opMutex() void {
    mt_mutex.lockUncancelable(io);
    mt_shared[0] += 1;
    mt_mutex.unlock(io);
}

fn opMalloc() void {
    const p = gpa.alloc(u8, 64) catch @panic("oom");
    std.mem.doNotOptimizeAway(p.ptr);
    gpa.free(p);
}

threadlocal var churn_slots: [256]?[]u8 = @splat(null);
threadlocal var churn_k: u32 = 0;

fn opMallocChurn() void {
    const j = churn_k & 255;
    churn_k +%= 1;
    if (churn_slots[j]) |p| gpa.free(p);
    const p = gpa.alloc(u8, 16 + @as(usize, (churn_k *% 7) & 31) * 16) catch @panic("oom");
    std.mem.doNotOptimizeAway(p.ptr);
    churn_slots[j] = p;
}

fn mtWorker(comptime op: fn () void, id: usize) void {
    var n: u64 = 0;
    while (@atomicLoad(u32, &mt_stop, .monotonic) == 0) {
        for (0..64) |_| @call(.never_inline, op, .{});
        n += 64;
    }
    mt_counts[id] = n;
}

fn mtBench(comptime name: []const u8, comptime op: fn () void, threads: usize) void {
    if (threads > mt_max) @panic("too many threads");
    var th: [mt_max]std.Thread = undefined;
    @atomicStore(u32, &mt_stop, 0, .monotonic);
    const t0 = now();
    for (0..threads) |i|
        th[i] = std.Thread.spawn(.{}, mtWorker, .{ op, i }) catch @panic("spawn");
    const req: linux.timespec = .{ .sec = 0, .nsec = @intCast(budget_ns) };
    _ = linux.nanosleep(&req, null);
    @atomicStore(u32, &mt_stop, 1, .monotonic);
    var total: u64 = 0;
    for (0..threads) |i| {
        th[i].join();
        total += mt_counts[i];
    }
    var nb: [64]u8 = undefined;
    const name_t = std.fmt.bufPrint(&nb, "{s}_{d}t", .{ name, threads }) catch unreachable;
    emit(name_t, @as(f64, @floatFromInt(now() - t0)) / @as(f64, @floatFromInt(total)));
}

fn noop() void {}

fn threadCreate() u64 {
    const t = std.Thread.spawn(.{}, noop, .{}) catch @panic("spawn");
    t.join();
    return 0;
}

fn clockMono() i64 {
    var ts: linux.timespec = undefined;
    _ = linux.clock_gettime(.MONOTONIC, &ts);
    return ts.nsec;
}

fn clockReal() i64 {
    var ts: linux.timespec = undefined;
    _ = linux.clock_gettime(.REALTIME, &ts);
    return ts.nsec;
}

fn ioClock(clock: Io.Clock) i96 {
    return clock.now(io).nanoseconds;
}

fn getpid() i32 {
    return linux.getpid();
}

fn parseInt(s: []const u8) i64 {
    return std.fmt.parseInt(i64, s, 10) catch unreachable;
}

var fmt_buf: [128]u8 = undefined;
var fmt_i: i64 = 0;

fn printInt() usize {
    fmt_i +%= 1;
    const r = std.fmt.bufPrint(&fmt_buf, "{d} {d} {d}", .{ fmt_i, fmt_i *% 7, -fmt_i }) catch unreachable;
    return r.len;
}

fn printDouble() usize {
    fmt_i +%= 1;
    const x: f64 = @floatFromInt(fmt_i & 15);
    const r = std.fmt.bufPrint(&fmt_buf, "{d:.6} {e}", .{ x * 0.001, x * 1.5e-7 }) catch unreachable;
    return r.len;
}

var math_i: u32 = 0;

fn mathX() f64 {
    math_i +%= 1;
    return @floatFromInt(math_i & 15);
}

fn exp() f64 {
    return @exp(mathX() * 1e-3);
}

fn log() f64 {
    return @log(1.0 + mathX());
}

fn pow() f64 {
    const x = mathX();
    return std.math.pow(f64, 1.0001 + x * 1e-4, 1.5 + x * 1e-3);
}

var sort_arr: [4096]i32 = undefined;
var sort_tmp: [4096]i32 = undefined;

fn sort4096() i32 {
    sort_tmp = sort_arr;
    std.mem.sortUnstable(i32, &sort_tmp, {}, std.sort.asc(i32));
    return sort_tmp[0];
}

fn memcpyFn(d: []u8, s: []const u8) usize {
    @memcpy(d, s);
    return @intFromPtr(d.ptr);
}

fn memsetFn(d: []u8) usize {
    @memset(d, 'x');
    return @intFromPtr(d.ptr);
}

fn memcmpFn(a: []const u8, b: []const u8) std.math.Order {
    return std.mem.order(u8, a, b);
}

fn memchrFn(s: []const u8) ?usize {
    return std.mem.findScalar(u8, s, 'Z');
}

fn strlenFn(s: [*:0]const u8) usize {
    return std.mem.len(s);
}

fn mallocFn(n: usize) usize {
    const p = gpa.alloc(u8, n) catch @panic("oom");
    std.mem.doNotOptimizeAway(p.ptr);
    gpa.free(p);
    return n;
}

fn sizeSweep() void {
    const s = gpa.alloc(u8, sw_max + 64) catch @panic("oom");
    const d = gpa.alloc(u8, sw_max + 64) catch @panic("oom");
    const e = gpa.alloc(u8, sw_max + 64) catch @panic("oom");
    budget_ns = 30_000_000;
    var nb: [64]u8 = undefined;
    for (sizes) |n| {
        @memset(s[0..n], 'x');
        s[n] = 0;
        @memcpy(e[0 .. n + 1], s[0 .. n + 1]);
        const z: [*:0]const u8 = @ptrCast(s.ptr);
        bench(std.fmt.bufPrint(&nb, "memcpy_{d}", .{n}) catch unreachable, memcpyFn, .{ d[0..n], s[0..n] });
        bench(std.fmt.bufPrint(&nb, "memset_{d}", .{n}) catch unreachable, memsetFn, .{d[0..n]});
        bench(std.fmt.bufPrint(&nb, "memcmp_{d}", .{n}) catch unreachable, memcmpFn, .{ s[0..n], e[0..n] });
        bench(std.fmt.bufPrint(&nb, "memchr_{d}", .{n}) catch unreachable, memchrFn, .{s[0..n]});
        bench(std.fmt.bufPrint(&nb, "strlen_{d}", .{n}) catch unreachable, strlenFn, .{z});
        bench(std.fmt.bufPrint(&nb, "malloc_{d}", .{n}) catch unreachable, mallocFn, .{n});
    }
    budget_ns = 200_000_000;
}

pub fn main(init: std.process.Init) !void {
    io = init.io;
    var out_buf: [4096]u8 = undefined;
    var fw: Io.File.Writer = .init(.stdout(), io, &out_buf);
    out = &fw.interface;

    rssTest();

    for (&sort_arr, 0..) |*v, i| v.* = @intCast((@as(u32, @intCast(i)) *% 2654435761) & 0xffffff);
    var num = "123456789".*;
    std.mem.doNotOptimizeAway(&num);
    bench("strtol", parseInt, .{@as([]const u8, &num)});
    bench("snprintf_int", printInt, .{});
    bench("snprintf_double", printDouble, .{});
    bench("exp", exp, .{});
    bench("log", log, .{});
    bench("pow", pow, .{});
    bench("sort_4096", sort4096, .{});
    bench("getpid", getpid, .{});
    bench("clock_gettime_mono", clockMono, .{});
    bench("clock_gettime_real", clockReal, .{});
    bench("io_clock_awake", ioClock, .{Io.Clock.awake});
    bench("io_clock_real", ioClock, .{Io.Clock.real});
    bench("thread_create", threadCreate, .{});

    for ([_]usize{ 1, 4, 12 }) |t| {
        mtBench("atomic", opAtomic, t);
        mtBench("mutex", opMutex, t);
        mtBench("malloc_mt", opMalloc, t);
        mtBench("malloc_churn", opMallocChurn, t);
    }

    sizeSweep();
}
