//! Curves through the points a tracing gives, a pixel or less apart: smoothed along their length, with a corner only
//! where the drawing has one, and as few cubics as the tolerance allows.
use kurbo::{CubicBez, ParamCurve, ParamCurveExtrema, Point, Rect, Vec2};

/// A cubic by its last three points; the first is where the one before ends.
pub type Cubic = [Point; 3];

/// A run of points. `keep` are places among them, in order, where a curve must end though nothing turns there.
pub struct Run {
    pub points: Vec<Point>,
    pub closed: bool,
    pub keep: Vec<usize>,
}

/// The curves of a run: where each ends, as a place among the points, and the curve. Of a closed run the first point
/// is where the curves begin, which `begins` says.
pub struct Fitted {
    pub begins: Point,
    pub curves: Vec<(usize, Cubic)>,
}

fn unit(v: Vec2) -> Vec2 {
    let l = v.hypot();
    if l > 1e-12 { v / l } else { Vec2::ZERO }
}

/// Places that a closed run goes round.
fn step(i: usize, by: isize, n: usize, closed: bool) -> Option<usize> {
    let to = i as isize + by;
    if closed { Some(to.rem_euclid(n as isize) as usize) } else { (0..n as isize).contains(&to).then_some(to as usize) }
}

/// The point as far as `reach` along the run, one way or the other; `None` past an open end.
fn along(run: &Run, i: usize, way: isize, reach: f64) -> Option<Point> {
    let (p, n) = (&run.points, run.points.len());
    let (mut at, mut left) = (i, reach);
    for _ in 0..n {
        let next = step(at, way, n, run.closed)?;
        let d = (p[next] - p[at]).hypot();
        if d >= left {
            return Some(p[at].lerp(p[next], left / d.max(1e-12)));
        }
        left -= d;
        at = next;
    }
    None
}

/// Where the run turns at a point and not over a length: the turn seen from close by is most of that from farther off.
pub fn corners(run: &Run, reach: f64) -> Vec<usize> {
    let n = run.points.len();
    let turn = |i: usize, reach: f64| {
        let (a, b) = (along(run, i, -1, reach)?, along(run, i, 1, reach)?);
        let (u, v) = (run.points[i] - a, b - run.points[i]);
        Some(u.cross(v).atan2(u.dot(v)).abs())
    };
    let far: Vec<f64> = (0..n).map(|i| turn(i, reach).unwrap_or(0.0)).collect();
    let is = |&i: &usize| {
        let t = far[i];
        if t < 50f64.to_radians() || turn(i, reach * 0.5).unwrap_or(0.0) < t * 0.62 {
            return false;
        }
        // The sharpest of its surroundings, the first of equals.
        let mut from = 0.0;
        for way in [-1, 1] {
            let mut at = i;
            while let Some(next) = step(at, way, n, run.closed) {
                from += (run.points[next] - run.points[at]).hypot();
                at = next;
                if from > reach || at == i {
                    break;
                }
                if far[at] > t || far[at] == t && at < i {
                    return false;
                }
            }
            from = 0.0;
        }
        true
    };
    (0..n).filter(is).collect()
}

/// The place and the direction at `at` of the parabola nearest to points, each by its place along the run: nearer ones
/// count more.
fn parabola(points: &[(f64, Point)], width: f64) -> (Point, Vec2) {
    let mut m = [0f64; 5];
    let mut v = [Vec2::ZERO; 3];
    for (s, p) in points {
        let t = s / width;
        let w = (-0.5 * t * t).exp();
        let mut k = w;
        for (i, m) in m.iter_mut().enumerate() {
            *m += k;
            if i < 3 {
                v[i] += p.to_vec2() * k;
            }
            k *= t;
        }
    }
    let [a, b, c, d, e] = m;
    // The symmetric system [[a b c] [b c d] [c d e]] by its cofactors.
    let c0 = [c * e - d * d, c * d - b * e, b * d - c * c];
    let det = a * c0[0] + b * c0[1] + c * c0[2];
    if points.len() < 3 || det.abs() < 1e-9 * a * a * a {
        // On a line at most.
        let det = a * c - b * b;
        if det.abs() < 1e-9 * a * a {
            return ((v[0] / a).to_point(), Vec2::ZERO);
        }
        return (((v[0] * c - v[1] * b) / det).to_point(), (v[1] * a - v[0] * b) / (det * width));
    }
    let c1 = [c0[1], a * e - c * c, b * c - a * d];
    let at = (v[0] * c0[0] + v[1] * c0[1] + v[2] * c0[2]) / det;
    let slope = (v[0] * c1[0] + v[1] * c1[1] + v[2] * c1[2]) / (det * width);
    (at.to_point(), slope)
}

