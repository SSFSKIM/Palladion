//! The borders between areas, each one curve that both sides have.
//!
//! The picture's pixels are the corners of a net. Where two neighbours belong to different areas a border crosses the
//! side between them, as far along as their colours say; in each square of the net the crossings on its sides are
//! joined. Where three areas meet the borders end, in a joint.
use std::collections::HashMap;

use kurbo::{BezPath, Point, Shape, Vec2};

use super::field::Grid;
use super::fit::{Cubic, Run, fit, keep_in};

/// A border from joint to joint, or closed, with one area on its left all along and one on its right.
pub struct Border {
    pub left: u32,
    pub right: u32,
    /// The joints it runs between; `None` for a closed one.
    pub ends: Option<[usize; 2]>,
    pub points: Vec<Point>,
    pub begins: Point,
    pub curves: Vec<Cubic>,
}

pub struct Map {
    pub borders: Vec<Border>,
    /// For each area the closed ways around it, itself on the left; a border by its place, and whether forwards.
    pub loops: Vec<Vec<Vec<(usize, bool)>>>,
}

impl Map {
    /// Whether all that a closed way goes round, but for `area` whose way it is, is `so`: what lies in it, and in that.
    pub fn holds_only(&self, way: &[(usize, bool)], area: usize, so: impl Fn(u32) -> bool) -> bool {
        let beyond = |&(b, forward): &(usize, bool)| if forward { self.borders[b].right } else { self.borders[b].left };
        let mut open: Vec<u32> = way.iter().map(beyond).collect();
        let mut seen: std::collections::HashSet<u32> = open.iter().copied().collect();
        while let Some(a) = open.pop() {
            if !so(a) {
                return false;
            }
            for next in self.loops[a as usize].iter().flatten().map(beyond) {
                if next as usize != area && seen.insert(next) {
                    open.push(next);
                }
            }
        }
        true
    }
}

/// The sides of a square of the net, clockwise from the upper.
const SIDES: usize = 4;

struct Net<'a> {
    ids: &'a Grid<u32>,
}

/// A side of the net: between a pixel and the one right of it, or the one below it.
#[derive(Clone, Copy, PartialEq, Eq, Hash)]
struct Side {
    x: i32,
    y: i32,
    down: bool,
}

impl Net<'_> {
    fn id(&self, x: i32, y: i32) -> u32 {
        self.ids.get(x as isize, y as isize).unwrap_or(0)
    }

    /// The side `k` of the square whose upper left corner is the pixel (x, y).
    fn side(x: i32, y: i32, k: usize) -> Side {
        match k {
            0 => Side { x, y, down: false },
            1 => Side { x: x + 1, y, down: true },
            2 => Side { x, y: y + 1, down: false },
            _ => Side { x, y, down: true },
        }
    }

    fn crossed(&self, x: i32, y: i32) -> [bool; SIDES] {
        let [a, b, c, d] = self.corners(x, y);
        [a != b, b != c, c != d, d != a]
    }

    /// Clockwise from the upper left.
    fn corners(&self, x: i32, y: i32) -> [u32; 4] {
        [self.id(x, y), self.id(x + 1, y), self.id(x + 1, y + 1), self.id(x, y + 1)]
    }
}

