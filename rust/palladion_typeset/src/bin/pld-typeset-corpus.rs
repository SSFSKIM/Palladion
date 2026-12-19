//! The `typeset-corpus` job and the latency measurement (C1 K3.a, FD15, FD16).
//!
//!   pld-typeset-corpus run PUBLIC_JSONL MALFORMED_JSONL OUT_DIR [--timeout SECONDS]
//!       Typesets the public corpus (a blob, never in the repository: the job reads it at
//!       $PALLADION_GATE_BLOBS/public.jsonl) and corpus/malformed.jsonl one string at a time
//!       in a supervised worker process (this binary, `worker`), under a wall-clock
//!       watchdog, and checks FD15's bars: at least 95% of the public corpus compiles;
//!       zero panics, hangs or crashes on both corpora. Writes summary.json and
//!       results.jsonl (counts and statuses, no corpus text) to OUT_DIR; exits non-zero
//!       when a bar fails.
//!   pld-typeset-corpus latency PUBLIC_JSONL [--n N] [--repeat R]
//!       Per-equation latency of unseen equations through the C interface, in process,
//!       with the machine's load average before and after. Built with `--features
//!       phases`, each run also reports the mean time per equation in each phase.
//!   pld-typeset-corpus one TEX
//!       Typesets one equation and prints its Typst markup and result (diagnostics).
//!   pld-typeset-corpus worker
//!       Serves JSON lines {"id", "tex"} on stdin with one result line each on stdout.
//!   pld-typeset-corpus items
//!       Reads JSON lines {"id", "tex"} on stdin and writes, per line, the equation's ink as
//!       the layout comparisons read it (layout/score_manim.py, layout/score_lualatex.py):
//!       the content box; `items`, the items that have ink, in drawing order, each with
//!       its ink box (the library's own, `Item::ink`), origin (x, y), advance, source
//!       range, syntax node (index and kind), font, and outline (`verbs`, `points`, in
//!       em, placed by `transform`, a b c d e f); `all_items`, every item in the typesetter's order, the same fields
//!       with a null ink box for an item that draws nothing; and the syntax tree.
//!       A line {"id", "text", "family", "weight", "italic"} is a text instead (V6's
//!       `Text` members): `family` "" is the bundled default, `weight` 0 or 100..900
//!       (0 is 400), set on one line per paragraph; its reply is the math reply's, with
//!       `syntax` empty and each item's `node`, `kind` and `text` null (the library
//!       gives a text no syntax tree); a field of the wrong type answers status
//!       `Invalid`, naming it. A line with a string `tex` is math, whatever else it holds.
//!       A line {"id", "kind": "tex", "source", "environment", "markers"} is a `Tex`
//!       paragraph (Y6's `PLD_TS_TEX`): `environment` as Manim writes it ("center", "" for
//!       none, "minipage}{4cm", ...), `markers` the sorted byte offsets of Manim's group
//!       markers in `source` (absent: none); its reply is the math reply's, each item with
//!       its `line`.
//!   pld-typeset-corpus canon FILE
//!       Typesets each line of FILE as one batch and prints the batch, results and
//!       outline table, in a canonical form (the determinism test compares two runs). A
//!       line is a request as JSON, {"kind": "tex", "source", "environment", "markers"}
//!       (a `Tex` paragraph, the fields of Y6's `PLD_TS_TEX`) or {"kind": "math", "source"};
//!       any other line is a math source as it stands.
use std::io::{BufRead, BufReader, Read, Write};
use std::path::Path;
use std::process::{Child, ChildStdin, Command, Stdio};
use std::sync::mpsc::{Receiver, RecvTimeoutError, channel};
use std::time::{Duration, Instant};

use palladion_typeset::ffi::{self, PldTsRequest, PldTsResults, PldTsStr};
use serde_json::{Value, json};

/// FD15's coverage bar on the public corpus.
const COVERAGE_BAR: f64 = 0.95;
/// S2's measured rate, which the report compares against.
const S2_RATE: f64 = 0.974;
const KNOWN_GOOD: &str = "x^2 + y^2 = z^2";