/// A run's points without their jitter, and the direction at each, as [arriving, leaving], which differ at a corner.
/// A corner goes where its two sides meet.
fn smooth(run: &Run, corners: &[usize], width: f64) -> (Vec<Point>, Vec<[Vec2; 2]>) {
    let n = run.points.len();
    let reach = 2.5 * width;
    // Points near one, on one side of it or on both, up to the next corner.
    let near = |i: usize, ways: &[isize], skip: bool| {
        let mut out = Vec::with_capacity(16);
        if !skip {
            out.push((0.0, run.points[i]));
        }
        for &way in ways {
            let (mut at, mut s) = (i, 0.0);
            while let Some(next) = step(at, way, n, run.closed) {
                s += (run.points[next] - run.points[at]).hypot();
                at = next;
                if s > reach || at == i {
                    break;
                }
                // What lies right at a corner is rounded off by the pixels.
                if corners.binary_search(&at).is_ok() {
                    break;
                }
                if !(skip && s < 0.8) {
                    out.push((s * way as f64, run.points[at]));
                }
            }
        }
        out
    };
    let mut points = run.points.clone();
    let mut ways = vec![[Vec2::ZERO; 2]; n];
    for i in 0..n {
        let open = !run.closed && (i == 0 || i + 1 == n);
        if corners.binary_search(&i).is_ok() {
            let (a, b) = (near(i, &[-1], true), near(i, &[1], true));
            let (pa, da) = parabola(&a, width);
            let (pb, db) = parabola(&b, width);
            let (da, db) = (unit(da), unit(db));
            let cross = da.cross(db);
            let mut to = run.points[i];
            if a.len() > 1 && b.len() > 1 && cross.abs() > 0.2 {
                let meet = pa + da * ((pb - pa).cross(db) / cross);
                let off = meet - run.points[i];
                to = run.points[i] + off * (1.6 / off.hypot().max(1.6));
            }
            points[i] = to;
            ways[i] = [da, db];
        } else if open {
            let d = unit(parabola(&near(i, &[-1, 1], false), width).1);
            ways[i] = [d, d];
        } else {
            let (p, d) = parabola(&near(i, &[-1, 1], false), width);
            points[i] = p;
            ways[i] = [unit(d); 2];
        }
    }
    (points, ways)
}

