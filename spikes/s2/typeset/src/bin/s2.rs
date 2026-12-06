use std::alloc::{GlobalAlloc, Layout, System};
use std::io::{BufRead, Write};
use std::sync::atomic::{AtomicUsize, Ordering::Relaxed};
use s2_typeset::*;

/// Counting allocator: tracks live and peak bytes; aborts the process when live bytes
/// exceed S2_ALLOC_LIMIT_MB (default 4096) so a runaway allocation is caught by the
/// external watchdog as a crash with a marker on stderr.
struct Counting;
static LIVE: AtomicUsize = AtomicUsize::new(0);
static PEAK: AtomicUsize = AtomicUsize::new(0);
static LIMIT: AtomicUsize = AtomicUsize::new(usize::MAX);

unsafe impl GlobalAlloc for Counting {
    unsafe fn alloc(&self, l: Layout) -> *mut u8 {
        let p = System.alloc(l);
        if !p.is_null() {
            let now = LIVE.fetch_add(l.size(), Relaxed) + l.size();
            PEAK.fetch_max(now, Relaxed);
            if now > LIMIT.load(Relaxed) {
                LIMIT.store(usize::MAX, Relaxed);
                let _ = std::io::stderr().write_all(b"S2_ALLOC_LIMIT_EXCEEDED\n");
                std::process::abort();
            }
        }
        p
    }
    unsafe fn dealloc(&self, p: *mut u8, l: Layout) {
        System.dealloc(p, l);
        LIVE.fetch_sub(l.size(), Relaxed);
    }
}
#[global_allocator]
static A: Counting = Counting;

#[derive(serde::Deserialize)]
struct Req {
    id: serde_json::Value,
    tex: String,
    #[serde(default)]
    native: bool,
    #[serde(default)]
    items: bool,
    /// Drop every memoized result first (cold-memo latency bound).
    #[serde(default)]
    evict: bool,
    #[serde(default)]
    ext: bool,
}

fn main() {
    let args: Vec<String> = std::env::args().collect();
    match args.get(1).map(|s| s.as_str()) {
        Some("one") => {
            let sh = Shared::new();
            let native = args.iter().any(|a| a == "--native");
            let ext = args.iter().any(|a| a == "--ext");
            let r = typeset(&sh, &args[2], &Options { native, items: true, ext });
            println!("{}", serde_json::to_string_pretty(&r).unwrap());
        }
        Some("dump") => {
            let sh = Shared::new();
            let c = emitter::convert_math_mapped(&args[2], true).unwrap();
            let (doc, _) = equation_doc(&c.typst);
            let w = sh.world(doc);
            let d = typst::compile::<typst_layout::PagedDocument>(&w).output.unwrap();
            let f = &d.pages()[0].frame;
            println!("page size {:?}", f.size());
            dump(f, 0);
        }
        Some("prov") => {
            // provenance dump for a list of equations (one per stdin line): typst, items, tree
            let sh = Shared::new();
            for line in std::io::stdin().lock().lines() {
                let tex = line.unwrap();
                let r = typeset(&sh, &tex, &Options { native: true, items: true, ext: std::env::var("S2_PROV_EXT").is_ok() });
                let tree = emitter::syntax_tree(&tex);
                println!("{}", serde_json::json!({"tex": tex, "r": r, "tree": tree}));
            }
        }
        Some("layout") => {
            let sh = Shared::new();
            println!("{}", serde_json::to_string_pretty(&s2_typeset::layout::demos(&sh)).unwrap());
        }
        Some("convert") => {
            let t = std::time::Instant::now();
            let r = emitter::convert_math_mapped(&args[2], true);
            eprintln!("convert_us {} ok {}", t.elapsed().as_micros(), r.is_ok());
        }
        Some("parse") => println!("{}", emitter::parse_debug(&args[2])),
        Some("terms") => println!("{:?}", emitter::top_level_terms(&args[2])),
        Some("worker") | None => {
            // JSONL in, JSONL out, one line per request, flushed per line.
            let t = std::time::Instant::now();
            let sh = Shared::new();
            let mb: usize = std::env::var("S2_ALLOC_LIMIT_MB").ok().and_then(|v| v.parse().ok()).unwrap_or(4096);
            LIMIT.store(mb << 20, Relaxed);
            let stdout = std::io::stdout();
            let mut out = stdout.lock();
            writeln!(out, "{}", serde_json::json!({"ready": true, "init_us": t.elapsed().as_micros() as u64})).unwrap();
            out.flush().unwrap();
            for line in std::io::stdin().lock().lines() {
                let line = line.unwrap();
                let req: Req = match serde_json::from_str(&line) {
                    Ok(r) => r,
                    Err(e) => { writeln!(out, "{}", serde_json::json!({"bad_request": e.to_string()})).unwrap(); continue; }
                };
                if req.evict {
                    comemo::evict(0);
                }
                let base = LIVE.load(Relaxed);
                PEAK.store(base, Relaxed);
                let res = std::panic::catch_unwind(std::panic::AssertUnwindSafe(|| {
                    typeset(&sh, &req.tex, &Options { native: req.native, items: req.items, ext: req.ext })
                }));
                let v = match res {
                    Ok(r) => serde_json::json!({"id": req.id, "r": r, "peak_extra_kb": (PEAK.load(Relaxed) - base) / 1024, "live_kb": LIVE.load(Relaxed) / 1024}),
                    Err(p) => {
                        let msg = p.downcast_ref::<String>().cloned()
                            .or_else(|| p.downcast_ref::<&str>().map(|s| s.to_string()))
                            .unwrap_or_default();
                        serde_json::json!({"id": req.id, "panic": msg})
                    }
                };
                writeln!(out, "{}", v).unwrap();
                out.flush().unwrap();
                comemo::evict(10);
            }
        }
        _ => eprintln!("usage: s2 [worker|one TEX [--native]|parse TEX|terms TEX]"),
    }
}

#[allow(dead_code)]
pub fn dump(frame: &typst::layout::Frame, depth: usize) {
    for (p, it) in frame.items() {
        let pad = " ".repeat(depth * 2);
        match it {
            typst::layout::FrameItem::Group(g) => {
                println!("{pad}group at {:?} size {:?} baseline {:?}", p, g.frame.size(), g.frame.baseline());
                dump(&g.frame, depth + 1);
            }
            typst::layout::FrameItem::Text(t) => println!("{pad}text at {:?} {:?}", p, t.text),
            typst::layout::FrameItem::Shape(_, _) => println!("{pad}shape at {:?}", p),
            _ => println!("{pad}other"),
        }
    }
}