fn main() {
    let args: Vec<String> = std::env::args().collect();
    let code = match args.get(1).map(String::as_str) {
        Some("run") if args.len() >= 5 => {
            run(Path::new(&args[2]), Path::new(&args[3]), Path::new(&args[4]), opt(&args, "--timeout", 20.0))
        }
        Some("latency") if args.len() >= 3 => latency(Path::new(&args[2]), opt(&args, "--n", 2000.0) as usize, opt(&args, "--repeat", 3.0) as usize),
        Some("one") if args.len() >= 3 => one(&args[2]),
        Some("worker") => worker(),
        Some("canon") if args.len() >= 3 => canon(Path::new(&args[2])),
        Some("items") => items(),
        _ => {
            eprintln!("usage: pld-typeset-corpus run PUBLIC_JSONL MALFORMED_JSONL OUT_DIR [--timeout S] | latency PUBLIC_JSONL [--n N] [--repeat R] | one TEX | worker | canon FILE | items");
            2
        }
    };
    std::process::exit(code);
}

fn opt(args: &[String], name: &str, default: f64) -> f64 {
    args.iter().position(|a| a == name).and_then(|i| args.get(i + 1)).and_then(|v| v.parse().ok()).unwrap_or(default)
}

/// One equation through the C interface: status, message, items, unattributed items and
/// the box (width, height, depth).
fn typeset_c(tex: &str) -> (i32, String, usize, usize, [f32; 3]) {
    let req = PldTsRequest {
        kind: ffi::PLD_TS_MATH,
        flags: 0,
        source: PldTsStr { ptr: tex.as_ptr().cast(), len: tex.len() },
        font: PldTsStr { ptr: std::ptr::null(), len: 0 },
        weight: 0,
        wrap_width: 0.0,
        nodes: std::ptr::null(),
        node_count: 0,
        environment: PldTsStr { ptr: std::ptr::null(), len: 0 },
        markers: std::ptr::null(),
        marker_count: 0,
    };
    let mut out: *mut PldTsResults = std::ptr::null_mut();
    // SAFETY: one valid request; `out` receives the arena, freed below.
    let rc = unsafe { ffi::pld_typeset_checked(ffi::ABI_VERSION, std::mem::size_of::<PldTsRequest>(), &req, 1, &mut out) };
    if rc != ffi::PLD_TS_OK || out.is_null() {
        return (ffi::PLD_TS_ERR_INTERNAL, format!("pld_typeset_checked returned {rc}"), 0, 0, [0.0; 3]);
    }
    // SAFETY: a successful call returns a valid arena with one result.
    let r = unsafe { &*(*out).results };
    let msg = if r.message.len == 0 {
        String::new()
    } else {
        // SAFETY: arena strings are valid UTF-8 for the arena's lifetime.
        unsafe { String::from_utf8_lossy(std::slice::from_raw_parts(r.message.ptr.cast(), r.message.len)).into_owned() }
    };
    let items = if r.content.item_count == 0 {
        &[][..]
    } else {
        // SAFETY: as above.
        unsafe { std::slice::from_raw_parts(r.content.items, r.content.item_count) }
    };
    let unattributed = items.iter().filter(|i| i.node == palladion_typeset::NONE).count();
    let res = (r.status, msg, items.len(), unattributed, [r.content.width, r.content.height, r.content.depth]);
    // SAFETY: from pld_typeset_checked, freed once.
    unsafe { ffi::pld_typeset_free(out) };
    res
}

fn status_name(s: i32) -> &'static str {
    match s {
        ffi::PLD_TS_OK => "ok",
        ffi::PLD_TS_ERR_INVALID => "invalid",
        ffi::PLD_TS_ERR_CONVERT => "convert_error",
        ffi::PLD_TS_ERR_COMPILE => "compile_error",
        ffi::PLD_TS_ERR_LIMIT => "limit",
        ffi::PLD_TS_ERR_GLYPH => "glyph_error",
        ffi::PLD_TS_ERR_VERSION => "version_error",
        _ => "panic",
    }
}

fn worker() -> i32 {
    let stdout = std::io::stdout();
    let mut out = stdout.lock();
    let _ = writeln!(out, "{}", json!({"ready": true}));
    let _ = out.flush();
    for line in std::io::stdin().lock().lines() {
        let Ok(line) = line else { break };
        let req: Value = match serde_json::from_str(&line) {
            Ok(v) => v,
            Err(e) => {
                let _ = writeln!(out, "{}", json!({"bad_request": e.to_string()}));
                continue;
            }
        };
        let tex = req["tex"].as_str().unwrap_or("");
        let t = Instant::now();
        let (status, message, items, unattributed, b) = typeset_c(tex);
        let us = t.elapsed().as_micros() as u64;
        let _ = writeln!(
            out,
            "{}",
            json!({"id": req["id"], "status": status_name(status), "message": message, "items": items, "unattributed": unattributed, "box": b, "us": us})
        );
        let _ = out.flush();
    }
    0
}

