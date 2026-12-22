//! Growing and shrinking a region by a distance.
//!
//! The band of points within `d` of the region's boundary, on one side of it, is added or taken away.
//! Every point of the band is nearest either to a point where the boundary is smooth, and then lies on
//! the normal there no farther than the boundary's radius of curvature, or to a corner. So the band is
//! exactly these pieces, for one side:
//! - a strip between the boundary and its parallel, along stretches curved less than `1/d`;
//! - fans out to the centres of curvature, along stretches curved more, where the parallel has folded
//!   back and says nothing (a circle shrunk past its radius has a parallel, and nothing left);
//! - a join at each corner that opens to this side.
//!
//! Each piece winds one way, so all of them together are one non-zero fill in which nothing cancels.
use std::collections::HashMap;

use kurbo::{BezPath, CubicBez, ParamCurve, ParamCurveDeriv, PathEl, PathSeg, Point, Shape as _, Vec2};

use super::boolean::{Op, combine};
use super::{FillRule, Region, Shape, ShapeError};

/// How a corner that opens to the offset's side is filled.
#[derive(Clone, Copy, Debug, PartialEq)]
pub enum Join {
    Round,
    Bevel,
    /// Up to this ratio of the miter's length to the stroke's width (SVG's `stroke-miterlimit`), beyond
    /// which the corner is bevelled.
    Miter(f64),
}

/// The parallel's error, of the shape's extent: 0.004 px for a shape as wide as a 4K frame.
const ERROR: f64 = 1e-6;
/// How far a piece reaches over the boundary to its other side, where it changes nothing, of the extent: a
/// piece that ended on the boundary would leave shreds along it.
const LIP: f64 = 1e-5;
/// A fan turns by no more than the angle with this cosine (0.3 rad).
const FAN: f64 = 0.955;

/// The region `distance` larger all round, or smaller when it is negative. A region too thin to survive
/// shrinking gives an empty shape. `join` shapes the convex corners of a region that grows and the
/// concave ones of a region that shrinks; the other corners stay as sharp as they were.
pub fn offset(region: &Region, distance: f64, join: Join) -> Result<Shape, ShapeError> {
    if !distance.is_finite() || matches!(join, Join::Miter(limit) if limit.is_nan()) {
        return Err(ShapeError::NotFinite);
    }
    // The boundary alone: the fill rule applied, crossings and contours that bound nothing gone.
    let solid = combine(Op::Union, std::slice::from_ref(region))?;
    if distance == 0.0 || solid.is_empty() {
        return Ok(solid);
    }
    let path = solid.path();
    let size = path.bounding_box();
    let error = ERROR * size.width().max(size.height()).max(distance.abs());
    // Outer contours have positive area and holes negative, so the outside is on one hand throughout.
    let hand = -distance.signum();
    let mut side = Side { d: distance.abs(), hand, join, error, lip: distance.abs().min(LIP / ERROR * error), tips: Tips::default(), out: BezPath::new() };
    for contour in &solid.contours {
        side.contour(&contour.path);
    }
    let band = Region::new(side.out, FillRule::NonZero);
    let mut shape = combine(if distance > 0.0 { Op::Union } else { Op::Subtract }, &[solid.region(), band])?;
    // What is as small as the error is the error's: where a circle shrinks to its centre, say.
    shape.drop_small(4.0 * error);
    Ok(shape)
}

struct Side {
    d: f64,
    /// Which way the side lies from the direction of travel: 1 for a quarter turn from x to y.
    hand: f64,
    join: Join,
    error: f64,
    lip: f64,
    tips: Tips,
    out: BezPath,
}

/// The points at the pieces' far ends, those within the error of each other made one. All the normals of a
/// circle meet at its centre, to rounding, and there the pieces would cross each other in every way.
#[derive(Default)]
struct Tips(HashMap<(i64, i64), Point>);

