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
//! The pieces are not laid out one by one. Taken all the same way round, each winds its own points once
//! and the others' not at all, and the edges two of them share cancel, so the region's boundary together
//! with all of them is one curve, the band's far side. It winds a point as often as the region does plus,
//! growing, or less, shrinking, as often as pieces hold it. Either way the result is what it winds more
//! than zero times.
use std::collections::HashMap;

use kurbo::{BezPath, CubicBez, ParamCurve, ParamCurveDeriv, PathEl, PathSeg, Point, Shape as _, Vec2};

use super::boolean::{Op, collapse, combine, positive};
use super::{Region, Shape, ShapeError};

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
    let mut side = Side { d: distance.abs(), hand, join, error, tips: Tips::default(), far: BezPath::new(), more: BezPath::new() };
    for contour in &solid.contours {
        // Where edges cross at a slant, the sweep may leave a hook of no size, whose turns are not the shape's.
        side.contour(&collapse(&contour.path, 0.2 * error));
    }
    side.far.extend(side.more);
    let mut shape = positive(&side.far)?;
    // Specks as small as the error are the error's: where a circle shrinks to its centre, say.
    shape.drop_small(10.0 * error);
    Ok(shape)
}

struct Side {
    d: f64,
    /// Which way the side lies from the direction of travel: 1 for a quarter turn from x to y.
    hand: f64,
    join: Join,
    error: f64,
    tips: Tips,
    /// The band's far side.
    far: BezPath,
    /// Pieces of their own.
    more: BezPath,
}