impl Map {
    /// `cross` says for two neighbouring pixels of different areas how far from the first to the second the border is.
    /// Every point then goes where `moved` says, which keeps their order.
    /// `count` is the number of areas with the ground, which is 0; `tolerance` how far a curve may be off, and `rough` how
    /// far the picture's edges stray (`fit`).
    pub fn new(ids: &Grid<u32>, count: usize, [tolerance, rough]: [f64; 2], cross: impl Fn([i32; 2], [i32; 2]) -> f64, moved: impl Fn(Point) -> Point) -> Map {
        let net = Net { ids };
        let (w, h) = (ids.w as i32, ids.h as i32);
        let place = |s: Side| {
            let to = if s.down { [s.x, s.y + 1] } else { [s.x + 1, s.y] };
            let t = cross([s.x, s.y], to);
            let (x, y) = (f64::from(s.x) + 0.5, f64::from(s.y) + 0.5);
            moved(if s.down { Point::new(x, y + t) } else { Point::new(x + t, y) })
        };
        // In a square with two crossings, or four of two areas, where a border goes on; else the joint.
        let onward = |x: i32, y: i32, k: usize| -> Option<usize> {
            let crossed = net.crossed(x, y);
            match crossed.iter().filter(|&&c| c).count() {
                2 => (0..SIDES).find(|&j| j != k && crossed[j]),
                4 => {
                    let [a, b, c, d] = net.corners(x, y);
                    (a == c && b == d).then(|| if a > b { [1, 0, 3, 2][k] } else { [3, 2, 1, 0][k] })
                }
                _ => None,
            }
        };
        let joint = |x: i32, y: i32| {
            let n = net.crossed(x, y).iter().filter(|&&c| c).count();
            n > 2 && onward(x, y, 0).is_none()
        };
        let mut joints: Vec<Point> = Vec::new();
        let mut at: HashMap<(i32, i32), usize> = HashMap::new();
        let mut borders: Vec<Border> = Vec::new();
        // At each joint, by the side it leaves through: the border and whether it goes out forwards.
        let mut leaves: Vec<[Option<(usize, bool)>; SIDES]> = Vec::new();
        let mut seen: Grid<[bool; 2]> = Grid::new(ids.w + 1, ids.h + 1, [false; 2]);
        let cell = |s: Side| (s.y + 1) as usize * (w as usize + 1) + (s.x + 1) as usize;
        for y in -1..h {
            for x in -1..w {
                if joint(x, y) {
                    at.insert((x, y), joints.len());
                    let crossed = net.crossed(x, y);
                    let on: Vec<Point> = (0..SIDES).filter(|&k| crossed[k]).map(|k| place(Net::side(x, y, k))).collect();
                    joints.push((on.iter().map(|p| p.to_vec2()).sum::<Vec2>() / on.len() as f64).to_point());
                    leaves.push([None; SIDES]);
                }
            }
        }
        // The square on the other side, and what the side is called there.
        let over = |x: i32, y: i32, k: usize| match k {
            0 => (x, y - 1, 2),
            1 => (x + 1, y, 3),
            2 => (x, y + 1, 0),
            _ => (x - 1, y, 1),
        };
        // Leaving a square by a side, what lies on the left.
        let sides = |x: i32, y: i32, k: usize| {
            let c = net.corners(x, y);
            (c[k], c[(k + 1) % 4])
        };
        let mut follow = |x0: i32, y0: i32, k0: usize, from: Option<usize>, borders: &mut Vec<Border>| {
            let (left, right) = sides(x0, y0, k0);
            let mut points = Vec::new();
            let (mut x, mut y, mut k) = (x0, y0, k0);
            loop {
                let s = Net::side(x, y, k);
                let c = cell(s);
                if seen.at[c][usize::from(s.down)] {
                    if points.is_empty() {
                        return None;
                    }
                    // Round once.
                    borders.push(Border { left, right, ends: None, points, begins: Point::ZERO, curves: Vec::new() });
                    return None;
                }
                seen.at[c][usize::from(s.down)] = true;
                points.push(place(s));
                let (nx, ny, side) = over(x, y, k);
                match onward(nx, ny, side) {
                    Some(next) => (x, y, k) = (nx, ny, next),
                    None => {
                        let to = at[&(nx, ny)];
                        let ends = from.map(|f| [f, to]);
                        borders.push(Border { left, right, ends, points, begins: Point::ZERO, curves: Vec::new() });
                        return Some((to, side));
                    }
                }
            }
        };
        let mut all: Vec<_> = at.iter().map(|(&(x, y), &j)| (j, x, y)).collect();
        all.sort_unstable();
        for (j, x, y) in all {
            for k in 0..SIDES {
                if net.crossed(x, y)[k] && leaves[j][k].is_none() {
                    let me = borders.len();
                    if let Some((to, side)) = follow(x, y, k, Some(j), &mut borders) {
                        leaves[j][k] = Some((me, true));
                        leaves[to][side] = Some((me, false));
                    }
                }
            }
        }
        for y in -1..h {
            for x in -1..w {
                for k in [1, 2] {
                    if net.crossed(x, y)[k] && !joint(x, y) {
                        follow(x, y, k, None, &mut borders);
                    }
                }
            }
        }
        let mut map = Map { loops: loops(&borders, &leaves, count), borders };
        map.curves(&joints, tolerance, rough);
        map.boxed();
        map
    }

