//! S1 workload builder. `cargo run --release -- all` rebuilds every file in ../data.
mod fixtures;
mod geom;
mod illus;
mod manim;
mod math;
mod pdl;
mod preview;
mod svgimp;
mod typst;

use pdl::{DisplayList, Node};
use serde_json::{json, Value};
use std::path::{Path, PathBuf};

pub fn data_dir() -> PathBuf {
    Path::new(env!("CARGO_MANIFEST_DIR")).join("../data")
}

pub fn sources_dir() -> PathBuf {
    let home = std::env::var("HOME").unwrap();
    Path::new(&home).join(".local/share/palladion-spikes/s1-sources")
}

/// Counts every consumer may want, computed from the display list itself.
pub fn counts(dl: &DisplayList) -> Value {
    let mut verbs = [0usize; 5];
    for p in &dl.paths {
        for &v in &p.verbs {
            verbs[v as usize] += 1;
        }
    }
    let (mut draws, mut stroke_draws, mut layers, mut blur, mut shadow, mut clipped) = (0, 0, 0, 0, 0, 0);
    let (mut lin_draws, mut rad_draws, mut translucent) = (0, 0, 0);
    let mut depth = 0;
    let mut max_depth = 0;
    for n in &dl.nodes {
        match n {
            Node::Draw { paint, flags, opacity, .. } => {
                draws += 1;
                stroke_draws += (*flags & 1) as usize;
                let p = &dl.paints[*paint as usize];
                match p.kind {
                    1 => lin_draws += 1,
                    2 => rad_draws += 1,
                    _ => {}
                }
                let opaque_paint = if p.kind == 0 { p.rgba[3] == 255 } else { p.stops.iter().all(|s| s.1[3] == 255) };
                if *opacity < 1.0 || !opaque_paint {
                    translucent += 1;
                }
            }
            Node::Push(l) => {
                layers += 1;
                depth += 1;
                max_depth = max_depth.max(depth);
                match l.filter {
                    1 => blur += 1,
                    2 => shadow += 1,
                    _ => {}
                }
                if l.clip_path != pdl::NO_CLIP {
                    clipped += 1;
                }
            }
            Node::Pop => depth -= 1,
        }
    }
    let lin = dl.paints.iter().filter(|p| p.kind == 1).count();
    let rad = dl.paints.iter().filter(|p| p.kind == 2).count();
    json!({
        "paths": dl.paths.len(),
        "verbs": dl.n_verbs(),
        "verbs_by_kind": {"move": verbs[0], "line": verbs[1], "quad": verbs[2], "cubic": verbs[3], "close": verbs[4]},
        "points": dl.n_points(),
        "nodes": dl.nodes.len(),
        "draws": draws,
        "stroke_derived_draws": stroke_draws,
        "translucent_draws": translucent,
        "layers": layers,
        "filtered_layers": blur + shadow,
        "filters": {"blur": blur, "drop_shadow": shadow},
        "clipped_layers": clipped,
        "max_layer_depth": max_depth,
        "paints": dl.paints.len(),
        "gradients": {"linear_paints": lin, "radial_paints": rad, "linear_draws": lin_draws, "radial_draws": rad_draws},
        "stops": dl.n_stops(),
        "groups": dl.groups.len(),
    })
}

/// Writes `<name>.pdl`, `<name>.pdl.json` and `previews/<name>.png` (frame 0 at s = 1).
pub fn finish(dl: &DisplayList, name: &str, meta: Value) {
    let dir = data_dir();
    std::fs::create_dir_all(dir.join("previews")).unwrap();
    let bytes = dl.to_bytes();
    std::fs::write(dir.join(format!("{name}.pdl")), &bytes).unwrap();
    // Round-trip through our reader to catch layout mistakes early.
    let back = pdl::read(&bytes).expect("round trip");
    assert_eq!(back.paths.len(), dl.paths.len());
    let mut side = json!({
        "name": name,
        "format": "PDL v1 (spikes/s1/common/PDL-FORMAT.md)",
        "canvas": {"width": dl.width, "height": dl.height, "units": "logical units, y down"},
        "frames": {"first": 0, "count": dl.frame_count, "fps": dl.fps},
        "render_presets": [
            {"name": "1080p", "scale": 1, "width_px": (dl.width) as u32, "height_px": (dl.height) as u32},
            {"name": "4K", "scale": 2, "width_px": (dl.width * 2.0) as u32, "height_px": (dl.height * 2.0) as u32}
        ],
        "background_rgba": dl.background,
        "counts": counts(dl),
        "file_bytes": bytes.len(),
        "builder": "spikes/s1/workloads (cargo run --release -- all)",
        "stroke_expansion": format!("kurbo {} stroke(), tolerance {} units, nonzero", "0.13.1", geom::STROKE_TOL),
    });
    if let (Value::Object(s), Value::Object(m)) = (&mut side, meta) {
        for (k, v) in m {
            s.insert(k, v);
        }
    }
    std::fs::write(dir.join(format!("{name}.pdl.json")), serde_json::to_string_pretty(&side).unwrap() + "\n").unwrap();
    preview::render(&back, 0, 1.0).save_png(dir.join(format!("previews/{name}.png"))).unwrap();
    eprintln!("{name}: {}", side["counts"]);
}

/// W-math from the real-Manim capture, when the capture is present.
fn manim_build() {
    let cap = Path::new(env!("CARGO_MANIFEST_DIR")).join("manim/capture.json.gz");
    if cap.exists() {
        manim::build(&cap, "W-math");
    } else {
        eprintln!("W-math: {} missing; see manim/ to recapture", cap.display());
    }
}

fn main() {
    let args: Vec<String> = std::env::args().skip(1).collect();
    let what = args.first().map(String::as_str).unwrap_or("all");
    match what {
        "fixtures" => fixtures::build_all(),
        "math" => math::build(),
        "manim" if args.len() >= 3 => manim::build(Path::new(&args[1]), &args[2]),
        "manim" => manim_build(),
        "illus" => illus::build(),
        "all" => {
            fixtures::build_all();
            math::build();
            manim_build();
            illus::build();
        }
        "survey" => {
            for f in &args[1..] {
                let s = svgimp::load(Path::new(f));
                let grad = s.draws.iter().filter(|d| d.paint.kind != 0).count();
                let strokes = s.draws.iter().filter(|d| d.stroke_width.is_some()).count();
                println!("{}\t{}\t{}\t{}\t{}x{}\t{:?}", Path::new(f).file_name().unwrap().to_string_lossy(), s.draws.len(), grad, strokes, s.width, s.height, s.drops.counts);
            }
        }
        "preview" => {
            // preview <file.pdl> <frame> <scale> <out.png>
            let data = std::fs::read(&args[1]).unwrap();
            let dl = pdl::read(&data).unwrap();
            let frame: u32 = args.get(2).map(|s| s.parse().unwrap()).unwrap_or(0);
            let scale: f32 = args.get(3).map(|s| s.parse().unwrap()).unwrap_or(1.0);
            let out = args.get(4).cloned().unwrap_or_else(|| "preview.png".into());
            preview::render(&dl, frame, scale).save_png(out).unwrap();
        }
        _ => panic!("usage: s1-workloads [all|fixtures|math|illus|preview <pdl> <frame> <scale> <png>]"),
    }
}
