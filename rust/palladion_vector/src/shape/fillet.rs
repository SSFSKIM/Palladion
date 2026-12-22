//! Rounding corners by circles that touch both edges.
//!
//! An edge runs from one corner to the next, over any number of curves that join smoothly. The circle of
//! a corner touches both its edges and crosses neither; it is found on the curves themselves. For a point of
//! the first edge there is one circle that touches the edge there and has grown until it met the second;
//! that point moves back from the corner until the circle is as large as asked.
use std::cell::RefCell;

use kurbo::{BezPath, CubicBez, ParamCurve, ParamCurveDeriv, PathSeg, Point, Vec2};

use super::boolean::{collapse, positive};
use super::offset::{arc, ends, steady, unit};
use super::{Contour, Shape, ShapeError};

/// Joins that turn by less than this (radians, nearly) are smooth: what rounding to a few digits does to a
/// curve drawn smooth.
const CORNER: f64 = 0.01;
/// How deep an edge may dip into the circle that touches it, of the radius.
const DIP: f64 = 1e-4;
/// The arc's error, and the shortest edge that has a corner at each end, of the shape's extent.
const ERROR: f64 = 1e-7;
const SHORT: f64 = 1e-8;
/// A circle smaller than this, of the shape's extent, is lost in rounding, and the corner stays as it is.
const LEAST: f64 = 1e-7;
/// A circle larger than this, of the shape's extent, fits no corner, and its size would drown the shape's own.
const MOST: f64 = 1e6;

/// A corner of a shape.
#[derive(Clone, Copy, Debug, PartialEq)]
pub struct Corner {
    /// The contour it is on.
    pub contour: usize,
    pub at: Point,
    /// Whether the region is inside the corner's angle (a square's corner) or outside (a notch's).
    pub convex: bool,
}

/// The shape's corners: contour by contour, each from its start.
pub fn corners(shape: &Shape) -> Vec<Corner> {
    let short = SHORT * extent(shape);
    shape.contours.iter().enumerate().flat_map(|(i, c)| rounds(c, i, short)).filter_map(|r| r.corner).collect()
}

/// Rounds `corners(shape)` by `radii`, one for each; zero or less leaves a corner as it is. Returns the shape
/// and the radii the corners got. A radius is reduced only where no circle that size touches both edges, or
/// where the arcs from both ends of an edge would overlap on it: those two shrink by one factor until they
/// meet, as `border-radius` does in CSS, or one alone where the other's other edge already holds it smaller.
pub fn fillet(shape: &Shape, radii: &[f64]) -> Result<(Shape, Vec<f64>), ShapeError> {
    let extent = extent(shape);
    let contours: Vec<Vec<Round>> = shape.contours.iter().enumerate().map(|(i, c)| rounds(c, i, SHORT * extent)).collect();
    if radii.len() != contours.iter().flatten().filter(|r| r.corner.is_some()).count() || radii.iter().any(|r| !r.is_finite()) {
        return Err(ShapeError::Radii);
    }
    let (mut path, mut got) = (BezPath::new(), Vec::with_capacity(radii.len()));
    for (contour, rounds) in shape.contours.iter().zip(&contours) {
        let mut asked = radii[got.len()..].iter();
        let radii: Vec<f64> = rounds.iter().map(|r| r.corner.map_or(0.0, |_| asked.next().unwrap().clamp(0.0, MOST * extent))).collect();
        let circles = share(rounds, &radii, LEAST * extent);
        if circles.iter().any(|c| c.1.is_some()) {
            draw(rounds, &circles, ERROR * extent, &mut path);
        } else {
            path.extend(contour.path.iter());
        }
        got.extend(rounds.iter().zip(&circles).filter(|(r, _)| r.corner.is_some()).map(|(_, c)| c.0));
    }
    // An arc may cut off a hole or run into another contour.
    Ok((positive(&path)?, got))
}

fn extent(shape: &Shape) -> f64 {
    let size = shape.contours.iter().map(|c| c.path.control_box()).reduce(|a, b| a.union(b)).unwrap_or_default();
    size.width().max(size.height())
}

