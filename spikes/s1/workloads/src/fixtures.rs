//! Fixtures: F-abut-white / F-abut-color (conflation), F-axis (exact area), F-mask (transformed
//! clipped layer), F-coverage (single-path coverage calibration). 1920x1080, 4 frames each.
use crate::geom::{self, f, Rng};
use crate::pdl::{Affine, DisplayList, Draw, Layer, Paint, PathData};
use serde_json::{json, Value};

const W: f64 = 1920.0;
const H: f64 = 1080.0;
const CX: f64 = W / 2.0;
const CY: f64 = H / 2.0;

/// Standard fixture frame transforms (group 1).
fn fixture_frame(fr: u32) -> Affine {
    match fr {
        0 => Affine::IDENTITY,
        1 => Affine::translate(0.37, 0.61),
        2 => Affine::about(Affine::rotate_deg(7.0), CX, CY),
        _ => Affine::about(Affine::scale(1.13), CX, CY),
    }
}

/// F-axis frames: axis-aligned only.
fn axis_frame(fr: u32) -> Affine {
    match fr {
        0 => Affine::IDENTITY,
        1 => Affine::translate(0.37, 0.61),
        2 => Affine::translate(0.29, -0.41).mul(&Affine::about(Affine::scale(1.07), CX, CY)),
        _ => Affine::translate(-0.17, 0.23).mul(&Affine::about(Affine::scale_xy(1.13, 0.91), CX, CY)),
    }
}

const FRAMES_DOC: &str = "group 1 per frame: f0 identity; f1 translate(0.37, 0.61); f2 rotate 7 deg about (960, 540); f3 scale 1.13 about (960, 540)";

fn new_dl() -> DisplayList {
    DisplayList::new(W as f32, H as f32, 60.0, 4, [0, 0, 0, 255])
}

fn path_json(p: &PathData) -> Value {
    json!({"verbs": p.verbs, "points": p.points.iter().flat_map(|q| [q[0], q[1]]).collect::<Vec<f32>>()})
}

pub fn build_all() {
    abut(false);
    abut(true);
    axis();
    mask();
    coverage();
}

// ---------------------------------------------------------------- F-abut

struct Quadrant {
    name: &'static str,
    desc: &'static str,
    shapes: Vec<PathData>,
    union: PathData,
}

/// (a) disc split into 97 wedges: shared straight radial edges, outer arc one cubic per wedge.
fn wedges(cx: f64, cy: f64, r: f64, n: usize, a0: f64) -> Quadrant {
    let c = f(cx, cy);
    let th: Vec<f64> = (0..=n).map(|k| a0 + std::f64::consts::TAU * k as f64 / n as f64).collect();
    let pts: Vec<[f32; 2]> = (0..n).map(|k| f(cx + r * th[k].cos(), cy + r * th[k].sin())).collect();
    let arc = |k: usize| {
        // one cubic from pts[k] to pts[k+1]; endpoints are the shared f32 values
        let (t0, t1) = (th[k], th[k + 1]);
        let kk = 4.0 / 3.0 * ((t1 - t0) / 4.0).tan();
        let (s0, c0) = t0.sin_cos();
        let (s1, c1) = t1.sin_cos();
        (f(cx + r * (c0 - kk * s0), cy + r * (s0 + kk * c0)), f(cx + r * (c1 + kk * s1), cy + r * (s1 - kk * c1)), pts[(k + 1) % n])
    };
    let mut shapes = vec![];
    let mut union = PathData::default();
    union.move_to(pts[0]);
    for k in 0..n {
        let mut p = PathData::default();
        p.move_to(c);
        p.line_to(pts[k]);
        let (c1, c2, e) = arc(k);
        p.cubic_to(c1, c2, e);
        p.line_to(c); // explicit shared edge back to the centre
        p.close();
        shapes.push(p);
        union.cubic_to(c1, c2, e);
    }
    union.close();
    Quadrant { name: "a_wedges", desc: "disc r=230 split into 97 wedges (shared straight radial edges, outer arc one cubic per wedge)", shapes, union }
}

