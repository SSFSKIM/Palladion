//! Drawn lines: where a picture is darker than what lies on both sides, close by.
use kurbo::{CubicBez, ParamCurve, ParamCurveArclen, ParamCurveDeriv, Point, Vec2};

use super::field::{Grid, Lab, largest, nearest};
use super::fit::{Fitted, Run, fit};

pub struct Line {
    /// The middle, about a pixel apart, and how wide it is there.
    pub points: Vec<Point>,
    pub widths: Vec<f64>,
    /// How wide it is there if all of it is drawn as dark as it is at its darkest: less where it is thinner than a pixel;
    /// `NAN` where what lies beside it is as dark, so that it has no edge to measure to.
    pub ink: Vec<f64>,
    pub color: Lab,
    pub width: f64,
    pub closed: bool,
    /// How much darker than around, at its darkest.
    pub depth: f64,
}

impl Line {
    pub fn curves(&self, tolerance: f64) -> Fitted {
        // The middle of a rough line strays with its edges, more the wider it is.
        let run = Run { points: self.points.clone(), closed: self.closed, keep: Vec::new() };
        fit(&run, tolerance + 0.1 * self.width, 0.4 * self.width, true)
    }

    pub fn length(&self) -> f64 {
        self.points.windows(2).map(|w| (w[1] - w[0]).hypot()).sum()
    }
}

/// The lines of a picture, and which pixels they darken. `light` is its lightness, as it is; `calm` without grain;
/// `grain` how much that strays.
pub fn lines(light: &Grid<f32>, calm: &Grid<f32>, colors: &Grid<Lab>, solid: &Grid<bool>, grain: f32) -> (Vec<Line>, Grid<bool>) {
    let (w, h) = (light.w, light.h);
    let some = (w.min(h) as f64 / 110.0).round().max(3.0) as usize;
    let high = (4.0 * grain).max(0.055);
    // How much darker than around, without grain, to find lines by, and as it is, to measure them.
    let depth = |radius| -> [Grid<f32>; 2] {
        let closed = largest(calm, radius);
        let mut turned = closed;
        turned.at.iter_mut().for_each(|v| *v = -*v);
        let closed = largest(&turned, radius);
        [calm, light].map(|of| Grid::from(w, h, |x, y| (-closed.px(x, y) - of.px(x, y)).max(0.0), 0.0))
    };
    // How wide this picture's lines are, first; what is wider than three of them is an area.
    let first = trace(&depth(some), colors, solid, high, some);
    let mut all: Vec<(f64, f64)> = first.iter().map(|l| (l.width, l.length())).collect();
    all.sort_by(|a, b| a.0.total_cmp(&b.0));
    let half = all.iter().map(|a| a.1).sum::<f64>() / 2.0;
    let mut sum = 0.0;
    let usual = all.iter().find(|a| {
        sum += a.1;
        sum >= half
    });
    let Some(&(usual, _)) = usual else { return (Vec::new(), Grid::new(w, h, false)) };
    let radius = ((usual * 1.5).round() as usize + 1).clamp(2, some + some / 2);
    let mut lines = trace(&depth(radius), colors, solid, high, radius);
    // Short and faint, beside this picture's others, is the paper's or the brush's.
    let long: f64 = lines.iter().map(Line::length).sum();
    let deep = lines.iter().map(|l| l.depth * l.length()).sum::<f64>() / long.max(1.0);
    lines.retain(|l| l.depth / deep * l.length() / (10.0 * usual) > 0.3);
    let mut under = Grid::new(w, h, false);
    for l in &lines {
        for (p, wide) in l.points.iter().zip(&l.widths) {
            let r = wide * 0.5 + 1.2;
            let [x0, x1] = [(p.x - r).floor().max(0.0) as usize, ((p.x + r).ceil() as usize).min(w)];
            let [y0, y1] = [(p.y - r).floor().max(0.0) as usize, ((p.y + r).ceil() as usize).min(h)];
            for y in y0..y1 {
                for x in x0..x1 {
                    let d = (x as f64 + 0.5 - p.x).hypot(y as f64 + 0.5 - p.y);
                    under.at[y * w + x] |= d <= r;
                }
            }
        }
    }
    (lines, under)
}