/// A corner and the edge that leaves it, which ends at the contour's next corner.
struct Round {
    /// None halfway round a contour with one corner, whose two edges would else be the same.
    corner: Option<Corner>,
    /// Which way the contour turns: 1 from x to y, -1 the other.
    hand: f64,
    /// tan(turn / 2): the distance from a corner between straight edges to where the unit circle touches them.
    reach: f64,
    /// Forward from this corner, and back from the next one.
    edge: Edge,
    back: Edge,
}

fn rounds(contour: &Contour, index: usize, short: f64) -> Vec<Round> {
    let mut segs: Vec<(PathSeg, Vec2, Vec2)> = collapse(&contour.path, short)
        .segments()
        .filter_map(|s| ends(&s.to_cubic()).map(|(from, to)| (s, from, to)))
        .collect();
    let turn = |segs: &[(PathSeg, Vec2, Vec2)], i: usize| {
        let (into, out) = (segs[(i + segs.len() - 1) % segs.len()].2, segs[i].1);
        (into.cross(out), into.dot(out))
    };
    let mut at: Vec<usize> = (0..segs.len()).filter(|&i| turn(&segs, i).0.abs() > CORNER || turn(&segs, i).1 < 0.0).collect();
    let mut halfway = None;
    if at.len() == 1 {
        segs.rotate_left(at[0]);
        let around = Edge::new(segs.iter().map(|s| s.0));
        let mut half = 0.5 * around.length;
        let lengths = segs.iter().map(|s| Edge::new(std::iter::once(s.0)).length).collect::<Vec<_>>();
        let i = lengths.iter().position(|l| { half -= l; half <= 0.0 }).unwrap_or(segs.len() - 1);
        let t = (1.0 + half / lengths[i]).clamp(0.01, 0.99);
        let (from, to) = (segs[i].0.subsegment(0.0..t), segs[i].0.subsegment(t..1.0));
        let way = unit(segs[i].0.to_cubic().deriv().eval(t).to_vec2()).unwrap_or(segs[i].2);
        let (_, first, last) = segs[i];
        segs.splice(i..=i, [(from, first, way), (to, way, last)]);
        halfway = Some(i + 1);
        at = vec![0, i + 1];
    }
    let n = segs.len();
    at.iter()
        .enumerate()
        .map(|(k, &i)| {
            let end = if k + 1 < at.len() { at[k + 1] } else { at[0] + n };
            let along: Vec<PathSeg> = (i..end).map(|j| segs[j % n].0).collect();
            let (mut sin, cos) = turn(&segs, i);
            let back = Edge::new(std::iter::once(segs[(i + n - 1) % n].0.reverse()));
            let edge = Edge::new(along.iter().copied());
            if cos < 0.0 && sin.abs() < 1e-6 {
                // It turns right back, and which way shows only a little farther along the edges.
                let near = 0.01 * edge.length.min(back.length);
                let from = segs[i].0.start();
                sin = 1e-6f64.copysign((edge.at(near).0 - from).cross(back.at(near).0 - from));
            }
            let hand = if sin > 0.0 { 1.0 } else { -1.0 };
            Round {
                corner: (halfway != Some(i)).then(|| Corner { contour: index, at: segs[i].0.start(), convex: hand > 0.0 }),
                hand,
                reach: sin.abs() / (1.0 + cos).max(1e-12),
                back: Edge::new(along.iter().rev().map(|s| s.reverse())),
                edge,
            }
        })
        .collect()
}

/// A run of curves cut into parts that turn little. Places on it are lengths from its start, measured on
/// each part's chord; past the end it goes on straight.
struct Edge {
    parts: Vec<Part>,
    length: f64,
}

struct Part {
    curve: CubicBez,
    line: bool,
    from: f64,
    length: f64,
    /// How far the curve strays from its chord, at most.
    bow: f64,
    /// Its tightest radius of curvature, nearly: from a point nearer than this one place on it is nearest.
    tight: f64,
}

impl Edge {
    fn new(segs: impl Iterator<Item = PathSeg>) -> Self {
        let mut edge = Edge { parts: Vec::new(), length: 0.0 };
        for s in segs {
            match s {
                // Even in t, as `to_cubic` does not make it.
                PathSeg::Line(l) => edge.add(CubicBez::new(l.p0, l.eval(1.0 / 3.0), l.eval(2.0 / 3.0), l.p1), true, 0),
                _ => edge.add(s.to_cubic(), false, 0),
            }
        }
        edge
    }

