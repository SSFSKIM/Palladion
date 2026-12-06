//! W-math from a real Manim CE scene: converts the per-frame Cairo capture
//! (manim/capture.json.gz, schema in manim/README or the capture script) into PDL.
//!
//! Every frame of the capture is an ordered draw list. Identical items (same geometry, paint and
//! stroke) in different frames are merged into one draw node by aligning each frame's list with
//! the running merged list (longest common subsequence), so the relative order of every frame's
//! draws is preserved exactly. Each node's group is the identity matrix with opacity 1 on the
//! frames where the item is drawn and 0 elsewhere (one group per distinct visibility pattern;
//! items drawn on every frame use group 0). Rendering frame f therefore paints exactly the
//! captured list of frame f, in order.
use crate::geom::{self, StrokeStyle};
use crate::pdl::{Affine, DisplayList, Draw, Paint, PathData};
use serde_json::{json, Value};
use std::collections::HashMap;
use std::io::Read;
use std::path::Path;

fn rgba(v: &Value) -> [u8; 4] {
    let a = v.as_array().unwrap();
    [0, 1, 2, 3].map(|i| a[i].as_f64().unwrap().round().clamp(0.0, 255.0) as u8)
}

fn cap_of(s: &str) -> kurbo::Cap {
    match s {
        "butt" => kurbo::Cap::Butt,
        "square" => kurbo::Cap::Square,
        _ => kurbo::Cap::Round,
    }
}
fn join_of(s: &str) -> kurbo::Join {
    match s {
        "round" => kurbo::Join::Round,
        "bevel" => kurbo::Join::Bevel,
        _ => kurbo::Join::Miter,
    }
}

fn subpaths(item: &Value) -> PathData {
    let mut p = PathData::default();
    let closed = item.get("closed").and_then(|c| c.as_array()).cloned().unwrap_or_default();
    for (k, sp) in item["subpaths"].as_array().unwrap().iter().enumerate() {
        let v: Vec<f32> = sp.as_array().unwrap().iter().map(|x| x.as_f64().unwrap() as f32).collect();
        if v.len() < 2 {
            continue;
        }
        p.move_to([v[0], v[1]]);
        for c in v[2..].chunks_exact(6) {
            p.cubic_to([c[0], c[1]], [c[2], c[3]], [c[4], c[5]]);
        }
        if closed.get(k).and_then(|c| c.as_bool()).unwrap_or(false) {
            p.close();
        }
    }
    p
}

fn paint(item: &Value) -> Paint {
    if let Some(g) = item.get("gradient") {
        let n = |k: &str| g[k].as_f64().unwrap() as f32;
        let stops = g["stops"].as_array().unwrap().iter().map(|s| (s[0].as_f64().unwrap() as f32, rgba(&s[1]))).collect();
        Paint::linear([n("x0"), n("y0")], [n("x1"), n("y1")], stops, Affine::IDENTITY, 0)
    } else {
        Paint::solid(rgba(&item["rgba"]))
    }
}

