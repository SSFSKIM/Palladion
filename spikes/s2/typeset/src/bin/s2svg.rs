//! S2 spike: usvg import survey.
//!
//!   s2svg run <svg-sets-dir> <out-dir>   per-file JSONL + aggregate summary (sets = first-level dirs)
//!   s2svg selftest                       hand-written named-parts file: which animator targets survive
//!   s2svg tree <file.svg>                print the Palladion node tree + report for one file
use std::collections::BTreeMap;
use std::io::Write;
use std::path::{Path, PathBuf};

use s2_typeset::svg;
use serde_json::{json, Map, Value};

fn collect(dir: &Path, out: &mut Vec<PathBuf>) {
    let mut entries: Vec<_> = std::fs::read_dir(dir).unwrap().flatten().map(|e| e.path()).collect();
    entries.sort();
    for p in entries {
        if p.is_dir() {
            collect(&p, out);
        } else if p.extension().is_some_and(|e| e == "svg") {
            out.push(p);
        }
    }
}

/// Recursively sums numbers and merges objects; ignores strings, arrays, nulls.
fn accumulate(acc: &mut Map<String, Value>, v: &Map<String, Value>) {
    for (k, x) in v {
        match x {
            Value::Number(n) => {
                let cur = acc.get(k).and_then(Value::as_f64).unwrap_or(0.0);
                acc.insert(k.clone(), json!(cur + n.as_f64().unwrap()));
            }
            Value::Object(o) => {
                let e = acc.entry(k.clone()).or_insert_with(|| Value::Object(Map::new()));
                accumulate(e.as_object_mut().unwrap(), o);
            }
            _ => {}
        }
    }
}

fn pct(v: &[f64], q: f64) -> f64 {
    if v.is_empty() {
        return 0.0;
    }
    let mut s = v.to_vec();
    s.sort_by(|a, b| a.partial_cmp(b).unwrap());
    s[((s.len() as f64 - 1.0) * q).round() as usize]
}

fn dist(v: &[f64]) -> Value {
    json!({"median": pct(v, 0.5), "p90": pct(v, 0.9), "max": pct(v, 1.0), "sum": v.iter().sum::<f64>()})
}

fn ratio(a: f64, b: f64) -> Value {
    if b == 0.0 { Value::Null } else { json!((1000.0 * a / b).round() / 10.0) }
}

/// Strips quoted identifiers so warnings bucket by kind.
fn warn_kind(w: &str) -> String {
    let mut out = String::new();
    let mut inq = false;
    for c in w.chars() {
        if c == '\'' {
            inq = !inq;
            out.push_str(if inq { "'_" } else { "'" });
        } else if !inq {
            out.push(c);
        }
    }
    out
}

#[derive(Default)]
struct SetAgg {
    files: u32,
    failures: Vec<String>,
    sums: Map<String, Value>,
    import_ms: Vec<f64>,
    nodes: Vec<f64>,
    depth: Vec<f64>,
    warnings: BTreeMap<String, u32>,
}

impl SetAgg {
    fn add(&mut self, r: &svg::Report, v: &Value) {
        self.files += 1;
        if r.failed() {
            let why = r.xml_error.clone().or(r.usvg_error.clone()).or(r.panic.clone().map(|p| format!("panic: {p}")));
            self.failures.push(format!("{}: {}", r.file, why.unwrap_or_default()));
            return;
        }
        accumulate(&mut self.sums, v.as_object().unwrap());
        self.import_ms.push(r.usvg_ms + r.walk_ms);
        self.nodes.push(r.tree.nodes as f64);
        self.depth.push(r.tree.max_depth as f64);
        for w in &r.warnings {
            *self.warnings.entry(warn_kind(w)).or_default() += 1;
        }
    }

