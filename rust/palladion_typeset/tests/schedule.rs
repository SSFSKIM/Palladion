//! typeset_batch's contract: its results, and the outline table they share, depend only on
//! the requests. So a batch mapped on the pool and the same batch mapped one request after
//! another on one thread (the thread-sanitize preset's schedule, lib.rs `SCHEDULE`) give the
//! same bytes. Both schedules run here, in every build, whichever one `typeset_batch` uses.
//!
//! Over the corpora `pld-typeset-corpus run` reads: the malformed corpus always, and the
//! public corpus (a blob, never in the repository) when `PALLADION_TYPESET_CORPUS` names it,
//! in batches of `CHUNK`. Also the frozen Tex cases, S2's 20 amsmath equations, and texts
//! and layout trees, so that every request kind and both of `assemble`'s arms are covered.
mod common;
use common::crate_dir;

use palladion_typeset::{Batch, LayoutNode, Leaf, Request, STACK_BYTES, Schedule, TexRequest, TextRequest, typeset_batch_on};
use serde_json::Value;

/// Public-corpus requests per batch: a batch's results are held whole until it is compared.
const CHUNK: usize = 1000;

/// A batch as bytes: each result as JSON, then each outline, as `pld-typeset-corpus canon`
/// prints them (floats in their shortest round-trip form, so equal bytes are equal bits).
fn bytes(b: &Batch) -> Vec<u8> {
    let mut out = Vec::new();
    for r in &b.results {
        out.extend(serde_json::to_vec(r).expect("result serializes"));
        out.push(b'\n');
    }
    for o in &b.outlines {
        out.extend(format!("{:?} {:?} {:?} {:?} {:?}\n", o.glyph, o.font, o.path.verbs, o.path.points, o.path.bounds).into_bytes());
    }
    out
}

/// Typeset `requests` on each schedule from an empty memo cache (so the second schedule's
/// results are computed, not recalled from the first's) and require equal bytes. The
/// sequential batch runs on a thread with the pool's stack, so the comparison is of the
/// schedules and not of the test harness's stack. Returns how many requests succeeded.
fn same_on_both(name: &str, requests: &[Request]) -> usize {
    assert!(!requests.is_empty(), "{name}: no requests");
    comemo::evict(0);
    let batch = typeset_batch_on(requests, Schedule::Pooled);
    let ok = batch.results.iter().filter(|r| r.is_ok()).count();
    let pooled = bytes(&batch);
    drop(batch);
    comemo::evict(0);
    let sequential = std::thread::scope(|s| {
        std::thread::Builder::new()
            .stack_size(STACK_BYTES)
            .spawn_scoped(s, || bytes(&typeset_batch_on(requests, Schedule::Sequential)))
            .expect("spawns")
            .join()
            .expect("no panic")
    });
    if pooled != sequential {
        let (p, q) = (String::from_utf8_lossy(&pooled), String::from_utf8_lossy(&sequential));
        let line = p.lines().zip(q.lines()).position(|(a, b)| a != b);
        panic!("{name}: the schedules differ (first differing line {line:?} of {} and {})", p.lines().count(), q.lines().count());
    }
    eprintln!("{name}: {} requests, {ok} typeset, {} bytes the same on both schedules", requests.len(), pooled.len());
    ok
}

fn read(name: &str) -> String {
    let path = format!("{}/corpus/{name}", crate_dir());
    std::fs::read_to_string(&path).unwrap_or_else(|e| panic!("{path}: {e}"))
}

fn json_lines(text: &str) -> Vec<Value> {
    text.lines().filter(|l| !l.trim().is_empty()).map(|l| serde_json::from_str(l).expect("a JSON line")).collect()
}

fn markers(v: &Value) -> Vec<u32> {
    v["markers"].as_array().map_or_else(Vec::new, |a| a.iter().map(|m| m.as_u64().expect("an offset") as u32).collect())
}

/// A JSON-lines corpus of `{"tex": ...}` lines (malformed.jsonl, the public corpus).
fn math_requests(lines: &[Value]) -> Vec<Request<'_>> {
    lines.iter().map(|v| Request::Math(v["tex"].as_str().expect("a tex string"))).collect()
}

#[test]
fn the_malformed_corpus_is_the_same_on_both_schedules() {
    let lines = json_lines(&read("malformed.jsonl"));
    same_on_both("malformed.jsonl", &math_requests(&lines));
}

#[test]
fn the_public_corpus_is_the_same_on_both_schedules() {
    let Some(path) = std::env::var_os("PALLADION_TYPESET_CORPUS") else {
        eprintln!("PALLADION_TYPESET_CORPUS names no corpus: the public corpus is not compared");
        return;
    };
    let text = std::fs::read_to_string(&path).unwrap_or_else(|e| panic!("{}: {e}", path.to_string_lossy()));
    let lines = json_lines(&text);
    assert!(lines.len() > 10_000, "the public corpus has {} strings", lines.len());
    let ok: usize = lines.chunks(CHUNK).enumerate().map(|(i, c)| same_on_both(&format!("public corpus, batch {i}"), &math_requests(c))).sum();
    // FD15's bar on this corpus is 95% (`pld-typeset-corpus run`); here only a sign that it typeset
    assert!(ok * 10 > lines.len() * 9, "{ok} of {} typeset", lines.len());
}

#[test]
fn tex_paragraphs_equations_texts_and_layouts_are_the_same_on_both_schedules() {
    let frozen = json_lines(&read("tex-frozen.jsonl"));
    let frozen_markers: Vec<Vec<u32>> = frozen.iter().map(markers).collect();
    let amsmath = read("amsmath-20.txt");
    let para = "Typesetting is a pure function of its request, so where it runs changes nothing.";
    let text = |text, weight, italic, wrap| TextRequest { text, family: None, weight, italic, wrap };
    let tree = |width: &'static str| {
        vec![
            LayoutNode { parent: None, style: width, leaf: None, ..Default::default() },
            LayoutNode { parent: Some(0), style: "", leaf: Some(Leaf::Text(text("Definition", 700, false, None))), ..Default::default() },
            LayoutNode { parent: Some(0), style: "", leaf: Some(Leaf::Math(r"f'(x) = \lim_{h \to 0} \frac{f(x+h) - f(x)}{h}")), ..Default::default() },
            LayoutNode { parent: Some(0), style: "flex-grow: 1; flex-basis: 12em", leaf: Some(Leaf::Text(text(para, 0, false, None))), ..Default::default() },
        ]
    };
    let mut requests: Vec<Request> = frozen
        .iter()
        .zip(&frozen_markers)
        .map(|(v, m)| {
            Request::Tex(TexRequest {
                source: v["source"].as_str().expect("a source"),
                environment: v["environment"].as_str().expect("an environment"),
                markers: m,
            })
        })
        .collect();
    requests.extend(amsmath.lines().filter(|l| !l.trim().is_empty()).map(Request::Math));
    requests.extend([
        Request::Text(text(para, 0, false, Some(14.0))),
        Request::Text(text("Theorem", 700, true, None)),
        Request::Layout(tree("display: flex; flex-direction: row; flex-wrap: wrap; gap: 0.8em; width: 40em")),
        Request::Layout(tree("display: flex; flex-direction: row; flex-wrap: wrap; gap: 0.8em; width: 18em")),
    ]);
    let ok = same_on_both("tex-frozen.jsonl, amsmath-20.txt, texts and layouts", &requests);
    // some frozen cases are ones the typesetter does not take yet; most typeset
    assert!(ok * 2 > requests.len(), "{ok} of {} typeset", requests.len());
}
