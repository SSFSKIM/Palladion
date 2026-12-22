//! `fillet` against closed forms, and the properties every result has.
use kurbo::{Affine, BezPath, Circle, ParamCurve, Point, Rect, Shape as _, Vec2};
use palladion_vector::shape::{FillRule, Op, Region, Shape, ShapeError, combine, corners, fillet};
use std::f64::consts::PI;

fn nz(p: BezPath) -> Region {
    Region::new(p, FillRule::NonZero)
}
fn solid(r: Region) -> Shape {
    combine(Op::Union, &[r]).unwrap()
}
fn svg(d: &str) -> Shape {
    solid(nz(BezPath::from_svg(d).unwrap()))
}
fn circle(x: f64, y: f64, r: f64) -> Region {
    nz(Circle::new((x, y), r).to_path(1e-11 * r))
}
fn rect(x0: f64, y0: f64, x1: f64, y1: f64) -> Region {
    nz(Rect::new(x0, y0, x1, y1).to_path(1.0))
}
fn all(s: &Shape, r: f64) -> (Shape, Vec<f64>) {
    let (out, got) = fillet(s, &vec![r; corners(s).len()]).unwrap();
    smooth(&out);
    (out, got)
}
/// No corner is left.
fn smooth(s: &Shape) {
    for c in &s.contours {
        let segs: Vec<_> = c.path.segments().map(|s| s.to_cubic()).collect();
        for (i, a) in segs.iter().enumerate() {
            let b = &segs[(i + 1) % segs.len()];
            let way = |of: [Vec2; 3]| of.into_iter().find(|v| v.hypot() > 1e-12).unwrap().normalize();
            let (v, w) = (way([a.p3 - a.p2, a.p3 - a.p1, a.p3 - a.p0]), way([b.p1 - b.p0, b.p2 - b.p0, b.p3 - b.p0]));
            assert!(v.dot(w) > 0.0 && v.cross(w).abs() < 0.011, "a corner at {:?}, {v:?} to {w:?}: {}", b.p0, c.path.to_svg());
        }
    }
}
fn near(name: &str, got: f64, want: f64, within: f64) {
    assert!((got - want).abs() <= within, "{name}: {got}, want {want}");
}
/// What the arc of radius r takes from a corner between straight edges with this angle inside.
fn cut(r: f64, angle: f64) -> f64 {
    r * r * (1. / (angle / 2.).tan() - (PI - angle) / 2.)
}
/// Every point of the boundary near `centre` is `r` from it, and there are some.
fn assert_circle(s: &Shape, centre: Point, r: f64, ends: [Point; 2]) {
    for e in ends {
        let d = s.path().segments().map(|s| s.start().distance(e)).fold(f64::MAX, f64::min);
        near(&format!("arc's end {e:?}"), d, 0., 1e-7);
        near("the end's distance", e.distance(centre), r, 1e-9);
    }
    let middle = centre + ((ends[0] - centre) + (ends[1] - centre)).normalize() * r;
    let d = s.path().segments().flat_map(|s| (0..=2000).map(move |i| s.eval(i as f64 / 2000.))).map(|p| p.distance(middle)).fold(f64::MAX, f64::min);
    near("the arc's middle", d, 0., 2e-3 * r);
}

#[test]
fn between_straight_edges() {
    let r = solid(rect(0., 0., 4., 3.));
    assert_eq!(corners(&r).len(), 4);
    assert!(corners(&r).iter().all(|c| c.convex));
    for d in [0.01, 0.5, 1.5] {
        let (s, got) = all(&r, d);
        near("rectangle", s.path().area(), 12. - 4. * cut(d, PI / 2.), 1e-6);
        got.iter().for_each(|g| near("radius", *g, d, 1e-12));
    }
    // Every other corner, one out and one in.
    let ell = svg("M0,0 H4 V1 H1 V4 H0 Z");
    let at = corners(&ell);
    assert_eq!((at.len(), at.iter().filter(|c| !c.convex).map(|c| c.at).collect::<Vec<_>>()), (6, vec![Point::new(1., 1.)]));
    let radii: Vec<f64> = at.iter().map(|c| if c.convex { 0. } else { 0.7 }).collect();
    let (s, got) = fillet(&ell, &radii).unwrap();
    near("a notch filled", s.path().area(), 7. + cut(0.7, PI / 2.), 1e-6);
    assert_eq!((got, corners(&s).len()), (radii, 5));
    let plus = svg("M36,15 L21,15 L21,5 L15,5 L15,15 L0,15 L0,21 L15,21 L15,31 L21,31 L21,21 L36,21 Z");
    near("a plus", all(&plus, 1.8).0.path().area(), 336. - 4. * cut(1.8, PI / 2.), 1e-5);
    for (x, angle) in [(0.3, 0.3f64.atan()), (3., 3f64.atan())] {
        // A right triangle, one unit wide and x high; its corner at (1, 0).
        let t = svg(&format!("M0,0 H1 L0,{x} Z"));
        let radii: Vec<f64> = corners(&t).iter().map(|c| if c.at == Point::new(1., 0.) { 0.1 } else { 0. }).collect();
        near("triangle", fillet(&t, &radii).unwrap().0.path().area(), x / 2. - cut(0.1, angle), 1e-7);
    }
}

