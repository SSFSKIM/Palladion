//! A count of its own that says whether a result is right.
//!
//! The sweep decides everything from an order it keeps as it goes, and on shapes with cusps, doubled
//! edges and tangencies it can lose that order and still finish. So a result is checked against the
//! operands' winding numbers just beside the middle of its edges and of the operands' edges: a lobe too
//! many or too few has edges of its own, and one side of them is wrong. The points follow from the
//! input alone and the arithmetic is products, sums and square roots, so every host checks alike.
use kurbo::{BezPath, CubicBez, ParamCurve, ParamCurveDeriv, PathSeg, Point, Vec2};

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
    up: i32,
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
                let up = if piece.p3.y >= piece.p0.y { 1 } else { -1 };
                if up < 0 {
                    piece = CubicBez::new(piece.p3, piece.p2, piece.p1, piece.p0);
                }
                let xs = [piece.p0.x, piece.p1.x, piece.p2.x, piece.p3.x];
                let x = (xs.into_iter().fold(f64::MAX, f64::min), xs.into_iter().fold(f64::MIN, f64::max));
                pieces.push(Piece { curve: piece, up, line: matches!(seg, PathSeg::Line(_)), x });
            }
        }
        Crossings(pieces)
    }

    /// The winding number at `q`, however near an edge is.
    pub fn count(&self, q: Point) -> i32 {
        let crossed = |p: &&Piece| p.curve.p0.y <= q.y && q.y < p.curve.p3.y && p.x.0 < q.x;
        self.0.iter().filter(crossed).filter(|p| p.x.1 < q.x || p.x_at(q.y) < q.x).map(|p| p.up).sum()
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
                winding += if crosses { p.up } else { 0 };
                continue;
            }
            if p.near(q) {
                return None;
            }
            if crosses && p.x_at(q.y) < q.x {
                winding += p.up;
            }
        }
        Some(winding)
    }
}

impl Piece {
    fn x_at(&self, y: f64) -> f64 {
        let c = &self.curve;
        if self.line {
            return c.p0.x + (c.p3.x - c.p0.x) * ((y - c.p0.y) / (c.p3.y - c.p0.y));
        }
        let (mut lo, mut hi) = (0.0, 1.0);
        for _ in 0..44 {
            let mid = 0.5 * (lo + hi);
            if c.eval(mid).y <= y { lo = mid } else { hi = mid }
        }
        c.eval(lo).x
    }

    fn near(&self, q: Point) -> bool {
        let steps = if self.line { 1 } else { 24 };
        let mut a = self.curve.p0;
        (1..=steps).any(|i| {
            let b = if i == steps { self.curve.p3 } else { self.curve.eval(i as f64 / steps as f64) };
            let (d, e) = (b - a, q - a);
            let t = (e.dot(d) / d.dot(d).max(f64::MIN_POSITIVE)).clamp(0.0, 1.0);
            a = b;
            (e - d * t).hypot2() < CLEAR * CLEAR
        })
    }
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

/// The points beside the middles of up to `POINTS` of the edges of `paths`, spread evenly over them.
fn beside<'a>(paths: impl Iterator<Item = &'a BezPath>) -> Vec<Point> {
    let edges: Vec<PathSeg> = paths.flat_map(|p| p.segments()).collect();
    let take = edges.len().min(POINTS / 2);
    let mut out = Vec::with_capacity(2 * take);
    for i in 0..take {
        let c = edges[i * edges.len() / take].to_cubic();
        let v: Vec2 = c.deriv().eval(0.5).to_vec2();
        let speed = v.dot(v).sqrt();
        if speed > 0.0 {
            let aside = Vec2::new(-v.y, v.x) * (BESIDE / speed);
            out.extend([c.eval(0.5) + aside, c.eval(0.5) - aside]);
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