/// Where the middles of lines draw the edges of areas to: a wash ends short of its line here and past it there, and the
/// painter meant the line.
pub struct Pull {
    /// Along the lines: a point, its direction, and how wide the line is.
    at: Vec<(Point, Vec2, f64)>,
    /// For each pixel the nearest of those, by its own nearest pixel.
    near: Vec<u32>,
    size: [usize; 2],
}

impl Pull {
    pub fn new<'a>(w: usize, h: usize, lines: impl Iterator<Item = (&'a Fitted, f64)>) -> Self {
        let mut at = Vec::new();
        let mut own = vec![u32::MAX; w * h];
        for (f, width) in lines {
            let mut from = f.begins;
            for (_, [a, b, c]) in &f.curves {
                let curve = CubicBez::new(from, *a, *b, *c);
                from = *c;
                let n = (2.0 * curve.arclen(0.5)).ceil().max(1.0) as usize;
                for i in 0..=n {
                    let t = i as f64 / n as f64;
                    let (p, d) = (curve.eval(t), curve.deriv().eval(t).to_vec2());
                    if d.hypot() > 0.0 && p.x >= 0.0 && p.y >= 0.0 && (p.x as usize) < w && (p.y as usize) < h {
                        own[p.y as usize * w + p.x as usize] = at.len() as u32;
                        at.push((p, d.normalize(), width));
                    }
                }
            }
        }
        let near = nearest(w, h, |k| own[k] != u32::MAX);
        let near = near.map_or_else(Vec::new, |(who, _)| who.iter().map(|&k| own[k as usize]).collect());
        Pull { at, near, size: [w, h] }
    }

    /// The point, or the one on a line's middle that it is beside; between the two farther off.
    pub fn moved(&self, p: Point) -> Point {
        if self.near.is_empty() {
            return p;
        }
        let [w, h] = self.size;
        let k = (p.y.max(0.0) as usize).min(h - 1) * w + (p.x.max(0.0) as usize).min(w - 1);
        let mid = self.near[k] as usize;
        let some = mid.saturating_sub(5)..(mid + 6).min(self.at.len());
        let far = |q: &&(Point, Vec2, f64)| (q.0 - p).hypot2();
        let Some(&(q, d, width)) = self.at[some].iter().min_by(|a, b| far(a).total_cmp(&far(b))) else { return p };
        let by = q - p;
        let r = by.hypot();
        // Past the end of a line nothing holds an edge.
        if r > 1.0 && by.dot(d).abs() > 0.5 * r {
            return p;
        }
        let (hold, free) = (0.5 * width + 1.5, 0.5 * width + 4.5);
        let t = ((free - r) / (free - hold)).clamp(0.0, 1.0);
        p + by * (t * t * (3.0 - 2.0 * t))
    }
}

/// Whether these are lines someone drew and not the narrow shapes of a picture that has none: thin for a picture whose
/// shorter side is `side`, about as wide as one another, and as wide at their ends, where a shape runs out in a point.
pub fn drawn(lines: &[Line], side: usize) -> bool {
    let all: f64 = lines.iter().map(Line::length).sum();
    let mean = |of: &dyn Fn(&Line) -> f64| lines.iter().map(|l| of(l) * l.length()).sum::<f64>() / all;
    let ends = |l: &Line| {
        let n = l.widths.len();
        let k = (n / 8).max(1);
        l.widths[..k].iter().chain(&l.widths[n - k..]).sum::<f64>() / (2 * k) as f64 / l.width
    };
    let mut widths: Vec<(f64, f64)> = lines.iter().map(|l| (l.width, l.length())).collect();
    widths.sort_by(|a, b| a.0.total_cmp(&b.0));
    let at = |share: f64| {
        let mut sum = 0.0;
        let found = widths.iter().find(|w| {
            sum += w.1;
            sum >= share * all
        });
        found.map_or(0.0, |w| w.0)
    };
    all > side as f64 && mean(&ends) > 1.0 && mean(&|l| l.width) < (0.0052 * side as f64).max(3.5) && at(0.8) < 3.0 * at(0.2)
}