#[test]
fn between_a_line_and_an_arc() {
    for turn in [0., 0.7, 2.] {
        let m = Affine::rotate(turn);
        let place = |s: &Shape| solid(nz(m * s.path()));
        // Half a disc: the circle is r from the line and 1 - r from the disc's centre.
        let half = place(&combine(Op::Intersect, &[circle(0., 0., 1.), rect(-2., 0., 2., 2.)]).unwrap());
        for r in [0.05, 0.3, 0.45] {
            let (s, _) = all(&half, r);
            let x = ((1. - r) * (1. - r) - r * r).sqrt();
            for x in [x, -x] {
                let c = Point::new(x, r);
                assert_circle(&s, m * c, r, [m * Point::new(x, 0.), m * (c.to_vec2() / (1. - r)).to_point()]);
            }
        }
        // A disc standing on a slab, its lowest quarter in it: outside the disc, 1 + r from its centre.
        let on = place(&combine(Op::Union, &[circle(0., 0., 1.), rect(-4., -2., 4., -0.5)]).unwrap());
        let r = 0.25;
        let radii: Vec<f64> = corners(&on).iter().map(|c| if c.convex { 0. } else { r }).collect();
        let (s, got) = fillet(&on, &radii).unwrap();
        assert_eq!((radii.iter().filter(|&&r| r > 0.).count(), got), (2, radii));
        let x = ((1. + r) * (1. + r) - (r - 0.5) * (r - 0.5)).sqrt();
        let c = Point::new(x, r - 0.5);
        assert_circle(&s, m * c, r, [m * Point::new(x, -0.5), m * (c.to_vec2() / (1. + r)).to_point()]);
    }
}

#[test]
fn between_arcs() {
    let pair = [circle(0., 0., 1.), circle(1., 0., 1.)];
    let lens = combine(Op::Intersect, &pair).unwrap();
    assert_eq!(corners(&lens).len(), 2);
    let inner = |r: f64| Point::new(0.5, ((1. - r) * (1. - r) - 0.25).sqrt());
    for r in [0.02, 0.2, 0.45] {
        let (s, got) = all(&lens, r);
        near("radius", got[0], r, 1e-12);
        let c = inner(r);
        let end = |of: f64| Point::new(of, 0.) + (c - Point::new(of, 0.)) / (1. - r);
        assert_circle(&s, c, r, [end(0.), end(1.)]);
    }
    // No circle wider than the lens touches both sides: the two corners get its inscribed circle and meet.
    let (s, got) = all(&lens, 3.);
    got.iter().for_each(|g| near("the widest", *g, 0.5, 1e-6));
    near("the inscribed circle", s.path().area(), PI / 4., 2e-3);
    // The notches of two discs joined, filled from outside.
    let both = combine(Op::Union, &pair).unwrap();
    assert!(corners(&both).iter().all(|c| !c.convex));
    let r = 0.4;
    let (s, _) = all(&both, r);
    let c = Point::new(0.5, ((1. + r) * (1. + r) - 0.25).sqrt());
    let end = |of: f64| Point::new(of, 0.) + (c - Point::new(of, 0.)) / (1. + r);
    assert_circle(&s, c, r, [end(0.), end(1.)]);
}