pub fn build(capture: &Path, out_name: &str) {
    let mut raw = String::new();
    flate2::read::GzDecoder::new(std::fs::File::open(capture).unwrap_or_else(|e| panic!("{}: {e}", capture.display()))).read_to_string(&mut raw).unwrap();
    let cap: Value = serde_json::from_str(&raw).unwrap();
    let frames = cap["frames"].as_array().unwrap();
    let nf = frames.len();
    assert!(nf <= 128, "visibility masks hold 128 frames");
    let def_cap = cap.get("stroke_cap").and_then(|v| v.as_str()).unwrap_or("round").to_string();
    let def_join = cap.get("stroke_join").and_then(|v| v.as_str()).unwrap_or("miter").to_string();
    // Cairo's miter limit (Manim sets 10); recorded by the capture under notes.miter_limits.
    let miter = cap.pointer("/notes/miter_limits/0").and_then(|v| v.as_f64()).unwrap_or(10.0);

    // Intern items by their JSON text (geometry + paint + stroke parameters).
    let mut keys: HashMap<String, usize> = HashMap::new();
    let mut items: Vec<Value> = vec![];
    let mut per_frame: Vec<Vec<usize>> = vec![];
    for fr in frames {
        let mut l = vec![];
        for it in fr["items"].as_array().unwrap() {
            let k = it.to_string();
            let id = *keys.entry(k).or_insert_with(|| {
                items.push(it.clone());
                items.len() - 1
            });
            l.push(id);
        }
        per_frame.push(l);
    }
    // Merge per-frame lists: merged entries are (item id, visibility mask).
    let mut merged: Vec<(usize, u128)> = vec![];
    for (f, l) in per_frame.iter().enumerate() {
        let (n, m) = (merged.len(), l.len());
        // LCS table (suffix form) on item ids
        let mut t = vec![0u32; (n + 1) * (m + 1)];
        for i in (0..n).rev() {
            for j in (0..m).rev() {
                t[i * (m + 1) + j] = if merged[i].0 == l[j] { t[(i + 1) * (m + 1) + j + 1] + 1 } else { t[(i + 1) * (m + 1) + j].max(t[i * (m + 1) + j + 1]) };
            }
        }
        let mut out = Vec::with_capacity(n + m);
        let (mut i, mut j) = (0, 0);
        while i < n || j < m {
            if i < n && j < m && merged[i].0 == l[j] {
                out.push((merged[i].0, merged[i].1 | (1u128 << f)));
                i += 1;
                j += 1;
            } else if j < m && (i == n || t[i * (m + 1) + j + 1] >= t[(i + 1) * (m + 1) + j]) {
                out.push((l[j], 1u128 << f));
                j += 1;
            } else {
                out.push(merged[i]);
                i += 1;
            }
        }
        merged = out;
    }
    // Check: replaying the merged list per frame reproduces each frame's list.
    for (f, l) in per_frame.iter().enumerate() {
        let replay: Vec<usize> = merged.iter().filter(|e| e.1 >> f & 1 == 1).map(|e| e.0).collect();
        assert_eq!(&replay, l, "frame {f} replay differs");
    }
    let fps = cap["fps"].as_f64().unwrap_or(60.0) as f32;
    let bg = cap.get("background_rgba").map(rgba).unwrap_or([0, 0, 0, 255]);
    let mut dl = DisplayList::new(1920.0, 1080.0, fps, nf as u32, [bg[0], bg[1], bg[2], 255]);
    let all: u128 = if nf == 128 { u128::MAX } else { (1u128 << nf) - 1 };
    let mut groups: HashMap<u128, u32> = HashMap::new();
    groups.insert(all, 0);
    let mut expanded: HashMap<usize, PathData> = HashMap::new();
    let (mut n_fill, mut n_stroke, mut n_grad) = (0, 0, 0);
    for &(id, mask) in &merged {
        let g = *groups.entry(mask).or_insert_with(|| dl.add_group_fn(|fr| (Affine::IDENTITY, if mask >> fr & 1 == 1 { 1.0 } else { 0.0 })));
        let it = &items[id];
        let pt = paint(it);
        n_grad += (pt.kind != 0) as usize;
        let rule = if it.get("fill_rule").and_then(|v| v.as_str()) == Some("evenodd") { 1 } else { 0 };
        if it["kind"].as_str() == Some("stroke") {
            let w = it["width"].as_f64().unwrap();
            let path = expanded
                .entry(id)
                .or_insert_with(|| {
                    let mut st = StrokeStyle::new(w);
                    st.cap = cap_of(it.get("cap").and_then(|v| v.as_str()).unwrap_or(&def_cap));
                    st.join = join_of(it.get("join").and_then(|v| v.as_str()).unwrap_or(&def_join));
                    st.miter_limit = it.get("miter_limit").and_then(|v| v.as_f64()).unwrap_or(miter);
                    geom::stroke(&subpaths(it), &st)
                })
                .clone();
            dl.draw(Draw { stroke_width: Some(w as f32), ..Draw::fill(path, pt) }, g);
            n_stroke += 1;
        } else {
            dl.draw(Draw { fill_rule: rule, ..Draw::fill(subpaths(it), pt) }, g);
            n_fill += 1;
        }
    }
    let per_frame_counts: Vec<usize> = per_frame.iter().map(|l| l.len()).collect();
    let mut meta = json!({
        "purpose": "W-math from a real Manim CE scene of the owner's video set: per-frame Cairo draw lists captured during rendering",
        "encoding": "identical items across frames are merged into one draw node (LCS alignment of each frame's ordered list with the merged list; verified at build time that replaying the nodes visible on frame f reproduces frame f's captured list in order). Each draw's group is the identity with opacity 1 on the frames where the item is drawn and 0 elsewhere; items drawn on every frame use group 0. Renderers skip draws whose effective opacity is 0.",
        "items": {"unique_items": items.len(), "draw_nodes": merged.len(), "fill_draws": n_fill, "stroke_draws": n_stroke, "gradient_draws": n_grad, "visibility_groups": dl.groups.len(), "items_per_frame_min": per_frame_counts.iter().min(), "items_per_frame_max": per_frame_counts.iter().max(), "items_drawn_over_all_frames": per_frame_counts.iter().sum::<usize>()},
        "strokes": format!("Manim strokes are centred; expanded with kurbo, default cap {def_cap}, join {def_join}, miter limit {miter} (per-item overrides from the capture), width = Cairo line width in canvas px at 1080p"),
    });
    meta["capture"] = json!({
        "manim_version": cap.get("manim_version"),
        "video": cap.get("video"),
        "scene_file": cap.get("scene_file"),
        "scene_class": cap.get("scene_class"),
        "frame_window": cap.get("frame_window"),
        "notes": cap.get("notes"),
    });
    meta["sources"] = json!([
        {"name": format!("owner's Manim CE video '{}' (scene {} in {})", cap["video"].as_str().unwrap_or("?"), cap["scene_class"].as_str().unwrap_or("?"), cap["scene_file"].as_str().unwrap_or("?")), "licence": "owner's own material (private reference set ~/.local/share/palladion-manim-ref)"},
        {"name": "glyph outlines from Manim's TeX pipeline (TeX Live, Computer Modern via dvisvgm)", "licence": "Knuth/AMS Computer Modern fonts (free licences, SIL OFL for the AMS Type 1 versions)"},
    ]);
    crate::finish(&dl, out_name, meta);
}