/// The far side's points where pieces meet, those within the error of each other made one. All the normals of a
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
        if stretches.is_empty() {
            return;
        }
        for (i, s) in stretches.iter().enumerate() {
            if i == 0 {
                let m = self.normal(s.from);
                let start = self.tip(s.curve.p0, m, if s.folded { self.radius(&s.curve, 0.0) } else { self.d });
                self.far.move_to(start);
            }
            if s.folded { self.fans(s.curve, 0) } else { self.strip(s) }
            let next = &stretches[(i + 1) % stretches.len()];
            self.corner(s.curve.p3, s.to, next.from);
        }
        self.far.close_path();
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
        let mut curve = seg.to_cubic();
        // A handle of no size turns the curve where no one can see it, and there only rounding knows how.
        let short = |a: Point, b: Point| (b - a).hypot2() <= 1e-12 * (curve.p3 - curve.p0).hypot2();
        let (first, last) = (short(curve.p0, curve.p1), short(curve.p2, curve.p3));
        if first { curve.p1 = curve.p0 }
        if last { curve.p2 = curve.p3 }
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

    /// How far the band reaches on the normal at `t` of a folded stretch: to the centre of curvature.
    fn radius(&self, c: &CubicBez, t: f64) -> f64 {
        // With a control point on the end the curve starts from rest there, bent without limit.
        let rests = |a: Point, b: Point| (b - a).hypot2() <= 1e-20 * (c.p3 - c.p0).hypot2();
        let t = if t == 0.0 && rests(c.p0, c.p1) { 1e-4 } else if t == 1.0 && rests(c.p2, c.p3) { 1.0 - 1e-4 } else { t };
        let (v, a) = (c.deriv().eval(t).to_vec2(), c.deriv().deriv().eval(t).to_vec2());
        let (bend, speed) = (self.hand * v.cross(a), v.hypot());
        if bend > 0.0 { (speed * speed * speed / bend).min(self.d) } else { self.d }
    }

    /// The far side of a stretch's strip: its parallel.
    fn strip(&mut self, s: &Stretch) {
        let (c, m, n) = (s.curve, self.normal(s.from), self.normal(s.to));
        let (a, b) = (self.tip(c.p0, m, self.d), self.tip(c.p3, n, self.d));
        self.far.line_to(a);
        if s.line {
            return self.far.line_to(b);
        }
        // A curve about as far from its centre of curvature has a parallel of almost no size.
        let still = [0.25, 0.5, 0.75].iter().all(|&t| {
            let v = c.deriv().eval(t).to_vec2();
            let q = c.eval(t) + self.normal(v) * (self.d / v.hypot());
            (q - a).hypot() < 2.0 * self.error
        });
        if still {
            return self.far.line_to(b);
        }
        let mut parallel = BezPath::new();
        parallel.move_to(a);
        self.parallel(c, 0, &mut parallel);
        if let Some(PathEl::CurveTo(_, _, end)) = parallel.elements_mut().last_mut() { *end = b }
        self.far.extend(parallel.elements()[1..].iter().copied());
    }

    /// Adds the parallel of `c` as cubics: `c` moved over by its normal, itself taken as
    /// the cubic of the arc its ends turn through. (kurbo's own needs fewer, but solves for them with cosines,
    /// whose last bits differ between hosts.)
    fn parallel(&self, c: CubicBez, depth: u32, out: &mut BezPath) {
        let Some((from, to)) = ends(&c) else { return };
        let (m, n) = (self.normal(from), self.normal(to));
        let (sin, cos) = (m.cross(n), m.dot(n));
        if [c.p1, c.p2, c.p3].iter().all(|p| p.distance(c.p0) <= 1e-3 * self.error) {
            // Near a cusp the directions of ever smaller pieces are rounding's: it turns as a corner does.
            return arc(out, c.p3, m * self.d, n * self.d, 1f64.copysign(sin), self.d, self.error);
        }
        // 4/3 tan(x/4) for the turn x.
        let half_cos = (0.5 * (1.0 + cos)).max(0.0).sqrt();
        let k = 4.0 / 3.0 * (0.5 * (1.0 - cos)).max(0.0).sqrt().copysign(sin) / (1.0 + half_cos);
        let aside = CubicBez::new(
            m.to_point(),
            (m + Vec2::new(-m.y, m.x) * k).to_point(),
            (n - Vec2::new(-n.y, n.x) * k).to_point(),
            n.to_point(),
        );
        let off = |t: f64| {
            let (v, a) = (c.deriv().eval(t).to_vec2(), c.deriv().deriv().eval(t).to_vec2());
            let (speed, w) = (v.hypot(), aside.eval(t).to_vec2() * self.d);
            // Sliding along the parallel is no error but for its bend.
            let slip = w.dot(v) / speed;
            let bend = v.cross(a).abs() / self.unfolded(&c, t).abs();
            (w.dot(self.normal(v)) / speed - self.d).abs() + 0.5 * slip * slip * bend
        };
        let close = steady(&c, from + to, 0.6) && [0.15, 0.3, 0.5, 0.7, 0.85].into_iter().all(|t| off(t) <= 0.7 * self.error);
        if !close && depth < 40 {
            let (a, b) = c.subdivide();
            self.parallel(a, depth + 1, out);
            self.parallel(b, depth + 1, out);
            return;
        }
        let over = |p: Point, d: Point| p + d.to_vec2() * self.d;
        out.curve_to(over(c.p1, aside.p1), over(c.p2, aside.p2), over(c.p3, aside.p3));
    }

    /// From a stretch to its centres of curvature. The normals of a short piece all touch the curve of
    /// centres, which lies in the triangle its two end normals and their centres make.
    fn fans(&mut self, c: CubicBez, depth: u32) {
        let Some((from, to)) = ends(&c) else { return };
        let small = [c.p1, c.p2, c.p3].iter().all(|p| p.distance(c.p0) <= 0.01 * self.error);
        if depth < 40 && !small && !(steady(&c, from, FAN) && steady(&c, to, FAN)) {
            let (a, b) = c.subdivide();
            self.fans(a, depth + 1);
            self.fans(b, depth + 1);
            return;
        }
        let (m, n) = (self.normal(from), self.normal(to));
        let (first, last) = (self.radius(&c, 0.0), self.radius(&c, 1.0));
        let (e, f) = (self.tip(c.p0, m, first), self.tip(c.p3, n, last));
        self.far.line_to(e);
        self.far.line_to(f);
        // Where the end normals meet, which is between the centres.
        let across = m.cross(n);
        if e != f && across.abs() > 1e-9 {
            let along = (c.p3 - c.p0).cross(n) / across;
            if along > 0.0 && along <= first.max(last) + self.error {
                let x = self.tip(c.p0, m, along);
                self.triangle(c.p0, c.p3, x);
                if x != e && x != f {
                    self.triangle(e, x, f);
                }
            }
        }
    }

    /// From the end of one stretch's far side to the start of the next one's.
    fn corner(&mut self, at: Point, from: Vec2, to: Vec2) {
        // Only a corner that opens to this side has points nearest to it there; the far sides beside any other
        // meet at the corner itself. One that turns right back opens to one side or the other by rounding
        // alone; its join lies ahead of the tip, where it is wanted on the one side and changes nothing on
        // the other.
        let (sin, cos) = (from.cross(to), from.dot(to));
        let opens = -self.hand * sin;
        if cos > 0.0 && opens.abs() < 1e-7 {
            return;
        }
        if opens <= 0.0 && (cos > 0.0 || opens < -1e-9) {
            return self.far.line_to(at);
        }
        let (m, n) = (self.normal(from), self.normal(to));
        let (a, b) = (self.tip(at, m, self.d), self.tip(at, n, self.d));
        let half_cos2 = 0.5 * (1.0 + cos); // of half the turn
        self.far.line_to(a);
        match self.join {
            Join::Miter(limit) if half_cos2 > 1e-12 && 1.0 <= limit * limit * half_cos2 => {
                self.far.line_to(at + (m + n) * (self.d / (2.0 * half_cos2)));
            }
            Join::Miter(_) | Join::Bevel => {}
            Join::Round => arc(&mut self.far, at, m * self.d, n * self.d, -self.hand, self.d, self.error),
        }
        self.far.line_to(b);
    }

    /// A piece of its own, wound the band's way: with the region growing, against it shrinking.
    fn triangle(&mut self, a: Point, b: Point, c: Point) {
        let (b, c) = if (b - a).cross(c - a) * self.hand < 0.0 { (b, c) } else { (c, b) };
        self.more.move_to(a);
        self.more.line_to(b);
        self.more.line_to(c);
        self.more.close_path();
    }
}