    fn add(&mut self, curve: CubicBez, line: bool, depth: u32) {
        let Some((from, to)) = ends(&curve) else { return };
        if !line && depth < 24 && !(steady(&curve, from, 0.955) && steady(&curve, to, 0.955)) {
            let (a, b) = curve.subdivide();
            self.add(a, false, depth + 1);
            self.add(b, false, depth + 1);
            return;
        }
        let length = curve.p0.distance(curve.p3);
        if length > 0.0 {
            let chord = (curve.p3 - curve.p0) / length;
            let far = [curve.p1, curve.p2].map(|p| off(p - curve.p0, chord, length));
            let bow = if line { 0.0 } else { 0.75 * far[0].max(far[1]) };
            let tight = [0.0, 0.25, 0.5, 0.75, 1.0].map(|t| {
                let (v, a) = (curve.deriv().eval(t).to_vec2(), curve.deriv().deriv().eval(t).to_vec2());
                let turn = v.cross(a).abs();
                if line || turn == 0.0 { f64::MAX } else { 0.7 * v.hypot2() * v.hypot() / turn }
            });
            let tight = tight.into_iter().fold(f64::MAX, f64::min);
            self.parts.push(Part { curve, line, from: self.length, length, bow, tight });
            self.length += length;
        }
    }

    fn straight(&self) -> bool {
        self.parts.len() == 1 && self.parts[0].line
    }

    fn index(&self, place: f64) -> usize {
        self.parts.partition_point(|p| p.from <= place).max(1) - 1
    }

    /// The part at `place`, and where on it.
    fn part(&self, place: f64) -> (&Part, f64) {
        let p = &self.parts[self.index(place)];
        (p, ((place - p.from) / p.length).clamp(0.0, 1.0))
    }

    /// The point and the direction at `place`.
    fn at(&self, place: f64) -> (Point, Vec2) {
        let (p, t) = self.part(place);
        let direction = p.direction(t);
        let over = (place - self.length).max(0.0);
        (p.curve.eval(t) + direction * over, direction)
    }

    /// The place nearest to `q`, and how far it is; `on` counts the straight run past the end too.
    fn nearest(&self, q: Point, on: bool) -> (f64, f64) {
        let (end, direction) = self.at(self.length);
        let over = if on { (q - end).dot(direction).max(0.0) } else { 0.0 };
        let mut best = (self.length + over, (end + direction * over - q).hypot());
        for p in &self.parts {
            if p.within(q, best.1) {
                let t = p.nearest(q);
                let d = (p.curve.eval(t) - q).hypot();
                if d < best.1 {
                    best = (p.from + t * p.length, d);
                }
            }
        }
        best
    }

    /// The curves between two places.
    fn draw(&self, from: f64, to: f64, out: &mut BezPath) {
        for p in &self.parts {
            let [a, b] = [from, to].map(|v| ((v - p.from) / p.length).clamp(0.0, 1.0));
            if a >= b {
                continue;
            }
            let c = if (a, b) == (0.0, 1.0) { p.curve } else { p.curve.subsegment(a..b) };
            if p.line { out.line_to(c.p3) } else { out.curve_to(c.p1, c.p2, c.p3) }
        }
    }
}

impl Part {
    fn direction(&self, t: f64) -> Vec2 {
        let v = self.curve.deriv().eval(t).to_vec2();
        // A control point on an end leaves no velocity there.
        let ends = || ends(&self.curve).map(|(from, to)| if t < 0.5 { from } else { to });
        if v.hypot() > 1e-9 * self.length { unit(v) } else { ends() }.unwrap_or(Vec2::new(1.0, 0.0))
    }

    /// Whether the part comes nearer to `q` than `d`, as far as its chord tells.
    fn within(&self, q: Point, d: f64) -> bool {
        off(q - self.curve.p0, (self.curve.p3 - self.curve.p0) / self.length, self.length) < d + self.bow
    }

