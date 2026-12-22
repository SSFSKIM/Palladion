//! `combine` against closed forms, coincident boundaries, and point-by-point winding.
use kurbo::{Affine, BezPath, Circle, ParamCurve, ParamCurveNearest, Point, Rect, Shape as _};
use palladion_vector::shape::{FillRule, Join, Op, Region, Shape, ShapeError, combine, corners, fillet, offset};
use std::f64::consts::PI;

const OPS: [Op; 4] = [Op::Union, Op::Intersect, Op::Subtract, Op::Xor];

fn nz(p: BezPath) -> Region {
    Region::new(p, FillRule::NonZero)
}
/// A circle true to 1e-10 of its radius.
fn circle(x: f64, y: f64, r: f64) -> Region {
    nz(Circle::new((x, y), r).to_path(1e-10 * r))
}
/// A circle of four cubics, as SVG tools and the SDK draw one.
fn drawn(x: f64, y: f64, r: f64) -> Region {
    let d = format!(
        "M1,0 C1,{k} {k},1 0,1 C-{k},1 -1,{k} -1,0 C-1,-{k} -{k},-1 0,-1 C{k},-1 1,-{k} 1,0 Z",
        k = 0.5522847498307936
    );
    nz(Affine::translate((x, y)) * Affine::scale(r) * BezPath::from_svg(&d).unwrap())
}
fn rect(x0: f64, y0: f64, x1: f64, y1: f64) -> Region {
    nz(Rect::new(x0, y0, x1, y1).to_path(1.0))
}
fn turned(r: &Region, angle: f64) -> Region {
    Region::new(Affine::rotate(angle) * r.path.clone(), r.rule)
}
fn ops(operands: &[Region]) -> [Shape; 4] {
    OPS.map(|op| combine(op, operands).unwrap())
}
fn assert_areas(name: &str, operands: &[Region], want: [f64; 4], tolerance: f64) -> [Shape; 4] {
    let got = ops(operands);
    for ((s, w), op) in got.iter().zip(want).zip(OPS) {
        check(s);
        let a = s.path().area();
        assert!((a - w).abs() <= tolerance, "{name} {op:?}: area {a}, want {w}");
        if w == 0.0 {
            assert!(s.is_empty(), "{name} {op:?}: a sliver is left: {}", s.path().to_svg());
        }
    }
    got
}
/// What every result promises: holes negative, outers positive, parents consistent, no short edge.
fn check(s: &Shape) {
    let extent = s.path().bounding_box();
    let extent = extent.width().max(extent.height());
    for c in &s.contours {
        let depth = std::iter::successors(c.parent, |&p| s.contours[p].parent).count();
        assert_eq!(c.hole, depth % 2 == 1);
        assert_eq!(c.hole, c.path.area() < 0.0, "{}", c.path.to_svg());
        for seg in c.path.segments() {
            assert!(seg.bounding_box().size().to_vec2().hypot() > 1e-9 * extent, "short edge in {}", c.path.to_svg());
        }
    }
}

#[test]
fn circles_match_closed_forms() {
    let lens = 2.0 * PI / 3.0 - 3f64.sqrt() / 2.0;
    let t = 2e-8;
    assert_areas("crossing", &[circle(0., 0., 1.), circle(1., 0., 1.)], [2. * PI - lens, lens, PI - lens, 2. * PI - 2. * lens], t);
    assert_areas("apart", &[circle(0., 0., 1.), circle(3., 0., 1.)], [2. * PI, 0., PI, 2. * PI], t);
    assert_areas("touching outside", &[circle(0., 0., 1.), circle(2., 0., 1.)], [2. * PI, 0., PI, 2. * PI], t);
    assert_areas("touching inside", &[circle(0., 0., 1.), circle(0.5, 0., 0.5)], [PI, PI / 4., 0.75 * PI, 0.75 * PI], t);
    let ring = assert_areas("nested", &[circle(0., 0., 1.), circle(0.1, 0., 0.5)], [PI, PI / 4., 0.75 * PI, 0.75 * PI], t);
    assert_eq!(ring[2].contours.iter().map(|c| (c.parent, c.hole)).collect::<Vec<_>>(), [(None, false), (Some(0), true)]);
}