#[test]
fn corners_share_an_edge() {
    let r = solid(rect(0., 0., 4., 3.));
    let at = corners(&r);
    let by = |f: &dyn Fn(Point) -> f64| {
        let (s, got) = fillet(&r, &at.iter().map(|c| f(c.at)).collect::<Vec<_>>()).unwrap();
        (s, move |x: f64, y: f64| got[at_index(&corners(&solid(rect(0., 0., 4., 3.))), x, y)])
    };
    let (s, got) = by(&|_| 1e6);
    near("a stadium", s.path().area(), 3. + PI * 2.25, 2e-6);
    near("half the short side", got(0., 0.), 1.5, 1e-9);
    // Unequal radii share one side; those that fit are left alone, on either side of the start.
    for (a, b) in [((0., 0.), (0., 3.)), ((4., 0.), (4., 3.)), ((0., 3.), (0., 0.))] {
        let (s, got) = by(&|p| if (p.x, p.y) == a { 3. } else if (p.x, p.y) == b { 1.5 } else { 0.5 });
        smooth(&s);
        near("the larger", got(a.0, a.1), 2., 1e-9);
        near("the smaller", got(b.0, b.1), 1., 1e-9);
        near("the others", got(4. - a.0, a.1), 0.5, 0.);
        near("area", s.path().area(), 12. - cut(2., PI / 2.) - cut(1., PI / 2.) - 2. * cut(0.5, PI / 2.), 1e-6);
    }
    // A corner held back by one edge leaves the other edge's corner its room.
    let long = solid(rect(0., 0., 10., 2.));
    let ask = |p: Point| if p == Point::ZERO { 20. } else if p == Point::new(10., 0.) { 1. } else { 0. };
    let radii: Vec<f64> = corners(&long).iter().map(|c| ask(c.at)).collect();
    let got = fillet(&long, &radii).unwrap().1;
    near("held by the short side", got[at_index(&corners(&long), 0., 0.)], 2., 1e-9);
    near("room enough", got[at_index(&corners(&long), 10., 0.)], 1., 0.);
    // All corners of a regular shape get the same, whatever their number.
    let point = |k: i32| Point::new((k as f64 * 0.4 * PI).cos(), (k as f64 * 0.4 * PI).sin());
    let pentagon = svg(&format!("M{} L{} L{} L{} L{} Z", xy(point(0)), xy(point(1)), xy(point(2)), xy(point(3)), xy(point(4))));
    all(&pentagon, 100.).1.iter().for_each(|&g| near("a pentagon's inscribed circle", g, (0.2 * PI).cos(), 1e-7));
    // One corner alone, both of whose edges are one curve.
    let drop = svg("M0,0 C4,3 -4,3 0,0 Z");
    assert_eq!(corners(&drop).len(), 1);
    let (s, small) = all(&drop, 0.2);
    let angle = 2. * (4f64 / 3.).atan();
    near("a drop's area", s.path().area(), drop.path().area() - cut(0.2, angle), 2e-3);
    near("a drop", small[0], 0.2, 1e-12);
    let (s, large) = all(&drop, 50.);
    assert!(large[0] > 0.5 && large[0] < 1.2 && s.contours.len() == 1, "{large:?} {}", s.path().to_svg());
}

fn xy(p: Point) -> String {
    format!("{},{}", p.x, p.y)
}

fn at_index(corners: &[palladion_vector::shape::Corner], x: f64, y: f64) -> usize {
    corners.iter().position(|c| c.at == Point::new(x, y)).unwrap()
}

#[test]
fn a_smooth_join_is_no_corner() {
    // An edge of many curves: the arc's end lies past the first of them.
    let disc = "M1,0 C1,0.5522847 0.5522847,1 0,1 C-0.5522847,1 -1,0.5522847 -1,0 C-1,-0.5522847 -0.5522847,-1 0,-1 C0.5522847,-1 1,-0.5522847 1,0 Z";
    assert!(corners(&svg(disc)).is_empty());
    assert_eq!(all(&svg(disc), 0.3).0, svg(disc));
    let half = combine(Op::Intersect, &[svg(disc).region(), rect(-0.05, -2., 2., 2.)]).unwrap();
    assert_eq!(corners(&half).len(), 2);
    let (s, got) = all(&half, 0.4);
    near("radius", got[0], 0.4, 1e-12);
    let y = (0.36f64 - 0.35 * 0.35).sqrt();
    let c = Vec2::new(0.35, y);
    let d = s.path().segments().map(|s| s.start().distance((c / 0.6).to_point())).fold(f64::MAX, f64::min);
    near("the arc's end on the disc", d, 0., 2e-3);
    // Joins that turn by half a degree, as rounded coordinates leave.
    let bent = svg("M0,0 L2,0 L4,0.015 L4,3 L0,3 Z");
    assert_eq!(corners(&bent).len(), 4);
    let (_, got) = all(&bent, 1.4999);
    assert!(got.iter().all(|&r| r > 1.45), "{got:?}");
}