    fn nearest(&self, q: Point) -> f64 {
        let chord = self.curve.p3 - self.curve.p0;
        let t = ((q - self.curve.p0).dot(chord) / chord.hypot2()).clamp(0.0, 1.0);
        if self.line {
            return t;
        }
        let c = &self.curve;
        let from = c.p0 - q;
        let (u, v, w) = (3.0 * (c.p1 - c.p0), 3.0 * ((c.p2 - c.p1) - (c.p1 - c.p0)), (c.p3 - c.p0) - 3.0 * (c.p2 - c.p1));
        let way = |t: f64| from + (u + (v + w * t) * t) * t;
        // Where the curve's direction is square to the way to `q`, by Newton's method kept to an interval.
        let foot = |mut low: f64, mut high: f64, mut t: f64| {
            for _ in 0..24 {
                let (way, velocity) = (way(t), u + (2.0 * v + 3.0 * w * t) * t);
                let slope = way.dot(velocity);
                if slope < 0.0 { low = t } else { high = t }
                let bend = velocity.hypot2() + way.dot(2.0 * v + 6.0 * w * t);
                let next = t - slope / bend;
                let straight = bend > 0.0 && next > low && next < high;
                let next = if straight { next } else { 0.5 * (low + high) };
                let step = (next - t).abs();
                t = next;
                // The error left is about the step's square.
                if straight && step < 1e-8 || step < 1e-15 {
                    break;
                }
            }
            t
        };
        // At an end the curve may rest, with a control point on it, and has a direction all the same.
        let slope = |t: f64| way(t).dot(self.direction(t));
        let (start, end) = (slope(0.0), slope(1.0));
        if way(0.5).hypot() + 0.5 * self.length + self.bow < self.tight {
            return if start >= 0.0 { 0.0 } else if end <= 0.0 { 1.0 } else { foot(0.0, 1.0, t) };
        }
        // From past the centre of curvature several places may be nearer than those around them.
        let ends = [(0.0, from.hypot2()), (1.0, way(1.0).hypot2())];
        let (mut best, mut near) = if ends[1].1 < ends[0].1 { ends[1] } else { ends[0] };
        let (mut low, mut last) = (0.0, start);
        for high in [0.25, 0.5, 0.75, 1.0] {
            let now = if high == 1.0 { end } else { slope(high) };
            if last < 0.0 && now > 0.0 {
                let t = foot(low, high, t.clamp(low, high));
                let d = way(t).hypot2();
                if d < near {
                    (best, near) = (t, d);
                }
            }
            (low, last) = (high, now);
        }
        best
    }
}

/// How far `p` is from the segment `length` long from the origin along `chord`, a unit vector.
fn off(p: Vec2, chord: Vec2, length: f64) -> f64 {
    let past = p.dot(chord);
    Vec2::new((past - past.clamp(0.0, length)).abs(), p.cross(chord)).hypot()
}

/// Where a corner's circle is.
struct Touch {
    centre: Point,
    /// The places it touches: on the edge before the corner, from the corner back, and on the one after.
    before: f64,
    after: f64,
}

/// The circles that touch both edges of a corner. Each place on the edge before (`back`, run backwards) has one:
/// the circle that touches the edge there, grown until it meets the edge after. How large it gets is kept for the
/// places already looked at, since sharing an edge asks for many radii.
struct Wedge<'a> {
    round: &'a Round,
    back: &'a Edge,
    /// Radii are looked for up to this, well above any asked for: one cut off here says nothing of where it touches.
    most: f64,
    /// Between the edges as they are, and as they would be if they went on straight past their ends.
    stops: [RefCell<Vec<Stop>>; 2],
}

/// A place on the edge before the corner. Where two curves of it meet at a slight turn, the circle rolls about their
/// joint, and `turn` is how far it has, from 0 to 1; elsewhere it is 1.
#[derive(Clone, Copy)]
struct Stop {
    place: f64,
    turn: f64,
    radius: Option<f64>,
    /// Whether it is the best place between its neighbours, not just the best of the three.
    peak: bool,
}

impl<'a> Wedge<'a> {
    fn new(round: &'a Round, back: &'a Edge, asked: f64) -> Self {
        Wedge { round, back, most: 2.0 * asked, stops: Default::default() }
    }

    fn size(&self) -> f64 {
        self.back.length + self.round.edge.length
    }

