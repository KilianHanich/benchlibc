import math
import statistics
import sys
from pathlib import Path

import matplotlib

matplotlib.use("Agg")
import matplotlib.pyplot as plt
import matplotlib.ticker

HERE = Path(__file__).parent
LIBS = [
    ("glibc", "glibc", "#257de0", "o"),
    ("musl", "musl", "#f47230", "s"),
    ("zigmusl", "zig-musl", "#00b894", "^"),
    ("llvmlibc", "llvm-libc", "#f2a600", "D"),
    ("zigstd", "zig-std", "#ee7fac", "v"),
    ("ruststd", "rust-std", "#008a17", "P"),
]
NAN = float("nan")
RAND = ["memcpy", "memmove", "memset", "memcmp", "memchr",
         "strlen", "strchr", "strcmp", "strcpy"]
SIZES = [8, 16, 32, 64, 128, 256, 1024, 4096, 16384, 65536, 1048576]
INK, INK2, GRID, AXIS = "#191919", "#666666", "#e7e7e7", "#c2c2c2"


def load():
    data, order = {}, []
    for key, _, _, _ in LIBS:
        runs = sorted((HERE / "raw").glob(f"{key}.*.txt"))
        if not runs:
            sys.exit(f"no runs for {key}")
        vals = {}
        for run in runs:
            for line in run.read_text().split("\n"):
                if not line:
                    continue
                name, v = line.split()
                vals.setdefault(name, []).append(float(v))
                if name not in order:
                    order.append(name)
        for name, vs in vals.items():
            assert len(vs) == len(runs), f"{key} {name}"
        data[key] = {n: statistics.median(vs) for n, vs in vals.items()}
    return data, order


def style(ax):
    ax.set_facecolor("white")
    ax.grid(True, color=GRID, linewidth=0.8)
    ax.set_axisbelow(True)
    for side in ("top", "right"):
        ax.spines[side].set_visible(False)
    for side in ("left", "bottom"):
        ax.spines[side].set_color(AXIS)
    ax.tick_params(colors=INK2, labelsize=8)


def size_label(n):
    if n >= 1 << 20:
        return f"{n >> 20}M"
    if n >= 1024:
        return f"{n >> 10}K"
    return str(n)


def table(data, order):
    head = "| func | " + " | ".join(lbl for _, lbl, _, _ in LIBS) + " |"
    rows = [head, "|---|" + "---:|" * len(LIBS)]
    for name in order:
        cells = [f"{data[k][name]:.2f}" if name in data[k] else "-"
                 for k, _, _, _ in LIBS]
        rows.append(f"| {name} | " + " | ".join(cells) + " |")
    (HERE / "table.md").write_text("\n".join(rows) + "\n")


COMMON = ["isalpha", "isdigit", "isspace", "tolower", "toupper", "atoi",
          "strtol", "strtoul", "strtoll", "strtoimax", "rand", "rand_r",
          "drand48", "bsearch", "getpid", "uname", "hypot", "cbrt", "tanh",
          "log1p", "lround", "pthread_self", "clock_gettime_mono",
          "clock_gettime_real", "gettimeofday", "time"]
GROUPS = [
    ("copy", "copy and set",
     ["memcpy", "memmove", "mempcpy", "memccpy", "memset", "bzero",
      "explicit_bzero"]),
    ("compare", "compare",
     ["memcmp", "bcmp", "strcmp", "strncmp", "strcasecmp", "strncasecmp",
      "strcoll", "strverscmp"]),
    ("search", "search",
     ["memchr", "memrchr", "memmem", "strlen", "strnlen", "strchr",
      "strrchr", "strchrnul", "strstr", "strcasestr", "strspn", "strcspn",
      "strpbrk"]),
    ("strcopy", "string copy",
     ["strcpy", "stpcpy", "strncpy", "stpncpy", "strlcpy", "strcat",
      "strncat", "strlcat", "strxfrm", "strdup", "strndup"]),
    ("wide", "wide strings",
     ["wcslen", "wcscmp", "wcscpy", "wcschr", "wmemcpy", "wmemset",
      "wmemcmp", "wmemchr"]),
    ("alloc", "tokens and alloc",
     ["strtok", "strtok_r", "strsep", "malloc", "calloc"]),
]