impl Tips {
    fn at(&mut self, p: Point, error: f64) -> Point {
        let cell = |v: f64| (v / error).floor() as i64;
        let (i, j) = (cell(p.x), cell(p.y));
        let around = (-1..=1).flat_map(|a| (-1..=1).map(move |b| (i.saturating_add(a), j.saturating_add(b))));
        let near = around.filter_map(|c| self.0.get(&c)).map(|&q| (q, (q - p).hypot2())).filter(|(_, d)| *d <= error * error);
        near.min_by(|a, b| a.1.total_cmp(&b.1)).map(|(q, _)| q).unwrap_or_else(|| *self.0.entry((i, j)).or_insert(p))
    }
}

/// A stretch of one curve that does not change between folded and not.
struct Stretch {
    curve: CubicBez,
    line: bool,
    folded: bool,
    from: Vec2,
    to: Vec2,
}

impl Side {
    fn contour(&mut self, path: &BezPath) {
        let stretches: Vec<Stretch> = path.segments().flat_map(|s| self.stretches(s)).collect();
        for (i, s) in stretches.iter().enumerate() {
            if s.folded { self.fans(s.curve, 0) } else { self.strips(s.curve, s.line, 0) }
            let next = &stretches[(i + 1) % stretches.len()];
            self.corner(s.curve.p3, s.to, next.from);
        }
    }

    fn normal(&self, tangent: Vec2) -> Vec2 {
        Vec2::new(-tangent.y, tangent.x) * self.hand
    }

    /// Where the normal at `p` ends, `reach` away.
    fn tip(&mut self, p: Point, normal: Vec2, reach: f64) -> Point {
        self.tips.at(p + normal * reach, self.error)
    }

    /// Positive while the parallel runs the curve's way, negative where it has folded back or stands still.
    fn unfolded(&self, c: &CubicBez, t: f64) -> f64 {
        let (v, a) = (c.deriv().eval(t).to_vec2(), c.deriv().deriv().eval(t).to_vec2());
        let speed = v.dot(v).sqrt();
        (1.0 - 1e-6) * speed * speed * speed - self.d * self.hand * v.cross(a)
    }