#[test]
fn shared_edges_of_polygons_are_exact() {
    let unit = rect(0., 0., 1., 1.);
    assert_areas("equal", &[unit.clone(), unit.clone()], [1., 1., 0., 0.], 0.);
    assert_areas("whole edge", &[unit.clone(), rect(1., 0., 2., 1.)], [2., 0., 1., 2.], 0.);
    assert_areas("part of an edge", &[unit.clone(), rect(1., 0.5, 2., 1.5)], [2., 0., 1., 2.], 0.);
    assert_areas("two edges", &[unit.clone(), rect(0., 0., 0.5, 1.)], [1., 0.5, 0.5, 0.5], 0.);
    assert_areas("corner", &[unit.clone(), rect(1., 1., 2., 2.)], [2., 0., 1., 2.], 0.);
    let turn = |r| turned(&r, 0.7);
    assert_areas("turned", &[turn(unit), turn(rect(1., 0.25, 2., 0.75))], [1.5, 0., 1., 1.5], 1e-9);
}

#[test]
fn everyday_coincidences_are_exact() {
    let union = |r: &[Region]| combine(Op::Union, r).unwrap();
    let one = |name: &str, s: &Shape, area: f64, contours: usize| {
        check(s);
        // Straight edges are exact; arcs that coincide are true to about 2e-6 of their radius.
        let within = if area.fract() == 0. { 0. } else { 5e-6 * area };
        assert!((s.path().area() - area).abs() <= within, "{name}: area {}, want {area}", s.path().area());
        assert_eq!(s.contours.len(), contours, "{name}: {}", s.path().to_svg());
    };
    let cell = |i: i32, j: i32| rect(i as f64, j as f64, i as f64 + 1., j as f64 + 1.);
    let cells = |keep: fn(i32, i32) -> bool| -> Vec<Region> {
        (0..64).map(|n| (n % 8, n / 8)).filter(|&(i, j)| keep(i, j)).map(|(i, j)| cell(i, j)).collect()
    };
    one("a grid of squares", &union(&cells(|_, _| true)), 64., 1);
    one("a frame of squares", &union(&cells(|i, j| i % 7 == 0 || j % 7 == 0)), 28., 2);
    one("a checkerboard", &union(&cells(|i, j| (i + j) % 2 == 0)), 32., 32);
    one("a brick wall", &union(&[rect(0., 0., 2., 1.), rect(2., 0., 4., 1.), rect(-1., 1., 1., 2.), rect(1., 1., 3., 2.)]), 8., 1);
    let disc = circle(0., 0., 1.);
    for angle in [0., 0.4, PI / 2.] {
        let at = |x0, y0, x1, y1| turned(&rect(x0, y0, x1, y1), angle);
        let name = |what: &str| format!("{what} at {angle}");
        assert_areas(&name("a circle on a line"), &[disc.clone(), at(-3., -2., 3., -1.)], [PI + 6., 0., PI, PI + 6.], 1e-7);
        assert_areas(&name("a circle under a line"), &[disc.clone(), at(-3., -1., 3., 2.)], [18., PI, 0., 18. - PI], 1e-7);
        let square = at(-1., -1., 1., 1.);
        let corners = combine(Op::Subtract, &[square.clone(), disc.clone()]).unwrap();
        // Turned, the circle touches only to rounding, and whether the corners join there is not fixed.
        one(&name("a square less its circle"), &corners, 4. - PI, if angle == 0. { 4 } else { corners.contours.len() });
        assert_areas(&name("a circle in its square"), &[square, disc.clone()], [4., PI, 4. - PI, 4. - PI], 1e-6);
        assert_areas(&name("half a circle"), &[disc.clone(), at(0., -1., 1., 1.)], [PI / 2. + 2., PI / 2., PI / 2., 2.], 1e-7);
    }
    for n in 1..5 {
        one("the same circle again", &union(&vec![disc.clone(); n]), PI, 1);
        let s = combine(Op::Xor, &vec![disc.clone(); n]).unwrap();
        assert_eq!(s.is_empty(), n % 2 == 0, "{n} equal circles");
    }
    // A ring and the disc that fills it; quarters of a disc; a rounded rectangle on its rectangle.
    let ring = combine(Op::Subtract, &[drawn(0., 0., 1.), drawn(0., 0., 0.5)]).unwrap().region();
    one("a ring filled", &union(&[ring, drawn(0., 0., 0.5)]), drawn(0., 0., 1.).path.area(), 1);
    let quarters: Vec<Region> = (0..4)
        .map(|k| combine(Op::Intersect, &[drawn(0., 0., 1.), turned(&rect(0., 0., 2., 2.), k as f64 * PI / 2.)]).unwrap().region())
        .collect();
    one("quarters of a disc", &union(&quarters), drawn(0., 0., 1.).path.area(), 1);
    let rounded = nz(kurbo::RoundedRect::new(0., 0., 4., 3., 0.5).to_path(1e-10));
    let whole = rounded.path.area();
    assert_areas("rounded corners", &[rect(0., 0., 4., 3.), rounded], [12., whole, 12. - whole, 12. - whole], 1e-7);
    // Circles touching in a row and a stack.
    let packed: Vec<Region> = (0..9).map(|n| circle((n % 3) as f64 * 2., (n / 3) as f64 * 2., 1.)).collect();
    let touching = union(&packed); // to rounding, so some join at a point
    one("touching circles", &touching, 9. * PI, touching.contours.len());
}