struct Worker {
    child: Child,
    stdin: ChildStdin,
    lines: Receiver<Option<String>>,
}

impl Worker {
    fn start() -> Worker {
        let exe = std::env::current_exe().expect("current exe");
        let mut child = Command::new(exe)
            .arg("worker")
            .stdin(Stdio::piped())
            .stdout(Stdio::piped())
            .stderr(Stdio::piped())
            .spawn()
            .expect("start worker");
        let stdin = child.stdin.take().expect("worker stdin");
        let stdout = child.stdout.take().expect("worker stdout");
        let mut stderr = child.stderr.take().expect("worker stderr");
        // A panic message on the worker's stderr is evidence; keep it out of the job's log
        // unless the worker crashes (it is read and dropped otherwise).
        std::thread::spawn(move || {
            let mut sink = Vec::new();
            let _ = stderr.read_to_end(&mut sink);
        });
        let (tx, rx) = channel();
        std::thread::spawn(move || {
            for line in BufReader::new(stdout).lines() {
                if tx.send(line.ok()).is_err() {
                    return;
                }
            }
            let _ = tx.send(None);
        });
        let w = Worker { child, stdin, lines: rx };
        match w.lines.recv_timeout(Duration::from_secs(120)) {
            Ok(Some(l)) if l.contains("ready") => w,
            _ => panic!("worker failed to start"),
        }
    }

    /// One request: Ok(result), or Err("hang" | "crash").
    fn ask(&mut self, id: &str, tex: &str, timeout: Duration) -> Result<Value, &'static str> {
        let line = json!({"id": id, "tex": tex}).to_string();
        if writeln!(self.stdin, "{line}").and_then(|_| self.stdin.flush()).is_err() {
            return Err("crash");
        }
        match self.lines.recv_timeout(timeout) {
            Ok(Some(l)) => serde_json::from_str(&l).map_err(|_| "crash"),
            Ok(None) | Err(RecvTimeoutError::Disconnected) => Err("crash"),
            Err(RecvTimeoutError::Timeout) => Err("hang"),
        }
    }

    fn kill(mut self) {
        let _ = self.child.kill();
        let _ = self.child.wait();
    }
}

fn read_jsonl(path: &Path) -> Vec<Value> {
    let text = std::fs::read_to_string(path).unwrap_or_else(|e| panic!("{}: {e}", path.display()));
    text.lines().filter(|l| !l.trim().is_empty()).map(|l| serde_json::from_str(l).expect("corpus line is JSON")).collect()
}

