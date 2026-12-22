//! Rounding corners by circles that touch both edges.
//!
//! An edge runs from one corner to the next, over any number of curves that join smoothly. The circle of
//! a corner touches both its edges and crosses neither; it is found on the curves themselves, by moving
//! the point where it touches the first edge back from the corner until it reaches the second.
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
/// meet, as `border-radius` does in CSS.
pub fn fillet(shape: &Shape, radii: &[f64]) -> Result<(Shape, Vec<f64>), ShapeError> {
    let extent = extent(shape);
    let contours: Vec<Vec<Round>> = shape.contours.iter().enumerate().map(|(i, c)| rounds(c, i, SHORT * extent)).collect();
    if radii.len() != contours.iter().flatten().filter(|r| r.corner.is_some()).count() || radii.iter().any(|r| !r.is_finite()) {
        return Err(ShapeError::Radii);
    }
    let (mut path, mut got) = (BezPath::new(), Vec::with_capacity(radii.len()));
    for (contour, rounds) in shape.contours.iter().zip(&contours) {
        let mut asked = radii[got.len()..].iter();
        let radii: Vec<f64> = rounds.iter().map(|r| r.corner.map_or(0.0, |_| asked.next().unwrap().max(0.0))).collect();
        let radii = share(rounds, &radii);
        if radii.iter().any(|&r| r > 0.0) {
            draw(rounds, &radii, ERROR * extent, &mut path);
        } else {
            path.extend(contour.path.iter());
        }
        got.extend(rounds.iter().zip(&radii).filter(|(r, _)| r.corner.is_some()).map(|(_, r)| r));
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
            let (sin, cos) = turn(&segs, i);
            let hand = if sin > 0.0 { 1.0 } else { -1.0 };
            Round {
                corner: (halfway != Some(i)).then(|| Corner { contour: index, at: segs[i].0.start(), convex: hand > 0.0 }),
                hand,
                reach: sin.abs() / (1.0 + cos).max(1e-12),
                back: Edge::new(along.iter().rev().map(|s| s.reverse())),
                edge: Edge::new(along.into_iter()),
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
            self.parts.push(Part { curve, line, from: self.length, length });
            self.length += length;
        }
    }

    /// The part at `place`, and where on it.
    fn part(&self, place: f64) -> (&Part, f64) {
        let i = self.parts.partition_point(|p| p.from <= place).max(1) - 1;
        let p = &self.parts[i];
        (p, ((place - p.from) / p.length).clamp(0.0, 1.0))
    }

    /// The point and the direction at `place`.
    fn at(&self, place: f64) -> (Point, Vec2) {
        let (p, t) = self.part(place);
        let direction = p.direction(t);
        let over = (place - self.length).max(0.0);
        (p.curve.eval(t) + direction * over, direction)
    }

    /// The place nearest to `q`, and how far it is.
    fn nearest(&self, q: Point) -> (f64, f64) {
        let (end, direction) = self.at(self.length);
        let over = (q - end).dot(direction).max(0.0);
        let mut best = (self.length + over, (end + direction * over - q).hypot2());
        for p in &self.parts {
            if p.outside(q) < best.1 {
                let t = p.nearest(q);
                let d = (p.curve.eval(t) - q).hypot2();
                if d < best.1 {
                    best = (p.from + t * p.length, d);
                }
            }
        }
        (best.0, best.1.sqrt())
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

    /// The square of a distance no greater than from `q` to the part.
    fn outside(&self, q: Point) -> f64 {
        let c = &self.curve;
        let gap = |v: f64, of: [f64; 4]| {
            let (low, high) = of.into_iter().fold((f64::MAX, f64::MIN), |(l, h), x| (l.min(x), h.max(x)));
            (low - v).max(v - high).max(0.0)
        };
        Vec2::new(gap(q.x, [c.p0.x, c.p1.x, c.p2.x, c.p3.x]), gap(q.y, [c.p0.y, c.p1.y, c.p2.y, c.p3.y])).hypot2()
    }

    fn nearest(&self, q: Point) -> f64 {
        let chord = self.curve.p3 - self.curve.p0;
        let mut t = ((q - self.curve.p0).dot(chord) / chord.hypot2()).clamp(0.0, 1.0);
        if self.line {
            return t;
        }
        // Where the curve's direction is square to the way to `q`, by Newton's method kept to an interval.
        let velocity = self.curve.deriv();
        let slope = |t: f64| (self.curve.eval(t) - q).dot(velocity.eval(t).to_vec2());
        if slope(0.0) >= 0.0 && slope(1.0) >= 0.0 {
            return 0.0;
        }
        if slope(1.0) <= 0.0 && slope(0.0) <= 0.0 {
            return 1.0;
        }
        let (mut low, mut high) = (0.0, 1.0);
        for _ in 0..24 {
            let s = slope(t);
            if s < 0.0 { low = t } else { high = t }
            let v = velocity.eval(t).to_vec2();
            let bend = v.hypot2() + (self.curve.eval(t) - q).dot(velocity.deriv().eval(t).to_vec2());
            let next = t - s / bend;
            let next = if bend > 0.0 && next > low && next < high { next } else { 0.5 * (low + high) };
            if (next - t).abs() < 1e-15 {
                break;
            }
            t = next;
        }
        t
    }
}

/// Where a corner's circle is.
struct Touch {
    centre: Point,
    /// The places it touches: on the edge before the corner, from the corner back, and on the one after.
    before: f64,
    after: f64,
}

impl Round {
    /// The circle of radius `r` that touches the edge before (`back`, run backwards) and after the corner.
    fn touch(&self, back: &Edge, r: f64) -> Option<Touch> {
        // The direction of travel on the edge before is against `back`'s.
        let normal = |place: f64| {
            let d = back.at(place).1;
            Vec2::new(d.y, -d.x) * self.hand
        };
        // How far the second edge is inside the circle that touches the first one there.
        let inside = |centre: Point| {
            let (place, distance) = self.edge.nearest(centre);
            let (foot, along) = self.edge.at(place);
            let side = along.cross(centre - foot) * self.hand;
            (if place > 0.0 && side > 0.0 { r - distance } else { r }, place)
        };
        let centre = |place: f64| back.at(place).0 + normal(place) * r;
        let size = back.length + self.edge.length;
        let straight = r * self.reach;
        let depth = |place: f64| inside(centre(place)).0;
        let (mut low, mut high) = (0.0, straight.min(size) / 32.0);
        let (mut before, mut last) = ((0.0, r), (0.0, r));
        loop {
            let now = (high, depth(high));
            if now.1 <= 0.0 {
                break;
            }
            // A circle about as wide as the shape touches only in a short stretch, between two steps.
            if last.1 < before.1 && last.1 <= now.1 && last.1 < 0.05 * r {
                let (mut a, mut b) = (before.0, now.0);
                for _ in 0..50 {
                    let third = (b - a) / 3.0;
                    if depth(a + third) <= depth(b - third) { b -= third } else { a += third }
                }
                if depth(b) <= 0.0 {
                    (low, high) = (before.0, b);
                    break;
                }
            }
            (before, last) = (last, now);
            // With straight edges it touches at `straight`; between curves it may be well past that, or nowhere.
            if high > 64.0 * (straight + size) {
                return None;
            }
            low = high;
            high *= if high < 0.7 * straight || high > 1.5 * straight { 1.25 } else { 1.05 };
        }
        for _ in 0..60 {
            let mid = 0.5 * (low + high);
            if depth(mid) > 0.0 { low = mid } else { high = mid }
        }
        // Where two curves of the edge meet at a slight turn, the circle rolls about their joint.
        let at = back.at(high).0;
        let (from, to) = (normal(low), normal(high));
        let (mut a, mut b) = (0.0, 1.0);
        if from.dot(to) < 1.0 - 1e-14 {
            for _ in 0..40 {
                let mid = 0.5 * (a + b);
                if inside(at + unit(from.lerp(to, mid)).unwrap_or(to) * r).0 > 0.0 { a = mid } else { b = mid }
            }
        }
        let centre = at + unit(from.lerp(to, b)).unwrap_or(to) * r;
        // It may have passed from one part of the second edge to another without touching either.
        let (after, distance) = self.edge.nearest(centre);
        let fits = (distance - r).abs() <= r * DIP && back.nearest(centre).1 >= r * (1.0 - DIP);
        fits.then_some(Touch { centre, before: high, after })
    }
}

/// The greatest factor up to 1, to 40 bits of its own, at which `fits` holds.
fn greatest(fits: impl Fn(f64) -> bool) -> f64 {
    if fits(1.0) {
        return 1.0;
    }
    let (mut low, mut high) = (0.0, 1.0);
    while high - low > 1e-12 * high && high > 1e-15 {
        let mid = 0.5 * (low + high);
        if fits(mid) { low = mid } else { high = mid }
    }
    low
}

/// The radii the corners of one contour get.
fn share(rounds: &[Round], radii: &[f64]) -> Vec<f64> {
    let n = rounds.len();
    let touch = |i: usize, r: f64| rounds[i].touch(&rounds[(i + n - 1) % n].back, r);
    let own: Vec<f64> = (0..n)
        .map(|i| if radii[i] > 0.0 { radii[i] * greatest(|f| touch(i, f * radii[i]).is_some()) } else { 0.0 })
        .collect();
    let mut factors = vec![1.0f64; n];
    for i in 0..n {
        let j = (i + 1) % n;
        let factor = greatest(|f| {
            let used = |k: usize, side: fn(&Touch) -> f64| {
                if own[k] > 0.0 { touch(k, f * own[k]).map_or(f64::INFINITY, |t| side(&t)) } else { 0.0 }
            };
            used(i, |t| t.after) + used(j, |t| t.before) <= rounds[i].edge.length * (1.0 + 1e-12)
        });
        factors[i] = factors[i].min(factor);
        factors[j] = factors[j].min(factor);
    }
    own.iter().zip(&factors).map(|(r, f)| r * f).collect()
}

/// Adds the contour with its corners rounded.
fn draw(rounds: &[Round], radii: &[f64], error: f64, out: &mut BezPath) {
    let n = rounds.len();
    let touches: Vec<Option<Touch>> =
        (0..n).map(|i| if radii[i] > 0.0 { rounds[i].touch(&rounds[(i + n - 1) % n].back, radii[i]) } else { None }).collect();
    // From where the first corner's arc ends, round to it again.
    let after = |i: usize| touches[i].as_ref().map_or(0.0, |t| t.after);
    out.move_to(rounds[0].edge.at(after(0)).0);
    for i in 0..n {
        let j = (i + 1) % n;
        let edge = &rounds[i].edge;
        let Some(t) = &touches[j] else {
            edge.draw(after(i), edge.length, out);
            continue;
        };
        edge.draw(after(i), edge.length - t.before, out);
        let (from, to) = (rounds[i].back.at(t.before).0, rounds[j].edge.at(t.after).0);
        out.line_to(from); // no longer than rounding
        arc(out, t.centre, from - t.centre, to - t.centre, rounds[j].hand, radii[j], error);
    }
    out.close_path();
}