#[test]
fn edges_that_rest_or_come_back() {
    // Control points on the corner, at the start of one edge and the end of the other.
    for d in ["M0,0 C0,0 3,0 4,0.125 V5 H0 Z", "M0,0 H5 V4 C5,4 0.125,4 0.125,4 C0,3 0,0 0,0 Z"] {
        let s = svg(d);
        let radii: Vec<f64> = corners(&s).iter().map(|c| if c.at == Point::ZERO { 0.5 } else { 0. }).collect();
        assert_eq!(fillet(&s, &radii).unwrap().1, radii, "{d}");
    }
    // An edge that turns round and ends facing the corner, above the circle's top.
    let hook = svg("M0,0 H5 C6,0 6,2 5,2 H4 V5 H0 Z");
    let radii: Vec<f64> = corners(&hook).iter().map(|c| if c.at == Point::ZERO { 1.5 } else { 0. }).collect();
    let (s, got) = fillet(&hook, &radii).unwrap();
    assert_eq!(got, radii);
    near("the hook", hook.path().area() - s.path().area(), cut(1.5, PI / 2.), 1e-6);
}

#[test]
fn an_arc_past_a_hole_cuts_it_off() {
    let mut p = Rect::new(0., 0., 4., 4.).to_path(1.);
    p.extend(Rect::new(0.05, 0.05, 0.15, 0.15).to_path(1.).reverse_subpaths());
    let s = solid(nz(p));
    let radii: Vec<f64> = corners(&s).iter().map(|c| if c.at == Point::ZERO { 2. } else { 0. }).collect();
    let (out, _) = fillet(&s, &radii).unwrap();
    assert_eq!(out.contours.len(), 1);
    near("the hole is gone", out.path().area(), 16. - cut(2., PI / 2.), 1e-6);
}

#[test]
fn bad_radii_and_empty_shapes() {
    let r = solid(rect(0., 0., 1., 1.));
    assert_eq!(fillet(&r, &[0.1; 3]), Err(ShapeError::Radii));
    assert_eq!(fillet(&r, &[0.1, 0.1, f64::NAN, 0.1]), Err(ShapeError::Radii));
    assert_eq!(fillet(&r, &[0., -1., 0., 0.]).unwrap(), (r, vec![0.; 4]));
    assert_eq!(fillet(&Shape::default(), &[]).unwrap(), (Shape::default(), vec![]));
}