#[test]
fn small_shapes_and_thin_tails_stay() {
    let unit = rect(10., 10., 11., 11.);
    assert_eq!(combine(Op::Intersect, &[unit.clone(), rect(0., 0., 131072., 131072.)]).unwrap().path().area(), 1.0);
    let tail = combine(Op::Union, &[rect(-1., -1., 1., 1.), rect(0., -0.0005, 1024., 0.0005)]).unwrap().region();
    let cut = combine(Op::Subtract, &[tail, rect(-0.5, -0.5, 0.5, 0.5)]).unwrap();
    check(&cut);
    assert_eq!(cut.contours.len(), 2);
    assert!((cut.path().area() - (3. + 1.023)).abs() < 1e-6);
    // Far away the plain area of a contour rounds to nothing.
    let far = 2f64.powi(27);
    let s = combine(Op::Union, &[rect(far, far, far + 1., far + 1.)]).unwrap();
    assert_eq!((s.contours.len(), s.contours[0].hole), (1, false));
}

#[test]
fn a_hole_keeps_the_thin_shape_around_it() {
    let diamond = nz(BezPath::from_svg("M0,0 L0.5,-6e-6 L1,0 L0.5,6e-6 Z").unwrap());
    let cut = combine(Op::Subtract, &[diamond.clone(), rect(0.499999, -1e-6, 0.500001, 1e-6)]).unwrap();
    check(&cut);
    assert_eq!(cut.contours.iter().map(|c| (c.parent, c.hole)).collect::<Vec<_>>(), [(None, false), (Some(0), true)]);
}

#[test]
fn a_hole_near_the_edge_keeps_its_place() {
    for gap in [2e-5, 1.2e-5, 8e-6, 5e-6, 1e-6] {
        let s = combine(Op::Subtract, &[rect(0., 0., 1., 1.), rect(0.1, gap, 0.3, 0.5)]).unwrap();
        assert_eq!(s.contours.iter().map(|c| c.hole).collect::<Vec<_>>(), [false, true], "gap {gap}");
    }
}