    fn stretches(&self, seg: PathSeg) -> Vec<Stretch> {
        if let PathSeg::Line(l) = seg {
            let u = unit(l.p1 - l.p0).unwrap_or(Vec2::new(1., 0.));
            let curve = CubicBez::new(l.p0, l.p0.lerp(l.p1, 1. / 3.), l.p0.lerp(l.p1, 2. / 3.), l.p1);
            return vec![Stretch { curve, line: true, folded: false, from: u, to: u }];
        }
        let curve = seg.to_cubic();
        // Cut where the curve stops (a cusp, then a corner like any other) and where it passes from folded to
        // not. Curvature peaks where the curve is slowest, maybe over a stretch no even sampling would meet, so
        // the slowest points and then the peaks are sampled too.
        let speed = |t: f64| curve.deriv().eval(t).to_vec2().hypot2();
        let mut at: Vec<f64> = (0..=48).map(|i| i as f64 / 48.0).collect();
        let slowest = lowest(&at, speed);
        let legs = [curve.p1 - curve.p0, curve.p2 - curve.p1, curve.p3 - curve.p2];
        let stopped = 1e-14 * legs.iter().map(|l| l.hypot2()).sum::<f64>();
        let mut cuts: Vec<f64> = slowest.iter().copied().filter(|&t| speed(t) < stopped).collect();
        let straightness = |t: f64| {
            let v = speed(t);
            if v < stopped { 0.0 } else { self.unfolded(&curve, t) / (v * v.sqrt()) }
        };
        at.extend(slowest);
        at.sort_by(f64::total_cmp);
        // The centres of curvature turn back where the curvature peaks either way, and a fan spans no turn.
        let least = lowest(&at, |t| -straightness(t));
        cuts.extend(least.iter().copied().filter(|&t| straightness(t) < 0.0));
        let most = lowest(&at, straightness);
        cuts.extend(most.iter().copied().filter(|&t| straightness(t) < 0.0));
        at.extend(most);
        at.extend(least);
        at.sort_by(f64::total_cmp);
        for w in at.windows(2) {
            let (mut lo, mut hi) = (w[0], w[1]);
            let folded = self.unfolded(&curve, lo) < 0.0;
            if folded != (self.unfolded(&curve, hi) < 0.0) {
                for _ in 0..52 {
                    let mid = 0.5 * (lo + hi);
                    if (self.unfolded(&curve, mid) < 0.0) == folded { lo = mid } else { hi = mid }
                }
                cuts.push(0.5 * (lo + hi));
            }
        }
        cuts.push(0.0);
        cuts.push(1.0);
        cuts.sort_by(f64::total_cmp);
        cuts.dedup_by(|b, a| *b - *a < 1e-9);
        *cuts.last_mut().unwrap() = 1.0;
        let mut out = Vec::with_capacity(cuts.len() - 1);
        for w in cuts.windows(2) {
            let c = curve.subsegment(w[0]..w[1]);
            let Some((from, to)) = ends(&c) else { continue };
            let folded = self.unfolded(&curve, 0.5 * (w[0] + w[1])) < 0.0;
            out.push(Stretch { curve: c, line: false, folded, from, to });
        }
        // The pieces must meet the neighbours' and each other's points exactly.
        for i in 1..out.len() {
            out[i].curve.p0 = out[i - 1].curve.p3;
        }
        if let Some(first) = out.first_mut() {
            first.curve.p0 = curve.p0;
        }
        if let Some(last) = out.last_mut() {
            last.curve.p3 = curve.p3;
        }
        out
    }

    /// The side of a piece along the boundary, from a new path's start: `c`, moved over by the lip.
    fn near_side(&self, c: &CubicBez, line: bool, from: Vec2, to: Vec2) -> BezPath {
        let over = unit(self.normal(from + to)).unwrap_or(Vec2::ZERO) * -self.lip;
        let mut p = BezPath::new();
        p.move_to(c.p0);
        p.line_to(c.p0 + over);
        if line {
            p.line_to(c.p3 + over);
        } else {
            p.curve_to(c.p1 + over, c.p2 + over, c.p3 + over);
        }
        p.line_to(c.p3);
        p
    }

    /// Between a stretch and its parallel, in parts that turn by less than a right angle.
    fn strips(&mut self, c: CubicBez, line: bool, depth: u32) {
        let Some((from, to)) = ends(&c) else { return };
        if !line && depth < 40 && !steady(&c, from + to, 0.6) {
            let (a, b) = c.subdivide();
            self.strips(a, false, depth + 1);
            self.strips(b, false, depth + 1);
            return;
        }
        let (m, n) = (self.normal(from), self.normal(to));
        let (a, b) = (self.tip(c.p0, m, self.d), self.tip(c.p3, n, self.d));
        let mut p = self.near_side(&c, line, from, to);
        // A curve about as far from its centre of curvature has a parallel of almost no size.
        let still = [0.25, 0.5, 0.75].iter().all(|&t| {
            let v = c.deriv().eval(t).to_vec2();
            let q = c.eval(t) + self.normal(v) * (self.d / v.hypot());
            (q - a).hypot() < 2.0 * self.error
        });
        p.line_to(b);
        if !line && !still {
            let mut parallel = BezPath::new();
            kurbo::offset::offset_cubic(c, self.hand * self.d, self.error, &mut parallel);
            let mut segs: Vec<PathSeg> = parallel.segments().collect();
            if let Some(PathSeg::Cubic(c)) = segs.first_mut() { c.p0 = a }
            if let Some(PathSeg::Cubic(c)) = segs.last_mut() { c.p3 = b }
            for seg in segs.iter().rev() {
                p.push(seg.reverse().as_path_el());
            }
        } else if a != b {
            p.line_to(a);
        }
        self.piece(p);
    }

