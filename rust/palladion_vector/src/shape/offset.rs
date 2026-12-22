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
use kurbo::{BezPath, CubicBez, Line, ParamCurve, ParamCurveArea, ParamCurveDeriv, PathEl, PathSeg, Point, Shape as _, Vec2};

use super::boolean::{Op, combine, polygon_length, seg_points};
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
/// A fan turns no more than this (radians).
const FAN: f64 = 0.3;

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
    let mut band = BezPath::new();
    for contour in &solid.contours {
        // Outer contours have positive area and holes negative, so the outside is on one hand throughout.
        Side { d: distance.abs(), hand: -distance.signum(), join, error, out: &mut band }.contour(&contour.path);
    }
    let band = Region::new(band, FillRule::NonZero);
    combine(if distance > 0.0 { Op::Union } else { Op::Subtract }, &[solid.region(), band])
}

struct Side<'a> {
    d: f64,
    /// Which way the side lies from the direction of travel: 1 for a quarter turn from x to y.
    hand: f64,
    join: Join,
    error: f64,
    out: &'a mut BezPath,
}

/// A stretch of one curve that does not change between folded and not.
struct Stretch {
    curve: CubicBez,
    line: bool,
    folded: bool,
    from: Vec2,
    to: Vec2,
}

impl Side<'_> {
    fn contour(&mut self, path: &BezPath) {
        let stretches: Vec<Stretch> = path.segments().flat_map(|s| self.stretches(s)).collect();
        for (i, s) in stretches.iter().enumerate() {
            if s.folded { self.fans(s.curve, 0) } else { self.strip(s) }
            let next = &stretches[(i + 1) % stretches.len()];
            self.corner(s.curve.p3, s.to, next.from);
        }
    }

    fn normal(&self, tangent: Vec2) -> Vec2 {
        Vec2::new(-tangent.y, tangent.x) * self.hand
    }

    /// Positive while the parallel runs the curve's way, negative where it has folded back.
    fn unfolded(&self, c: &CubicBez, t: f64) -> f64 {
        let (v, a) = (c.deriv().eval(t).to_vec2(), c.deriv().deriv().eval(t).to_vec2());
        let speed = v.dot(v).sqrt();
        speed * speed * speed - self.d * self.hand * v.cross(a)
    }

    fn stretches(&self, seg: PathSeg) -> Vec<Stretch> {
        if let PathSeg::Line(l) = seg {
            let u = unit(l.p1 - l.p0).unwrap_or(Vec2::new(1., 0.));
            let curve = CubicBez::new(l.p0, l.p0.lerp(l.p1, 1. / 3.), l.p0.lerp(l.p1, 2. / 3.), l.p1);
            return vec![Stretch { curve, line: true, folded: false, from: u, to: u }];
        }
        let curve = seg.to_cubic();
        // Where the curve stops (a cusp) or passes from folded to not. The first is a corner like any other.
        const STEPS: usize = 64;
        let at = |i: usize| i as f64 / STEPS as f64;
        let mut cuts = vec![0.0];
        for i in 0..STEPS {
            let (mut lo, mut hi) = (at(i), at(i + 1));
            let folded = self.unfolded(&curve, lo) < 0.0;
            if folded != (self.unfolded(&curve, hi) < 0.0) {
                for _ in 0..52 {
                    let mid = 0.5 * (lo + hi);
                    if (self.unfolded(&curve, mid) < 0.0) == folded { lo = mid } else { hi = mid }
                }
                cuts.push(0.5 * (lo + hi));
            }
        }
        let velocity = curve.deriv();
        cuts.extend(velocity.extrema_of_speed().into_iter().filter(|&t| {
            let reach = polygon_length(&BezPath::from_path_segments(std::iter::once(seg)));
            velocity.eval(t).to_vec2().hypot2() < (1e-7 * reach) * (1e-7 * reach)
        }));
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
        if let (Some(first), true) = (out.first_mut(), true) {
            first.curve.p0 = curve.p0;
        }
        if let Some(last) = out.last_mut() {
            last.curve.p3 = curve.p3;
        }
        out
    }

    /// Between a stretch and its parallel.
    fn strip(&mut self, s: &Stretch) {
        let (a, b) = (self.normal(s.from) * self.d, self.normal(s.to) * self.d);
        let mut p = BezPath::new();
        p.move_to(s.curve.p0);
        if s.line {
            p.line_to(s.curve.p3);
            p.line_to(s.curve.p3 + b);
            p.line_to(s.curve.p0 + a);
        } else {
            p.curve_to(s.curve.p1, s.curve.p2, s.curve.p3);
            let mut parallel = BezPath::new();
            kurbo::offset::offset_cubic(s.curve, self.hand * self.d, self.error, &mut parallel);
            let mut segs: Vec<PathSeg> = parallel.segments().collect();
            if let Some(PathSeg::Cubic(c)) = segs.first_mut() { c.p0 = s.curve.p0 + a }
            if let Some(PathSeg::Cubic(c)) = segs.last_mut() { c.p3 = s.curve.p3 + b }
            p.line_to(s.curve.p3 + b);
            for seg in segs.iter().rev() {
                p.push(seg.reverse().as_path_el());
            }
        }
        self.piece(p);
    }

    /// From a stretch to its centres of curvature. The normals of a short piece all touch the curve of
    /// centres, which lies in the triangle its two end normals and their centres make.
    fn fans(&mut self, c: CubicBez, depth: u32) {
        let Some((from, to)) = ends(&c) else { return };
        let turn = from.cross(to).atan2(from.dot(to)).abs();
        let polygon: f64 = {
            let legs = [c.p1 - c.p0, c.p2 - c.p1, c.p3 - c.p2];
            legs.windows(2).map(|w| w[0].cross(w[1]).atan2(w[0].dot(w[1])).abs()).sum()
        };
        if (turn > FAN || polygon > 2.0 * FAN) && depth < 40 {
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
            p + n * radius.min(self.d)
        };
        let (e, f) = (centre(0.0, c.p0, m), centre(1.0, c.p3, n));
        let mut fan = BezPath::new();
        fan.move_to(c.p0);
        fan.curve_to(c.p1, c.p2, c.p3);
        fan.line_to(f);
        fan.line_to(e);
        self.piece(fan);
        // Where the end normals meet.
        let across = m.cross(n);
        if across.abs() > 1e-9 {
            let x = c.p0 + m * ((c.p3 - c.p0).cross(n) / across);
            if (x - c.p0).hypot() <= 1.5 * self.d {
                self.piece(polygon_path(&[c.p0, c.p3, x]));
                self.piece(polygon_path(&[e, x, f]));
            }
        }
    }

    fn corner(&mut self, at: Point, from: Vec2, to: Vec2) {
        // Only a corner that opens to this side has points nearest to it there.
        let (sin, cos) = (from.cross(to), from.dot(to));
        let opens = -self.hand * sin;
        if opens < 0.0 || (opens == 0.0 && cos > 0.0) {
            return;
        }
        let (a, b) = (self.normal(from) * self.d, self.normal(to) * self.d);
        let half_cos2 = 0.5 * (1.0 + cos); // of half the turn
        // A turn too small to see closes the gap with a line, whatever the join.
        if cos > 0.0 && opens < 1e-6 {
            return self.piece(polygon_path(&[at, at + a, at + b]));
        }
        match self.join {
            Join::Bevel => self.piece(polygon_path(&[at, at + a, at + b])),
            Join::Miter(limit) if half_cos2 > 1e-12 && 1.0 <= limit * limit * half_cos2 => {
                let tip = (a + b) / (2.0 * half_cos2);
                self.piece(polygon_path(&[at, at + a, at + tip, at + b]));
            }
            Join::Miter(_) => self.piece(polygon_path(&[at, at + a, at + b])),
            Join::Round => {
                let mut p = BezPath::new();
                p.move_to(at);
                p.line_to(at + a);
                arc(&mut p, at, a, b, -self.hand, self.d, self.error);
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
    // The standard cubic's error on an arc turning by x is about 2/27 (1 - cos(x/2))^3 / cos(x/2)... bounded
    // here by sin(x/2)^6 / 54, which is above it up to a quarter turn.
    if cos >= -1e-9 && half_sin.powi(6) / 54.0 * radius <= error {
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