#[test]
fn coincident_curves_leave_no_sliver() {
    for angle in [0.0, 0.3, 1.1, 2.0] {
        for size in [1.0, 1e-3, 640.0] {
            let a = turned(&drawn(0., 0., size), angle);
            let b = turned(&drawn(size, 0.3 * size, size), angle);
            let area = a.path.area();
            let name = format!("angle {angle} size {size}");
            assert_areas(&name, &[a.clone(), a.clone()], [area, area, 0., 0.], 1e-5 * area);
            // The same boundary drawn the other way round.
            let back = nz(a.path.reverse_subpaths());
            assert_areas(&name, &[a.clone(), back], [area, area, 0., 0.], 1e-5 * area);
            let both = combine(Op::Intersect, &[a.clone(), b.clone()]).unwrap().region();
            let rest = combine(Op::Subtract, &[a.clone(), b.clone()]).unwrap().region();
            let (ab, r) = (both.path.area(), rest.path.area());
            let joined = assert_areas(&name, &[both.clone(), rest.clone()], [area, 0., ab, area], 1e-5 * area);
            assert_eq!(joined[0].contours.len(), 1, "{name}: the two parts of a circle join without a seam");
            assert_areas(&name, &[a.clone(), both], [area, ab, r, r], 1e-5 * area);
            assert_areas(&name, &[a.clone(), rest], [area, r, ab, ab], 1e-5 * area);
        }
    }
}

#[test]
fn the_parts_of_one_arrangement_abut() {
    let (a, b) = (drawn(0., 0., 1.), drawn(1., 0.3, 1.));
    let both = combine(Op::Intersect, &[a.clone(), b.clone()]).unwrap().path();
    let rest = combine(Op::Subtract, &[a, b.clone()]).unwrap().path();
    // The common boundary is b's, inside a: every point of one part's lies on the other's.
    let mut shared = 0;
    for seg in both.segments() {
        let mid = seg.eval(0.5);
        if (mid - Point::new(1., 0.3)).hypot() < 1.001 && mid.to_vec2().hypot() < 0.99 {
            shared += 1;
            for t in [0.0, 0.1, 0.35, 0.8, 1.0] {
                let d = rest.segments().map(|r| r.nearest(seg.eval(t), 1e-12).distance_sq).fold(f64::MAX, f64::min).sqrt();
                assert!(d <= 1e-9, "parts are {d} apart");
            }
        }
    }
    assert!(shared >= 1);
}

#[test]
fn fill_rules_of_a_star() {
    let star = |rule| {
        let mut p = BezPath::new();
        for k in 0..5 {
            let a = PI / 2. + k as f64 * 4. * PI / 5.;
            let q = Point::new(a.cos(), a.sin());
            if k == 0 { p.move_to(q) } else { p.line_to(q) }
        }
        p.close_path();
        Region::new(p, rule)
    };
    let (s36, c36) = (PI / 5.).sin_cos();
    let inner = (PI / 10.).sin() / (3. * PI / 10.).sin(); // radius of the inner pentagon
    let whole = 5. * inner * s36;
    let core = 5. * inner * inner * s36 * c36;
    let nonzero = combine(Op::Union, &[star(FillRule::NonZero)]).unwrap();
    let evenodd = combine(Op::Union, &[star(FillRule::EvenOdd)]).unwrap();
    assert!((nonzero.path().area() - whole).abs() < 1e-9);
    assert!((evenodd.path().area() - (whole - core)).abs() < 1e-9);
    // Rules are each operand's own.
    let mixed = combine(Op::Subtract, &[star(FillRule::NonZero), star(FillRule::EvenOdd)]).unwrap();
    assert!((mixed.path().area() - core).abs() < 1e-9);
}

#[test]
fn many_operands_at_once() {
    let row: Vec<Region> = (0..40).map(|i| rect(i as f64 * 0.5, 0., i as f64 * 0.5 + 1., 1.)).collect();
    let areas = ops(&row).map(|s| s.path().area());
    assert_eq!(areas, [20.5, 0., 0.5, 1.0]); // the ends are covered once, everything between twice
    let petals: Vec<Region> = (0..12).map(|i| turned(&drawn(1., 0., 1.), i as f64 * PI / 6.)).collect();
    let flower = combine(Op::Union, &petals).unwrap();
    check(&flower);
    assert_eq!(flower.contours.len(), 1);
}

