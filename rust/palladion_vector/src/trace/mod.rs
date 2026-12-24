//! A picture as shapes: its areas closed, its lines as strokes along their middle, written as an SVG file.
//!
//! What touches shares the same curve, point for point, and the area that lies under runs on beneath the other for some
//! pixels, so that neither a seam nor a small move shows a gap. An area under a line reaches to the line's middle.
mod field;
mod fit;
mod lines;
mod map;
mod names;
mod regions;
mod widths;

use std::fmt::Write;

use kurbo::{BezPath, ParamCurve, PathSeg, Point, Shape, Vec2};

use crate::svg::pixels::{Decoded, decode};
use field::{Grid, Lab, dist, lab, nearest, rgb};
use fit::{Cubic, Run, fit, keep_in};
use map::Map;
use regions::GROUND;

/// Of what a part is made: what lies in a box (x, y, width, height), or where a second picture has a colour.
#[derive(Clone, Copy, PartialEq, Debug)]
pub enum Where {
    Box([f64; 4]),
    Color([u8; 3]),
}

#[derive(Clone, PartialEq, Debug)]
pub enum Colors {
    /// As many as can be told apart.
    Auto,
    Most(usize),
    These(Vec<[u8; 3]>),
}

#[derive(Clone, PartialEq, Debug)]
pub struct Options<'a> {
    pub colors: Colors,
    /// Whether thin dark shapes become strokes; by the look of the picture if not said.
    pub lines: Option<bool>,
    /// How far a curve may be from what is drawn, in the picture's pixels.
    pub tolerance: f64,
    /// The colour of the paper, which becomes nothing where it touches the picture's edge.
    pub ground: Option<[u8; 3]>,
    /// The rectangle of it to take, x, y, width and height, as if it were the whole picture.
    pub crop: Option<[u32; 4]>,
    /// From the back to the front.
    pub parts: Vec<(String, Where)>,
    /// The second picture, for the parts told by colour.
    pub labels: Option<&'a [u8]>,
}

impl Default for Options<'_> {
    fn default() -> Self {
        Options { colors: Colors::Auto, lines: None, tolerance: 0.6, ground: None, crop: None, parts: Vec::new(), labels: None }
    }
}

/// Pictures of up to 32 million pixels: each takes some seventy bytes while it is worked on.
const MOST: u64 = 32_000_000;

fn read(file: &[u8]) -> Result<Decoded, String> {
    let kind = match file {
        [0x89, b'P', b'N', b'G', ..] => "image/png",
        [0xff, 0xd8, ..] => "image/jpeg",
        [b'G', b'I', b'F', ..] => "image/gif",
        [b'R', b'I', b'F', b'F', _, _, _, _, b'W', b'E', b'B', b'P', ..] => "image/webp",
        _ => return Err("the picture is no PNG, JPEG, WebP or GIF file".into()),
    };
    decode(kind, file, MOST).ok_or_else(|| "the picture can't be read, or has more than 32 million pixels".into())
}

/// A rectangle of a picture.
fn cropped(of: Decoded, [x, y, w, h]: [u32; 4]) -> Result<Decoded, String> {
    let fits = |at: u32, long: u32, all: u32| long > 0 && at.checked_add(long).is_some_and(|end| end <= all);
    if !fits(x, w, of.width) || !fits(y, h, of.height) {
        return Err(format!("a crop of {w} by {h} pixels at ({x}, {y}) is not in the picture, which is {} by {}", of.width, of.height));
    }
    let row = |j: u32| {
        let at = 4 * (j as usize * of.width as usize + x as usize);
        &of.pixels[at..at + 4 * w as usize]
    };
    Ok(Decoded { width: w, height: h, pixels: (y..y + h).flat_map(row).copied().collect() })
}