fn trace([depth, measured]: &[Grid<f32>; 2], colors: &Grid<Lab>, solid: &Grid<bool>, high: f32, radius: usize) -> Vec<Line> {
    let (w, h) = (depth.w, depth.h);
    // From where it is surely a line on to where it fades.
    let low = high * 0.4;
    let mut on = Grid::new(w, h, false);
    let mut open: Vec<usize> = (0..w * h).filter(|&k| depth.at[k] >= high).collect();
    open.iter().for_each(|&k| on.at[k] = true);
    while let Some(k) = open.pop() {
        let (x, y) = ((k % w) as isize, (k / w) as isize);
        for (i, j) in [(-1, 0), (1, 0), (0, -1), (0, 1), (-1, -1), (1, -1), (-1, 1), (1, 1)] {
            if depth.get(x + i, y + j).is_some_and(|d| d >= low) {
                let k = (y + j) as usize * w + (x + i) as usize;
                if !std::mem::replace(&mut on.at[k], true) {
                    open.push(k);
                }
            }
        }
    }
    // Beside something much deeper a faint pixel is only its edge.
    let deepest = largest(depth, 2);
    for (k, on) in on.at.iter_mut().enumerate() {
        *on &= depth.at[k] > 0.4 * deepest.at[k];
    }
    let far = nearest(w, h, |k| !on.at[k]).map_or_else(|| vec![0.0; w * h], |n| n.1);
    let mut thin = on.clone();
    thinned(&mut thin);
    let ways = ways(&thin, |k| f64::from(far[k]));
    let mut lines = ways.into_iter().filter_map(|(points, closed)| line(points, closed, measured, colors, solid, radius)).collect();
    // Near ends first; then what lies on in the direction of a longer line, dot by dot, as far as a dotted line's gaps go.
    lines = joined(lines, false);
    for _ in 0..3 {
        let before = lines.len();
        lines = joined(lines, true);
        if lines.len() == before {
            break;
        }
    }
    lines.retain(|l| l.length() >= (3.5 * l.width).max(6.0));
    lines
}