#[test]
fn empty_and_degenerate_input() {
    assert!(combine(Op::Union, &[]).unwrap().is_empty());
    let empty = nz(BezPath::new());
    assert!(combine(Op::Intersect, &[circle(0., 0., 1.), empty.clone()]).unwrap().is_empty());
    assert_eq!(combine(Op::Subtract, &[rect(0., 0., 1., 1.), empty]).unwrap().path().area(), 1.0);
    let parse = |d: &str| nz(BezPath::from_svg(d).unwrap());
    // A lone move, a dot, a line there and back: nothing to fill. An open subpath fills closed.
    assert!(combine(Op::Union, &[parse("M1,1 M2,2 L2,2 Z M0,0 L3,1 Z")]).unwrap().is_empty());
    assert_eq!(combine(Op::Union, &[parse("M0,0 L1,0 L1,1 L0,1")]).unwrap().path().area(), 1.0);
    let mut nan = BezPath::new();
    nan.move_to((0., f64::NAN));
    nan.line_to((1., 1.));
    assert_eq!(combine(Op::Union, &[nz(nan)]), Err(ShapeError::NotFinite));
    let headless = BezPath::from_vec(vec![kurbo::PathEl::MoveTo(Point::ZERO)]);
    assert!(combine(Op::Union, &[nz(headless)]).unwrap().is_empty());
}

#[test]
fn far_from_the_origin_and_at_any_size() {
    for (offset, size) in [(1e4, 1.), (1e6, 1.), (-1e6, 1.), (-300., 1e-2), (0., 1e-9), (0., 1e12)] {
        let a = nz(Affine::translate((offset, offset)) * drawn(0., 0., size).path);
        let b = nz(Affine::translate((offset, offset)) * drawn(size, 0., size).path);
        // Measured beside the origin: far from it the area's own sum rounds.
        let measure = |p: BezPath| (Affine::translate((-offset, -offset)) * p).area();
        let area = measure(a.path.clone());
        let [u, i, d, x] = ops(&[a, b]).map(|s| measure(s.path()));
        assert!((u + i - 2. * area).abs() < 1e-5 * area && (d + i - area).abs() < 1e-5 * area, "{offset} {size}");
        assert!((x - 2. * d).abs() < 1e-5 * area, "{offset} {size}");
    }
}

#[test]
fn contours_keep_their_order_as_an_input_moves() {
    // A bar cuts a row of three circles; it slides and tilts, so the contours' highest points trade places.
    let row = [drawn(0., 0., 1.), drawn(3., 0., 1.), drawn(6., 0., 1.)];
    let mut before: Option<Vec<Point>> = None;
    for step in 0..60 {
        let tilt = (step as f64 - 30.) * 0.0013;
        let bar = nz(Affine::rotate_about(tilt, (3., 0.)) * rect(-3., -0.2, 9., 0.2).path);
        let mut operands = row.to_vec();
        operands.push(bar);
        let mut all = BezPath::new();
        for r in &row {
            all.extend(r.path.iter());
        }
        let cut = combine(Op::Subtract, &[nz(all), operands[3].clone()]).unwrap();
        assert_eq!(cut.contours.len(), 6);
        let at: Vec<Point> = cut.contours.iter().map(|c| c.path.segments().next().unwrap().start()).collect();
        if let Some(b) = before {
            for (p, q) in at.iter().zip(&b) {
                assert!(p.distance(*q) < 0.05, "step {step}: a contour's start jumped from {q:?} to {p:?}");
            }
        }
        before = Some(at);
    }
}

#[test]
fn a_flat_s_curve_keeps_its_shape() {
    // Monotone in y with control points outside its ends' heights, over its own chord (vendor/linesweeper, patch 1).
    let p = BezPath::from_svg("M0.4363,1.429 C1.2778,5.9609 3.1399,3.5588 3.8836,5.2455 Z").unwrap();
    let [a, b] = [0, 1].map(|i| p.segments().nth(i).unwrap());
    // The lobes either side of the crossing, by Green's theorem on samples.
    let n = 200_000;
    let (mut lobes, mut last) = (0.0, a.eval(0.0));
    let side = |q: Point| (b.eval(0.0) - b.eval(1.0)).cross(q - b.eval(1.0));
    for i in 1..=n {
        let q = a.eval(i as f64 / n as f64);
        let base = (b.eval(0.0) - b.eval(1.0)).hypot();
        let along = (b.eval(0.0) - b.eval(1.0)).dot(q - last) / base;
        lobes += (0.5 * (side(q) + side(last)) / base).abs() * along;
        last = q;
    }
    let got: f64 = combine(Op::Union, &[nz(p)]).unwrap().contours.iter().map(|c| c.path.area()).sum();
    assert!((got - lobes).abs() < 1e-6, "area {got}, want {lobes}");
}

