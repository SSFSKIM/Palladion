//! A count of its own that says whether a result is right.
//!
//! The sweep decides everything from an order it keeps as it goes, and on shapes with cusps, doubled
//! edges and tangencies it can lose that order and still finish. So a result is checked against the
//! operands' winding numbers at points just beside its edges and the operands' edges: a lobe too many or
//! too few is bounded by pieces of those, and one side of them is wrong. The points follow from the
//! input alone and the arithmetic is products, sums and square roots, so every host checks alike.
use kurbo::{BezPath, CubicBez, ParamCurve, ParamCurveDeriv, PathSeg, Point, Vec2};
use smallvec::SmallVec;

/// The points taken, at most: of the result's edges and of the operands' each.
const POINTS: usize = 128;
/// How far a point stands beside its edge, and how near another edge may be, for shapes of about unit
/// extent. Between a sliver's width and what an eye can see: 0.4 and 0.1 px on a shape as wide as a 4K frame.
const BESIDE: f64 = 1e-4;
const CLEAR: f64 = 2.5e-5;

/// A path's curves cut where they turn vertically, for counting crossings.
pub struct Crossings(Vec<Piece>);

struct Piece {
    curve: CubicBez, // rising in y
    adds: i32, // to the winding right of it: a loop of positive area winds once
    line: bool,
    x: (f64, f64),
}

impl Crossings {
    pub fn of(path: &BezPath) -> Self {
        let mut pieces = Vec::new();
        for seg in path.segments() {
            let c = seg.to_cubic();
            let mut from = 0.0;
            for t in level(&c).into_iter().chain([1.0]) {
                if t <= from {
                    continue;
                }
                let mut piece = c.subsegment(from..t);
                // The cut is the neighbour's point exactly, so that no height falls between two pieces.
                piece.p0 = if from == 0.0 { c.p0 } else { c.eval(from) };
                piece.p3 = if t == 1.0 { c.p3 } else { c.eval(t) };
                from = t;
                let adds = if piece.p3.y >= piece.p0.y { -1 } else { 1 };
                if adds > 0 {
                    piece = CubicBez::new(piece.p3, piece.p2, piece.p1, piece.p0);
                }
                let xs = [piece.p0.x, piece.p1.x, piece.p2.x, piece.p3.x];
                let x = (xs.into_iter().fold(f64::MAX, f64::min), xs.into_iter().fold(f64::MIN, f64::max));
                pieces.push(Piece { curve: piece, adds, line: matches!(seg, PathSeg::Line(_)), x });
            }
        }
        Crossings(pieces)
    }

    /// The winding number at `q`, however near an edge is.
    pub fn count(&self, q: Point) -> i32 {
        let crossed = |p: &&Piece| p.curve.p0.y <= q.y && q.y < p.curve.p3.y && p.x.0 < q.x;
        self.0.iter().filter(crossed).filter(|p| p.x.1 < q.x || p.left_of(q)).map(|p| p.adds).sum()
    }

    /// The winding number at `q`, or nothing when an edge is too near to say.
    fn winding(&self, q: Point) -> Option<i32> {
        let mut winding = 0;
        for p in &self.0 {
            let c = &p.curve;
            if q.y < c.p0.y - CLEAR || q.y > c.p3.y + CLEAR || q.x < p.x.0 - CLEAR {
                continue;
            }
            let crosses = c.p0.y <= q.y && q.y < c.p3.y;
            if q.x > p.x.1 + CLEAR {
                winding += if crosses { p.adds } else { 0 };
                continue;
            }
            if p.near(q) {
                return None;
            }
            if crosses && p.left_of(q) {
                winding += p.adds;
            }
        }
        Some(winding)
    }
}

impl Piece {
    /// Whether the curve passes left of `q` at `q`'s height, which it crosses.
    fn left_of(&self, q: Point) -> bool {
        let mut c = self.curve;
        if self.line {
            return c.p0.x + (c.p3.x - c.p0.x) * ((q.y - c.p0.y) / (c.p3.y - c.p0.y)) < q.x;
        }
        // Halved toward that height until `q` is beside the whole of what is left.
        for _ in 0..44 {
            let xs = [c.p0.x, c.p1.x, c.p2.x, c.p3.x];
            if xs.iter().all(|&x| x < q.x) {
                return true;
            }
            if xs.iter().all(|&x| x >= q.x) {
                return false;
            }
            let (a, b) = c.subdivide();
            c = if a.p3.y <= q.y { b } else { a };
        }
        c.p0.x < q.x
    }

    /// Whether the curve comes within `CLEAR` of `q`.
    fn near(&self, q: Point) -> bool {
        let mut rest = SmallVec::<[(CubicBez, u32); 24]>::from_slice(&[(self.curve, 0)]);
        while let Some((c, depth)) = rest.pop() {
            let points = [c.p0, c.p1, c.p2, c.p3];
            let beyond = |v: fn(Point) -> f64| {
                let (least, most) = points.iter().fold((f64::MAX, f64::MIN), |(l, m), &p| (l.min(v(p)), m.max(v(p))));
                v(q) < least - CLEAR || v(q) > most + CLEAR
            };
            if beyond(|p| p.x) || beyond(|p| p.y) {
                continue;
            }
            // A chord stands for the curve once the control points are as good as on it.
            let flat = self.line || depth == 20 || [c.p1, c.p2].iter().all(|&p| apart(p, c.p0, c.p3) < 0.1 * CLEAR);
            if !flat {
                let (a, b) = c.subdivide();
                rest.extend([(a, depth + 1), (b, depth + 1)]);
            } else if apart(q, c.p0, c.p3) < CLEAR {
                return true;
            }
        }
        false
    }
}