/// The cubic nearest to points, with the directions at its ends; and how far off the farthest is, and which.
fn cubic(p: &[Point], from: Vec2, to: Vec2) -> (Cubic, f64, usize) {
    let (a, d) = (p[0], p[p.len() - 1]);
    let chord = (d - a).hypot();
    if p.len() == 2 {
        let third = chord / 3.0;
        return ([a + from * third, d - to * third, d], 0.0, 0);
    }
    let mut t = Vec::with_capacity(p.len());
    let mut s = 0.0;
    t.push(0.0);
    for w in p.windows(2) {
        s += (w[1] - w[0]).hypot();
        t.push(s);
    }
    t.iter_mut().for_each(|t| *t /= s.max(1e-12));
    let mut best = ([a, d, d], f64::MAX, p.len() / 2);
    for round in 0..5 {
        let (mut c00, mut c01, mut c11, mut x0, mut x1) = (1e-12, 0.0, 1e-12, 0.0, 0.0);
        for (&t, &q) in t.iter().zip(p) {
            let u = 1.0 - t;
            let [b0, b1, b2, b3] = [u * u * u, 3.0 * u * u * t, 3.0 * u * t * t, t * t * t];
            let (v0, v1) = (from * b1, to * -b2);
            let rest = q.to_vec2() - a.to_vec2() * (b0 + b1) - d.to_vec2() * (b2 + b3);
            c00 += v0.dot(v0);
            c01 += v0.dot(v1);
            c11 += v1.dot(v1);
            x0 += v0.dot(rest);
            x1 += v1.dot(rest);
        }
        let det = c00 * c11 - c01 * c01;
        let (mut l0, mut l1) = ((x0 * c11 - x1 * c01) / det, (c00 * x1 - c01 * x0) / det);
        // Handles that point back, or reach far past the other end, are no answer.
        if det.abs() < 1e-12 || !(l0 > 0.02 * s && l1 > 0.02 * s && l0 < 1.5 * s && l1 < 1.5 * s) {
            (l0, l1) = (s / 3.0, s / 3.0);
        }
        let (b, c) = (a + from * l0, d - to * l1);
        let (mut worst, mut which) = (0.0, p.len() / 2);
        for (k, (t, &q)) in t.iter_mut().zip(p).enumerate() {
            let u = 1.0 - *t;
            let at = (a.to_vec2() * (u * u * u) + b.to_vec2() * (3.0 * u * u * *t)
                + c.to_vec2() * (3.0 * u * *t * *t) + d.to_vec2() * (*t * *t * *t)) - q.to_vec2();
            let d1 = ((b - a) * (u * u) + (c - b) * (2.0 * u * *t) + (d - c) * (*t * *t)) * 3.0;
            let d2 = ((c.to_vec2() - b.to_vec2() * 2.0 + a.to_vec2()) * u + (d.to_vec2() - c.to_vec2() * 2.0 + b.to_vec2()) * *t) * 6.0;
            // Across the curve: how far along it a point lies is what the next round sets right.
            let along = d1.hypot();
            let off = if along > 1e-9 && k > 0 && k + 1 < p.len() { (at.cross(d1) / along).abs().max(at.hypot() * 0.25) } else { at.hypot() };
            if off > worst {
                (worst, which) = (off, k);
            }
            let slope = d1.dot(d1) + at.dot(d2);
            if slope > 1e-12 {
                *t = (*t - at.dot(d1) / slope).clamp(0.0, 1.0);
            }
        }
        if worst < best.1 {
            best = ([b, c, d], worst, which);
        }
        if round > 1 && worst > 0.98 * best.1 && worst != best.1 {
            break;
        }
    }
    best
}

/// The curves of a run, no farther than `tolerance` from its smoothed points. `rough` is how far its points stray over
/// some length, as the middle of a wide line does, and are to be smoothed all the more; `sharp` whether it has corners.
pub fn fit(run: &Run, tolerance: f64, rough: f64, sharp: bool) -> Fitted {
    let n = run.points.len();
    if n < 2 {
        return Fitted { begins: run.points.first().copied().unwrap_or_default(), curves: Vec::new() };
    }
    let width = 1.2 + 1.2 * tolerance + rough;
    let corners = if sharp { corners(run, 3.5 + 2.0 * tolerance + 3.0 * rough) } else { Vec::new() };
    let (mut points, mut ways) = smooth(run, &corners, width);
    // A closed run begins at a corner, or at a place to keep, so that no curve ends where nothing asks for it.
    let first = if run.closed { corners.first().or(run.keep.first()).copied().unwrap_or(0) } else { 0 };
    if run.closed {
        points.rotate_left(first);
        ways.rotate_left(first);
        points.push(points[0]);
        ways.push(ways[0]);
    }
    let last = points.len() - 1;
    let place = |i: usize| if run.closed { (i + n - first) % n } else { i };
    let hard: Vec<usize> = corners.iter().map(|&i| place(i)).collect();
    let mut firm: Vec<usize> = hard.iter().copied().chain(run.keep.iter().map(|&i| place(i))).chain([0, last]).collect();
    firm.sort_unstable();
    firm.dedup();
    let between = |a: usize, b: usize| cubic(&points[a..=b], ways[a][1], ways[b][0]);
    // Halved where they are farthest off, then every end taken away that isn't needed.
    let mut ends: Vec<(usize, Cubic, f64)> = Vec::new();
    for w in firm.windows(2) {
        let mut open = vec![(w[0], w[1])];
        while let Some((a, b)) = open.pop() {
            let (c, off, at) = between(a, b);
            if off <= tolerance || b - a < 2 {
                ends.push((b, c, off));
            } else {
                let quarter = ((b - a) / 5).max(1);
                let at = (a + at).clamp(a + quarter, b - quarter);
                open.push((at, b));
                open.push((a, at));
            }
        }
    }
    let firm = |i: usize| firm.binary_search(&i).is_ok();
    loop {
        let before = ends.len();
        let mut k = 0;
        while k + 1 < ends.len() {
            if !firm(ends[k].0) {
                let from = if k == 0 { 0 } else { ends[k - 1].0 };
                let to = ends[k + 1].0;
                let (c, off, _) = between(from, to);
                if off <= tolerance {
                    ends[k + 1] = (to, c, off);
                    ends.remove(k);
                    continue;
                }
            }
            k += 1;
        }
        if ends.len() == before {
            break;
        }
    }
    let back = |i: usize| if run.closed { (i + first) % n } else { i };
    Fitted { begins: points[0], curves: ends.into_iter().map(|(i, c, _)| (back(i), c)).collect() }
}