    /// From a stretch to its centres of curvature. The normals of a short piece all touch the curve of
    /// centres, which lies in the triangle its two end normals and their centres make.
    fn fans(&mut self, c: CubicBez, depth: u32) {
        let Some((from, to)) = ends(&c) else { return };
        if depth < 40 && !(steady(&c, from, FAN) && steady(&c, to, FAN)) {
            let (a, b) = c.subdivide();
            self.fans(a, depth + 1);
            self.fans(b, depth + 1);
            return;
        }
        let (m, n) = (self.normal(from), self.normal(to));
        let centre = |t: f64, p: Point, n: Vec2| {
            let (v, a) = (c.deriv().eval(t).to_vec2(), c.deriv().deriv().eval(t).to_vec2());
            let bend = self.hand * v.cross(a);
            let speed = v.dot(v).sqrt();
            let radius = if bend > 0.0 { speed * speed * speed / bend } else { self.d };
            (p, n, radius.min(self.d))
        };
        let (start, end) = (centre(0.0, c.p0, m), centre(1.0, c.p3, n));
        let reach = start.2.max(end.2) + self.error;
        let (e, f) = (self.tip(start.0, start.1, start.2), self.tip(end.0, end.1, end.2));
        let mut fan = self.near_side(&c, false, from, to);
        fan.line_to(f);
        if e != f {
            fan.line_to(e);
        }
        self.piece(fan);
        // Where the end normals meet, which is between the centres.
        let across = m.cross(n);
        if e != f && across.abs() > 1e-9 {
            let along = (c.p3 - c.p0).cross(n) / across;
            if along > 0.0 && along <= reach {
                let x = self.tip(c.p0, m, along);
                self.piece(polygon_path(&[c.p0, c.p3, x]));
                if x != e && x != f {
                    self.piece(polygon_path(&[e, x, f]));
                }
            }
        }
    }

    fn corner(&mut self, at: Point, from: Vec2, to: Vec2) {
        // Only a corner that opens to this side has points nearest to it there. One that turns right back
        // opens to one side or the other by rounding alone; its join lies ahead of the tip, where it is wanted
        // on the one side and changes nothing on the other.
        let (sin, cos) = (from.cross(to), from.dot(to));
        let opens = -self.hand * sin;
        if opens <= 0.0 && (cos > 0.0 || opens < -1e-9) {
            return;
        }
        let (m, n) = (self.normal(from), self.normal(to));
        let (a, b) = (self.tip(at, m, self.d), self.tip(at, n, self.d));
        let half_cos2 = 0.5 * (1.0 + cos); // of half the turn
        // A turn too small to see closes the gap with a line, whatever the join.
        if cos > 0.0 && opens < 1e-6 {
            return self.piece(polygon_path(&[at, a, b]));
        }
        match self.join {
            Join::Bevel => self.piece(polygon_path(&[at, a, b])),
            Join::Miter(limit) if half_cos2 > 1e-12 && 1.0 <= limit * limit * half_cos2 => {
                let tip = at + (m + n) * (self.d / (2.0 * half_cos2));
                self.piece(polygon_path(&[at, a, tip, b]));
            }
            Join::Miter(_) => self.piece(polygon_path(&[at, a, b])),
            Join::Round => {
                let mut p = BezPath::new();
                p.move_to(at);
                p.line_to(a);
                arc(&mut p, at, m * self.d, n * self.d, -self.hand, self.d, self.error);
                if let Some(PathEl::CurveTo(_, _, last)) = p.elements_mut().last_mut() { *last = b }
                self.piece(p);
            }
        }
    }

    /// Adds a closed piece, wound the positive way.
    fn piece(&mut self, mut p: BezPath) {
        p.close_path();
        if p.area() < 0.0 {
            p = p.reverse_subpaths();
        }
        self.out.extend(p);
    }
}