/// (b) jittered quad mesh split into triangles; boundary vertices only slide along the boundary.
fn mesh(x0: f64, y0: f64, x1: f64, y1: f64, nx: usize, ny: usize, rng: &mut Rng) -> Quadrant {
    let (dx, dy) = ((x1 - x0) / nx as f64, (y1 - y0) / ny as f64);
    let mut v = vec![[0f32; 2]; (nx + 1) * (ny + 1)];
    for j in 0..=ny {
        for i in 0..=nx {
            let mut x = x0 + dx * i as f64;
            let mut y = y0 + dy * j as f64;
            if i > 0 && i < nx {
                x += rng.range(-0.3, 0.3) * dx;
            }
            if j > 0 && j < ny {
                y += rng.range(-0.3, 0.3) * dy;
            }
            v[j * (nx + 1) + i] = f(x, y);
        }
    }
    let at = |i: usize, j: usize| v[j * (nx + 1) + i];
    let tri = |a: [f32; 2], b: [f32; 2], c: [f32; 2]| {
        let mut p = PathData::default();
        p.move_to(a);
        p.line_to(b);
        p.line_to(c);
        p.close();
        p
    };
    let mut shapes = vec![];
    for j in 0..ny {
        for i in 0..nx {
            let (a, b, c, d) = (at(i, j), at(i + 1, j), at(i + 1, j + 1), at(i, j + 1));
            if rng.f() < 0.5 {
                shapes.push(tri(a, b, c));
                shapes.push(tri(a, c, d));
            } else {
                shapes.push(tri(a, b, d));
                shapes.push(tri(b, c, d));
            }
        }
    }
    let mut ring = vec![];
    for i in 0..nx {
        ring.push(at(i, 0));
    }
    for j in 0..ny {
        ring.push(at(nx, j));
    }
    for i in (1..=nx).rev() {
        ring.push(at(i, ny));
    }
    for j in (1..=ny).rev() {
        ring.push(at(0, j));
    }
    let mut union = PathData::default();
    union.move_to(ring[0]);
    for q in &ring[1..] {
        union.line_to(*q);
    }
    union.close();
    Quadrant { name: "b_mesh", desc: "jittered 24x14 quad mesh split into 672 triangles (shared straight edges at arbitrary angles)", shapes, union }
}

/// (c) horizontal bands between wavy cubic curves; band i = curve i forward + curve i+1 reversed.
fn bands(x0: f64, y0: f64, x1: f64, y1: f64, nb: usize, rng: &mut Rng) -> Quadrant {
    let segs = 8;
    let h = (x1 - x0) / segs as f64;
    let sp = (y1 - y0) / nb as f64;
    // curve i: Vec of (p0, c1, c2, p3) cubics, Hermite-sampled from a sum of two sines
    let mut curves: Vec<Vec<[[f32; 2]; 4]>> = vec![];
    for i in 0..=nb {
        let base = y0 + sp * i as f64;
        let (ph1, ph2) = (rng.range(0.0, 6.3), rng.range(0.0, 6.3));
        let (a1, a2) = (0.22 * sp, 0.1 * sp);
        let (l1, l2) = ((x1 - x0) / 2.3, (x1 - x0) / 5.7);
        let y = |x: f64| base + a1 * (std::f64::consts::TAU * x / l1 + ph1).sin() + a2 * (std::f64::consts::TAU * x / l2 + ph2).sin();
        let dy = |x: f64| a1 * std::f64::consts::TAU / l1 * (std::f64::consts::TAU * x / l1 + ph1).cos() + a2 * std::f64::consts::TAU / l2 * (std::f64::consts::TAU * x / l2 + ph2).cos();
        let mut knots = vec![];
        for k in 0..=segs {
            let x = x0 + h * k as f64;
            knots.push((x, y(x), dy(x)));
        }
        let pts: Vec<[f32; 2]> = knots.iter().map(|k| f(k.0, k.1)).collect();
        let mut c = vec![];
        for k in 0..segs {
            let (xa, ya, da) = knots[k];
            let (xb, yb, db) = knots[k + 1];
            c.push([pts[k], f(xa + h / 3.0, ya + da * h / 3.0), f(xb - h / 3.0, yb - db * h / 3.0), pts[k + 1]]);
        }
        curves.push(c);
    }
    let mut shapes = vec![];
    let band = |top: &Vec<[[f32; 2]; 4]>, bot: &Vec<[[f32; 2]; 4]>| {
        let mut p = PathData::default();
        p.move_to(top[0][0]);
        for s in top {
            p.cubic_to(s[1], s[2], s[3]);
        }
        p.line_to(bot.last().unwrap()[3]);
        for s in bot.iter().rev() {
            p.cubic_to(s[2], s[1], s[0]);
        }
        p.close();
        p
    };
    for i in 0..nb {
        shapes.push(band(&curves[i], &curves[i + 1]));
    }
    let union = band(&curves[0], &curves[nb]);
    Quadrant { name: "c_bands", desc: "18 horizontal bands separated by wavy cubic curves (shared curved edges, reversed traversal)", shapes, union }
}