def short(v):
    if v >= 1e6:
        return f"{v / 1e6:.1f}M"
    if v >= 1e4:
        return f"{v / 1e3:.0f}k"
    if v >= 1e3:
        return f"{v / 1e3:.1f}k"
    if v >= 100:
        return f"{v:.0f}"
    return f"{v:.1f}"


def draw_bars(ax, data, rows, log):
    libs = [l for l in LIBS if any(r in data[l[0]] for r in rows)]
    w = 0.8 / len(libs)
    vals_all = [data[k][r] for k, _, _, _ in libs for r in rows if r in data[k]]
    top = max(vals_all)
    if log is None:
        log = top / min(vals_all) > 30
    for i, (key, lbl, color, _) in enumerate(libs):
        vals = [data[key].get(r, NAN) for r in rows]
        xs = [x + (i - (len(libs) - 1) / 2) * w for x in range(len(rows))]
        bars = ax.bar(xs, vals, w - 0.01, color=color, label=lbl)
        ax.bar_label(bars, labels=["" if math.isnan(v) else short(v)
                                   for v in vals],
                     color=INK, fontsize=7 if log else 9, padding=1,
                     rotation=90 if log else 0)
    if log:
        ax.set_yscale("log")
        ax.set_ylim(top=top * 8)
    else:
        ax.set_ylim(0, top * 1.15)
        ax.yaxis.set_major_formatter(
            matplotlib.ticker.FuncFormatter(lambda v, _: short(v) if v else "0"))
    ax.legend(loc="upper left", ncol=min(len(libs), 3), frameon=False, fontsize=9,
              labelcolor=INK)


def func_chart(data, fn):
    fig, ax = plt.subplots(figsize=(14, 5))
    style(ax)
    ax.grid(False, axis="x")
    draw_bars(ax, data, [f"{fn}_{n}" for n in SIZES], True)
    ax.set_title(f"{fn}: ns per call by size in bytes, lower is better",
                 color=INK, fontsize=12, loc="left")
    ax.set_xticks(range(len(SIZES)), [size_label(n) for n in SIZES])
    ax.set_ylabel("ns per call", color=INK2, fontsize=9)
    fig.tight_layout()
    fig.savefig(HERE / "charts" / f"{fn}.png", dpi=100, facecolor="white")
    plt.close(fig)


def bars_chart(data, rows, labels, title, file, log=None):
    fig, ax = plt.subplots(figsize=(max(7, 1.6 * len(rows)), 5))
    style(ax)
    ax.grid(False, axis="x")
    draw_bars(ax, data, rows, log)
    ax.set_title(title, color=INK, fontsize=12, loc="left")
    ax.set_xticks(range(len(rows)), labels)
    ax.set_ylabel("ns per call", color=INK2, fontsize=9)
    fig.tight_layout()
    fig.savefig(HERE / "charts" / f"{file}.png", dpi=100, facecolor="white")
    plt.close(fig)


def rand_chart(data):
    fig, ax = plt.subplots(figsize=(9, 5.5))
    style(ax)
    ys = range(len(RAND))
    libs = [l for l in LIBS if f"{RAND[0]}_rand" in data[l[0]]]
    for i, (key, lbl, color, marker) in enumerate(libs):
        xs = [data[key][f"{fn}_rand"] for fn in RAND]
        ax.scatter(xs, [y + (i - 1.5) * 0.15 for y in ys], color=color,
                   marker=marker, s=60, label=lbl, edgecolors="white",
                   linewidths=1.5, zorder=3)
    ax.set_yticks(list(ys), RAND)
    ax.invert_yaxis()
    ax.set_xscale("log")
    ax.set_xlabel("ns per call, random size 2-257 bytes (lower is better)",
                  color=INK2, fontsize=9)
    ax.legend(loc="lower center", bbox_to_anchor=(0.5, 1.0), ncol=4,
              frameon=False, fontsize=9, labelcolor=INK)
    fig.tight_layout()
    fig.savefig(HERE / "rand.png", dpi=110, facecolor="white")
    plt.close(fig)