/// The picture as an SVG file of its size.
pub fn trace(file: &[u8], options: &Options) -> Result<String, String> {
    let mut picture = read(file)?;
    let mut labels = options.labels.map(read).transpose().map_err(|e| format!("the labels: {e}"))?;
    if let Some(l) = &labels && (l.width, l.height) != (picture.width, picture.height) {
        let size = |p: &Decoded| format!("{} by {}", p.width, p.height);
        return Err(format!("the labels are {} pixels, the picture {}", size(l), size(&picture)));
    }
    if let Some(crop) = options.crop {
        picture = cropped(picture, crop)?;
        labels = labels.map(|l| cropped(l, crop)).transpose()?;
    }
    // A part's box is said in the whole picture's pixels.
    let [x, y, ..] = options.crop.unwrap_or_default().map(f64::from);
    let mut options = options.clone();
    for (_, at) in &mut options.parts {
        if let Where::Box([l, t, ..]) = at {
            (*l, *t) = (*l - x, *t - y);
        }
    }
    let traced = Traced::new(&picture, labels.as_ref(), &options);
    if traced.areas.is_empty() && traced.lines.is_empty() {
        return Err("nothing of the picture is left: it is transparent, or all of the ground's colour".into());
    }
    Ok(traced.svg())
}

struct Area {
    color: usize,
    part: usize,
    path: BezPath,
    id: String,
}

struct Stroke {
    color: usize,
    part: usize,
    width: f64,
    /// Of the width at each point of the path, where it is not the same all along.
    shares: Option<Vec<f64>>,
    path: BezPath,
    beside: Vec<u32>,
}

struct Traced {
    size: [usize; 2],
    parts: Vec<String>,
    palette: Vec<(Lab, String)>,
    inks: Vec<(Lab, String)>,
    /// From the back, with their numbers on the map.
    areas: Vec<(u32, Area)>,
    lines: Vec<Stroke>,
}

/// Where the paper is: what is like it and hangs together with the picture's edge. How much of a pixel is not paper.
fn off_paper(colors: &Grid<Lab>, paper: Lab) -> Grid<f32> {
    let (w, h) = (colors.w, colors.h);
    let far = |k: usize| dist(colors.at[k], paper);
    let mut on = vec![false; w * h];
    let edge = (0..w).flat_map(|x| [x, (h - 1) * w + x]).chain((0..h).flat_map(|y| [y * w, y * w + w - 1]));
    let mut open: Vec<usize> = edge.filter(|&k| far(k) < 0.06).collect();
    open.iter().for_each(|&k| on[k] = true);
    while let Some(k) = open.pop() {
        let (x, y) = (k % w, k / w);
        let sides = [(x > 0).then(|| k - 1), (x + 1 < w).then(|| k + 1), (y > 0).then(|| k - w), (y + 1 < h).then(|| k + w)];
        for k in sides.into_iter().flatten() {
            if !on[k] && far(k) < 0.06 {
                on[k] = true;
                open.push(k);
            }
        }
    }
    let of = |x: usize, y: usize| {
        if on[y * w + x] {
            return 0.0;
        }
        let near = |r: isize| (-r..=r).flat_map(move |j| (-r..=r).map(move |i| (x as isize + i, y as isize + j)));
        let inside = |(i, j): (isize, isize)| i >= 0 && j >= 0 && (i as usize) < w && (j as usize) < h;
        let at = |(i, j): (isize, isize)| j as usize * w + i as usize;
        if !near(1).filter(|&p| inside(p)).any(|p| on[at(p)]) {
            return 1.0;
        }
        // Beside the paper a pixel is partly paper, as far as what lies behind it is farther from it.
        let full = near(2).filter(|&p| inside(p)).map(|p| far(at(p))).fold(0.0, f32::max);
        (far(y * w + x) / full.max(1e-6)).clamp(0.0, 1.0)
    };
    Grid::from(w, h, of, 0.0)
}