    /// The circle of radius `r`. Where none touches, but one would if the edges went on straight, it is that one: it
    /// says how much too short the edges are for it.
    fn touch(&self, r: f64) -> Option<Touch> {
        let inside = |t: &Touch| t.before < self.back.length && t.after < self.round.edge.length;
        self.circle(r, false).filter(inside).or_else(|| self.circle(r, true))
    }

    /// The largest circle up to `r`, to a ten-millionth of it, with its radius.
    fn largest(&self, r: f64, least: f64) -> (f64, Option<Touch>) {
        if r <= least {
            return (0.0, None);
        }
        if let Some(t) = self.touch(r) {
            return (r, Some(t));
        }
        let high = r.min(self.peak(false).max(self.peak(true)) * (1.0 - 1e-9));
        if high <= least {
            return (0.0, None);
        }
        if let Some(t) = self.touch(high) {
            return (high, Some(t));
        }
        let (mut low, mut high) = ((0.0, None), high);
        while high - low.0 > 1e-7 * high {
            let mid = 0.5 * (low.0 + high);
            if mid <= least {
                low.0 = mid;
                continue;
            }
            match self.touch(mid) {
                Some(t) => low = (mid, Some(t)),
                None => high = mid,
            }
        }
        if low.1.is_some() { low } else { (0.0, None) }
    }

    /// The places looked at first. A circle's radius changes little between two of them.
    fn begin(&self, on: bool) -> Vec<Stop> {
        let stop = |place, turn| Stop { place, turn, radius: None, peak: false };
        let mut stops = vec![Stop { radius: Some(0.0), ..stop(0.0, 1.0) }];
        let end = if on { 2.0 * self.size() } else { self.back.length };
        // Nearer to the corner than both this and a quarter of the first curves, the edges are as good as straight.
        let straight = 0.5 * self.most * self.round.reach;
        let mut place = 0.25 * straight.min(self.back.parts[0].length).min(self.round.edge.parts[0].length);
        // Edges that bend toward each other at once may leave circles nearer still.
        let mut near = place;
        while near > 1e-9 * end && self.radius(on, near, 1.0, self.most) == 0.0 {
            near *= 0.5;
            stops.push(stop(near, 1.0));
        }
        while place < end {
            stops.push(stop(place, 1.0));
            place *= 1.2;
        }
        stops.push(stop(end, 1.0));
        for pair in self.back.parts.windows(2) {
            if pair[0].direction(1.0).dot(pair[1].direction(0.0)) < 1.0 - 1e-14 {
                stops.extend([stop(pair[1].from, 0.0), stop(pair[1].from, 1.0)]);
            }
        }
        stops.sort_by(|a, b| a.place.total_cmp(&b.place).then(a.turn.total_cmp(&b.turn)));
        stops
    }

    /// The point at a stop, and the way from it to the circle's centre.
    fn normal(&self, place: f64, turn: f64) -> (Point, Vec2) {
        let i = self.back.index(place);
        let (at, mut direction) = self.back.at(place);
        if turn < 1.0 && i > 0 && self.back.parts[i].from == place {
            let before = self.back.parts[i - 1].direction(1.0);
            direction = unit(before.lerp(direction, turn)).unwrap_or(direction);
        }
        // The direction of travel on the edge before is against `back`'s.
        (at, Vec2::new(direction.y, -direction.x) * self.round.hand)
    }

    /// The radius of the circle that touches the edge before at a stop and has grown to touch the edge after; 0 where
    /// it would come at that edge from its other side, or on the corner. No more than `most`.
    fn radius(&self, on: bool, place: f64, turn: f64, most: f64) -> f64 {
        let (at, normal) = self.normal(place, turn);
        let edge = &self.round.edge;
        let mut r = most;
        let mut met = None; // the place and the point there
        // The circle that touches at `at` and passes through a point of the edge inside this one is smaller; the
        // point deepest inside gives the next, and the third or fourth is the last.
        let mut shrink = |nearest: &dyn Fn(Point, f64) -> Option<(f64, Point)>| {
            for _ in 0..32 {
                let centre = at + normal * r;
                let Some(to) = nearest(centre, r) else { break };
                let v = to.1 - at;
                let next = v.hypot2() / (2.0 * normal.dot(v));
                if (to.1 - centre).hypot2() >= r * r || !(next >= 0.0 && next < r) {
                    break;
                }
                let last = r - next < 1e-9 * r;
                (r, met) = (next, Some(to));
                if last {
                    break;
                }
            }
        };
        for p in &edge.parts {
            shrink(&|centre, within| {
                p.within(centre, within).then(|| {
                    let t = p.nearest(centre);
                    (p.from + t * p.length, p.curve.eval(t))
                })
            });
        }
        if on {
            let (end, direction) = edge.at(edge.length);
            shrink(&|centre, _| {
                let over = (centre - end).dot(direction);
                (over > 0.0).then(|| (edge.length + over, end + direction * over))
            });
        }
        let centre = at + normal * r;
        let place = met.map_or_else(|| edge.nearest(centre, on).0, |m| m.0);
        let (foot, along) = edge.at(place);
        if (place > 0.0 || met.is_none()) && along.cross(centre - foot) * self.round.hand > 0.0 { r } else { 0.0 }
    }