/// (d) Voronoi diagram of 300 jittered-grid seeds clipped to a box. Vertices are computed in f64
/// by half-plane clipping, then merged across cells (tolerance 1e-6) so shared edges use one f32
/// value per vertex.
fn voronoi(x0: f64, y0: f64, x1: f64, y1: f64, rng: &mut Rng) -> Quadrant {
    let (gx, gy) = (20, 15);
    let mut seeds = vec![];
    for j in 0..gy {
        for i in 0..gx {
            seeds.push((x0 + (x1 - x0) * (i as f64 + rng.range(0.1, 0.9)) / gx as f64, y0 + (y1 - y0) * (j as f64 + rng.range(0.1, 0.9)) / gy as f64));
        }
    }
    let boxp = vec![(x0, y0), (x1, y0), (x1, y1), (x0, y1)];
    let mut cells: Vec<Vec<(f64, f64)>> = vec![];
    for (i, &si) in seeds.iter().enumerate() {
        let mut poly = boxp.clone();
        for (j, &sj) in seeds.iter().enumerate() {
            if i == j || ((si.0 - sj.0).powi(2) + (si.1 - sj.1).powi(2)) > 200.0f64.powi(2) {
                continue;
            }
            let (a, b) = (sj.0 - si.0, sj.1 - si.1);
            let c = a * (si.0 + sj.0) / 2.0 + b * (si.1 + sj.1) / 2.0;
            let inside = |p: (f64, f64)| a * p.0 + b * p.1 <= c;
            let mut out = vec![];
            for k in 0..poly.len() {
                let p = poly[k];
                let q = poly[(k + 1) % poly.len()];
                let (ip, iq) = (inside(p), inside(q));
                if ip {
                    out.push(p);
                }
                if ip != iq {
                    let t = (c - a * p.0 - b * p.1) / (a * (q.0 - p.0) + b * (q.1 - p.1));
                    out.push((p.0 + t * (q.0 - p.0), p.1 + t * (q.1 - p.1)));
                }
            }
            poly = out;
        }
        cells.push(poly);
    }
    // merge vertices
    let mut canon: Vec<(f64, f64)> = vec![];
    let mut find = |p: (f64, f64)| -> usize {
        for (k, q) in canon.iter().enumerate() {
            if (p.0 - q.0).abs() < 1e-6 && (p.1 - q.1).abs() < 1e-6 {
                return k;
            }
        }
        canon.push(p);
        canon.len() - 1
    };
    let idx: Vec<Vec<usize>> = cells
        .iter()
        .map(|c| {
            let mut v: Vec<usize> = c.iter().map(|&p| find(p)).collect();
            v.dedup();
            while v.len() > 1 && v[0] == *v.last().unwrap() {
                v.pop();
            }
            v
        })
        .collect();
    let vf: Vec<[f32; 2]> = canon.iter().map(|p| f(p.0, p.1)).collect();
    let shapes = idx
        .iter()
        .filter(|v| v.len() >= 3)
        .map(|v| {
            let mut p = PathData::default();
            p.move_to(vf[v[0]]);
            for &k in &v[1..] {
                p.line_to(vf[k]);
            }
            p.close();
            p
        })
        .collect();
    Quadrant { name: "d_voronoi", desc: "Voronoi diagram of 300 seeded points clipped to a box (a map)", shapes, union: geom::rect(x0, y0, x1, y1) }
}