/// Lines that go on into one another past a gap where the pen left the paper's grain, as one. `along` a long line's own
/// direction the gaps may be wider and what lies past them a dot, which has no direction.
fn joined(lines: Vec<Line>, along: bool) -> Vec<Line> {
    let long = |l: &Line| l.length() > 8.0 * l.width;
    let widest = if along { 9.0 } else { 5.0 };
    // A broad stroke has no longer gaps than the picture's others.
    let usual = {
        let mut all: Vec<f64> = lines.iter().map(|l| l.width).collect();
        all.sort_by(f64::total_cmp);
        all.get(all.len() / 2).copied().unwrap_or(0.0)
    };
    // Out of an end, over some of the line.
    let out = |l: &Line, end: usize| {
        let n = l.points.len();
        // Not by the very last of them, which are its rough end.
        let (near, far) = (if n > 12 { 2 } else { 0 }, (n - 1).min(14));
        let at = |k: usize| l.points[if end == 0 { k } else { n - 1 - k }];
        (at(0), (at(near) - at(far)).normalize())
    };
    let ends: Vec<(usize, usize, Point, Vec2)> = (0..lines.len())
        .filter(|&i| !lines[i].closed)
        .flat_map(|i| [0, 1].map(|e| (i, e)))
        .map(|(i, e)| {
            let (p, d) = out(&lines[i], e);
            (i, e, p, d)
        })
        .collect();
    // By squares as wide as a gap may be: what is farther than the next square need not be looked at.
    let square = widest * lines.iter().map(|l| l.width).fold(0.0, f64::max) + 4.0;
    let cell = |p: Point| ((p.x / square).floor() as i32, (p.y / square).floor() as i32);
    let mut near: std::collections::HashMap<(i32, i32), Vec<usize>> = std::collections::HashMap::new();
    let mut found = Vec::new();
    for (k, a) in ends.iter().enumerate() {
        let (x, y) = cell(a.2);
        let around = (-1..=1).flat_map(|j| (-1..=1).map(move |i| (x + i, y + j)));
        let others: Vec<usize> = around.filter_map(|c| near.get(&c)).flatten().copied().collect();
        near.entry((x, y)).or_default().push(k);
        for b in others.iter().map(|&b| &ends[b]) {
            let (la, lb) = (&lines[a.0], &lines[b.0]);
            let gap = b.2 - a.2;
            let far = gap.hypot();
            let wide = if along { la.width.min(lb.width).min(1.5 * usual) } else { la.width.max(lb.width) };
            if a.0 == b.0 || far > widest * wide + 4.0 || la.width.max(lb.width) > if along { 2.0 } else { 3.0 } * la.width.min(lb.width) {
                continue;
            }
            if along {
                // Every long one of the two looks at the other's end, which is its nearer.
                let looks = |l: &Line, way: Vec2, to: Vec2| !long(l) || way.dot(to) > 0.97 * far;
                let nearer = |l: &Line, p: Point, from: Point| l.closed || [l.points[0], l.points[l.points.len() - 1]].iter().all(|q| (*q - from).hypot() >= (p - from).hypot());
                let one = long(la) || long(lb);
                if one && far > 1.0 && looks(la, a.3, gap) && looks(lb, b.3, -gap) && nearer(lb, b.2, a.2) && nearer(la, a.2, b.2)
                    && super::field::dist(la.color, lb.color) < 0.2 {
                    found.push((far, (a.0, a.1), (b.0, b.1)));
                }
                continue;
            }
            if far > 0.8 * la.length().min(lb.length()) + 6.0 || super::field::dist(la.color, lb.color) > 0.3 {
                continue;
            }
            // Both ends look at one another.
            let straight = if far > 1.5 { (a.3.dot(gap) / far).min(-b.3.dot(gap) / far) } else { -a.3.dot(b.3) };
            // Of a dot, or a dash hardly longer, the direction is a guess.
            let dots = far < 3.0 * wide && la.length().min(lb.length()) < 4.0 * wide;
            let (one, both) = if dots { (0.6, -0.3) } else { (0.8, -0.6) };
            if straight > one && a.3.dot(b.3) < both {
                found.push((far * (2.0 - straight), (a.0, a.1), (b.0, b.1)));
            }
        }
    }
    found.sort_by(|a, b| a.0.total_cmp(&b.0).then(a.1.cmp(&b.1)));
    let mut next = std::collections::HashMap::new();
    for (_, a, b) in found {
        if !next.contains_key(&a) && !next.contains_key(&b) {
            next.insert(a, b);
            next.insert(b, a);
        }
    }
    let mut lines: Vec<Option<Line>> = lines.into_iter().map(Some).collect();
    let mut out = Vec::new();
    for i in 0..lines.len() {
        // From one that nothing comes before.
        let (mut b, mut e, mut n) = (i, 0, 0);
        while let Some(&(to, end)) = next.get(&(b, e)) {
            (b, e, n) = (to, 1 - end, n + 1);
            if n > lines.len() || to == i {
                break;
            }
        }
        if lines[b].is_none() {
            continue;
        }
        let (mut points, mut widths, mut ink) = (Vec::<Point>::new(), Vec::<f64>::new(), Vec::<f64>::new());
        let (mut color, mut all) = ([0.0f32; 3], 0.0f32);
        let mut depth = 0.0;
        let mut closed = false;
        let (mut at, mut from) = (b, e);
        while let Some(mut l) = lines[at].take() {
            let long = l.length() as f32;
            closed = l.closed;
            if from == 1 {
                l.points.reverse();
                l.widths.reverse();
                l.ink.reverse();
            }
            if let (Some(&p), Some(&w), Some(&i)) = (points.last(), widths.last(), ink.last()) {
                // Over the gap.
                let q = l.points[0];
                let n = (q - p).hypot().floor() as usize;
                for k in 1..n {
                    let t = k as f64 / n as f64;
                    points.push(p.lerp(q, t));
                    widths.push(w + (l.widths[0] - w) * t);
                    ink.push(if i.is_nan() || l.ink[0].is_nan() { f64::NAN } else { i + (l.ink[0] - i) * t });
                }
            }
            points.extend(l.points);
            widths.extend(l.widths);
            ink.extend(l.ink);
            (0..3).for_each(|k| color[k] += l.color[k] * long);
            depth += l.depth * f64::from(long);
            all += long;
            let Some(&(to, end)) = next.get(&(at, 1 - from)) else { break };
            (at, from) = (to, end);
        }
        let mut sorted = widths.clone();
        sorted.sort_by(f64::total_cmp);
        let width = sorted[sorted.len() / 2];
        out.push(Line { points, widths, ink, color: color.map(|c| c / all), width, closed, depth: depth / f64::from(all) });
    }
    out
}