    fn known(&self, on: bool, stops: &mut [Stop], i: usize) -> f64 {
        let s = &mut stops[i];
        *s.radius.get_or_insert_with(|| self.radius(on, s.place, s.turn, self.most))
    }

    /// Finds the best place between a stop better than its neighbours and those, and adds it. Returns where.
    fn climb(&self, on: bool, stops: &mut Vec<Stop>, i: usize) -> usize {
        let around = [stops[i - 1], stops[i], stops[i + 1]];
        let of = |x: f64| {
            let j = x.min(1.0) as usize;
            between(&around[j], &around[(j + 1).min(2)], x - j as f64)
        };
        let radius = |x: f64| { let (place, turn) = of(x); self.radius(on, place, turn, self.most) };
        const STEP: f64 = 0.618033988749895;
        let (mut low, mut high) = (0.0, 2.0);
        let (mut a, mut b) = (high - STEP * (high - low), low + STEP * (high - low));
        let (mut at_a, mut at_b) = (radius(a), radius(b));
        for _ in 0..36 {
            if at_a >= at_b {
                (high, b, at_b) = (b, a, at_a);
                a = high - STEP * (high - low);
                at_a = radius(a);
            } else {
                (low, a, at_a) = (a, b, at_b);
                b = low + STEP * (high - low);
                at_b = radius(b);
            }
        }
        let (x, best) = if at_a >= at_b { (a, at_a) } else { (b, at_b) };
        stops[i].peak = true;
        if best <= around[1].radius.unwrap_or(0.0) {
            return i;
        }
        let (place, turn) = of(x);
        let new = if x < 1.0 { i } else { i + 1 };
        stops.insert(new, Stop { place, turn, radius: Some(best), peak: true });
        new
    }

    /// The largest radius at any place.
    fn peak(&self, on: bool) -> f64 {
        let mut stops = self.stops[usize::from(on)].borrow_mut();
        if stops.is_empty() {
            return 0.0; // between straight edges
        }
        let best = (0..stops.len()).map(|i| (self.known(on, &mut stops, i), i)).max_by(|a, b| a.0.total_cmp(&b.0));
        let (radius, i) = best.unwrap();
        if i == 0 || i + 1 == stops.len() || stops[i].peak {
            return radius;
        }
        let i = self.climb(on, &mut stops, i);
        self.known(on, &mut stops, i)
    }