/// Cubics from `centre + a`, where the pen is, to `centre + b`, turning by at most half a turn the way
/// `hand` says, within `error` of the circle. Built by halving the angle, so with square roots alone.
pub(super) fn arc(p: &mut BezPath, centre: Point, a: Vec2, b: Vec2, hand: f64, radius: f64, error: f64) {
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
pub(super) fn steady(c: &CubicBez, direction: Vec2, cos: f64) -> bool {
    [c.p1 - c.p0, c.p2 - c.p1, c.p3 - c.p2].iter().all(|l| l.dot(direction) >= cos * (l.hypot2() * direction.hypot2()).sqrt())
}

pub(super) fn unit(v: Vec2) -> Option<Vec2> {
    let l = v.dot(v).sqrt();
    (l > 0.0).then(|| v / l)
}

/// Unit tangents where the curve starts and ends, from the first control point that is away from there by
/// more than rounding.
pub(super) fn ends(c: &CubicBez) -> Option<(Vec2, Vec2)> {
    let size = [c.p1, c.p2, c.p3].iter().map(|&p| (p - c.p0).hypot2()).fold(0.0, f64::max);
    let away = |v: &Vec2| v.hypot2() > 1e-20 * size;
    let from = [c.p1 - c.p0, c.p2 - c.p0, c.p3 - c.p0].into_iter().find(away)?;
    let to = [c.p3 - c.p2, c.p3 - c.p1, c.p3 - c.p0].into_iter().find(away)?;
    Some((unit(from)?, unit(to)?))
}