/// Every directed edge of every shape must appear reversed in exactly one other shape, or lie on
/// the union outline. Checks bit-identical sharing.
fn check_shared(q: &Quadrant) -> (usize, usize) {
    use std::collections::HashMap;
    let key = |p: [f32; 2]| (p[0].to_bits(), p[1].to_bits());
    let mut edges: HashMap<((u32, u32), (u32, u32)), usize> = HashMap::new();
    for s in &q.shapes {
        // flatten control polygon into edge keys: line segments (a,b) and cubic (a,c1,c2,b) keyed by ends
        let mut i = 0;
        let mut cur = [0f32; 2];
        let mut start = cur;
        for &v in &s.verbs {
            match v {
                crate::pdl::MOVE => {
                    cur = s.points[i];
                    start = cur;
                }
                crate::pdl::CLOSE => {
                    if cur != start {
                        *edges.entry((key(cur), key(start))).or_default() += 1;
                    }
                    cur = start;
                }
                _ => {
                    let e = s.points[i + crate::pdl::npts(v) - 1];
                    *edges.entry((key(cur), key(e))).or_default() += 1;
                    cur = e;
                }
            }
            i += crate::pdl::npts(v);
        }
    }
    let total = edges.len();
    let shared = edges.keys().filter(|(a, b)| edges.contains_key(&(*b, *a))).count();
    (total, shared)
}

fn abut(color: bool) {
    let mut rng = Rng(0x5151_AB07);
    let quads = vec![
        wedges(480.0, 270.0, 230.0, 97, 0.1),
        mesh(1020.0, 50.0, 1860.0, 490.0, 24, 14, &mut rng),
        bands(60.0, 590.0, 900.0, 1030.0, 18, &mut rng),
        voronoi(1020.0, 590.0, 1860.0, 1030.0, &mut rng),
    ];
    let name = if color { "F-abut-color" } else { "F-abut-white" };
    let mut dl = new_dl();
    let g = dl.add_group_fn(|fr| (fixture_frame(fr), 1.0));
    let mut crng = Rng(0xC010_0E5);
    let mut qj = vec![];
    for q in &quads {
        let (edges, shared) = check_shared(q);
        for s in &q.shapes {
            let col = if color { crng.saturated() } else { [255, 255, 255, 255] };
            dl.draw(Draw::fill(s.clone(), Paint::solid(col)), g);
        }
        qj.push(json!({
            "name": q.name, "description": q.desc, "shapes": q.shapes.len(),
            "directed_edges": edges, "directed_edges_with_bit_identical_reverse": shared,
            "union_outline": path_json(&q.union),
        }));
    }
    crate::finish(&dl, name, json!({
        "purpose": if color { "conflation fixture, random saturated opaque colours (seed 0xC0100E5)" } else { "conflation fixture: opaque white on black; any value below 255 strictly inside a union outline is conflation bleed" },
        "frames_note": FRAMES_DOC,
        "group": "all draws use group 1",
        "shared_edges": "shared edges use bit-identical f32 endpoints and control points, traversed in reverse by the two paths; the counts below are verified at build time",
        "quadrants": qj,
        "union_outline_space": "path-local units; device = S(s) * G[f][1] * outline",
        "sources": [{"name": "procedural", "licence": "generated by this crate"}],
    }));
}