impl Traced {
    fn new(picture: &Decoded, labels: Option<&Decoded>, options: &Options) -> Self {
        let (w, h) = (picture.width as usize, picture.height as usize);
        let raw = Grid::from(w, h, |x, y| lab(picture.pixels[4 * (y * w + x)..][..3].try_into().expect("three")), [0.0; 3]);
        let mut cover = Grid::from(w, h, |x, y| f32::from(picture.pixels[4 * (y * w + x) + 3]) / 255.0, 0.0);
        if let Some(paper) = options.ground {
            let off = off_paper(&raw, lab(paper));
            cover.at.iter_mut().zip(&off.at).for_each(|(c, o)| *c *= o);
        }
        // What is partly there has the colour of what is wholly there beside it.
        let mut colors = raw;
        if let Some((who, far)) = nearest(w, h, |k| cover.at[k] > 0.95) {
            for k in 0..w * h {
                if cover.at[k] <= 0.95 && far[k] < 4.0 {
                    colors.at[k] = colors.at[who[k] as usize];
                }
            }
        }
        let solid = Grid::from(w, h, |x, y| cover.px(x, y) >= 0.5, false);
        let grain = field::grain(&colors, |k| cover.at[k] > 0.95);
        let calmed = |c: &Grid<Lab>| match grain {
            g if g < 0.0015 => c.clone(),
            g => field::smoothed(c, &solid, 3, (6.0 * g).clamp(0.02, 0.09)),
        };
        let calm = calmed(&colors);

        // The lines, then the picture as it was before they were drawn on it.
        let mut strokes = Vec::new();
        if options.lines != Some(false) {
            let mut all: Vec<f32> = solid.at.iter().zip(&calm.at).filter(|s| *s.0).map(|s| s.1[0]).collect();
            let k = all.len() * 7 / 10;
            // What a line at the edge is dark against.
            let paper = if all.is_empty() { 1.0 } else { *all.select_nth_unstable_by(k, f32::total_cmp).1 };
            let light = |c: &Grid<Lab>| Grid::from(w, h, |x, y| paper + (c.px(x, y)[0] - paper) * cover.px(x, y), 0.0);
            let (found, under) = lines::lines(&light(&colors), &light(&calm), &colors, &solid, grain);
            if options.lines == Some(true) || lines::drawn(&found, w.min(h)) {
                strokes = found;
                if let Some((who, _)) = nearest(w, h, |k| !under.at[k]) {
                    for k in (0..w * h).filter(|&k| under.at[k]) {
                        cover.at[k] = cover.at[who[k] as usize].round();
                        colors.at[k] = colors.at[who[k] as usize];
                    }
                }
            }
        }
        strokes.sort_by(|a, b| b.length().total_cmp(&a.length()));
        let solid = Grid::from(w, h, |x, y| cover.px(x, y) >= 0.5, false);
        let calm = calmed(&colors);

        let palette = match &options.colors {
            Colors::Auto => regions::palette(&calm, &solid, None),
            Colors::Most(n) => regions::palette(&calm, &solid, Some(*n)),
            Colors::These(all) => all.iter().map(|&c| lab(c)).collect(),
        };
        let palette = if palette.is_empty() { vec![[0.0; 3]] } else { palette };
        let mut of = regions::labels(&field::sharpened(&calm, &solid), &solid, &palette);
        of = regions::without_rims(&of, &palette);
        if grain >= 0.0015 {
            of = regions::settled(&of, &calm, &palette, grain);
        }
        // A label is a colour and a part: `part * n + colour`, the colours from 1, and 0 for the ground alone.
        let n = palette.len() as u32 + 1;
        let color = |l: u32| palette[(l % n) as usize - 1];
        let least = ((16.0 + 5000.0 * f64::from(grain)) * (options.tolerance / 0.6).powi(2)).max(6.0) as usize;
        let (mut ids, mut all) = regions::areas(&mut of, color, least);
        if grain >= 0.0015 && regions::washed(&mut of, &ids, &all, color, &calm, 40 * least) {
            (ids, all) = regions::areas(&mut of, color, least);
            regions::named(&mut of, &ids, all.len(), &calm, &palette);
            (ids, all) = regions::areas(&mut of, color, least);
        }
        if !options.parts.is_empty() {
            let which = parts(&ids, all.len(), labels, options);
            for (l, p) in of.at.iter_mut().zip(which) {
                *l += if *l == GROUND { 0 } else { p * n };
            }
            (ids, all) = regions::areas(&mut of, color, least);
        }
        let share = |p: [i32; 2], q: [i32; 2]| -> f64 {
            let at = |c: [i32; 2]| (c[0] >= 0 && c[1] >= 0 && c[0] < w as i32 && c[1] < h as i32).then(|| c[1] as usize * w + c[0] as usize);
            let (Some(p), Some(q)) = (at(p), at(q)) else { return 0.5 };
            let (a, b) = (of.at[p], of.at[q]);
            let (tp, tq) = if a == GROUND || b == GROUND {
                let not = |k: usize| f64::from(1.0 - cover.at[k]);
                if b == GROUND { (not(p), not(q)) } else { (1.0 - not(p), 1.0 - not(q)) }
            } else {
                let (a, b) = (color(a), color(b));
                let d = [0, 1, 2].map(|k| b[k] - a[k]);
                let long: f32 = d.iter().map(|v| v * v).sum();
                let t = |k: usize| f64::from((0..3).map(|i| (calm.at[k][i] - a[i]) * d[i]).sum::<f32>() / long.max(1e-9));
                (t(p), t(q))
            };
            let (tp, tq) = (tp.clamp(0.0, 0.49), tq.clamp(0.51, 1.0));
            (0.5 - tp) / (tq - tp)
        };
        let middles: Vec<fit::Fitted> = strokes.iter().map(|l| l.curves(options.tolerance)).collect();
        let pull = lines::Pull::new(w, h, middles.iter().zip(&strokes).map(|(f, l)| (f, l.width)));
        let map = Map::new(&ids, all.len(), [options.tolerance, f64::from(150.0 * grain).min(2.0)], share, |p| pull.moved(p));
        let margin = (w.min(h) as f64 / 220.0).clamp(2.5, 12.0);
        let mut names = names::Names::default();
        let palette: Vec<(Lab, String)> = palette.iter().map(|&c| (c, names.of(c))).collect();
        let part = |i: usize| (all[i].0 / n) as usize;
        let mut back: Vec<(usize, f64, usize)> = (1..all.len()).map(|i| (part(i), filled(&map, i), i)).collect();
        back.sort_by(|a, b| a.0.cmp(&b.0).then(b.1.total_cmp(&a.1)).then(a.2.cmp(&b.2)));
        let mut rank = vec![0u32; all.len()];
        back.iter().enumerate().for_each(|(r, b)| rank[b.2] = r as u32 + 1);
        let mut counts = vec![0; palette.len()];
        let areas = back.iter().map(|&(part, _, i)| {
            let color = (all[i].0 % n) as usize - 1;
            counts[color] += 1;
            let id = format!("{}-{}", palette[color].1, counts[color]);
            (i as u32, Area { color, part, path: painted(&map, i, &ids, &rank, margin), id })
        });
        let areas: Vec<(u32, Area)> = areas.collect();

        // The lines' colours, those alike as one.
        let mut inks: Vec<(Lab, f64)> = Vec::new();
        let mut lines = Vec::new();
        for (l, f) in strokes.iter().zip(middles) {
            let long = l.length();
            let found = inks.iter().position(|i| dist(i.0, l.color) < 0.055);
            let ink = found.unwrap_or_else(|| {
                inks.push((l.color, 0.0));
                inks.len() - 1
            });
            let i = &mut inks[ink];
            let t = (long / (i.1 + long)) as f32;
            (0..3).for_each(|k| i.0[k] += (l.color[k] - i.0[k]) * t);
            i.1 += long;
            let drawn = |curves: &[Cubic]| {
                let mut path = BezPath::new();
                path.move_to(f.begins);
                curves.iter().for_each(|[a, b, c]| path.curve_to(*a, *b, *c));
                path
            };
            let mut curves: Vec<Cubic> = f.curves.iter().map(|c| c.1).collect();
            let within = drawn(&curves).bounding_box();
            keep_in(f.begins, &mut curves, within);
            let shares = widths::widths(l, f.begins, &mut curves);
            let mut path = drawn(&curves);
            if l.closed {
                path.close_path();
            }
            let beside = beside(l, &ids);
            // Of the parts it lies in or between, the front one, which would cover it.
            let part = beside.iter().map(|&a| part(a as usize)).max().unwrap_or(0);
            lines.push(Stroke { color: ink, part, width: l.width, shares, path, beside });
        }
        let inks = inks.into_iter().map(|i| (i.0, names.line(i.0))).collect();
        let parts = options.parts.iter().map(|p| p.0.clone()).collect();
        Traced { size: [w, h], parts, palette, inks, areas, lines }
    }