fn run(public: &Path, malformed: &Path, out_dir: &Path, timeout_s: f64) -> i32 {
    std::fs::create_dir_all(out_dir).expect("output directory");
    let timeout = Duration::from_secs_f64(timeout_s);
    let mut sets: Vec<(&str, Vec<(String, String)>)> = Vec::new();
    let public = read_jsonl(public);
    sets.push(("public", public.iter().enumerate().map(|(i, v)| (format!("p{i:05}"), v["tex"].as_str().unwrap_or("").to_string())).collect()));
    let malformed = read_jsonl(malformed);
    sets.push(("malformed", malformed.iter().map(|v| (v["id"].as_str().unwrap_or("").to_string(), v["tex"].as_str().unwrap_or("").to_string())).collect()));

    let mut results = std::fs::File::create(out_dir.join("results.jsonl")).expect("results.jsonl");
    let mut w = Worker::start();
    let mut summary = serde_json::Map::new();
    let mut failed = false;
    let t_all = Instant::now();
    for (name, set) in &sets {
        let mut counts: std::collections::BTreeMap<String, usize> = Default::default();
        let mut events = Vec::new();
        let (mut items, mut unattributed, mut fully) = (0usize, 0usize, 0usize);
        let t = Instant::now();
        for (id, tex) in set {
            let (status, rec) = match w.ask(id, tex, timeout) {
                Ok(v) => (v["status"].as_str().unwrap_or("panic").to_string(), v),
                Err(what) => {
                    w.kill();
                    w = Worker::start();
                    (what.to_string(), json!({"id": id, "status": what}))
                }
            };
            if status == "ok" {
                let n = rec["items"].as_u64().unwrap_or(0) as usize;
                let u = rec["unattributed"].as_u64().unwrap_or(0) as usize;
                items += n;
                unattributed += u;
                fully += usize::from(u == 0);
            }
            if matches!(status.as_str(), "panic" | "hang" | "crash") {
                // The library must still serve after any event (S2's harness rule).
                let good = matches!(w.ask("known-good", KNOWN_GOOD, timeout), Ok(v) if v["status"] == "ok");
                if !good {
                    w.kill();
                    w = Worker::start();
                }
                events.push(json!({"id": id, "status": status, "known_good_after": good}));
            }
            *counts.entry(status).or_default() += 1;
            // statuses and counts only: an error message can quote the corpus string
            let mut rec = rec;
            if let Some(m) = rec.as_object_mut() {
                m.remove("message");
            }
            let _ = writeln!(results, "{}", json!({"set": name, "rec": rec}));
        }
        let total = set.len();
        let ok = counts.get("ok").copied().unwrap_or(0);
        let rate = ok as f64 / total.max(1) as f64;
        let bad = ["panic", "hang", "crash"].iter().map(|k| counts.get(*k).copied().unwrap_or(0)).sum::<usize>();
        let mut s = json!({
            "strings": total,
            "status": counts,
            "compile_rate": rate,
            "panics_hangs_crashes": bad,
            "events": events,
            "items": items,
            "unattributed_items": unattributed,
            "fully_attributed_strings": fully,
            "seconds": t.elapsed().as_secs_f64(),
        });
        if *name == "public" {
            s["coverage_bar"] = json!(COVERAGE_BAR);
            s["s2_rate"] = json!(S2_RATE);
            failed |= rate < COVERAGE_BAR;
        }
        failed |= bad > 0;
        summary.insert(name.to_string(), s);
    }
    w.kill();
    summary.insert("seconds".into(), json!(t_all.elapsed().as_secs_f64()));
    summary.insert("passed".into(), json!(!failed));
    let text = serde_json::to_string_pretty(&Value::Object(summary)).expect("summary");
    std::fs::write(out_dir.join("summary.json"), &text).expect("summary.json");
    println!("{text}");
    i32::from(failed)
}

fn load_average() -> String {
    let out = if cfg!(target_os = "linux") {
        std::fs::read_to_string("/proc/loadavg").ok()
    } else {
        Command::new("sysctl").args(["-n", "vm.loadavg"]).output().ok().map(|o| String::from_utf8_lossy(&o.stdout).into_owned())
    };
    out.unwrap_or_default().trim().to_string()
}

fn pct(sorted: &[f64], p: f64) -> f64 {
    sorted[((p / 100.0) * sorted.len() as f64).min(sorted.len() as f64 - 1.0) as usize]
}

fn latency(public: &Path, n: usize, repeat: usize) -> i32 {
    let rows = read_jsonl(public);
    // A fixed spread over the corpus (every k-th string), the same on every machine.
    let step = (rows.len() / n.max(1)).max(1);
    let sample: Vec<String> = rows.iter().step_by(step).take(n).map(|v| v["tex"].as_str().unwrap_or("").to_string()).collect();
    let load_before = load_average();
    typeset_c(KNOWN_GOOD); // fonts, scope and prelude: what a warm daemon has
    let mut runs = Vec::new();
    palladion_typeset::phases::take();
    for r in 0..repeat {
        let mut ms: Vec<f64> = Vec::with_capacity(sample.len());
        for tex in &sample {
            // Each repeat varies the string so no equation is ever seen twice.
            let tex = format!("{tex}{}", " ".repeat(r));
            let t = Instant::now();
            typeset_c(&tex);
            ms.push(t.elapsed().as_secs_f64() * 1e3);
        }
        let mean_ms = ms.iter().sum::<f64>() / ms.len() as f64;
        ms.sort_by(f64::total_cmp);
        let mut run = json!({"n": ms.len(), "p50_ms": pct(&ms, 50.0), "p90_ms": pct(&ms, 90.0), "p99_ms": pct(&ms, 99.0), "max_ms": ms[ms.len() - 1], "mean_ms": mean_ms});
        if let Some(t) = palladion_typeset::phases::take() {
            let per: serde_json::Map<String, Value> = palladion_typeset::phases::NAMES
                .iter()
                .zip(t)
                .map(|(n, ns)| (n.to_string(), json!(ns as f64 / 1e6 / ms.len() as f64)))
                .collect();
            run["mean_ms_by_phase"] = Value::Object(per);
        }
        runs.push(run);
    }
    let report = json!({
        "what": "per unseen equation, one-request batches through pld_typeset_checked, warm library",
        "load_average_before": load_before,
        "load_average_after": load_average(),
        "runs": runs,
    });
    println!("{}", serde_json::to_string_pretty(&report).expect("report"));
    0
}