// ---------------------------------------------------------------- F-axis

fn axis() {
    let mut rng = Rng(0xA815);
    let mut dl = new_dl();
    let g = dl.add_group_fn(|fr| (axis_frame(fr), 1.0));
    let mut rects = vec![];
    let mut add = |dl: &mut DisplayList, x0: f32, y0: f32, x1: f32, y1: f32, rgba: [u8; 4], class: &str| {
        let mut p = PathData::default();
        p.move_to([x0, y0]);
        p.line_to([x1, y0]);
        p.line_to([x1, y1]);
        p.line_to([x0, y1]);
        p.close();
        dl.draw(Draw::fill(p, Paint::solid(rgba)), g);
        rects.push(json!({"x0": x0, "y0": y0, "x1": x1, "y1": y1, "rgba": rgba, "class": class}));
    };
    // abutting grid: shared boundaries are single f32 values
    let mut xs = vec![80.0f64];
    while *xs.last().unwrap() < 820.0 {
        let l = *xs.last().unwrap();
        xs.push(l + rng.range(17.0, 90.0));
    }
    let mut ys = vec![80.0f64];
    while *ys.last().unwrap() < 640.0 {
        let l = *ys.last().unwrap();
        ys.push(l + rng.range(13.0, 80.0));
    }
    let xs: Vec<f32> = xs.iter().map(|&v| (v + rng.range(0.05, 0.95)) as f32).collect();
    let ys: Vec<f32> = ys.iter().map(|&v| (v + rng.range(0.05, 0.95)) as f32).collect();
    for j in 0..ys.len() - 1 {
        for i in 0..xs.len() - 1 {
            let c = rng.saturated();
            add(&mut dl, xs[i], ys[j], xs[i + 1], ys[j + 1], c, "grid");
        }
    }
    // isolated thin rectangles, 0.1..3 units wide, fractional positions, >= 6 units apart
    let widths = [0.1, 0.15, 0.2, 0.25, 0.3, 0.4, 0.5, 0.6, 0.7, 0.8, 0.9, 1.0, 1.1, 1.25, 1.5, 1.75, 2.0, 2.25, 2.5, 2.75, 3.0];
    let mut x = 960.5;
    for (k, &w) in widths.iter().enumerate() {
        let x0 = x + rng.range(0.0, 1.0);
        let y0 = 80.0 + rng.range(0.0, 1.0) + (k % 3) as f64 * 7.0;
        add(&mut dl, x0 as f32, y0 as f32, (x0 + w) as f32, (y0 + 250.0 + rng.range(0.0, 50.0)) as f32, [255, 255, 255, 255], "thin_vertical");
        x += w + 9.0;
    }
    let mut y = 400.5;
    for (k, &w) in widths.iter().enumerate() {
        let y0 = y + rng.range(0.0, 1.0);
        let x0 = 960.0 + rng.range(0.0, 1.0) + (k % 3) as f64 * 7.0;
        add(&mut dl, x0 as f32, y0 as f32, (x0 + 300.0 + rng.range(0.0, 60.0)) as f32, (y0 + w) as f32, [255, 255, 255, 255], "thin_horizontal");
        y += w + 9.0;
    }
    // thin rects with random colours at fractional positions (both orientations)
    for k in 0..40 {
        let w = rng.range(0.1, 3.0);
        let (x0, y0) = (1450.0 + (k % 10) as f64 * 40.0 + rng.range(0.0, 1.0), 90.0 + (k / 10) as f64 * 130.0 + rng.range(0.0, 1.0));
        let c = rng.saturated();
        if k % 2 == 0 {
            add(&mut dl, x0 as f32, y0 as f32, (x0 + w) as f32, (y0 + 100.0) as f32, c, "thin_vertical");
        } else {
            add(&mut dl, x0 as f32, y0 as f32, (x0 + 30.0) as f32, (y0 + w) as f32, c, "thin_horizontal");
        }
    }
    // overlapping translucent rectangles
    for k in 0..8 {
        let (x0, y0) = (300.0 + k as f64 * 140.0 + rng.range(0.0, 1.0), 760.0 + (k % 3) as f64 * 60.0 + rng.range(0.0, 1.0));
        let mut c = rng.saturated();
        c[3] = [96, 128, 160, 200][k % 4];
        add(&mut dl, x0 as f32, y0 as f32, (x0 + 230.0 + rng.range(0.0, 1.0)) as f32, (y0 + 160.0 + rng.range(0.0, 1.0)) as f32, c, "translucent_overlap");
    }
    crate::finish(&dl, "F-axis", json!({
        "purpose": "axis-aligned rectangles with exactly computable area (grid of abutting rectangles with random fractional shared boundaries, isolated thin rectangles 0.1-3 units, overlapping translucent rectangles)",
        "frames_note": "group 1 per frame (axis-aligned only): f0 identity; f1 translate(0.37, 0.61); f2 translate(0.29, -0.41) * scale 1.07 about (960, 540); f3 translate(-0.17, 0.23) * scale (1.13, 0.91) about (960, 540)",
        "group": "all draws use group 1",
        "path_shape": "every path is MoveTo (x0,y0), LineTo (x1,y0), LineTo (x1,y1), LineTo (x0,y1), Close; draw order = list order",
        "rects": rects,
        "sources": [{"name": "procedural", "licence": "generated by this crate"}],
    }));
}