/// A line from the pixels of its middle: its true middle, width and colour.
fn line(points: Vec<Point>, closed: bool, depth: &Grid<f32>, colors: &Grid<Lab>, solid: &Grid<bool>, radius: usize) -> Option<Line> {
    let n = points.len();
    if n < 2 {
        return None;
    }
    let reach = radius as f64 + 1.0;
    let (mut moved, mut widths, mut depths) = (Vec::with_capacity(n), Vec::with_capacity(n), Vec::with_capacity(n));
    let mut edges = Vec::with_capacity(n);
    let at = |i: isize| if closed { points[i.rem_euclid(n as isize) as usize] } else { points[i.clamp(0, n as isize - 1) as usize] };
    for i in 0..n {
        let along = at(i as isize + 3) - at(i as isize - 3);
        let across = if along.hypot() > 0.0 { Vec2::new(-along.y, along.x) / along.hypot() } else { Vec2::new(1.0, 0.0) };
        let p = points[i];
        let d = |t: f64| depth.between(p.x + across.x * t, p.y + across.y * t);
        let top = [-1.0, -0.5, 0.0, 0.5, 1.0].map(d).into_iter().fold(0.0, f64::max);
        let (mut sum, mut mean) = (d(0.0), 0.0);
        let mut edge = 0.0;
        for way in [-1.0, 1.0] {
            let half = |t: f64| (d((t - 0.5) * way), d(t * way));
            let out = (1..=(2.0 * reach) as usize).map(|k| 0.5 * k as f64).find(|&t| half(t).0 >= 0.5 * top && half(t).1 < 0.5 * top);
            edge += out.map_or(f64::NAN, |t| t - 0.5 + 0.5 * (half(t).0 - 0.5 * top) / (half(t).0 - half(t).1));
            let mut t = 0.5;
            let mut before = f64::MAX;
            while t <= reach {
                let v = d(t * way);
                // Out of this line, or into the next.
                if v < 0.12 * top || v > before + 0.1 * top && before < 0.5 * top {
                    break;
                }
                sum += v;
                mean += v * t * way;
                before = v;
                t += 0.5;
            }
        }
        let shift = (mean / sum.max(1e-9)).clamp(-1.5, 1.5);
        moved.push(p + across * shift);
        widths.push(sum * 0.5 / top.max(1e-6));
        depths.push(top);
        edges.push(edge);
    }
    let mut sorted = widths.clone();
    sorted.sort_by(f64::total_cmp);
    let width = sorted[n / 2];
    // The colour of the line where it is at its darkest: elsewhere it is thinner than a pixel, or pressed less.
    let mut deep: Vec<usize> = (0..n).collect();
    deep.sort_by(|&a, &b| depths[b].total_cmp(&depths[a]));
    let (mut color, mut all) = ([0.0f32; 3], 0.0f32);
    for &i in &deep[..n.div_ceil(3)] {
        let p = moved[i];
        let (x, y) = (p.x.floor() as isize, p.y.floor() as isize);
        if solid.get(x, y) == Some(true) {
            let c = colors.near(x, y);
            (0..3).for_each(|k| color[k] += c[k]);
            all += 1.0;
        }
    }
    if all == 0.0 {
        return None;
    }
    // Thinner than two pixels, how dark it seems says how wide it is; wider, how hard it was pressed.
    let full = depths[deep[n / 6]];
    let inked = |((&w, &d), &edge): ((&f64, &f64), &f64)| {
        let t = ((w - 1.2) / 1.0).clamp(0.0, 1.0);
        let thin = d / (full + (d - full) * t * t * (3.0 - 2.0 * t)).max(d).max(1e-6);
        if edge.is_nan() { edge } else { w.min(1.1 * edge) * thin }
    };
    let ink = widths.iter().zip(&depths).zip(&edges).map(inked).collect();
    let line = Line { points: moved, widths, ink, color: color.map(|c| c / all), width, closed, depth: full };
    // A dot may yet be one of a row.
    (line.length() >= (0.4 * width).max(1.0)).then_some(line)
}