    fn circle(&self, r: f64, on: bool) -> Option<Touch> {
        let edge = &self.round.edge;
        let straight = r * self.round.reach;
        if self.back.straight() && edge.straight() {
            let (at, normal) = self.normal(straight, 1.0);
            return Some(Touch { centre: at + normal * r, before: straight, after: straight });
        }
        let small = 1e-11 * r;
        let mut stops = self.stops[usize::from(on)].borrow_mut();
        if stops.is_empty() {
            *stops = self.begin(on);
        }
        // The first place where the circle is large enough. Between curves it may be far from `straight`, or nowhere.
        let mut i = 0;
        loop {
            i += 1;
            if i == stops.len() {
                return None;
            }
            let now = self.known(on, &mut stops, i);
            if now >= r {
                break;
            }
            // A circle about as wide as the shape touches only in a short stretch, between two stops; and where the
            // edge before turns away, the largest is at the end of what faces the edge after.
            if i > 1 && !stops[i - 1].peak {
                let (last, before) = (stops[i - 1].radius.unwrap(), self.known(on, &mut stops, i - 2));
                if last > before && last >= now && (last > 0.95 * r || now < 0.5 * last) {
                    let count = stops.len();
                    let top = self.climb(on, &mut stops, i - 1);
                    if self.known(on, &mut stops, top) >= r {
                        i = top;
                        break;
                    }
                    i += stops.len() - count;
                }
            }
        }
        let (a, b) = (stops[i - 1], stops[i]);
        let [below, above] = [a, b].map(|s| r - s.radius.unwrap());
        let (place, turn) = if above >= -small {
            (b.place, b.turn)
        } else if below <= small {
            (a.place, a.turn)
        } else {
            let short = |x: f64| {
                let (place, turn) = between(&a, &b, x);
                r - self.radius(on, place, turn, b.radius.unwrap())
            };
            let (low, high) = crossing(short, below, above, small);
            let (place, turn) = between(&a, &b, high);
            if low == high {
                stops.insert(i, Stop { place, turn, radius: Some(r), peak: false });
            }
            (place, turn)
        };
        let (at, normal) = self.normal(place, turn);
        let centre = at + normal * r;
        // It may have passed from one part of the second edge to another without touching either.
        let (after, distance) = edge.nearest(centre, on);
        // Where the edges bend against the corner's turn, the arc between the two would run the other way.
        let onward = (at - centre).cross(edge.at(after).0 - centre) * self.round.hand > 0.0;
        let fits = onward && (distance - r).abs() <= r * DIP && self.back.nearest(centre, on).1 >= r * (1.0 - DIP);
        fits.then_some(Touch { centre, before: place, after })
    }
}

/// The place and the turn `x` of the way from one stop to the next.
fn between(a: &Stop, b: &Stop, x: f64) -> (f64, f64) {
    if a.place == b.place {
        (a.place, a.turn + x * (b.turn - a.turn))
    } else if x == 0.0 {
        (a.place, a.turn)
    } else if x == 1.0 {
        (b.place, b.turn)
    } else {
        (a.place + x * (b.place - a.place), 1.0)
    }
}

/// Where `f` falls from above 0 to 0 or below, between 0 and 1: a place where it is within `small` of 0, or else two
/// near places on both sides of a jump. `above` and `below` are `f(0)` and `f(1)`. By Chandrupatla's method: a
/// parabola through the last three places where they lie nearly on one, else the middle.
fn crossing(f: impl Fn(f64) -> f64, above: f64, below: f64, small: f64) -> (f64, f64) {
    // The last place, the one across from it, and the one before.
    let (mut a, mut b) = ((1.0, below), (0.0, above));
    let mut c;
    if above <= 0.0 {
        return (0.0, 0.0);
    }
    let mut part = below / (below - above);
    let (mut low, mut high) = (0.0, 1.0);
    for _ in 0..100 {
        let x = a.0 + part * (b.0 - a.0);
        let now = (x, f(x));
        if now.1.abs() <= small {
            return (x, x);
        }
        if (now.1 > 0.0) == (a.1 > 0.0) {
            c = a;
        } else {
            (c, b) = (b, a);
        }
        a = now;
        (low, high) = if a.1 > 0.0 { (a.0, b.0) } else { (b.0, a.0) };
        let least = 1e-11 * high / (high - low);
        if !(least < 0.5) {
            break;
        }
        let (xi, phi) = ((a.0 - b.0) / (c.0 - b.0), (a.1 - b.1) / (c.1 - b.1));
        part = if phi * phi < xi && (1.0 - phi) * (1.0 - phi) < 1.0 - xi {
            a.1 / (b.1 - a.1) * (c.1 / (b.1 - c.1)) + (c.0 - a.0) / (b.0 - a.0) * (a.1 / (c.1 - a.1)) * (b.1 / (c.1 - b.1))
        } else {
            0.5
        };
        part = if part.is_finite() { part.clamp(least, 1.0 - least) } else { 0.5 };
    }
    (low, high)
}