    fn svg(&self) -> String {
        let [w, h] = self.size;
        let mut out = format!("<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"{w}\" height=\"{h}\" viewBox=\"0 0 {w} {h}\">\n");
        let names: std::collections::HashMap<u32, &str> = self.areas.iter().map(|(i, a)| (*i, a.id.as_str())).collect();
        let hex = |c: Lab| rgb(c).iter().fold("#".to_string(), |s, v| s + &format!("{v:02x}"));
        for part in 0..=self.parts.len() {
            let areas: Vec<&Area> = self.areas.iter().map(|a| &a.1).filter(|a| a.part == part).collect();
            let lines: Vec<(usize, &Stroke)> = self.lines.iter().enumerate().filter(|l| l.1.part == part).collect();
            if areas.is_empty() && lines.is_empty() {
                continue;
            }
            let (said, pad) = match part.checked_sub(1) {
                Some(p) => {
                    let _ = writeln!(out, "  <g id=\"{}\">", escaped(&self.parts[p]));
                    ("class", "    ")
                }
                None => ("id", "  "),
            };
            if !areas.is_empty() {
                let _ = writeln!(out, "{pad}<g {said}=\"areas\">");
                for a in areas {
                    let (color, class) = &self.palette[a.color];
                    let _ = writeln!(out, "{pad}  <path id=\"{}\" class=\"{class}\" fill=\"{}\" d=\"{}\"/>", a.id, hex(*color), data(&a.path));
                }
                let _ = writeln!(out, "{pad}</g>");
            }
            if !lines.is_empty() {
                let _ = writeln!(out, "{pad}<g {said}=\"lines\" fill=\"none\" stroke-linecap=\"round\" stroke-linejoin=\"round\">");
                for (i, l) in lines {
                    let (color, class) = &self.inks[l.color];
                    let beside: String = l.beside.iter().filter_map(|a| names.get(a)).map(|a| format!(" beside-{a}")).collect();
                    let shares: Vec<String> = l.shares.iter().flatten().map(|&s| number(s)).collect();
                    let shares = if shares.is_empty() { String::new() } else { format!(" data-widths=\"{}\"", shares.join(" ")) };
                    let _ = writeln!(
                        out,
                        "{pad}  <path id=\"line-{}\" class=\"{class}{beside}\" stroke=\"{}\" stroke-width=\"{}\"{shares} d=\"{}\"/>",
                        i + 1,
                        hex(*color),
                        number(l.width),
                        data(&l.path)
                    );
                }
                let _ = writeln!(out, "{pad}</g>");
            }
            if part > 0 {
                out.push_str("  </g>\n");
            }
        }
        out + "</svg>\n"
    }
}