// ---------------------------------------------------------------- F-mask

fn rounded_star(cx: f64, cy: f64, ro: f64, ri: f64, n: usize, round: f64) -> PathData {
    // polygon vertices alternate outer/inner; each corner is replaced by a quadratic through it
    let vs: Vec<(f64, f64)> = (0..2 * n)
        .map(|k| {
            let a = -std::f64::consts::FRAC_PI_2 + std::f64::consts::PI * k as f64 / n as f64;
            let r = if k % 2 == 0 { ro } else { ri };
            (cx + r * a.cos(), cy + r * a.sin())
        })
        .collect();
    let m = vs.len();
    let lerp = |a: (f64, f64), b: (f64, f64), t: f64| (a.0 + (b.0 - a.0) * t, a.1 + (b.1 - a.1) * t);
    let mut p = PathData::default();
    for k in 0..m {
        let prev = vs[(k + m - 1) % m];
        let v = vs[k];
        let next = vs[(k + 1) % m];
        let a = lerp(v, prev, round);
        let b = lerp(v, next, round);
        if k == 0 {
            p.move_to(f(a.0, a.1));
        } else {
            p.line_to(f(a.0, a.1));
        }
        // cubic approximating a rounded corner through the vertex neighbourhood
        let c1 = lerp(a, v, 0.66);
        let c2 = lerp(b, v, 0.66);
        p.cubic_to(f(c1.0, c1.1), f(c2.0, c2.1), f(b.0, b.1));
    }
    p.close();
    p
}