    /// Leaves no handle outside the box of an area whose border it is on.
    fn boxed(&mut self) {
        for _ in 0..3 {
            let mut cut = false;
            for area in 1..self.loops.len() {
                let own: Vec<usize> = self.loops[area].iter().flatten().map(|w| w.0).collect();
                let boxes = own.iter().map(|&b| {
                    let b = &self.borders[b];
                    let mut path = BezPath::new();
                    path.move_to(b.begins);
                    b.curves.iter().for_each(|[p, q, r]| path.curve_to(*p, *q, *r));
                    path.bounding_box()
                });
                let Some(within) = boxes.reduce(|a, b| a.union(b)) else { continue };
                for b in own {
                    let b = &mut self.borders[b];
                    cut |= keep_in(b.begins, &mut b.curves, within);
                }
            }
            if !cut {
                break;
            }
        }
    }

    /// Fits the borders: two that go on into one another at a joint as one, so that an edge doesn't bend where
    /// something ends at it.
    fn curves(&mut self, joints: &[Point], tolerance: f64, rough: f64) {
        let borders = &mut self.borders;
        let mut at: Vec<Vec<(usize, usize)>> = vec![Vec::new(); joints.len()];
        for (i, b) in borders.iter().enumerate() {
            if let Some(e) = b.ends {
                at[e[0]].push((i, 0));
                at[e[1]].push((i, 1));
            }
        }
        // Out of a joint along a border, some pixels far.
        let away = |b: &Border, end: usize, j: Point| {
            let n = b.points.len();
            let k = 5.min(n - 1);
            let p = if end == 0 { b.points[k] } else { b.points[n - 1 - k] };
            (p - j).normalize()
        };
        let mut next: HashMap<(usize, usize), (usize, usize)> = HashMap::new();
        for (j, on) in at.iter().enumerate() {
            let mut best = (-0.8, None);
            for (i, &a) in on.iter().enumerate() {
                for &b in &on[..i] {
                    let straight = away(&borders[a.0], a.1, joints[j]).dot(away(&borders[b.0], b.1, joints[j]));
                    if straight < best.0 && a.0 != b.0 {
                        best = (straight, Some((a, b)));
                    }
                }
            }
            if let (_, Some((a, b))) = best {
                next.insert(a, b);
                next.insert(b, a);
            }
        }
        // Strands: borders one after the other, each with its direction.
        let mut used = vec![false; borders.len()];
        let mut strands: Vec<(Vec<(usize, bool)>, bool)> = Vec::new();
        for i in 0..borders.len() {
            if used[i] {
                continue;
            }
            let mut strand = std::collections::VecDeque::from([(i, true)]);
            used[i] = true;
            let mut closed = borders[i].ends.is_none();
            while !closed {
                let &(b, forward) = strand.back().expect("one at least");
                let Some(&(to, end)) = next.get(&(b, usize::from(forward))) else { break };
                if used[to] {
                    closed = to == strand[0].0;
                    break;
                }
                used[to] = true;
                strand.push_back((to, end == 0));
            }
            while !closed {
                let &(b, forward) = strand.front().expect("one at least");
                let Some(&(to, end)) = next.get(&(b, usize::from(!forward))) else { break };
                if used[to] {
                    break;
                }
                used[to] = true;
                strand.push_front((to, end == 1));
            }
            strands.push((strand.into(), closed));
        }
        // First the joints go where the strands through them pass, then the strands that end there follow.
        let mut joints = joints.to_vec();
        let run = |strand: &[(usize, bool)], closed: bool, joints: &[Point], borders: &[Border]| {
            let (mut points, mut keep) = (Vec::new(), Vec::new());
            for (k, &(b, forward)) in strand.iter().enumerate() {
                let b = &borders[b];
                if let Some(e) = b.ends {
                    if k > 0 || closed {
                        keep.push(points.len());
                    }
                    points.push(joints[e[usize::from(!forward)]]);
                }
                if forward { points.extend(&b.points) } else { points.extend(b.points.iter().rev()) }
            }
            if let (Some(&(b, forward)), false) = (strand.last(), closed) {
                points.extend(borders[b].ends.map(|e| joints[e[usize::from(forward)]]));
            }
            Run { points, closed, keep }
        };
        let through = |strand: &[(usize, bool)], closed: bool, borders: &[Border]| -> Vec<usize> {
            let first = usize::from(!closed);
            strand[first..].iter().filter_map(|&(b, f)| borders[b].ends.map(|e| e[usize::from(!f)])).collect()
        };
        let mut fitted = vec![false; strands.len()];
        for round in 0..2 {
            for (i, (strand, closed)) in strands.iter().enumerate() {
                let passes = through(strand, *closed, borders);
                if fitted[i] || round == 0 && passes.is_empty() {
                    continue;
                }
                fitted[i] = true;
                let r = run(strand, *closed, &joints, borders);
                let f = fit(&r, tolerance, rough, true);
                // Each curve goes to the border whose points it runs along.
                let mut starts = Vec::with_capacity(strand.len());
                let mut n = 0;
                for &(b, _) in strand {
                    starts.push(n);
                    n += borders[b].points.len() + usize::from(borders[b].ends.is_some());
                }
                let mut from = f.begins;
                let mut parts: Vec<Vec<(usize, Point, Cubic)>> = vec![Vec::new(); strand.len()];
                for (end, c) in f.curves {
                    // It ends at `end`, so it lies in the part that has the place before.
                    let place = if end == 0 { r.points.len() - 1 } else { end - 1 };
                    let part = starts.partition_point(|&s| s <= place) - 1;
                    parts[part].push((place, from, c));
                    from = c[2];
                }
                for (k, &(b, forward)) in strand.iter().enumerate() {
                    let mut curves = std::mem::take(&mut parts[k]);
                    let b = &mut borders[b];
                    if curves.is_empty() {
                        continue;
                    }
                    if b.ends.is_some() {
                        // Of a closed strand that began amid a border the part before its beginning comes last.
                        curves.sort_by_key(|c| c.0);
                    }
                    if forward {
                        b.begins = curves[0].1;
                        b.curves = curves.iter().map(|c| c.2).collect();
                    } else {
                        b.begins = curves[curves.len() - 1].2[2];
                        b.curves = curves.iter().rev().map(|&(_, from, [p, q, _])| [q, p, from]).collect();
                    }
                }
                if round == 0 {
                    for &(b, forward) in &strand[usize::from(!closed)..] {
                        let b = &borders[b];
                        if let (Some(e), Some(last)) = (b.ends, b.curves.last()) {
                            joints[e[usize::from(!forward)]] = if forward { b.begins } else { last[2] };
                        }
                    }
                }
            }
        }
        // Every border ends right at its joints.
        for b in borders.iter_mut() {
            let (Some(e), Some(last)) = (b.ends, b.curves.len().checked_sub(1)) else { continue };
            let by = joints[e[0]] - b.begins;
            b.begins += by;
            b.curves[0][0] += by;
            let by = joints[e[1]] - b.curves[last][2];
            b.curves[last][1] += by;
            b.curves[last][2] += by;
        }
    }
}