fn one(tex: &str) -> i32 {
    if let Some(t) = tex.strip_prefix("typst:") {
        println!("{:?}", palladion_typeset::debug_typst_box(t));
        return 0;
    }
    match palladion_typeset::debug_typst(tex) {
        Ok(t) => println!("typst: {t}"),
        Err(e) => println!("convert: {e:?}"),
    }
    let b = palladion_typeset::typeset_batch(&[palladion_typeset::Request::Math(tex)]);
    match &b.results[0] {
        Ok(palladion_typeset::Output::Content(c)) => {
            println!("box: width {} height {} depth {} ink {:?}", c.width, c.height, c.depth, c.ink);
            if std::env::var_os("PLD_TREE").is_some() {
                for (i, n) in c.syntax.iter().enumerate() {
                    println!("  node {i} parent {} {} {:?}", n.parent as i64, n.kind, tex.get(n.start as usize..n.end as usize));
                }
            }
            for it in &c.items {
                let o = &b.outlines[it.outline as usize];
                let node = c.syntax.get(it.node as usize);
                let text = node.and_then(|n| tex.get(n.start as usize..n.end as usize));
                println!(
                    "  {:>5} {} rule={} at ({:.3},{:.3}) scale {:.3} node {:?} {:?} {:?}",
                    o.glyph.map_or(-1, i64::from),
                    o.font.as_deref().unwrap_or("-"),
                    it.rule,
                    it.transform[4],
                    it.transform[5],
                    it.transform[0],
                    it.node,
                    node.map(|n| n.kind),
                    text
                );
            }
        }
        other => println!("{other:?}"),
    }
    0
}


fn canon(file: &Path) -> i32 {
    let text = std::fs::read_to_string(file).unwrap_or_else(|e| panic!("{}: {e}", file.display()));
    let lines: Vec<&str> = text.lines().filter(|l| !l.trim().is_empty()).collect();
    let parsed: Vec<Option<Value>> =
        lines.iter().map(|l| l.trim_start().starts_with('{').then(|| serde_json::from_str::<Value>(l).ok()).flatten()).collect();
    let markers: Vec<Vec<u32>> = parsed.iter().map(|v| v.as_ref().map_or_else(Vec::new, marker_list)).collect();
    let reqs: Vec<palladion_typeset::Request> = lines
        .iter()
        .zip(&parsed)
        .zip(&markers)
        .map(|((l, v), m)| match v {
            Some(v) if v["kind"] == "tex" => palladion_typeset::Request::Tex(tex_request(v, m)),
            Some(v) if v["kind"] == "math" => palladion_typeset::Request::Math(v["source"].as_str().unwrap_or("")),
            _ => palladion_typeset::Request::Math(l),
        })
        .collect();
    let b = palladion_typeset::typeset_batch(&reqs);
    let out = std::io::stdout();
    let mut out = out.lock();
    for r in &b.results {
        let _ = writeln!(out, "{}", serde_json::to_string(r).expect("result serializes"));
    }
    for o in &b.outlines {
        let _ = writeln!(out, "{:?} {:?} {:?} {:?} {:?}", o.glyph, o.font, o.path.verbs, o.path.points, o.path.bounds);
    }
    0
}

/// A kind-4 line's markers: `markers`, an array of byte offsets (absent or null: none).
fn marker_list(v: &Value) -> Vec<u32> {
    v["markers"].as_array().map_or_else(Vec::new, |a| a.iter().filter_map(|m| m.as_u64().and_then(|m| u32::try_from(m).ok())).collect())
}

/// A kind-4 line's request: a `Tex` paragraph (`source`, `environment`, `markers`).
fn tex_request<'a>(v: &'a Value, markers: &'a [u32]) -> palladion_typeset::TexRequest<'a> {
    palladion_typeset::TexRequest {
        source: v["source"].as_str().unwrap_or(""),
        environment: v["environment"].as_str().unwrap_or("center"),
        markers,
    }
}

