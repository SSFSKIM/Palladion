//! W-illus: a heavy Kurzgesagt-style illustrated scene, 1920x1080, 60 frames at 60 fps, ~10^4
//! paths and 50 filtered layers. Art: Microsoft Fluent Emoji "Color" SVGs (MIT) and the public-
//! domain Wikimedia BlankMap-World, imported through usvg; procedural sky, hills and stars.
use crate::geom::{self, f, hex, Rng, StrokeStyle};
use crate::pdl::{Affine, DisplayList, Draw, Layer, Paint, PathData};
use crate::svgimp::{self, Drops};
use serde_json::json;
use std::collections::BTreeMap;
use std::path::PathBuf;

const FRAMES: u32 = 60;
const FLUENT_COMMIT: &str = "1ffb34c752ecf5d402f04cfb4b392c77f57c54bc";

struct Lib {
    dir: PathBuf,
    cache: BTreeMap<String, (Vec<Draw>, Drops)>,
    used: BTreeMap<String, usize>,
}

impl Lib {
    fn get(&mut self, name: &str) -> Vec<Draw> {
        if !self.cache.contains_key(name) {
            let s = svgimp::load(&self.dir.join(format!("{name}_color.svg")));
            assert!((s.width - 32.0).abs() < 2.0, "{name}: unexpected size");
            self.cache.insert(name.to_string(), (s.draws, s.drops));
        }
        *self.used.entry(name.to_string()).or_default() += 1;
        self.cache[name].0.clone()
    }
}

/// Parallax group: depth d in (0, 1]; the camera pans left->right and creeps in.
fn parallax(dl: &mut DisplayList, d: f64, bob: f64) -> u32 {
    dl.add_group_fn(|fr| {
        let t = fr as f64 / (FRAMES - 1) as f64;
        let tx = -90.0 * d * t;
        let ty = bob * (std::f64::consts::TAU * t).sin();
        let s = 1.0 + 0.035 * d * t;
        (Affine::translate(tx, ty).mul(&Affine::about(Affine::scale(s), 960.0, 700.0)), 1.0)
    })
}

/// Place an emoji (32x32 art, anchored at bottom centre) at (x, y) with height 32*k.
fn emoji(dl: &mut DisplayList, lib: &mut Lib, name: &str, x: f64, y: f64, k: f64, flip: bool, g: u32) -> usize {
    let m = Affine::translate(x, y).mul(&Affine::scale_xy(if flip { -k } else { k }, k)).mul(&Affine::translate(-16.0, -32.0));
    let ds = lib.get(name);
    let n = ds.len();
    for d in ds {
        dl.draw(Draw { local: m.mul(&d.local), ..d }, g);
    }
    n
}

struct Hill {
    base: f64,
    a: [f64; 3],
    l: [f64; 3],
    ph: [f64; 3],
}
impl Hill {
    fn y(&self, x: f64) -> f64 {
        self.base + (0..3).map(|i| self.a[i] * (std::f64::consts::TAU * x / self.l[i] + self.ph[i]).sin()).sum::<f64>()
    }
    fn dy(&self, x: f64) -> f64 {
        (0..3).map(|i| self.a[i] * std::f64::consts::TAU / self.l[i] * (std::f64::consts::TAU * x / self.l[i] + self.ph[i]).cos()).sum::<f64>()
    }
    fn path(&self, x0: f64, x1: f64, bottom: f64) -> PathData {
        let n = 16;
        let h = (x1 - x0) / n as f64;
        let mut p = PathData::default();
        p.move_to(f(x0, bottom));
        p.line_to(f(x0, self.y(x0)));
        for k in 0..n {
            let (xa, xb) = (x0 + h * k as f64, x0 + h * (k + 1) as f64);
            p.cubic_to(f(xa + h / 3.0, self.y(xa) + self.dy(xa) * h / 3.0), f(xb - h / 3.0, self.y(xb) - self.dy(xb) * h / 3.0), f(xb, self.y(xb)));
        }
        p.line_to(f(x1, bottom));
        p.close();
        p
    }
}