struct Rng(u64);
impl Rng {
    fn next(&mut self) -> f64 {
        self.0 ^= self.0 << 13;
        self.0 ^= self.0 >> 7;
        self.0 ^= self.0 << 17;
        (self.0 >> 11) as f64 / (1u64 << 53) as f64
    }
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

/// kurbo's own loses its way on some curves.
fn distance(s: &kurbo::PathSeg, q: Point) -> f64 {
    let far = |t: f64| s.eval(t).distance(q);
    let at = |i: i32| i.clamp(0, 256) as f64 / 256.;
    let dips = (0..=256).filter(|&i| far(at(i)) <= far(at(i - 1)) && far(at(i)) <= far(at(i + 1)));
    let least = dips.map(|i| {
        let (mut a, mut b) = (at(i - 1), at(i + 1));
        for _ in 0..60 {
            let third = (b - a) / 3.;
            if far(a + third) <= far(b - third) { b -= third } else { a += third }
        }
        far(a)
    });
    least.fold(f64::MAX, f64::min)
}

#[test]
fn random_shapes() {
    let cases = std::env::var("PLD_VECTOR_CASES").ok().and_then(|v| v.parse().ok()).unwrap_or(80);
    let threads: Vec<_> = (0..4u64)
        .map(|t| {
            std::thread::spawn(move || {
                let mut rng = Rng(0xE703_7ED1_A0B4_28DB ^ (t + 1));
                let (mut wrong, mut kept, mut asked) = (Vec::new(), 0, 0);
                for case in 0..cases {
                    let s = solid(nz(rng.path()));
                    let at = corners(&s);
                    let size = 2. * rng.next() * rng.next() * rng.next() + 1e-3;
                    let radii: Vec<f64> = at.iter().map(|_| size * (0.5 + rng.next())).collect();
                    let inputs = || format!("thread {t} case {case} radii {radii:?}\n  {}\n ", s.path().to_svg());
                    let (out, got) = match fillet(&s, &radii) {
                        Ok(o) => o,
                        Err(e) => {
                            wrong.push(format!("{} error {e}", inputs()));
                            continue;
                        }
                    };
                    asked += at.len();
                    kept += got.iter().zip(&radii).filter(|(g, r)| g == r).count();
                    if got.iter().zip(&radii).any(|(g, r)| !(0. ..=*r).contains(g)) {
                        wrong.push(format!("{} got {got:?}", inputs()));
                    }
                    // To 0.03 px on a shape as wide as a 4K frame, every edge runs along the shape's boundary or is an arc of a radius some corner got.
                    for seg in out.path().segments() {
                        let q = [0.1, 0.5, 0.9].map(|t| seg.eval(t));
                        let off = |q| s.path().segments().map(|s| distance(&s, q)).fold(f64::MAX, f64::min);
                        let (a, b, c) = (q[0].distance(q[1]), q[1].distance(q[2]), q[2].distance(q[0]));
                        let radius = a * b * c / (2. * (q[1] - q[0]).cross(q[2] - q[0]).abs());
                        let arc = got.iter().any(|r| (radius / r - 1.).abs() < 5e-3);
                        if c > 1e-3 && !arc && q.iter().any(|&q| off(q) > 5e-5) {
                            wrong.push(format!("{} got {got:?}\n  at {:?} neither the boundary (off by {:?}) nor an arc: {radius}\n {seg:?}", inputs(), q[1], q.map(off)));
                            break;
                        }
                    }
                    // Corners are left only where arcs cross another part of the shape.
                    let left = corners(&out).len();
                    if left > 0 && s.contours.len() == 1 && left > at.len() / 2 {
                        wrong.push(format!("{} {left} corners left of {}, got {got:?}\n  {}", inputs(), at.len(), out.path().to_svg()));
                    }
                }
                (wrong, kept, asked)
            })
        })
        .collect();
    let (mut wrong, mut kept, mut asked) = (Vec::new(), 0, 0);
    for t in threads {
        let (w, k, a) = t.join().unwrap();
        wrong.extend(w);
        kept += k;
        asked += a;
    }
    println!("{kept} of {asked} corners got the radius asked for");
    assert!(wrong.is_empty(), "{} of {} wrong:\n{}", wrong.len(), 4 * cases, wrong[..wrong.len().min(6)].join("\n"));
}

#[test]
fn a_radius_too_large_gets_the_largest_circle() {
    // However much more is asked for; the first three corners have room for a circle only next to them.
    let one = |s: &Shape, k: usize, r: f64| {
        let mut radii = vec![0.; corners(s).len()];
        radii[k] = r;
        fillet(s, &radii).unwrap().1[k]
    };
    for d in ["M4,1.6 C2.5,2.1 4.9,3.8 4.2,1.5 L2.3,0.4 Z", "M0.3,4 C4.7,0 1.7,2.4 0.2,4 L0.5,5.9 Z", "M3.6,0.8 C0.5,4.5 1.3,5.9 3.9,0.7 L2.8,0 Z"] {
        let s = svg(d);
        for k in 0..corners(&s).len() {
            let most = [5., 10., 1e3, 1e17, f64::MAX].map(|r| one(&s, k, r));
            assert!(most.iter().all(|m| *m > 0.04 && (m / most[0] - 1.).abs() < 0.02), "{d} corner {k}: {most:?}");
        }
    }
    for (d, r) in [("M0,0 H4 V3 C3,5 1,5 0,3 Z", None), ("M0,0 C4,3 -4,3 0,0 Z", None), ("M0,0 H1 V1 H0 Z", Some(0.5))] {
        let s = svg(d);
        let all = |r: f64| fillet(&s, &vec![r; corners(&s).len()]).unwrap().1;
        let some = all(100.);
        assert!(some.iter().all(|got| *got > 0.05 && r.is_none_or(|r: f64| (got - r).abs() < 1e-9)), "{d}: {some:?}");
        for r in [1e6, 6e15, 1e17, f64::MAX] {
            assert!(all(r).iter().zip(&some).all(|(a, b)| (a / b - 1.).abs() < 1e-4), "{d} at {r}: {:?}, not {some:?}", all(r));
        }
    }
}