    fn summary(&self) -> Value {
        let g = |path: &[&str]| -> f64 {
            let mut cur = self.sums.get(path[0]);
            for k in &path[1..] {
                cur = cur.and_then(|v| v.get(*k));
            }
            cur.and_then(Value::as_f64).unwrap_or(0.0)
        };
        let mut warns: Vec<_> = self.warnings.iter().collect();
        warns.sort_by(|a, b| b.1.cmp(a.1));
        json!({
            "files": self.files,
            "failures": self.failures.len(),
            "failure_list": self.failures,
            "import_ms_usvg_plus_walk": dist(&self.import_ms),
            "tree_nodes_per_file": dist(&self.nodes),
            "tree_max_depth_per_file": dist(&self.depth),
            "pct": {
                "drawable_ids_preserved": ratio(g(&["ids","drawable_survived"]), g(&["ids","drawable"])),
                "rendered_drawable_ids_preserved": ratio(g(&["ids","rendered_drawable_survived"]), g(&["ids","rendered_drawable"])),
                "rendered_named_g_preserved": ratio(g(&["groups","rendered_named_g_survived"]), g(&["groups","rendered_named_g"])),
                "surviving_id_ancestry_match": ratio(g(&["ids","ancestry_match"]), g(&["ids","ancestry_match"]) + g(&["ids","ancestry_mismatch"])),
                "tree_groups_anonymous": ratio(g(&["groups","tree_anonymous_groups"]), g(&["groups","tree_groups"])),
            },
            "warnings_by_kind": warns.iter().take(20).map(|(k, v)| json!([v, k])).collect::<Vec<_>>(),
            "sums": {
                "ids": self.sums.get("ids"), "groups": self.sums.get("groups"), "tree": self.sums.get("tree"),
                "flattened": self.sums.get("flattened"), "dropped": self.sums.get("dropped"), "source": self.sums.get("source"),
                "scan_ms": self.sums.get("scan_ms"), "usvg_ms": self.sums.get("usvg_ms"), "walk_ms": self.sums.get("walk_ms"),
            },
        })
    }
}

fn run(dir: &Path, out: &Path) {
    std::fs::create_dir_all(out).unwrap();
    let fi = svg::fonts();
    eprintln!("fontdb: {} faces in {:.0} ms", fi.faces, fi.load_ms);
    let mut files = Vec::new();
    collect(dir, &mut files);
    let mut jsonl = std::io::BufWriter::new(std::fs::File::create(out.join("svg-files.jsonl")).unwrap());
    let mut sets: BTreeMap<String, SetAgg> = BTreeMap::new();
    let mut all = SetAgg::default();
    for (i, p) in files.iter().enumerate() {
        let set = p.strip_prefix(dir).unwrap().components().next().unwrap().as_os_str().to_string_lossy().to_string();
        let r = svg::import(p);
        let mut v = serde_json::to_value(&r).unwrap();
        v.as_object_mut().unwrap().insert("set".into(), json!(set));
        writeln!(jsonl, "{}", serde_json::to_string(&v).unwrap()).unwrap();
        sets.entry(set).or_default().add(&r, &v);
        all.add(&r, &v);
        if (i + 1) % 100 == 0 {
            eprintln!("{}/{}", i + 1, files.len());
        }
    }
    let summary = json!({
        "usvg": "0.50.0",
        "fontdb_faces": fi.faces,
        "fontdb_load_ms": fi.load_ms,
        "overall": all.summary(),
        "sets": sets.iter().map(|(k, a)| (k.clone(), a.summary())).collect::<Map<_, _>>(),
    });
    std::fs::write(out.join("svg-summary.json"), serde_json::to_string_pretty(&summary).unwrap()).unwrap();
    eprintln!("wrote {} files to {}", files.len(), out.display());
}

fn selftest() {
    let r = svg::import_data("selftest.svg", svg::SELFTEST_SVG.as_bytes(), true);
    let mut on_tree = std::collections::HashSet::new();
    fn ids(n: &svg::PNode, out: &mut std::collections::HashSet<String>) {
        let (id, kids) = match n {
            svg::PNode::Group { id, children, .. } => (id, Some(children)),
            svg::PNode::Path { id, .. } | svg::PNode::Image { id, .. } | svg::PNode::Text { id, .. } => (id, None),
        };
        if let Some(i) = id {
            out.insert(i.clone());
        }
        for c in kids.into_iter().flatten() {
            ids(c, out);
        }
    }
    ids(r.node_tree.as_ref().unwrap(), &mut on_tree);
    let targets = [
        "background", "character", "body", "torso", "arm", "upper-arm", "hand", "palm", "head", "face",
        "empty-group", "plain-wrapper", "inner", "eye", "star", "star-shape", "star-1", "star-2",
        "torso-copy", "caption", "word", "hidden-layer", "hidden-rect", "invisible", "sky",
    ];
    let res: Vec<Value> = targets.iter().map(|t| json!([t, on_tree.contains(*t)])).collect();
    println!("{}", serde_json::to_string_pretty(&json!({"targets_on_tree": res, "report": r})).unwrap());
}

fn main() {
    let args: Vec<String> = std::env::args().collect();
    match args.get(1).map(String::as_str) {
        Some("run") if args.len() == 4 => run(Path::new(&args[2]), Path::new(&args[3])),
        Some("selftest") => selftest(),
        Some("tree") if args.len() == 3 => {
            let data = std::fs::read(&args[2]).unwrap();
            let r = svg::import_data(&args[2], &data, true);
            println!("{}", serde_json::to_string_pretty(&r).unwrap());
        }
        _ => {
            eprintln!("usage: s2svg run <dir> <out-dir> | selftest | tree <file.svg>");
            std::process::exit(2);
        }
    }
}