fn vgrad(y0: f64, y1: f64, stops: &[(f32, &str)]) -> Paint {
    Paint::linear(f(0.0, y0), f(0.0, y1), stops.iter().map(|(o, c)| (*o, hex(c))).collect(), Affine::IDENTITY, 0)
}

fn sparkle(cx: f64, cy: f64, r: f64) -> PathData {
    // four-point star with concave cubic sides
    let mut p = PathData::default();
    let pts = [(0.0, -r), (r, 0.0), (0.0, r), (-r, 0.0)];
    p.move_to(f(cx + pts[0].0, cy + pts[0].1));
    for i in 0..4 {
        let a = pts[i];
        let b = pts[(i + 1) % 4];
        p.cubic_to(f(cx + a.0 * 0.25, cy + a.1 * 0.25), f(cx + b.0 * 0.25, cy + b.1 * 0.25), f(cx + b.0, cy + b.1));
    }
    p.close();
    p
}

pub fn build() {
    let src = crate::sources_dir();
    let mut lib = Lib { dir: src.join("fluentui-emoji/svg"), cache: BTreeMap::new(), used: BTreeMap::new() };
    let mut dl = DisplayList::new(1920.0, 1080.0, 60.0, FRAMES, [11, 16, 51, 255]);
    let mut rng = Rng(0x111_0057);
    let shadow = |g: u32| Layer::shadow(g, 4.0, 3.0, 6.0, [8, 6, 40, 110]);
    let mut layer_log: Vec<serde_json::Value> = vec![];

    // ---------------- sky (no layer)
    let g_sky = parallax(&mut dl, 0.03, 0.0);
    dl.draw(
        Draw::fill(
            geom::rect(-120.0, -120.0, 2040.0, 1200.0),
            vgrad(-120.0, 1000.0, &[(0.0, "#0B1033"), (0.42, "#2A1B5C"), (0.72, "#8E3B82"), (0.88, "#E0607E"), (1.0, "#F9A66C")]),
        ),
        g_sky,
    );

    // ---------------- stars with a glow (drop shadow at zero offset)
    let g_stars = parallax(&mut dl, 0.05, 0.0);
    dl.push(Layer::shadow(g_stars, 3.0, 0.0, 0.0, [190, 210, 255, 200]));
    for _ in 0..240 {
        let (x, y) = (rng.range(-80.0, 2000.0), rng.range(0.0, 1.0f64).powf(1.6) * 640.0);
        let r = rng.range(0.6, 2.4);
        let a = (rng.range(0.45, 1.0) * 255.0) as u8;
        dl.draw(Draw::fill(geom::circle(x, y, r), Paint::solid([255, 255, 255, a])), g_stars);
    }
    for _ in 0..14 {
        let (x, y) = (rng.range(0.0, 1920.0), rng.range(20.0, 520.0));
        dl.draw(Draw::fill(sparkle(x, y, rng.range(6.0, 13.0)), Paint::solid(hex("#FFF4C9"))), g_stars);
    }
    dl.pop();
    layer_log.push(json!({"layer": "stars", "filter": "drop shadow (glow, zero offset)"}));

    // ---------------- sun with glow
    let g_sun = parallax(&mut dl, 0.06, 0.0);
    let (sx, sy) = (1520.0, 300.0);
    dl.push(Layer::blur(g_sun, 38.0));
    dl.draw(Draw { opacity: 0.8, ..Draw::fill(geom::circle(sx, sy, 170.0), Paint::solid(hex("#FFB36B"))) }, g_sun);
    dl.pop();
    layer_log.push(json!({"layer": "sun glow", "filter": "blur 38"}));
    dl.draw(
        Draw::fill(
            geom::circle(sx, sy, 105.0),
            Paint::radial(f(sx, sy), 105.0, f(sx - 30.0, sy - 30.0), 0.0, vec![(0.0, hex("#FFFBEA")), (0.55, hex("#FFD27A")), (1.0, hex("#FF8C4A"))], Affine::IDENTITY, 0),
        ),
        g_sun,
    );

    // ---------------- globe: atmosphere glow, then shadow layer > clipped map layer
    let g_globe = parallax(&mut dl, 0.10, 4.0);
    let (gx, gy, gr) = (430.0, 345.0, 265.0);
    dl.push(Layer::blur(g_globe, 26.0));
    dl.draw(Draw { opacity: 0.85, ..Draw::fill(geom::circle(gx, gy, gr + 22.0), Paint::solid(hex("#6FD6FF"))) }, g_globe);
    dl.pop();
    layer_log.push(json!({"layer": "globe atmosphere", "filter": "blur 26"}));
    dl.push(Layer::shadow(g_globe, 14.0, 10.0, 16.0, [5, 4, 30, 150]));
    let clip = dl.add_path(geom::circle(gx, gy, gr));
    dl.push(Layer { clip_path: clip, ..Layer::plain(g_globe) });
    dl.draw(
        Draw::fill(
            geom::circle(gx, gy, gr + 2.0),
            Paint::radial(f(gx, gy), gr as f32, f(gx - 90.0, gy - 110.0), 0.0, vec![(0.0, hex("#5CC8FF")), (0.7, hex("#2C7BD6")), (1.0, hex("#1A3F8F"))], Affine::IDENTITY, 0),
        ),
        g_globe,
    );
    let map = svgimp::load(&src.join("blankmap-world/BlankMap-World.svg"));
    let map_m = Affine::translate(gx, gy).mul(&Affine::scale(0.56)).mul(&Affine::translate(-1440.0, -520.0));
    let land = ["#7ED67B", "#5DBB63", "#A4DE6C", "#C9D86A", "#E6C46A", "#D9A45B", "#4FAE7A"];
    let (mut map_fill, mut map_stroke, mut map_skipped, mut ocean_skipped) = (0, 0, 0, 0);
    let mut mrng = Rng(0x3A9);
    for d in map.draws {
        let bb = d.path.bbox();
        if d.opacity <= 0.0 {
            map_skipped += 1;
            continue;
        }
        if bb[2] - bb[0] > 2500.0 && bb[3] - bb[1] > 1000.0 {
            ocean_skipped += 1; // the map's own ocean outline; the globe has its own ocean
            continue;
        }
        let paint = if d.stroke_width.is_some() {
            map_stroke += 1;
            Paint::solid([255, 255, 255, 150])
        } else {
            map_fill += 1;
            Paint::solid(hex(land[mrng.below(land.len())]))
        };
        dl.draw(Draw { local: map_m.mul(&d.local), paint, ..d }, g_globe);
    }
    // sphere shading on top of the map (inside the clip)
    dl.draw(
        Draw::fill(
            geom::circle(gx, gy, gr + 2.0),
            Paint::radial(f(gx, gy), gr as f32, f(gx - 100.0, gy - 120.0), 0.0, vec![(0.0, [255, 255, 255, 40]), (0.55, [20, 20, 60, 0]), (1.0, [10, 8, 40, 170])], Affine::IDENTITY, 0),
        ),
        g_globe,
    );
    dl.pop();
    dl.pop();
    layer_log.push(json!({"layer": "globe", "filter": "drop shadow", "nested": "clipped layer (circle) with ocean, world map, shading"}));

    // ---------------- sky clusters (clouds, flyers, space objects)
    let sky_sets: [&[&str]; 8] = [
        &["cloud", "cloud", "sun_behind_cloud"],
        &["ringed_planet", "comet", "glowing_star"],
        &["rocket", "satellite", "flying_saucer"],
        &["bird", "dove", "bird", "parrot"],
        &["airplane", "cloud", "helicopter"],
        &["crescent_moon", "glowing_star", "star", "star"],
        &["cloud", "rainbow", "cloud"],
        &["butterfly", "honeybee", "lady_beetle", "butterfly"],
    ];
    let sky_pos = [(760.0, 170.0), (1180.0, 120.0), (1820.0, 150.0), (980.0, 330.0), (1300.0, 470.0), (180.0, 680.0), (1700.0, 560.0), (650.0, 560.0)];
    for (i, set) in sky_sets.iter().enumerate() {
        let d = 0.12 + 0.03 * i as f64;
        let g = parallax(&mut dl, d, 6.0 + 2.0 * i as f64);
        let far_blur = i % 3 == 0;
        dl.push(if far_blur { Layer::blur(g, 1.5) } else { shadow(g) });
        let (cx, cy) = sky_pos[i];
        for (j, name) in set.iter().enumerate() {
            let k = rng.range(2.6, 4.2);
            emoji(&mut dl, &mut lib, name, cx + (j as f64 - 1.0) * 120.0 + rng.range(-20.0, 20.0), cy + rng.range(-40.0, 40.0), k, rng.f() < 0.3, g);
        }
        dl.pop();
        layer_log.push(json!({"layer": format!("sky cluster {i}"), "filter": if far_blur { "blur 1.5" } else { "drop shadow" }, "art": set}));
    }

    // ---------------- distant mountains + 4 hills, each followed by its clusters
    let hills = [
        Hill { base: 700.0, a: [55.0, 25.0, 9.0], l: [900.0, 410.0, 170.0], ph: [0.3, 1.1, 2.0] },
        Hill { base: 780.0, a: [40.0, 22.0, 7.0], l: [1100.0, 520.0, 210.0], ph: [2.1, 0.4, 1.3] },
        Hill { base: 870.0, a: [35.0, 18.0, 6.0], l: [1300.0, 600.0, 230.0], ph: [4.0, 2.2, 0.7] },
        Hill { base: 960.0, a: [30.0, 15.0, 6.0], l: [1500.0, 700.0, 260.0], ph: [1.0, 3.3, 2.5] },
        Hill { base: 1040.0, a: [25.0, 12.0, 5.0], l: [1700.0, 800.0, 300.0], ph: [5.1, 0.9, 1.9] },
    ];
    let hill_cols: [[&str; 3]; 5] = [
        ["#6C5B9E", "#4E3F7D", "#3A2E63"],
        ["#3E8E7E", "#2F6F67", "#24504F"],
        ["#58B368", "#3F9157", "#2E7044"],
        ["#79C267", "#5AA552", "#3F8040"],
        ["#9BD46A", "#78B954", "#558F3E"],
    ];
    let ground_sets: [&[&str]; 6] = [
        &["deciduous_tree", "evergreen_tree", "house", "evergreen_tree", "deciduous_tree"],
        &["palm_tree", "hut", "cactus", "rock", "palm_tree"],
        &["office_building", "houses", "factory", "classical_building"],
        &["rabbit", "deer", "fox", "herb", "mushroom"],
        &["tulip", "sunflower", "blossom", "seedling", "sheaf_of_rice", "tulip"],
        &["tent", "camping", "wood", "evergreen_tree", "snail"],
    ];
    let animals: &[&str] = &["elephant", "giraffe", "penguin", "turtle", "owl", "crab", "snail", "rabbit"];
    let clusters_per_hill = [4usize, 7, 7, 7, 3];
    let mut clusters = 0;
    for (hi, hill) in hills.iter().enumerate() {
        let d = 0.25 + 0.15 * hi as f64;
        let g = parallax(&mut dl, d, 0.0);
        dl.push(Layer::shadow(g, 10.0, 0.0, -6.0, [10, 5, 40, 120]));
        let c = hill_cols[hi];
        dl.draw(Draw::fill(hill.path(-200.0, 2120.0, 1200.0), vgrad(hill.base - 80.0, hill.base + 200.0, &[(0.0, c[0]), (0.5, c[1]), (1.0, c[2])])), g);
        // surface detail: lighter ridge strip and darker stripes (stroked curves)
        let mut ridge = PathData::default();
        geom::smooth_through(&(0..=40).map(|k| -200.0 + k as f64 * 58.0).map(|x| (x, hill.y(x) + 14.0)).collect::<Vec<_>>(), &mut ridge, true);
        dl.draw(Draw { opacity: 0.35, stroke_width: Some(10.0), ..Draw::fill(geom::stroke(&ridge, &StrokeStyle::new(10.0)), Paint::solid(hex(c[0]))) }, g);
        for s in 0..3 {
            let mut stripe = PathData::default();
            geom::smooth_through(&(0..=30).map(|k| -200.0 + k as f64 * 78.0).map(|x| (x, hill.y(x) + 45.0 + 38.0 * s as f64 + 8.0 * (x / 130.0).sin())).collect::<Vec<_>>(), &mut stripe, true);
            dl.draw(Draw { opacity: 0.25, stroke_width: Some(5.0), ..Draw::fill(geom::stroke(&stripe, &StrokeStyle::new(5.0)), Paint::solid(hex(c[2]))) }, g);
        }
        if hi == 2 {
            // power line: poles and sagging wires (strokes)
            let poles: Vec<f64> = (0..7).map(|k| -100.0 + k as f64 * 340.0).collect();
            for &px in &poles {
                let py = hill.y(px);
                dl.draw(Draw::fill(geom::rect(px - 4.0, py - 150.0, px + 4.0, py + 10.0), Paint::solid(hex("#3B2F4A"))), g);
                dl.draw(Draw::fill(geom::rect(px - 34.0, py - 146.0, px + 34.0, py - 138.0), Paint::solid(hex("#3B2F4A"))), g);
            }
            for w in poles.windows(2) {
                for off in [-30.0, 30.0] {
                    let (ax, ay) = (w[0] + off, hill.y(w[0]) - 142.0);
                    let (bx, by) = (w[1] + off, hill.y(w[1]) - 142.0);
                    let mut wire = PathData::default();
                    wire.move_to(f(ax, ay));
                    wire.cubic_to(f(ax + (bx - ax) / 3.0, ay + 45.0), f(bx - (bx - ax) / 3.0, by + 45.0), f(bx, by));
                    dl.draw(Draw { stroke_width: Some(2.5), ..Draw::fill(geom::stroke(&wire, &StrokeStyle::new(2.5).butt()), Paint::solid(hex("#2A2238"))) }, g);
                }
            }
        }
        dl.pop();
        layer_log.push(json!({"layer": format!("hill {hi}"), "filter": "drop shadow"}));
        // clusters standing on this hill, each its own layer and group
        let n = clusters_per_hill[hi];
        for ci in 0..n {
            let g = parallax(&mut dl, d + 0.02 * (ci as f64 + 1.0), 0.0);
            let x0 = -40.0 + (2000.0 / n as f64) * (ci as f64 + rng.range(0.15, 0.6));
            let set = ground_sets[rng.below(ground_sets.len())];
            let k = 2.4 + 1.1 * hi as f64;
            dl.push(shadow(g));
            let cnt = 3 + rng.below(3);
            let mut x = x0;
            for j in 0..cnt {
                let name = if j == cnt - 1 && rng.f() < 0.5 { animals[rng.below(animals.len())] } else { set[rng.below(set.len())] };
                let kk = k * rng.range(0.8, 1.25);
                emoji(&mut dl, &mut lib, name, x, hill.y(x) + 6.0 + 4.0 * hi as f64, kk, rng.f() < 0.4, g);
                x += 32.0 * kk * rng.range(0.7, 1.05);
            }
            dl.pop();
            clusters += 1;
            layer_log.push(json!({"layer": format!("hill {hi} cluster {ci}"), "filter": "drop shadow", "instances": cnt}));
        }
        if hi == 1 {
            // aquarium bubble: clipped layer inside a drop-shadow layer
            let g = parallax(&mut dl, 0.5, 10.0);
            let (ax, ay, ar) = (1560.0, 520.0, 135.0);
            dl.push(Layer::shadow(g, 12.0, 6.0, 12.0, [5, 10, 40, 140]));
            let clip = dl.add_path(geom::circle(ax, ay, ar));
            dl.push(Layer { clip_path: clip, ..Layer::plain(g) });
            dl.draw(Draw::fill(geom::rect(ax - ar, ay - ar, ax + ar, ay + ar), vgrad(ay - ar, ay + ar, &[(0.0, "#7FE3F0"), (0.6, "#2A9CC8"), (1.0, "#14507E")])), g);
            for r in 0..4 {
                let x = ax - 100.0 + 60.0 * r as f64;
                dl.draw(Draw { opacity: 0.18, ..Draw::fill(geom::polyline(&[(x, ay - ar), (x + 30.0, ay - ar), (x + 70.0, ay + ar), (x + 10.0, ay + ar)], true), Paint::solid([255, 255, 255, 255])) }, g);
            }
            for (name, x, y, k) in [("coral", ax - 70.0, ay + 140.0, 3.4), ("coral", ax + 80.0, ay + 145.0, 2.8), ("octopus", ax + 10.0, ay + 120.0, 2.4), ("tropical_fish", ax - 50.0, ay - 20.0, 2.0), ("fish", ax + 60.0, ay + 10.0, 1.8), ("dolphin", ax - 10.0, ay - 50.0, 2.6), ("crab", ax - 95.0, ay + 120.0, 1.6), ("tropical_fish", ax + 70.0, ay - 60.0, 1.5)] {
                emoji(&mut dl, &mut lib, name, x, y, k, rng.f() < 0.5, g);
            }
            for _ in 0..12 {
                let (bx, by, br) = (ax + rng.range(-110.0, 110.0), ay + rng.range(-110.0, 100.0), rng.range(3.0, 9.0));
                dl.draw(Draw { opacity: 0.8, stroke_width: Some(1.5), ..Draw::fill(geom::stroke(&geom::circle(bx, by, br), &StrokeStyle::new(1.5)), Paint::solid([230, 250, 255, 255])) }, g);
            }
            dl.pop();
            dl.draw(Draw { stroke_width: Some(7.0), ..Draw::fill(geom::stroke(&geom::circle(ax, ay, ar), &StrokeStyle::new(7.0)), Paint::solid([235, 250, 255, 170])) }, g);
            dl.draw(Draw { opacity: 0.6, stroke_width: Some(6.0), ..Draw::fill(geom::stroke(&{
                let mut p = PathData::default();
                p.move_to(f(ax - 95.0, ay - 60.0));
                p.cubic_to(f(ax - 80.0, ay - 95.0), f(ax - 50.0, ay - 112.0), f(ax - 20.0, ay - 118.0));
                p
            }, &StrokeStyle::new(6.0)), Paint::solid([255, 255, 255, 255])) }, g);
            dl.pop();
            layer_log.push(json!({"layer": "aquarium bubble", "filter": "drop shadow", "nested": "clipped layer (circle) with water gradient, light rays, fish emoji, stroked bubbles"}));
        }
    }

    // ---------------- foreground: blurred big foliage (depth of field)
    let fg: [(&[(&str, f64, f64, f64, bool)], f32); 4] = [
        (&[("leaf_fluttering_in_wind", 140.0, 1130.0, 11.0, false), ("herb", 330.0, 1150.0, 9.0, true)], 5.0),
        (&[("palm_tree", 1840.0, 1180.0, 16.0, true), ("four_leaf_clover", 1600.0, 1150.0, 7.0, false)], 7.0),
        (&[("maple_leaf", 60.0, 380.0, 6.5, false), ("fallen_leaf", 1880.0, 330.0, 6.0, true)], 9.0),
        (&[("cherry_blossom", 980.0, 1180.0, 8.0, false), ("tulip", 760.0, 1170.0, 7.0, true), ("blossom", 1210.0, 1175.0, 6.5, false)], 11.0),
    ];
    for (i, (items, sigma)) in fg.iter().enumerate() {
        let g = parallax(&mut dl, 1.0 + 0.1 * i as f64, 3.0);
        dl.push(Layer::blur(g, *sigma));
        for &(name, x, y, k, flip) in items.iter() {
            emoji(&mut dl, &mut lib, name, x, y, k, flip, g);
        }
        dl.pop();
        layer_log.push(json!({"layer": format!("foreground {i}"), "filter": format!("blur {sigma}")}));
    }

    // ---------------- provenance
    let mut drops = Drops::default();
    let mut per_source = serde_json::Map::new();
    for (name, n) in &lib.used {
        let (_, d) = &lib.cache[name];
        let mut scaled = Drops::default();
        for (k, v) in &d.counts {
            scaled.counts.insert(k.clone(), v * n);
        }
        drops.merge(&scaled);
        per_source.insert(name.clone(), json!({"instances": n, "paths_per_instance": lib.cache[name].0.len(), "dropped_per_instance": d.json()}));
    }
    let instances: usize = lib.used.values().sum();
    crate::finish(&dl, "W-illus", json!({
        "purpose": "heavy Kurzgesagt-style illustrated scene (P1-D5 W-illus): ~10^4 paths, 50 filtered layers",
        "composition": {
            "sky": "full-canvas 5-stop linear gradient",
            "stars": "240 circles + 14 cubic sparkles in a glow layer",
            "sun": "radial-gradient disc with a blurred glow layer",
            "globe": format!("atmosphere blur layer; drop-shadow layer containing a circle-clipped layer: ocean radial gradient, {map_fill} country fills + {map_stroke} stroke-expanded borders from BlankMap-World (abutting countries share edges), radial shading; {map_skipped} invisible map elements (opacity 0 circles) and the map's ocean outline ({ocean_skipped} draws: fill + border) skipped"),
            "sky_clusters": "8 layers of flying/space emoji (drop shadow or slight blur)",
            "hills": "5 procedural hills (3-stop linear gradients, stroked ridge and stripe curves, a power line with stroked wires), each a drop-shadow layer",
            "ground_clusters": format!("{clusters} drop-shadow layers of 3-5 emoji instances standing on the hills"),
            "aquarium": "drop-shadow layer containing a circle-clipped layer (water gradient, light rays, sea emoji, stroked bubbles) plus a stroked glass rim",
            "foreground": "4 blur layers (sigma 5-11) of large foliage emoji, depth of field",
            "emoji_instances": instances,
        },
        "layers": layer_log,
        "animation": "every layer (and the sky) has its own group: camera parallax pan tx = -90 d t, scale 1 + 0.035 d t about (960, 700), some layers bob vertically; d grows from 0.03 (sky) to 1.3 (nearest foreground). Group opacity is 1 everywhere.",
        "import": {
            "tool": "usvg 0.50.0 (CSS, use, objectBoundingBox units and gradient transforms resolved); nested groups flattened: group transforms folded into each draw's local transform, group opacity folded into draw opacity, fill/stroke opacity into draw opacity; strokes expanded with kurbo",
            "dropped_total_over_instances": drops.json(),
            "dropped_note": "Fluent Emoji Color art uses SVG filters (Figma-exported inner shadows: flood/colormatrix/offset/blur/composite/blend) on many shapes; filters are dropped and the unfiltered content kept, which flattens some highlights. A few clip-paths inside source art are dropped (content kept unclipped). No masks, patterns, images or text were present in the used art.",
            "per_source": per_source,
        },
        "sources": [
            {"name": "Microsoft Fluent Emoji (Color style SVGs)", "url": "https://github.com/microsoft/fluentui-emoji", "commit": FLUENT_COMMIT, "licence": "MIT", "local": "~/.local/share/palladion-spikes/s1-sources/fluentui-emoji/ (LICENSE alongside)"},
            {"name": "BlankMap-World.svg (Wikimedia Commons)", "url": "https://commons.wikimedia.org/wiki/File:BlankMap-World.svg", "revision": "2021-08-14T09:25:37Z sha1 45bf62cb455555028cf0a7593ceb7beef08a6298", "licence": "Public domain", "local": "~/.local/share/palladion-spikes/s1-sources/blankmap-world/ (LICENSE.txt alongside)"},
            {"name": "procedural sky, stars, sun, hills, power line, aquarium", "licence": "generated by this crate"},
        ],
    }));
}