#[test]
fn rejoined_parts_give_back_the_whole() {
    let mut rng = Rng(0x9E37_79B9_7F4A_7C15);
    for case in 0..600 {
        let size = 10f64.powf(rng.next() * 6. - 3.);
        let turn = rng.next() * 6.3;
        let mut ellipse = |x: f64, y: f64, s: f64, turn: f64| {
            let m = Affine::translate((x, y)) * Affine::rotate(turn) * Affine::scale_non_uniform(s, s * (0.3 + rng.next()));
            nz(m * drawn(0., 0., 1.).path)
        };
        let a = ellipse(0., 0., size, turn);
        let k = case as f64 / 600.;
        let b = ellipse(size * k, size * (1. - k), size * (0.3 + k), if case % 2 == 0 { turn } else { 5. * k });
        let area = |r: &Region| r.path.area() / a.path.area();
        let run = |op, x: &Region, y: &Region| combine(op, &[x.clone(), y.clone()]).unwrap().region();
        let (i, d) = (run(Op::Intersect, &a, &b), run(Op::Subtract, &a, &b));
        let (ai, ad) = (area(&i), area(&d));
        for (op, x, y, want) in [
            (Op::Union, &i, &d, 1.), (Op::Intersect, &i, &d, 0.), (Op::Union, &a, &i, 1.), (Op::Union, &a, &d, 1.),
            (Op::Intersect, &a, &i, ai), (Op::Intersect, &a, &d, ad), (Op::Subtract, &a, &i, ad),
            (Op::Subtract, &a, &d, ai), (Op::Xor, &a, &i, ad), (Op::Xor, &a, &a, 0.),
        ] {
            let got = run(op, x, y);
            assert!((area(&got) - want).abs() < 1e-5, "case {case} {op:?}: {} of {want}\n{}\n{}", area(&got), x.path.to_svg(), y.path.to_svg());
            assert!(want != 0. || got.path.elements().is_empty(), "case {case} {op:?}: a sliver is left");
        }
    }
}

#[test]
fn every_host_computes_the_same_bits() {
    // Results are baked into packages, so a Mac and a Linux machine must write the same ones.
    let mut rng = Rng(0x1234_5678_9ABC_DEF1);
    let mut digest = 0xCBF2_9CE4_8422_2325u64;
    for case in 0..400 {
        let r = [nz(rng.path(false)), nz(rng.path(case % 4 == 0))];
        let mut shapes = ops(&r).to_vec();
        if case % 8 == 1 {
            let d = 0.3 * rng.next();
            shapes.extend([d, -d].map(|d| offset(&r[0], d, Join::Round).unwrap()));
            shapes.push(fillet(&shapes[0], &vec![d; corners(&shapes[0]).len()]).unwrap().0);
        }
        for s in shapes {
            for el in s.path().elements() {
                let points: &[Point] = match el {
                    kurbo::PathEl::MoveTo(p) | kurbo::PathEl::LineTo(p) => &[*p],
                    kurbo::PathEl::QuadTo(a, p) => &[*a, *p],
                    kurbo::PathEl::CurveTo(a, b, p) => &[*a, *b, *p],
                    kurbo::PathEl::ClosePath => &[],
                };
                for v in points.iter().flat_map(|p| [p.x, p.y]) {
                    digest = (digest ^ v.to_bits()).wrapping_mul(0x100_0000_01B3);
                }
            }
        }
    }
    assert_eq!(format!("{digest:016x}"), "e4b1ac45785c5750");
}