fn escaped(s: &str) -> String {
    s.replace('&', "&amp;").replace('<', "&lt;").replace('"', "&quot;")
}

/// Two places after the point: a hundredth of a pixel.
fn number(v: f64) -> String {
    let s = format!("{v:.2}");
    let s = s.trim_end_matches('0').trim_end_matches('.');
    if s == "-0" { "0".into() } else { s.into() }
}

fn data(path: &BezPath) -> String {
    let mut out = String::new();
    let mut put = |c: &str, all: &[Point]| {
        out.push_str(c);
        for (i, p) in all.iter().enumerate() {
            let _ = write!(out, "{}{} {}", if i > 0 { " " } else { "" }, number(p.x), number(p.y));
        }
    };
    for e in path.elements() {
        match *e {
            kurbo::PathEl::MoveTo(p) => put("M", &[p]),
            kurbo::PathEl::LineTo(p) => put("L", &[p]),
            kurbo::PathEl::QuadTo(a, b) => put("Q", &[a, b]),
            kurbo::PathEl::CurveTo(a, b, c) => put("C", &[a, b, c]),
            kurbo::PathEl::ClosePath => put("Z", &[]),
        }
    }
    out
}

/// The part of each pixel, 0 where none is named. An area that lies nearly all in one part is wholly of it.
fn parts(ids: &Grid<u32>, count: usize, labels: Option<&Decoded>, options: &Options) -> Vec<u32> {
    let (w, h) = (ids.w, ids.h);
    let named = options.parts.len();
    let in_box = |x: usize, y: usize| {
        let (x, y) = (x as f64 + 0.5, y as f64 + 0.5);
        let is = |p: &(String, Where)| matches!(p.1, Where::Box([l, t, w, h]) if x >= l && y >= t && x < l + w && y < t + h);
        options.parts.iter().rposition(is).map_or(0, |i| i as u32 + 1)
    };
    let told: Vec<(Lab, u32)> = options.parts.iter().enumerate().filter_map(|(i, p)| match p.1 {
        Where::Color(c) => Some((lab(c), i as u32 + 1)),
        Where::Box(_) => None,
    }).collect();
    let by_color = |x: usize, y: usize| {
        let Some(l) = labels else { return 0 };
        let p = &l.pixels[4 * (y * w + x)..][..4];
        let c = lab([p[0], p[1], p[2]]);
        let near = told.iter().map(|t| (dist(t.0, c), t.1)).min_by(|a, b| a.0.total_cmp(&b.0));
        near.filter(|n| n.0 < 0.15 && p[3] > 127).map_or(0, |n| n.1)
    };
    let boxes = Grid::from(w, h, in_box, 0);
    let mut of = Grid::from(w, h, by_color, 0);
    let mut counts = vec![0usize; count * (named + 1)];
    let mut boxed = vec![0usize; count * (named + 1)];
    for (k, &a) in ids.at.iter().enumerate() {
        counts[a as usize * (named + 1) + of.at[k] as usize] += 1;
        boxed[a as usize * (named + 1) + boxes.at[k] as usize] += 1;
    }
    let most = |of: &[usize], a: usize| {
        let row = &of[a * (named + 1)..(a + 1) * (named + 1)];
        let (i, n) = row.iter().enumerate().max_by_key(|r| (r.1, std::cmp::Reverse(r.0))).expect("one at least");
        (i as u32, *n as f64 / row.iter().sum::<usize>().max(1) as f64)
    };
    let whole: Vec<Option<u32>> = (0..count).map(|a| match (most(&counts, a), most(&boxed, a)) {
        ((c, share), _) if c > 0 && share > 0.8 => Some(c),
        ((0, share), (b, _)) if share > 0.8 => Some(b),
        _ => None,
    }).collect();
    for (v, &a) in of.at.iter_mut().zip(&ids.at) {
        *v = whole[a as usize].unwrap_or(*v);
    }
    of.at
}

