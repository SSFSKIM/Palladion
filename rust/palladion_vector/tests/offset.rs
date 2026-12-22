//! `offset` against closed forms, and point by point against the distance to the boundary.
use kurbo::{Affine, BezPath, Circle, ParamCurve, ParamCurveNearest, Point, Rect, Shape as _};
use palladion_vector::shape::{FillRule, Join, Op, Region, Shape, ShapeError, combine, offset};
use std::f64::consts::PI;

const MITER: Join = Join::Miter(4.0);
const JOINS: [Join; 3] = [Join::Round, Join::Bevel, MITER];

fn nz(p: BezPath) -> Region {
    Region::new(p, FillRule::NonZero)
}
fn svg(d: &str) -> Region {
    nz(BezPath::from_svg(d).unwrap())
}
fn circle(x: f64, y: f64, r: f64) -> Region {
    nz(Circle::new((x, y), r).to_path(1e-10 * r))
}
fn rect(x0: f64, y0: f64, x1: f64, y1: f64) -> BezPath {
    Rect::new(x0, y0, x1, y1).to_path(1.0)
}
/// The area and the number of contours of `r` offset by `d`.
fn assert_offset(name: &str, r: &Region, d: f64, join: Join, area: f64, contours: usize) -> Shape {
    let s = offset(r, d, join).unwrap();
    let got = s.path().area();
    assert!((got - area).abs() < 2e-5 * area.max(1.0), "{name} by {d} {join:?}: area {got}, want {area}\n{}", s.path().to_svg());
    assert_eq!(s.contours.len(), contours, "{name} by {d} {join:?}: {}", s.path().to_svg());
    s
}

#[test]
fn circles_and_rectangles() {
    for join in JOINS {
        for d in [0.01, 1.0, 30.0] {
            assert_offset("circle", &circle(3., 4., 2.), d, join, PI * (2. + d) * (2. + d), 1);
        }
        for d in [-0.01, -1.0, -1.99] {
            assert_offset("circle", &circle(3., 4., 2.), d, join, PI * (2. + d) * (2. + d), 1);
        }
        for d in [-2.0, -2.01, -4.0, -50.0] {
            assert_offset("a circle past its radius", &circle(3., 4., 2.), d, join, 0., 0);
        }
        // Shrinking keeps convex corners sharp, whatever the join.
        let r = nz(rect(0., 0., 4., 3.));
        assert_offset("rectangle", &r, -1., join, 2., 1);
        assert_offset("rectangle", &r, -1.5, join, 0., 0);
        assert_offset("rectangle", &r, -7., join, 0., 0);
        assert_eq!(offset(&r, 0., join).unwrap().path().area(), 12.);
    }
    for d in [0.1, 1., 20.] {
        let corners = |join| match join {
            Join::Round => PI * d * d,
            Join::Bevel => 2. * d * d,
            Join::Miter(_) => 4. * d * d,
        };
        for join in JOINS {
            for angle in [0., 0.6] {
                let r = nz(Affine::rotate(angle) * rect(0., 0., 4., 3.));
                assert_offset("rectangle", &r, d, join, 12. + 14. * d + corners(join), 1);
            }
        }
        let r = nz(rect(0., 0., 4., 3.));
        assert_offset("a miter past its limit", &r, d, Join::Miter(1.4), 12. + 14. * d + corners(Join::Bevel), 1);
        assert_offset("a miter at its limit", &r, d, Join::Miter(1.4143), 12. + 14. * d + corners(MITER), 1);
    }
}

#[test]
fn reflex_corners_splits_and_holes() {
    let ell = svg("M0,0 H4 V1 H1 V4 H0 Z"); // area 7, perimeter 16, five corners out and one in
    let d = 0.25;
    for (join, out) in [(Join::Round, PI / 4.), (Join::Bevel, 0.5), (MITER, 1.)] {
        // The strips either side of the inner corner overlap in a square.
        assert_offset("ell", &ell, d, join, 7. + 16. * d + (5. * out - 1.) * d * d, 1);
        assert_offset("ell", &ell, -d, join, 7. - 16. * d + (5. - out) * d * d, 1);
    }
    // Two rooms and a passage: shrunk past the passage they come apart.
    let rooms = svg("M0,0 H3 V1.25 H4 V0 H7 V3 H4 V1.75 H3 V3 H0 Z");
    assert_offset("rooms", &rooms, -0.2, MITER, 2. * 2.6 * 2.6 + 1.4 * 0.1, 1);
    let apart = assert_offset("rooms", &rooms, -0.5, MITER, 8., 2);
    assert!(apart.contours.iter().all(|c| c.parent.is_none()));
    // A frame: its hole closes as it grows, and the frame goes as it shrinks.
    let mut frame = rect(0., 0., 6., 6.);
    frame.extend(rect(2., 2., 4., 4.).reverse_subpaths());
    let frame = nz(frame);
    let grown = assert_offset("frame", &frame, 0.5, MITER, 49. - 1., 2);
    assert_eq!(grown.contours[1].parent, Some(0));
    assert_offset("frame", &frame, 1.5, MITER, 81., 1);
    assert_offset("frame", &frame, -0.5, MITER, 25. - 9., 2);
    assert_offset("frame", &frame, -1.5, MITER, 0., 0);
    // An inner contour wound the same way bounds nothing in a non-zero fill, and does in an even-odd one.
    let mut twice = rect(0., 0., 6., 6.);
    twice.extend(rect(2., 2., 4., 4.));
    assert_offset("a contour inside", &nz(twice.clone()), -0.5, MITER, 25., 1);
    assert_offset("a contour inside", &Region::new(twice, FillRule::EvenOdd), -0.5, MITER, 25. - 9., 2);
    // Two squares that meet once they grow.
    let mut two = rect(0., 0., 1., 1.);
    two.extend(rect(1.5, 0., 2.5, 1.));
    assert_offset("two squares", &nz(two.clone()), 0.2, MITER, 2. * 1.4 * 1.4, 2);
    assert_offset("two squares", &nz(two), 0.5, MITER, 3.5 * 2., 1);
}