/// A text line's request: `family` a string ("": the bundled default), `weight` an
/// integer (0 is 400), `italic` a boolean; a field absent or null takes that default. A
/// field of another type is named in the error, so it is not set in a default style
/// unnoticed.
fn text_request<'a>(req: &'a Value, text: &'a str) -> Result<palladion_typeset::TextRequest<'a>, &'static str> {
    let family = match &req["family"] {
        Value::Null => None,
        Value::String(f) => (!f.is_empty()).then_some(f.as_str()),
        _ => return Err("family"),
    };
    let weight = match &req["weight"] {
        Value::Null => 0,
        w => w.as_u64().and_then(|w| u16::try_from(w).ok()).ok_or("weight")?,
    };
    let italic = match &req["italic"] {
        Value::Null => false,
        i => i.as_bool().ok_or("italic")?,
    };
    Ok(palladion_typeset::TextRequest { text, family, weight, italic, wrap: None })
}

/// Ink of each equation or text read from stdin, one JSON line out per line in (see
/// `items` above). Lengths in em, y up, origin at the left end of the first baseline.
fn items() -> i32 {
    let stdout = std::io::stdout();
    let mut out = stdout.lock();
    for line in std::io::stdin().lock().lines() {
        let Ok(line) = line else { break };
        let req: Value = serde_json::from_str(&line).expect("a JSON line {id, tex} or {id, text, ...}");
        // a line with a string `tex` is math, as it always was; else a string `text` is a text
        let text = req["tex"].as_str().is_none().then(|| req["text"].as_str()).flatten();
        let paragraph = req["kind"] == "tex";
        let tex = if paragraph { req["source"].as_str().unwrap_or("") } else { text.unwrap_or_else(|| req["tex"].as_str().unwrap_or("")) };
        let markers = marker_list(&req);
        let request = match text {
            _ if paragraph => palladion_typeset::Request::Tex(tex_request(&req, &markers)),
            Some(text) => match text_request(&req, text) {
                Ok(r) => palladion_typeset::Request::Text(r),
                Err(field) => {
                    let msg = format!("`{field}` is malformed");
                    let _ = writeln!(out, "{}", json!({"id": req["id"], "status": "Invalid", "message": msg}));
                    continue;
                }
            },
            None => palladion_typeset::Request::Math(tex),
        };
        let b = palladion_typeset::typeset_batch(&[request]);
        let rec = match &b.results[0] {
            Ok(palladion_typeset::Output::Content(c)) => {
                // every item in the typesetter's order, with a null ink box for one that
                // draws nothing
                let all: Vec<Value> = c
                    .items
                    .iter()
                    .map(|it| {
                        let o = &b.outlines[it.outline as usize];
                        let t = it.transform.map(f64::from);
                        // the library's own ink box for the item (`Item::ink`): the exact
                        // extrema of its outline under the unrounded placement (S2 3.3a), as
                        // the reference side bounds its SVG paths; null when it draws nothing
                        let ink = (!it.ink[0].is_nan()).then(|| it.ink.map(f64::from));
                        let node = c.syntax.get(it.node as usize);
                        let known = it.source.0 != palladion_typeset::NONE;
                        json!({
                            "rule": it.rule,
                            "s0": known.then_some(it.source.0),
                            "s1": known.then_some(it.source.1),
                            "node": node.is_some().then_some(it.node),
                            "kind": node.map(|n| n.kind),
                            "text": node.filter(|n| n.kind == "Char").and_then(|n| tex.get(n.start as usize..n.end as usize)),
                            "x": t[4],
                            "y": t[5],
                            "line": (it.line != palladion_typeset::NONE).then_some(it.line),
                            "adv": (!it.rule).then_some(it.advance),
                            "ink": ink,
                            "font": o.font.as_deref(),
                            "gid": o.glyph,
                            "scale": t[0],
                            "transform": t,
                            "verbs": o.path.verbs,
                            "points": o.path.points,
                        })
                    })
                    .collect();
                let items: Vec<Value> = all.iter().filter(|i| !i["ink"].is_null()).cloned().collect();
                let syntax: Vec<Value> = c.syntax.iter().map(|n| json!([n.parent as i64, n.start, n.end, n.kind])).collect();
                json!({"id": req["id"], "status": "ok", "box": [c.width, c.height, c.depth], "items": items, "all_items": all, "syntax": syntax})
            }
            Ok(_) => json!({"id": req["id"], "status": "not-content"}),
            Err(e) => json!({"id": req["id"], "status": format!("{:?}", e.kind), "message": e.message}),
        };
        let _ = writeln!(out, "{rec}");
    }
    0
}