/// How large an area is with all that lies in it.
fn filled(map: &Map, area: usize) -> f64 {
    let size = |way: &Vec<(usize, bool)>| outline(map, way).area().abs();
    map.loops[area].iter().map(size).fold(0.0, f64::max)
}

fn outline(map: &Map, way: &[(usize, bool)]) -> BezPath {
    let mut path = BezPath::new();
    way.iter().for_each(|&w| go(map, w, &mut path));
    path.close_path();
    path
}

/// Appends a border's curves.
fn go(map: &Map, (b, forward): (usize, bool), path: &mut BezPath) {
    let b = &map.borders[b];
    let Some(last) = b.curves.last() else { return };
    let begins = if forward { b.begins } else { last[2] };
    if path.elements().is_empty() {
        path.move_to(begins);
    }
    if forward {
        b.curves.iter().for_each(|[p, q, r]| path.curve_to(*p, *q, *r));
    } else {
        for (i, [p, q, _]) in b.curves.iter().enumerate().rev() {
            path.curve_to(*q, *p, if i == 0 { b.begins } else { b.curves[i - 1][2] });
        }
    }
}

/// What is painted of an area: as it is seen, and on beneath what lies over it. `rank` is each area's place from the
/// back.
fn painted(map: &Map, area: usize, ids: &Grid<u32>, rank: &[u32], margin: f64) -> BezPath {
    let over = |a: u32| rank[a as usize] > rank[area];
    // What lies over it, or is of it again.
    let under = |p: Point| ids.get(p.x.floor() as isize, p.y.floor() as isize).is_some_and(|a| over(a) || a as usize == area);
    let beyond = |&(b, forward): &(usize, bool)| {
        let b = &map.borders[b];
        over(if forward { b.right } else { b.left })
    };
    // The way round what is all covered needs no edge there. It is a hole or the outside: a hole goes.
    let mut out = BezPath::new();
    let outer = map.loops[area].iter().map(|w| outline(map, w).area()).fold(0.0, |a: f64, b| if b.abs() > a.abs() { b } else { a });
    for way in &map.loops[area] {
        let covered: Vec<bool> = way.iter().map(beyond).collect();
        if covered.iter().all(|&c| c) {
            let whole = outline(map, way);
            if whole.area() * outer < 0.0 && map.holds_only(way, area, over) {
                continue;
            }
            // It runs on beneath small things all around it, and beneath a ring in it, not to what shows through that.
            let run = pushed(&whole, true, under, margin);
            out.extend(run);
            continue;
        }
        let first = (0..way.len()).find(|&i| !covered[i]).expect("one is seen");
        let mut path = BezPath::new();
        let mut i = 0;
        while i < way.len() {
            let at = (first + i) % way.len();
            if !covered[at] {
                go(map, way[at], &mut path);
                i += 1;
                continue;
            }
            let mut hidden = BezPath::new();
            while i < way.len() && covered[(first + i) % way.len()] {
                go(map, way[(first + i) % way.len()], &mut hidden);
                i += 1;
            }
            let run = pushed(&hidden, false, under, margin);
            path.extend(run.elements().iter().skip(1).copied());
        }
        path.close_path();
        out.extend(path);
    }
    out
}