/// A mask down to lines a pixel wide (Zhang and Suen).
fn thinned(on: &mut Grid<bool>) {
    let (w, h) = (on.w, on.h);
    let mut live: Vec<usize> = (0..w * h).filter(|&k| on.at[k]).collect();
    loop {
        let before = live.len();
        for pass in 0..2 {
            let gone = |&k: &usize| {
                let n = around(on, k);
                let count = n.iter().filter(|&&v| v).count();
                let turns = (0..8).filter(|&i| !n[i] && n[(i + 1) % 8]).count();
                // Up, right, down, left are 0, 2, 4, 6.
                let sides = if pass == 0 {
                    !(n[0] && n[2] && n[4]) && !(n[2] && n[4] && n[6])
                } else {
                    !(n[0] && n[2] && n[6]) && !(n[0] && n[4] && n[6])
                };
                (2..=6).contains(&count) && turns == 1 && sides
            };
            let off: Vec<usize> = live.iter().filter(|k| gone(k)).copied().collect();
            off.iter().for_each(|&k| on.at[k] = false);
            live.retain(|&k| on.at[k]);
        }
        if live.len() == before {
            return;
        }
    }
}

/// The eight pixels around, clockwise from the upper.
fn around(on: &Grid<bool>, k: usize) -> [bool; 8] {
    let (x, y) = ((k % on.w) as isize, (k / on.w) as isize);
    [(0, -1), (1, -1), (1, 0), (1, 1), (0, 1), (-1, 1), (-1, 0), (-1, -1)].map(|(i, j)| on.get(x + i, y + j) == Some(true))
}