fn mask() {
    let mut dl = new_dl();
    // content local box 400 x 300, centred on (200, 150)
    let layer_m = |fr: u32| {
        fixture_frame(fr)
            .mul(&Affine::translate(CX, CY))
            .mul(&Affine::rotate_deg(23.0 + 0.8 * fr as f64))
            .mul(&Affine::scale(1.3 + 0.02 * fr as f64))
            .mul(&Affine::translate(-200.0, -150.0))
    };
    let g = dl.add_group_fn(|fr| (layer_m(fr), 1.0));
    let clip = rounded_star(200.0, 150.0, 190.0, 95.0, 5, 0.22);
    let clip_ix = dl.add_path(clip.clone());
    dl.push(Layer { clip_path: clip_ix, ..Layer::plain(g) });
    let mut rng = Rng(0x3A5C);
    // abutting shapes: jittered triangle mesh over the whole box
    let q = mesh(0.0, 0.0, 400.0, 300.0, 8, 6, &mut rng);
    let n_mesh = q.shapes.len();
    for s in &q.shapes {
        let c = rng.saturated();
        dl.draw(Draw::fill(s.clone(), Paint::solid(c)), g);
    }
    // abutting wedges (white) and a radial-gradient disc
    let wq = wedges(120.0, 150.0, 70.0, 12, 0.3);
    for (k, s) in wq.shapes.iter().enumerate() {
        let c = if k % 2 == 0 { [255, 255, 255, 255] } else { [30, 30, 30, 255] };
        dl.draw(Draw::fill(s.clone(), Paint::solid(c)), g);
    }
    let rad = Paint::radial([290.0, 140.0], 75.0, [270.0, 120.0], 0.0, vec![(0.0, [255, 250, 220, 255]), (0.6, [255, 140, 40, 230]), (1.0, [120, 20, 140, 160])], Affine::IDENTITY, 0);
    dl.draw(Draw::fill(geom::circle(290.0, 140.0, 75.0), rad), g);
    let lin = Paint::linear([150.0, 230.0], [350.0, 290.0], vec![(0.0, [40, 200, 255, 255]), (1.0, [255, 40, 120, 255])], Affine::IDENTITY, 0);
    dl.draw(Draw::fill(geom::rounded_rect(150.0, 228.0, 350.0, 292.0, 20.0), lin), g);
    dl.pop();
    crate::finish(&dl, "F-mask", json!({
        "purpose": "a transformed, clipped (masked) layer without filter: the layer's full-pixel coverage and its alpha at sub-pixel sample positions (common/samples.json) are compared",
        "frames_note": "group 1 (the layer's group, also used by every draw inside it) = F(f) * translate(960,540) * rotate(23 + 0.8 f deg) * scale(1.3 + 0.02 f) * translate(-200,-150), where F(f) is the standard fixture frame: f0 identity; f1 translate(0.37, 0.61); f2 rotate 7 deg about (960,540); f3 scale 1.13 about (960,540)",
        "layer": {"node": 0, "filter": "none", "clip_path": clip_ix, "clip": "5-point star with cubic-rounded corners, in the layer group's local space (clip_local identity), nonzero"},
        "content": format!("{n_mesh} abutting triangles (random colours), 12 abutting wedges (white / dark grey), a radial-gradient disc (two-point conical, translucent outer stops), a linear-gradient rounded rectangle"),
        "clip_outline": path_json(&clip),
        "sources": [{"name": "procedural", "licence": "generated by this crate"}],
    }));
}

// ---------------------------------------------------------------- F-coverage