/// A run moved outwards, to its right, as far as `margin` but only where it is covered, its ends where they are.
fn pushed(run: &BezPath, closed: bool, covered: impl Fn(Point) -> bool, margin: f64) -> BezPath {
    let mut points: Vec<(Point, Vec2)> = Vec::new();
    for seg in run.segments() {
        let PathSeg::Cubic(c) = seg else { continue };
        let n = ((c.p3 - c.p0).hypot() / 2.0).ceil().max(2.0) as usize;
        for i in 0..n {
            let t = (i as f64 + 0.5) / n as f64;
            let (a, b) = (c.eval((t - 0.01).max(0.0)), c.eval((t + 0.01).min(1.0)));
            let d = b - a;
            if d.hypot() > 1e-9 {
                points.push((c.eval(t), Vec2::new(-d.y, d.x) / d.hypot()));
            }
        }
    }
    let ends = run.segments().next().map(|s| s.start()).zip(run.segments().last().map(|s| s.end()));
    let Some((from, to)) = ends else { return BezPath::new() };
    let mut s = 0.0;
    let mut at: Vec<f64> = Vec::with_capacity(points.len());
    let mut before = from;
    for (p, _) in &points {
        s += (*p - before).hypot();
        at.push(s);
        before = *p;
    }
    let all = s + (to - before).hypot();
    let mut far: Vec<f64> = points.iter().zip(&at).map(|(&(p, n), s)| {
        let most = if closed { margin } else { margin.min(0.6 * s).min(0.6 * (all - s)) };
        let mut t = 1.0;
        while t < 2.0 * most && covered(p + n * t) {
            t += 0.7;
        }
        // Half way to what isn't covered, so that it doesn't come out on the other side.
        if t >= 2.0 * most { most } else { most.min(0.5 * (t - 1.0)) }
    }).collect();
    // No spikes: no farther than its neighbours say.
    for _ in 0..2 {
        let n = far.len();
        let get = |i: isize| if closed { far[i.rem_euclid(n as isize) as usize] } else { far[i.clamp(0, n as isize - 1) as usize] };
        let next: Vec<f64> = (0..n as isize).map(|i| (get(i - 1) + 2.0 * get(i) + get(i + 1)) / 4.0).map(|v| v.max(0.0)).collect();
        far = next.iter().zip(&far).map(|(a, b)| a.min(*b)).collect();
    }
    let mut moved: Vec<Point> = points.iter().zip(&far).map(|(&(p, n), f)| p + n * *f).collect();
    if !closed {
        moved.insert(0, from);
        moved.push(to);
    }
    let f = fit(&Run { points: moved, closed, keep: Vec::new() }, 0.4, 0.0, false);
    let mut out = BezPath::new();
    out.move_to(f.begins);
    f.curves.iter().for_each(|(_, [a, b, c])| out.curve_to(*a, *b, *c));
    if closed {
        out.close_path();
    }
    out
}

/// The areas along a line, on either side, that have a good part of it.
fn beside(line: &lines::Line, ids: &Grid<u32>) -> Vec<u32> {
    let mut counts: std::collections::BTreeMap<u32, usize> = std::collections::BTreeMap::new();
    let p = &line.points;
    for i in 2..p.len().saturating_sub(2) {
        let d = p[i + 2] - p[i - 2];
        let n = Vec2::new(-d.y, d.x) / d.hypot().max(1e-9) * (line.widths[i] * 0.5 + 1.0);
        for q in [p[i] + n, p[i] - n] {
            let id = ids.get(q.x.floor() as isize, q.y.floor() as isize).unwrap_or(GROUND);
            *counts.entry(id).or_default() += 1;
        }
    }
    let all: usize = counts.values().sum();
    counts.into_iter().filter(|&(a, n)| a != GROUND && n * 8 > all).map(|c| c.0).collect()
}