/// The lines of a mask a pixel wide: from end to end, and straight on where they cross. `half` is how far a pixel of
/// it is from the edge of what was thinned.
fn ways(on: &Grid<bool>, half: impl Fn(usize) -> f64) -> Vec<(Vec<Point>, bool)> {
    let w = on.w;
    let around = |k: usize| {
        let n = around(on, k);
        let to = [k.wrapping_sub(w), k.wrapping_sub(w) + 1, k + 1, k + w + 1, k + w, k + w - 1, k.wrapping_sub(1), k.wrapping_sub(w + 1)];
        // Over a corner only where no side leads there.
        let real = (0..8).filter(move |&i| n[i] && (i % 2 == 0 || !n[(i + 7) % 8] && !n[(i + 1) % 8]));
        real.map(move |i| to[i]).collect::<Vec<usize>>()
    };
    let pixels: Vec<usize> = (0..on.at.len()).filter(|&k| on.at[k]).collect();
    let mut kind: std::collections::HashMap<usize, Vec<usize>> = pixels.iter().map(|&k| (k, around(k))).collect();
    // From a node, an end or a crossing, to the next.
    let node = |kind: &std::collections::HashMap<usize, Vec<usize>>, k: usize| kind[&k].len() != 2;
    let paths = |kind: &std::collections::HashMap<usize, Vec<usize>>| {
        let mut out: Vec<(Vec<usize>, bool)> = Vec::new();
        let mut seen = std::collections::HashSet::new();
        for closed in [false, true] {
            for &k in &pixels {
                if !kind.contains_key(&k) || node(kind, k) == closed || closed && seen.contains(&k) {
                    continue;
                }
                for &to in &kind[&k] {
                    if closed && seen.contains(&k) || !closed && node(kind, to) && to < k {
                        continue;
                    }
                    let (mut path, mut at, mut before) = (vec![k], to, k);
                    if !closed && !node(kind, to) && seen.contains(&to) {
                        continue;
                    }
                    while !node(kind, at) && at != k {
                        path.push(at);
                        seen.insert(at);
                        let next = kind[&at].iter().copied().find(|&n| n != before).unwrap_or(k);
                        (before, at) = (at, next);
                    }
                    if closed {
                        seen.insert(k);
                    } else {
                        path.push(at);
                    }
                    out.push((path, closed));
                }
            }
        }
        out
    };
    // What sticks out of a line no farther than it is wide is its rough edge, not another line. Twice, as what was
    // a crossing may then be none.
    for _ in 0..2 {
        for (path, closed) in paths(&kind) {
            let ends = [path[0], path[path.len() - 1]];
            let free = ends.map(|k| kind.get(&k).is_none_or(|n| n.len() < 2));
            if closed || free == [false, false] || free == [true, true] {
                continue;
            }
            let root = if free[0] { ends[1] } else { ends[0] };
            if (path.len() as f64) < 2.0 * half(root) + 3.0 {
                for &k in path.iter().filter(|&&k| k != root) {
                    for n in kind.remove(&k).unwrap_or_default() {
                        if let Some(n) = kind.get_mut(&n) {
                            n.retain(|&m| m != k);
                        }
                    }
                }
            }
        }
    }
    let all = paths(&kind);
    let point = |k: usize| Point::new((k % w) as f64 + 0.5, (k / w) as f64 + 0.5);
    // Crossings that lie side by side are one.
    let mut nodes: std::collections::HashMap<usize, usize> = std::collections::HashMap::new();
    let mut open: Vec<usize> = kind.keys().copied().filter(|&k| kind[&k].len() > 2).collect();
    open.sort_unstable();
    for &k in &open {
        if nodes.contains_key(&k) {
            continue;
        }
        let mut more = vec![k];
        while let Some(a) = more.pop() {
            nodes.insert(a, k);
            more.extend(kind[&a].iter().copied().filter(|n| kind[n].len() > 2 && !nodes.contains_key(n)));
        }
    }
    let root = |k: usize| nodes.get(&k).copied();
    let all: Vec<(Vec<usize>, bool)> = all
        .into_iter()
        .filter(|(p, _)| p.len() > 2 || root(p[0]).is_none() || root(p[0]) != root(p[p.len() - 1]))
        .collect();
    // At a crossing the two that go on most straight are one line, then the next two.
    let mut at: std::collections::BTreeMap<usize, Vec<(usize, usize)>> = std::collections::BTreeMap::new();
    for (i, (p, closed)) in all.iter().enumerate() {
        if !closed {
            for (end, k) in [(0, p[0]), (1, p[p.len() - 1])] {
                if let Some(r) = root(k) {
                    at.entry(r).or_default().push((i, end));
                }
            }
        }
    }
    let away = |(i, end): (usize, usize)| {
        let p = &all[i].0;
        let far = 7.min(p.len() - 1);
        let (a, b) = if end == 0 { (p[0], p[far]) } else { (p[p.len() - 1], p[p.len() - 1 - far]) };
        (point(b) - point(a)).normalize()
    };
    let mut next: std::collections::HashMap<(usize, usize), (usize, usize)> = std::collections::HashMap::new();
    for on in at.values() {
        let mut pairs = Vec::new();
        for (i, &a) in on.iter().enumerate() {
            pairs.extend(on[..i].iter().filter(|b| b.0 != a.0).map(|&b| (away(a).dot(away(b)), a, b)));
        }
        pairs.sort_by(|a, b| a.0.total_cmp(&b.0));
        for (straight, a, b) in pairs {
            if straight < -0.7 && !next.contains_key(&a) && !next.contains_key(&b) {
                next.insert(a, b);
                next.insert(b, a);
            }
        }
    }
    let mut used = vec![false; all.len()];
    let mut out = Vec::new();
    for i in 0..all.len() {
        if used[i] {
            continue;
        }
        used[i] = true;
        let mut chain = std::collections::VecDeque::from([(i, true)]);
        let mut closed = all[i].1;
        for way in [true, false] {
            while !closed {
                let (b, f) = if way { *chain.back().expect("one") } else { *chain.front().expect("one") };
                let Some(&(to, end)) = next.get(&(b, usize::from(f == way))) else { break };
                if std::mem::replace(&mut used[to], true) {
                    closed = way && to == chain[0].0;
                    break;
                }
                if way { chain.push_back((to, end == 0)) } else { chain.push_front((to, end == 1)) }
            }
        }
        let mut points: Vec<Point> = Vec::new();
        for (b, forward) in chain {
            let p = &all[b].0;
            let part: Vec<Point> = if forward { p.iter().map(|&k| point(k)).collect() } else { p.iter().rev().map(|&k| point(k)).collect() };
            points.extend(part.into_iter().skip(usize::from(!points.is_empty())));
        }
        if closed && points.len() > 2 && points[0] == points[points.len() - 1] {
            points.pop();
        }
        out.push((points, closed));
    }
    out
}