/// Cubics from `centre + a`, where the pen is, to `centre + b`, turning by at most half a turn the way
/// `hand` says, within `error` of the circle. Built by halving the angle, so with square roots alone.
fn arc(p: &mut BezPath, centre: Point, a: Vec2, b: Vec2, hand: f64, radius: f64, error: f64) {
    let (a_, b_) = (a / radius, b / radius);
    let cos = a_.dot(b_).clamp(-1.0, 1.0);
    let half_cos = (0.5 * (1.0 + cos)).max(0.0).sqrt();
    let half_sin = (0.5 * (1.0 - cos)).max(0.0).sqrt();
    // The cubic's error on an arc that turns by x is below sin(x/2)^6 / 54 * 1.2 up to a quarter turn.
    let sin2 = half_sin * half_sin;
    if cos >= -1e-9 && sin2 * sin2 * sin2 / 45.0 * radius <= error {
        // 4/3 tan(x/4), and tan(x/4) = sin(x/2) / (1 + cos(x/2)).
        let k = 4.0 / 3.0 * half_sin / (1.0 + half_cos);
        let turn = |v: Vec2| Vec2::new(-v.y, v.x) * hand;
        p.curve_to(centre + a + turn(a) * k, centre + b - turn(b) * k, centre + b);
        return;
    }
    let middle = if cos > -0.5 {
        (a_ + b_) / (2.0 * half_cos)
    } else {
        // Near half a turn the sum of the two says little: turn a by half the angle.
        a_ * half_cos + Vec2::new(-a_.y, a_.x) * hand * half_sin
    };
    let middle = middle * radius;
    arc(p, centre, a, middle, hand, radius, error);
    arc(p, centre, middle, b, hand, radius, error);
}

fn polygon_path(points: &[Point]) -> BezPath {
    let mut p = BezPath::new();
    p.move_to(points[0]);
    for &q in &points[1..] {
        p.line_to(q);
    }
    p
}

/// Where `f` is least between its neighbours, from samples at `at` (in order).
fn lowest(at: &[f64], f: impl Fn(f64) -> f64) -> Vec<f64> {
    let values: Vec<f64> = at.iter().map(|&t| f(t)).collect();
    let last = at.len() - 1;
    let dips = (0..=last).filter(|&i| (i == 0 || values[i] <= values[i - 1]) && (i == last || values[i] < values[i + 1]));
    dips.map(|i| {
        let (mut lo, mut hi) = (at[i.saturating_sub(1)], at[(i + 1).min(last)]);
        for _ in 0..60 {
            let third = (hi - lo) / 3.0;
            if f(lo + third) <= f(hi - third) { hi -= third } else { lo += third }
        }
        0.5 * (lo + hi)
    })
    .collect()
}

/// Whether the curve runs within the angle of `cos` from `direction` all along.
fn steady(c: &CubicBez, direction: Vec2, cos: f64) -> bool {
    [c.p1 - c.p0, c.p2 - c.p1, c.p3 - c.p2].iter().all(|l| l.dot(direction) >= cos * (l.hypot2() * direction.hypot2()).sqrt())
}

fn unit(v: Vec2) -> Option<Vec2> {
    let l = v.dot(v).sqrt();
    (l > 0.0).then(|| v / l)
}

/// Unit tangents where the curve starts and ends, from the first control point that differs.
fn ends(c: &CubicBez) -> Option<(Vec2, Vec2)> {
    let near = |v: &Vec2| v.dot(*v) > 0.0;
    let from = [c.p1 - c.p0, c.p2 - c.p0, c.p3 - c.p0].into_iter().find(near)?;
    let to = [c.p3 - c.p2, c.p3 - c.p1, c.p3 - c.p0].into_iter().find(near)?;
    Some((unit(from)?, unit(to)?))
}