/// Cuts the curves whose handles stick out of `within`, the box of what they are part of, where they touch it: the box
/// of a shape is taken from all its points, handles too, as Manim's is. Whether any was cut.
pub fn keep_in(begins: Point, curves: &mut Vec<Cubic>, within: Rect) -> bool {
    let sticks = |p: Point| p.x < within.x0 - 0.02 || p.x > within.x1 + 0.02 || p.y < within.y0 - 0.02 || p.y > within.y1 + 0.02;
    if !curves.iter().any(|c| sticks(c[0]) || sticks(c[1])) {
        return false;
    }
    let mut out = Vec::with_capacity(curves.len() + 4);
    let mut from = begins;
    for &[a, b, c] in curves.iter() {
        let whole = CubicBez::new(from, a, b, c);
        from = c;
        let mut last = 0.0;
        if sticks(a) || sticks(b) {
            for t in whole.extrema() {
                if t - last > 0.02 && t < 0.98 {
                    let part = whole.subsegment(last..t);
                    out.push([part.p1, part.p2, part.p3]);
                    last = t;
                }
            }
        }
        let part = if last > 0.0 { whole.subsegment(last..1.0) } else { whole };
        out.push([part.p1, part.p2, c]);
    }
    let cut = out.len() > curves.len();
    *curves = out;
    cut
}

#[cfg(test)]
mod tests {
    use super::*;

    fn circle(r: f64, n: usize) -> Run {
        let at = |i: usize| {
            let a = i as f64 / n as f64 * std::f64::consts::TAU;
            // Off by up to a quarter of a pixel, as crossings are.
            let r = r + 0.25 * ((i * 7919 % 13) as f64 / 6.0 - 1.0);
            Point::new(50.0 + r * a.cos(), 50.0 + r * a.sin())
        };
        Run { points: (0..n).map(at).collect(), closed: true, keep: Vec::new() }
    }

    #[test]
    fn a_circle_has_no_corner_and_few_curves() {
        let run = circle(20.0, 150);
        assert!(corners(&run, 4.5).is_empty());
        let f = fit(&run, 0.5, 0.0, true);
        assert!(f.curves.len() <= 5, "{}", f.curves.len());
        for (_, [_, _, p]) in &f.curves {
            assert!(((*p - Point::new(50.0, 50.0)).hypot() - 20.0).abs() < 0.3);
        }
    }

    #[test]
    fn a_square_keeps_its_corners() {
        let side = |i: usize| match i / 20 {
            0 => Point::new(i as f64, 0.0),
            1 => Point::new(20.0, (i - 20) as f64),
            2 => Point::new(60.0 - i as f64, 20.0),
            _ => Point::new(0.0, 80.0 - i as f64),
        };
        // The very corners are rounded off by pixels.
        let points = (0..80).filter(|i| i % 20 != 0).map(side).collect();
        let f = fit(&Run { points, closed: true, keep: Vec::new() }, 0.5, 0.0, true);
        assert_eq!(f.curves.len(), 4);
        for (_, [_, _, p]) in &f.curves {
            let off = [0.0, 20.0].iter().map(|v| (p.x - v).abs()).fold(f64::MAX, f64::min);
            assert!(off < 0.1, "{p:?}");
        }
    }
}