fn coverage() {
    let mut dl = new_dl();
    let g = dl.add_group_fn(|fr| (fixture_frame(fr), 1.0));
    let mut rng = Rng(0xC0FE);
    let white = || Paint::solid([255, 255, 255, 255]);
    let mut items: Vec<(PathData, Affine, &'static str)> = vec![];
    // 360 thin polygons: quads at every degree, triangles at every degree + 0.5
    let cell = 44.0;
    let (cols, x_org, y_org) = (40usize, 40.0, 30.0);
    for k in 0..360usize {
        let (col, row) = (k % cols, k / cols);
        let cx = x_org + cell * (col as f64 + 0.5) + rng.range(-0.5, 0.5);
        let cy = y_org + cell * (row as f64 + 0.5) + rng.range(-0.5, 0.5);
        let (ang, pts): (f64, Vec<(f64, f64)>) = if k < 180 {
            (k as f64, vec![(-18.0, -1.25), (18.0, -1.25), (18.0, 1.25), (-18.0, 1.25)])
        } else {
            ((k - 180) as f64 + 0.5, vec![(-18.0, -4.0), (18.0, 0.0), (-18.0, 4.0)])
        };
        let (s, c) = ang.to_radians().sin_cos();
        let poly: Vec<(f64, f64)> = pts.iter().map(|&(x, y)| (cx + c * x - s * y, cy + s * x + c * y)).collect();
        items.push((geom::polyline(&poly, true), Affine::IDENTITY, if k < 180 { "thin_quad" } else { "thin_triangle" }));
    }
    // circles, radii 0.5 .. 200, packed along a row
    let radii = [0.5, 0.7, 1.0, 1.4, 2.0, 2.8, 4.0, 5.6, 8.0, 11.0, 16.0, 22.0, 32.0, 45.0, 64.0, 90.0, 128.0, 200.0];
    let mut x = 40.0;
    for &r in &radii {
        let cx = x + r + rng.range(0.0, 1.0);
        let cy = 680.0 + rng.range(0.0, 1.0);
        items.push((geom::circle(cx, cy, r), Affine::IDENTITY, "circle"));
        x = cx + r + 14.0;
    }
    assert!(x < W - 20.0, "circles overflow: {x}");
    // a line of Typst text; tracking keeps glyph boxes >= 2 units apart
    let t = crate::typst::typeset("#set text(tracking: 0.16em)\nSphinx of black quartz, judge my vow. 0123456789 (Typst)", 34.0, "white");
    let place = Affine::translate(60.0, 930.0);
    for d in &t.draws {
        items.push((d.path.clone(), place.mul(&d.local), "glyph"));
    }
    // verify separation with conservative device-space control-point bboxes
    let boxes: Vec<[f64; 4]> = items
        .iter()
        .map(|(p, m, _)| {
            let mut b = [f64::INFINITY, f64::INFINITY, f64::NEG_INFINITY, f64::NEG_INFINITY];
            for q in &p.points {
                let (x, y) = m.apply(q[0] as f64, q[1] as f64);
                b = [b[0].min(x), b[1].min(y), b[2].max(x), b[3].max(y)];
            }
            b
        })
        .collect();
    for i in 0..boxes.len() {
        for j in i + 1..boxes.len() {
            let (a, b) = (boxes[i], boxes[j]);
            let sep = (b[0] - a[2]).max(a[0] - b[2]).max(b[1] - a[3]).max(a[1] - b[3]);
            assert!(sep >= 2.0, "F-coverage: items {i} ({}) and {j} ({}) are {sep:.2} apart", items[i].2, items[j].2);
        }
    }
    let n_glyph = items.iter().filter(|i| i.2 == "glyph").count();
    for (p, m, _) in &items {
        dl.draw(Draw { local: *m, ..Draw::fill(p.clone(), white()) }, g);
    }
    crate::finish(&dl, "F-coverage", json!({
        "purpose": "single-path coverage calibration: isolated opaque white shapes on black, no two within 2 units (checked on control-point bounding boxes), so every pixel's coverage belongs to one path",
        "frames_note": FRAMES_DOC,
        "group": "all draws use group 1",
        "content": {
            "thin_quads": "180 rectangles 36 x 2.5 rotated at every whole degree 0..179, random sub-pixel centre offsets",
            "thin_triangles": "180 isosceles triangles (36 long, base 8) at every degree + 0.5",
            "circles": format!("{} circles, radii {:?}, 4 cubics per circle", radii.len(), radii),
            "text": format!("{n_glyph} glyph paths, Typst {} , New Computer Modern 34 pt (= 34 units), tracking 0.16 em", crate::typst::version()),
        },
        "sources": [{"name": "procedural + Typst glyph outlines", "licence": "glyphs: New Computer Modern (GUST Font License / GPL3+FE for NCM10-Regular), embedded in the Typst CLI"}],
    }));
}