/// How far `q` is from the line from `a` to `b`, between its ends.
fn apart(q: Point, a: Point, b: Point) -> f64 {
    let (d, e) = (b - a, q - a);
    let t = (e.dot(d) / d.dot(d).max(f64::MIN_POSITIVE)).clamp(0.0, 1.0);
    (e - d * t).hypot2().sqrt()
}

/// Where a cubic runs level, in order: the roots of y' in (0, 1).
fn level(c: &CubicBez) -> Vec<f64> {
    let (d0, d1, d2) = (c.p1.y - c.p0.y, c.p2.y - c.p1.y, c.p3.y - c.p2.y);
    let (a, b) = (d0 - 2.0 * d1 + d2, d0 - d1); // a t^2 - 2 b t + d0
    let disc = b * b - a * d0;
    let mut roots = Vec::new();
    if disc >= 0.0 {
        let q = b + if b < 0.0 { -disc.sqrt() } else { disc.sqrt() };
        roots.extend([q / a, d0 / q].into_iter().filter(|t| *t > 0.0 && *t < 1.0));
        roots.sort_by(f64::total_cmp);
    }
    roots
}

/// Up to about `POINTS` points beside the edges of `paths`, spread evenly: a few edges get several each, as
/// the piece of an edge that bounds a lobe may be anywhere on it.
fn beside<'a>(paths: impl Iterator<Item = &'a BezPath>) -> Vec<Point> {
    let edges: Vec<PathSeg> = paths.flat_map(|p| p.segments()).collect();
    let take = edges.len().min(POINTS / 2);
    let each = POINTS / 2 / take.max(1) | 1; // odd, so that the middle is one
    let mut out = Vec::with_capacity(2 * take * each);
    for i in 0..take {
        let c = edges[i * edges.len() / take].to_cubic();
        for j in 0..each {
            let t = (j as f64 + 0.5) / each as f64;
            let v: Vec2 = c.deriv().eval(t).to_vec2();
            let speed = v.dot(v).sqrt();
            if speed > 0.0 {
                let aside = Vec2::new(-v.y, v.x) * (BESIDE / speed);
                out.extend([c.eval(t) + aside, c.eval(t) - aside]);
            }
        }
    }
    out
}

/// Whether `result`, a non-zero fill, holds what `inside` says of the operands' windings. Everything is
/// of about unit extent.
pub fn holds(operands: &[Crossings], paths: &[BezPath], result: &BezPath, inside: impl Fn(&[i32]) -> bool) -> bool {
    let crossings = Crossings::of(result);
    let mut windings = Vec::with_capacity(operands.len());
    beside(paths.iter()).into_iter().chain(beside(std::iter::once(result))).all(|q| {
        windings.clear();
        for o in operands {
            match o.winding(q) {
                Some(w) => windings.push(w),
                None => return true,
            }
        }
        crossings.winding(q).is_none_or(|w| (w != 0) == inside(&windings))
    })
}

#[cfg(test)]
mod tests {
    use super::*;
    use kurbo::{Affine, Rect, Shape as _};

    #[test]
    fn a_lost_part_is_seen() {
        let square = |x: f64, y: f64| Rect::new(x, y, x + 1.0, y + 1.0).to_path(1.0);
        let paths = [square(0.0, 0.0), square(0.6, 0.6)];
        let crossings = paths.each_ref().map(Crossings::of);
        let both = |w: &[i32]| w.iter().all(|&w| w != 0);
        let common = Rect::new(0.6, 0.6, 1.0, 1.0).to_path(1.0);
        assert!(holds(&crossings, &paths, &common, both));
        assert!(!holds(&crossings, &paths, &BezPath::new(), both));
        assert!(!holds(&crossings, &paths, &square(0.0, 0.0), both));
        let bars = [Rect::new(0.0, 0.45, 1.0, 0.55).to_path(1.0), Rect::new(0.45, 0.0, 0.55, 1.0).to_path(1.0)];
        assert!(!holds(&bars.each_ref().map(Crossings::of), &bars, &BezPath::new(), both));
    }

    #[test]
    fn nearness_is_the_curves_own() {
        let p = BezPath::from_svg("M0,0 Q0.5,0 1,1 Z").unwrap();
        for turn in [Affine::IDENTITY, Affine::new([0.0, 1.0, 1.0, 0.0, 0.0, 0.0])] {
            let around = Crossings::of(&(turn * p.clone()));
            for i in 1..200 {
                let x = i as f64 / 200.0;
                let normal = Vec2::new(-2.0 * x, 1.0) / (1.0 + 4.0 * x * x).sqrt();
                let off = |d: f64| turn * (Point::new(x, x * x) + normal * (d * CLEAR));
                assert!([-0.8, 0.0, 0.8].iter().all(|&d| around.winding(off(d)).is_none()), "{x}");
                assert!(!(0.01..0.99).contains(&x) || [-1.2, 1.2].iter().all(|&d| around.winding(off(d)).is_some()), "{x}");
            }
        }
    }
}