/// The ways around each area: at a joint it is the next border clockwise that keeps the area on the left.
fn loops(borders: &[Border], leaves: &[[Option<(usize, bool)>; SIDES]], count: usize) -> Vec<Vec<Vec<(usize, bool)>>> {
    let mut sides = vec![[0; 2]; borders.len()];
    for on in leaves {
        for (k, leaf) in on.iter().enumerate() {
            if let Some((b, forward)) = *leaf {
                sides[b][usize::from(!forward)] = k;
            }
        }
    }
    let mut out = vec![Vec::new(); count];
    let mut seen = vec![[false; 2]; borders.len()];
    for start in 0..borders.len() {
        for forward in [true, false] {
            let mut way = Vec::new();
            let (mut b, mut f) = (start, forward);
            while !std::mem::replace(&mut seen[b][usize::from(f)], true) {
                way.push((b, f));
                let Some(e) = borders[b].ends else { break };
                let end = usize::from(f);
                let (j, k) = (e[end], sides[b][end]);
                let next = (1..=SIDES).find_map(|d| leaves[j][(k + d) % SIDES]);
                (b, f) = next.expect("a border comes back at the least");
            }
            if !way.is_empty() {
                let area = if forward { borders[start].left } else { borders[start].right };
                out[area as usize].push(way);
            }
        }
    }
    out
}
