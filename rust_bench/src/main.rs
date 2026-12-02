use std::fmt;
use std::hint::black_box;
use std::io::{self, Write};
use std::sync::Mutex;
use std::sync::atomic::{AtomicBool, AtomicU64, Ordering};
use std::thread;
use std::time::{Duration, Instant, SystemTime};

const BATCH: u64 = 16;
const BUDGET: Duration = Duration::from_millis(200);
const SWEEP_BUDGET: Duration = Duration::from_millis(30);
const SIZES: [usize; 11] = [8, 16, 32, 64, 128, 256, 1024, 4096, 16384, 65536, 1 << 20];
const THREADS: [usize; 3] = [1, 4, 12];

#[repr(align(64))]
struct Padded<T>(T);

static STOP: Padded<AtomicBool> = Padded(AtomicBool::new(false));
static SHARED_ATOMIC: Padded<AtomicU64> = Padded(AtomicU64::new(0));
static SHARED_MUTEX: Padded<Mutex<u64>> = Padded(Mutex::new(0));

fn bench<R>(out: &mut impl Write, name: &str, budget: Duration, mut f: impl FnMut() -> R) {
    let t0 = Instant::now();
    let mut n = 0u64;
    loop {
        for _ in 0..BATCH {
            black_box(f());
        }
        n += BATCH;
        if t0.elapsed() >= budget {
            break;
        }
    }
    let ns = t0.elapsed().as_nanos() as f64 / n as f64;
    writeln!(out, "{name} {ns:.2}").expect("stdout write failed");
    out.flush().expect("stdout flush failed");
}

#[inline(never)]
fn op_atomic() {
    SHARED_ATOMIC.0.fetch_add(1, Ordering::SeqCst);
}

#[inline(never)]
fn op_mutex() {
    *SHARED_MUTEX.0.lock().expect("lock poisoned") += 1;
}

fn mt_bench(out: &mut impl Write, name: &str, op: fn(), threads: usize) {
    STOP.0.store(false, Ordering::Relaxed);
    let t0 = Instant::now();
    let total: u64 = thread::scope(|s| {
        let workers: Vec<_> = (0..threads)
            .map(|_| {
                s.spawn(|| {
                    let mut n = 0u64;
                    while !STOP.0.load(Ordering::Relaxed) {
                        for _ in 0..64 {
                            op();
                        }
                        n += 64;
                    }
                    n
                })
            })
            .collect();
        thread::sleep(BUDGET);
        STOP.0.store(true, Ordering::Relaxed);
        workers
            .into_iter()
            .map(|w| w.join().expect("worker panicked"))
            .sum()
    });
    let ns = t0.elapsed().as_nanos() as f64 / total as f64;
    writeln!(out, "{name}_{threads}t {ns:.2}").expect("stdout write failed");
    out.flush().expect("stdout flush failed");
}

#[inline(never)]
fn parse_int(s: &str) -> i64 {
    s.parse().expect("valid integer")
}

struct ArrayBuf<'buf> {
    buf: &'buf mut [u8],
    len: usize,
}

impl fmt::Write for ArrayBuf<'_> {
    fn write_str(&mut self, s: &str) -> fmt::Result {
        let end = self.len + s.len();
        let dst = self.buf.get_mut(self.len..end).ok_or(fmt::Error)?;
        dst.copy_from_slice(s.as_bytes());
        self.len = end;
        Ok(())
    }
}

#[inline(never)]
fn print_int(buf: &mut [u8], i: i64) -> usize {
    let mut w = ArrayBuf { buf, len: 0 };
    fmt::Write::write_fmt(&mut w, format_args!("{} {} {}", i, i.wrapping_mul(7), -i))
        .expect("buffer is large enough");
    w.len
}

#[inline(never)]
fn print_double(buf: &mut [u8], x: f64) -> usize {
    let mut w = ArrayBuf { buf, len: 0 };
    fmt::Write::write_fmt(&mut w, format_args!("{:.6} {:e}", x * 0.001, x * 1.5e-7))
        .expect("buffer is large enough");
    w.len
}

#[inline(never)]
fn sort_4096(src: &[i32], tmp: &mut [i32]) -> i32 {
    tmp.copy_from_slice(src);
    tmp.sort_unstable();
    tmp[0]
}

#[inline(never)]
fn thread_create() {
    thread::spawn(|| {}).join().expect("thread panicked");
}

#[inline(never)]
fn memchr(s: &[u8]) -> bool {
    s.contains(&b'Z')
}

fn main() {
    let stdout = io::stdout();
    let mut out = stdout.lock();

    let num = black_box(String::from("123456789"));
    bench(&mut out, "strtol", BUDGET, || parse_int(&num));

    let mut buf = [0u8; 128];
    let mut i = 0i64;
    bench(&mut out, "snprintf_int", BUDGET, || {
        i = i.wrapping_add(1);
        print_int(&mut buf, i)
    });
    bench(&mut out, "snprintf_double", BUDGET, || {
        i = i.wrapping_add(1);
        print_double(&mut buf, (i & 15) as f64)
    });

    let arr: Vec<i32> = (0..4096u32)
        .map(|k| (k.wrapping_mul(2654435761) & 0xff_ffff) as i32)
        .collect();
    let mut tmp = vec![0i32; 4096];
    bench(&mut out, "sort_4096", BUDGET, || sort_4096(&arr, &mut tmp));

    bench(&mut out, "clock_gettime_mono", BUDGET, Instant::now);
    bench(&mut out, "clock_gettime_real", BUDGET, SystemTime::now);
    bench(&mut out, "thread_create", BUDGET, thread_create);

    for t in THREADS {
        mt_bench(&mut out, "atomic", op_atomic, t);
        mt_bench(&mut out, "mutex", op_mutex, t);
    }

    let mut s = vec![b'x'; (1 << 20) + 64];
    for n in SIZES {
        s[n] = 0;
        let name = format!("memchr_{n}");
        bench(&mut out, &name, SWEEP_BUDGET, || memchr(black_box(&s[..n])));
        s[n] = b'x';
    }
}