/// The circles the corners of one contour get, with their radii; none where the corner stays.
fn share(rounds: &[Round], radii: &[f64], least: f64) -> Vec<(f64, Option<Touch>)> {
    let n = rounds.len();
    let wedges: Vec<Wedge> = (0..n).map(|i| Wedge::new(&rounds[i], &rounds[(i + n - 1) % n].back, radii[i])).collect();
    let mut got: Vec<(f64, Option<Touch>)> = wedges.iter().zip(radii).map(|(w, &r)| w.largest(r, least)).collect();
    // Once is enough, except where a smaller circle of a corner between curves reaches farther along them.
    for pass in 0.. {
        let left = |i: usize, after: Option<&Touch>, before: Option<&Touch>| {
            rounds[i].edge.length - after.map_or(0.0, |t| t.after) - before.map_or(0.0, |t| t.before)
        };
        let fits = |i: usize| left(i, got[i].1.as_ref(), got[(i + 1) % n].1.as_ref()) >= -2e-10 * rounds[i].edge.length;
        let tight: Vec<bool> = (0..n).map(|i| !fits(i)).collect();
        if !tight.contains(&true) {
            break;
        }
        // All radii grow from nothing by one factor. Where an edge is full its two corners stop, and the rest go
        // on: a corner is held back only by its own edges, and no more than they need.
        let mut stopped: Vec<Option<f64>> = vec![None; n];
        // The factor at which edge `i` is full.
        let full = |i: usize, stopped: &[Option<f64>]| {
            let j = (i + 1) % n;
            let grown = |f: f64| {
                let [a, b] = [i, j].map(|k| {
                    let r = stopped[k].unwrap_or(f) * got[k].0;
                    (r > least).then(|| wedges[k].touch(r))
                });
                if matches!(a, Some(None)) || matches!(b, Some(None)) {
                    return -rounds[i].edge.length;
                }
                left(i, a.flatten().as_ref(), b.flatten().as_ref())
            };
            if stopped[i].is_some() && stopped[j].is_some() {
                return 1.0;
            }
            let whole = grown(1.0);
            if whole >= 0.0 {
                return 1.0;
            }
            crossing(grown, grown(0.0), whole, 1e-10 * rounds[i].edge.length).0
        };
        let mut factors: Vec<f64> = (0..n).map(|i| if tight[i] { full(i, &stopped) } else { 1.0 }).collect();
        loop {
            let i = (0..n).min_by(|&a, &b| factors[a].total_cmp(&factors[b])).unwrap();
            let factor = factors[i];
            if factor >= 1.0 {
                break;
            }
            for k in [i, (i + 1) % n] {
                stopped[k].get_or_insert(if pass < 8 { factor } else { 0.0 });
            }
            factors[i] = 1.0;
            for k in [(i + n - 1) % n, (i + 1) % n] {
                if factors[k] < 1.0 {
                    factors[k] = full(k, &stopped).max(factor);
                }
            }
        }
        // One that is not full by now was measured with another circle of the same radius: a search that has seen more
        // may find it nearer to the corner. It is measured again.
        for i in (0..n).filter(|&i| tight[i]) {
            for k in [i, (i + 1) % n] {
                stopped[k].get_or_insert(if pass < 8 { 1.0 } else { 0.0 });
            }
        }
        for i in 0..n {
            if let Some(f) = stopped[i] {
                got[i] = wedges[i].largest(got[i].0 * f, least);
            }
        }
    }
    got
}

/// Adds the contour with its corners rounded.
fn draw(rounds: &[Round], circles: &[(f64, Option<Touch>)], error: f64, out: &mut BezPath) {
    let n = rounds.len();
    // From where the first corner's arc ends, round to it again.
    let after = |i: usize| circles[i].1.as_ref().map_or(0.0, |t| t.after);
    out.move_to(rounds[0].edge.at(after(0)).0);
    for i in 0..n {
        let j = (i + 1) % n;
        let edge = &rounds[i].edge;
        let (radius, Some(t)) = &circles[j] else {
            edge.draw(after(i), edge.length, out);
            continue;
        };
        edge.draw(after(i), edge.length - t.before, out);
        let (from, to) = (rounds[i].back.at(t.before).0, rounds[j].edge.at(t.after).0);
        out.line_to(from); // no longer than rounding
        arc(out, t.centre, from - t.centre, to - t.centre, rounds[j].hand, *radius, error);
    }
    out.close_path();
}