def rss_chart(data):
    fig, ax = plt.subplots(figsize=(8, 4.5))
    style(ax)
    libs = [l for l in LIBS if "rss_peak_mb" in data[l[0]]]
    xs = range(len(libs))
    w = 0.38
    peak = [data[k]["rss_peak_mb"] for k, _, _, _ in libs]
    freed = [data[k]["rss_freed_mb"] for k, _, _, _ in libs]
    b1 = ax.bar([x - w / 2 - 0.01 for x in xs], peak, w, color="#84b9f3",
                label="peak")
    b2 = ax.bar([x + w / 2 + 0.01 for x in xs], freed, w, color="#1757ac",
                label="after free()")
    ax.bar_label(b1, fmt="%.0f", color=INK, fontsize=9, padding=2)
    ax.bar_label(b2, fmt="%.1f", color=INK, fontsize=9, padding=2)
    asked = data[LIBS[0][0]]["rss_asked_mb"]
    ax.axhline(asked, color=INK2, linewidth=1, linestyle="--")
    ax.text(len(libs) - 0.5, asked + 2, f"asked {asked:.0f} MB", color=INK2,
            fontsize=8, ha="right")
    names = {"llvmlibc": "llvm-libc\n(glibc malloc)",
             "zigstd": "zig-std\n(smp_allocator)"}
    ax.set_xticks(list(xs), [names.get(k, lbl) for k, lbl, _, _ in libs])
    ax.set_ylabel("RSS, MB (1M mallocs of 16-128 bytes)", color=INK2,
                  fontsize=9)
    ax.legend(loc="upper left", frameon=False, fontsize=9, labelcolor=INK)
    fig.tight_layout()
    fig.savefig(HERE / "rss.png", dpi=110, facecolor="white")
    plt.close(fig)


def main():
    data, order = load()
    table(data, order)
    (HERE / "charts").mkdir(exist_ok=True)
    for _, _, funcs in GROUPS:
        for fn in funcs:
            func_chart(data, fn)
    for fam in ("atomic", "mutex", "spin", "malloc_mt", "malloc_churn"):
        bars_chart(data, [f"{fam}_{t}t" for t in (1, 4, 12)],
                   ["1 thread", "4 threads", "12 threads"],
                   f"{fam}: wall ns per op, all threads together, lower is better",
                   fam)
    for fn in COMMON:
        bars_chart(data, [fn], [fn], f"{fn}: ns per call, lower is better",
                   fn, log=False)
    for fn in ("cond_pingpong", "thread_create", "snprintf_int",
               "snprintf_double", "sscanf_int", "fputc", "exp", "log", "pow"):
        bars_chart(data, [fn], [fn], f"{fn}: ns per call, lower is better",
                   fn, log=False)
    bars_chart(data, ["qsort_4096", "sort_4096"], ["qsort", "zig/rust sort_unstable"],
               "sort 4096 ints: ns per call, lower is better", "sort", log=False)
    bars_chart(data, ["clock_gettime_mono", "clock_gettime_real",
                      "io_clock_awake", "io_clock_real"],
               ["clock_gettime mono", "clock_gettime real",
                "Io.Clock.awake", "Io.Clock.real"],
               "time: ns per call, lower is better", "clock", log=False)
    for fn in ("realloc_grow", "malloc_1000x", "strtod", "sin", "qsort_4096"):
        bars_chart(data, [fn], [fn], f"{fn}: ns per call, lower is better",
                   fn, log=False)
    offs = [f"{n}+{o}" for n in (4096, 16384, 65536) for o in (0, 1, 64, 2048)]
    bars_chart(data, [f"memcpy_{o}".replace("+0", "") for o in offs], offs,
               "memcpy with dst moved by N bytes: ns per call, lower is better",
               "memcpy_offset")
    rand_chart(data)
    rss_chart(data)


main()