#[test]
fn empty_and_degenerate_input() {
    assert!(offset(&nz(BezPath::new()), 1., Join::Round).unwrap().is_empty());
    assert!(offset(&svg("M0,0 L3,1 Z"), 1., Join::Round).unwrap().is_empty()); // a line encloses nothing
    let r = nz(rect(0., 0., 1., 1.));
    assert_eq!(offset(&r, f64::NAN, Join::Round), Err(ShapeError::NotFinite));
    assert_eq!(offset(&r, f64::INFINITY, Join::Round), Err(ShapeError::NotFinite));
    assert_eq!(offset(&r, 1., Join::Miter(f64::NAN)), Err(ShapeError::NotFinite));
}

struct Rng(u64);
impl Rng {
    fn next(&mut self) -> f64 {
        self.0 ^= self.0 << 13;
        self.0 ^= self.0 >> 7;
        self.0 ^= self.0 << 17;
        (self.0 >> 11) as f64 / (1u64 << 53) as f64
    }
    /// Lines and curves between free points: crossings, loops, near-cusps and tight turns.
    fn path(&mut self) -> BezPath {
        let mut p = BezPath::new();
        let at = |r: &mut Self| Point::new(r.next() * 6., r.next() * 6.);
        for _ in 0..1 + (self.next() * 2.) as usize {
            p.move_to(at(self));
            for _ in 0..2 + (self.next() * 4.) as usize {
                match (self.next() * 3.) as u32 {
                    0 => p.line_to(at(self)),
                    1 => p.quad_to(at(self), at(self)),
                    _ => p.curve_to(at(self), at(self), at(self)),
                }
            }
            p.close_path();
        }
        p
    }
}

/// A shape as fine chords: its winding, and the distance to it.
struct Chords(Vec<(Point, Point)>);
impl Chords {
    fn of(p: &BezPath) -> Self {
        let mut v = Vec::new();
        for s in p.segments() {
            let n = if matches!(s, kurbo::PathSeg::Line(_)) { 1 } else { 400 };
            v.extend((0..n).map(|i| (s.eval(i as f64 / n as f64), if i + 1 == n { s.end() } else { s.eval((i + 1) as f64 / n as f64) })));
        }
        Chords(v)
    }
    fn inside(&self, q: Point) -> bool {
        let turn = |a: Point, b: Point| (b - a).cross(q - a);
        let winding: i32 = self.0.iter().map(|&(a, b)| match (a.y <= q.y, b.y <= q.y) {
            (true, false) if turn(a, b) > 0.0 => 1,
            (false, true) if turn(a, b) < 0.0 => -1,
            _ => 0,
        }).sum();
        winding != 0
    }
    fn distance(&self, q: Point) -> f64 {
        self.0.iter().map(|&(a, b)| kurbo::Line::new(a, b).nearest(q, 1e-9).distance_sq).fold(f64::MAX, f64::min).sqrt()
    }
}

/// With round joins a point belongs to the grown region when it is in the region or within `d` of it, and to
/// the shrunk one when it is in the region and farther than `d` from its boundary.
#[test]
fn random_shapes_agree_with_the_distance() {
    let threads: Vec<_> = (0..4u64)
        .map(|t| {
            std::thread::spawn(move || {
                let mut rng = Rng(0xD1B5_4A32_D192_ED03 ^ (t + 1));
                let cases = std::env::var("PLD_VECTOR_CASES").ok().and_then(|v| v.parse().ok()).unwrap_or(60);
                let mut wrong = Vec::new();
                for case in 0..cases {
                    let r = nz(rng.path());
                    let solid = combine(Op::Union, std::slice::from_ref(&r)).unwrap();
                    let chords = Chords::of(&solid.path());
                    let d = 3. * rng.next() * rng.next() * rng.next() + 1e-3;
                    for d in [d, -d] {
                        let inputs = || format!("thread {t} case {case} by {d}\n  {}\n ", r.path.to_svg());
                        let s = match offset(&r, d, Join::Round) {
                            Ok(s) => s,
                            Err(e) => {
                                wrong.push(format!("{} error {e}", inputs()));
                                continue;
                            }
                        };
                        let got = Chords::of(&s.path());
                        // The boundary stands at that distance.
                        let off = got.0.iter().step_by(23).map(|&(a, _)| (chords.distance(a) - d.abs()).abs()).fold(0., f64::max);
                        if off > 6e-5 {
                            wrong.push(format!("{} boundary off by {off:e}", inputs()));
                            continue;
                        }
                        for _ in 0..60 {
                            let q = Point::new(rng.next() * 10. - 2., rng.next() * 10. - 2.);
                            let (inside, distance) = (chords.inside(q), chords.distance(q));
                            if (distance - d.abs()).abs() < 1e-3 || distance < 1e-3 {
                                continue;
                            }
                            let want = if d > 0. { inside || distance < d } else { inside && distance > -d };
                            if got.inside(q) != want {
                                wrong.push(format!("{} at {q:?} want {want}", inputs()));
                                break;
                            }
                        }
                    }
                }
                (cases * 2, wrong)
            })
        })
        .collect();
    let (mut ran, mut wrong) = (0, Vec::new());
    for t in threads {
        let (n, w) = t.join().unwrap();
        ran += n;
        wrong.extend(w);
    }
    assert!(wrong.is_empty(), "{} of {ran} offsets wrong:\n{}", wrong.len(), wrong[..wrong.len().min(6)].join("\n"));
}