/// Winding from fine chords; kurbo's own miscounts points level with a vertex.
struct Chords(Vec<(Point, Point)>);
impl Chords {
    fn of(p: &BezPath) -> Self {
        let mut v = Vec::new();
        for s in p.segments() {
            let n = if matches!(s, kurbo::PathSeg::Line(_)) { 1 } else { 300 };
            v.extend((0..n).map(|i| (s.eval(i as f64 / n as f64), if i + 1 == n { s.end() } else { s.eval((i + 1) as f64 / n as f64) })));
        }
        Chords(v)
    }
    fn winding(&self, q: Point) -> i32 {
        let turn = |a: Point, b: Point| (b - a).cross(q - a);
        self.0.iter().map(|&(a, b)| match (a.y <= q.y, b.y <= q.y) {
            (true, false) if turn(a, b) > 0.0 => 1,
            (false, true) if turn(a, b) < 0.0 => -1,
            _ => 0,
        }).sum()
    }
    fn near(&self, q: Point, d: f64) -> bool {
        self.0.iter().any(|&(a, b)| kurbo::Line::new(a, b).nearest(q, 1e-9).distance_sq < d * d)
    }
}

struct Rng(u64);
impl Rng {
    fn next(&mut self) -> f64 {
        self.0 ^= self.0 << 13;
        self.0 ^= self.0 >> 7;
        self.0 ^= self.0 << 17;
        (self.0 >> 11) as f64 / (1u64 << 53) as f64
    }
    /// A closed path of lines and curves. On a small integer grid its points, edges and curves often coincide.
    fn path(&mut self, grid: bool) -> BezPath {
        let mut p = BezPath::new();
        let at = |r: &mut Self| {
            let (x, y) = (r.next() * 6., r.next() * 6.);
            if grid { Point::new(x.floor(), y.floor()) } else { Point::new(x, y) }
        };
        for _ in 0..1 + (self.next() * 2.) as usize {
            p.move_to(at(self));
            for _ in 0..2 + (self.next() * 5.) as usize {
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

#[test]
fn random_shapes_agree_with_their_winding() {
    let threads: Vec<_> = (0..4u64)
        .map(|t| {
            std::thread::spawn(move || {
                let mut rng = Rng(0x9E37_79B9_7F4A_7C15 ^ (t + 1));
                let cases = std::env::var("PLD_VECTOR_CASES").ok().and_then(|v| v.parse().ok()).unwrap_or(250);
                let mut wrong = Vec::new();
                for case in 0..cases {
                    let grid = case % 2 == 0;
                    let rule = if case % 3 == 0 { FillRule::EvenOdd } else { FillRule::NonZero };
                    let r = [Region::new(rng.path(grid), rule), nz(rng.path(grid))];
                    let chords = [0, 1].map(|i| Chords::of(&r[i].path));
                    let near = |q: Point| chords.iter().any(|c| c.near(q, 1e-3));
                    let points: Vec<Point> = (0..40).map(|_| Point::new(rng.next() * 6., rng.next() * 6.)).filter(|&q| !near(q)).collect();
                    for op in OPS {
                        let inputs = || format!("thread {t} case {case} {op:?}\n  {}\n  {}", r[0].path.to_svg(), r[1].path.to_svg());
                        let s = match combine(op, &r) {
                            Ok(s) => s,
                            Err(e) => {
                                wrong.push(format!("{} error {e}", inputs()));
                                continue;
                            }
                        };
                        let path = Chords::of(&s.path());
                        for &q in &points {
                            let [a, b] = [0, 1].map(|i| r[i].rule.inside(chords[i].winding(q)));
                            let want = match op {
                                Op::Union => a || b,
                                Op::Intersect => a && b,
                                Op::Subtract => a && !b,
                                Op::Xor => a != b,
                            };
                            if (path.winding(q) != 0) != want {
                                wrong.push(format!("{} at {q:?} want {want}", inputs()));
                                break;
                            }
                        }
                    }
                }
                (cases * 4, wrong)
            })
        })
        .collect();
    let (mut ran, mut wrong) = (0, Vec::new());
    for t in threads {
        let (n, w) = t.join().unwrap();
        ran += n;
        wrong.extend(w);
    }
    assert!(wrong.is_empty(), "{} of {ran} operations wrong:\n{}", wrong.len(), wrong[..wrong.len().min(6)].join("\n"));
}
