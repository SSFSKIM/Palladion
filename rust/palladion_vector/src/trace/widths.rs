//! How a drawn line's width changes along it: a number at each point of its curves, which runs between them as the
//! curve does.
use kurbo::{CubicBez, ParamCurve, ParamCurveArclen, Point};

use super::fit::Cubic;
use super::lines::Line;

/// How much wider than usual a line gets, and how fast, for each pixel along it. What is more is a blot, or another
/// line that leaves it.
const MOST: f64 = 1.9;
const FAST: f64 = 0.35;

/// The line's width along it, without the jitter of its edges; `None` where most of it has no edge to be measured by.
fn calm(line: &Line) -> Option<Vec<f64>> {
    let n = line.points.len();
    let known: Vec<usize> = (0..n).filter(|&i| !line.ink[i].is_nan()).collect();
    if 2 * known.len() < n {
        return None;
    }
    // Where it isn't known it runs from the one before to the one after.
    let most = |w: f64| if w > MOST * line.width { MOST * line.width } else { w }; // an unknown one stays NaN
    let mut wide: Vec<f64> = line.ink.iter().copied().map(most).collect();
    for i in 0..n {
        if wide[i].is_nan() {
            let next = known.partition_point(|&k| k < i);
            let (a, b) = (next.checked_sub(1).map(|k| known[k]), known.get(next).copied());
            let of = |k: usize| most(line.ink[k]);
            wide[i] = match (a, b) {
                (Some(a), Some(b)) => of(a) + (of(b) - of(a)) * (i - a) as f64 / (b - a) as f64,
                (Some(k), None) | (None, Some(k)) => of(k),
                (None, None) => return None,
            };
        }
    }
    let step: Vec<f64> = (0..n).map(|i| (line.points[(i + 1) % n] - line.points[i]).hypot()).collect();
    // Twice there and back, so that a closed one is held over where it begins.
    for _ in 0..if line.closed { 2 } else { 1 } {
        for i in if line.closed { 0 } else { 1 }..n {
            let before = (i + n - 1) % n;
            wide[i] = wide[i].min(wide[before] + FAST * step[before]);
        }
        for i in (0..if line.closed { n } else { n - 1 }).rev() {
            wide[i] = wide[i].min(wide[(i + 1) % n] + FAST * step[i]);
        }
    }
    let soft = (0.6 * line.width).max(1.5);
    let mean = |i: usize| {
        let (mut sum, mut all) = (wide[i], 1.0);
        for way in [-1isize, 1] {
            let (mut at, mut far) = (i as isize, 0.0);
            for _ in 1..n {
                far += step[if way > 0 { at } else { at - 1 }.rem_euclid(n as isize) as usize];
                at += way;
                if far > 2.5 * soft || !line.closed && !(0..n as isize).contains(&at) {
                    break;
                }
                let w = (-0.5 * (far / soft).powi(2)).exp();
                (sum, all) = (sum + w * wide[at.rem_euclid(n as isize) as usize], all + w);
            }
        }
        sum / all
    };
    Some((0..n).map(mean).collect())
}

/// The two inner numbers of a cubic from `a` to `b` nearest to `seen`, (share of the curve, number); and how far one
/// strays from it at most.
fn inner(a: f64, b: f64, seen: &[(f64, f64)]) -> ([f64; 2], f64) {
    let weights = |t: f64| {
        let u = 1.0 - t;
        [u * u * u, 3.0 * u * u * t, 3.0 * u * t * t, t * t * t]
    };
    // A little for the even course, so that few or crowded places still say one answer.
    let even = [a + (b - a) / 3.0, b - (b - a) / 3.0];
    let hold = 1e-3 * seen.len() as f64;
    let (mut m, mut v) = ([hold, 0.0, hold], [hold * even[0], hold * even[1]]);
    for &(t, w) in seen {
        let [p, q, r, s] = weights(t);
        let left = w - p * a - s * b;
        (m[0], m[1], m[2]) = (m[0] + q * q, m[1] + q * r, m[2] + r * r);
        (v[0], v[1]) = (v[0] + q * left, v[1] + r * left);
    }
    let det = m[0] * m[2] - m[1] * m[1];
    let c = [(v[0] * m[2] - v[1] * m[1]) / det, (v[1] * m[0] - v[0] * m[1]) / det].map(|c| c.max(0.0));
    let far = |&(t, w): &(f64, f64)| {
        let [p, q, r, s] = weights(t);
        (p * a + q * c[0] + r * c[1] + s * b - w).abs()
    };
    (c, seen.iter().map(far).fold(0.0, f64::max))
}

/// The width at each point of a line's curves, as shares of the line's own; `None` where it is as good as even. A curve
/// is cut where one course of the width doesn't do for it.
pub fn widths(line: &Line, begins: Point, curves: &mut Vec<Cubic>) -> Option<Vec<f64>> {
    let (n, wide) = (line.points.len(), calm(line)?);
    let mut from = begins;
    // Along the line with the curves, so that one that crosses itself is not left for its other branch.
    let start = if line.closed { (0..n).min_by(|&a, &b| (line.points[a] - begins).hypot2().total_cmp(&(line.points[b] - begins).hypot2()))? } else { 0 };
    let mut at = start;
    let end = if line.closed { start + n } else { n - 1 };
    let mut out = vec![wide[start]];
    let mut cut = Vec::with_capacity(curves.len());
    for (k, &[a, b, c]) in curves.iter().enumerate() {
        let whole = CubicBez::new(from, a, b, c);
        from = c;
        let long = whole.arclen(0.1);
        let count = (long.ceil() as usize).clamp(8, 4096);
        let mut seen = Vec::with_capacity(count);
        for i in 1..=count {
            let t = i as f64 / count as f64;
            let p = whole.eval(t);
            let ahead = at..=(at + 4 + 3 * (long / count as f64).ceil() as usize).min(end);
            at = ahead.min_by(|&i, &j| (line.points[i % n] - p).hypot2().total_cmp(&(line.points[j % n] - p).hypot2()))?;
            seen.push((t, wide[at % n]));
        }
        if k + 1 == curves.len() {
            seen[count - 1].1 = if line.closed { out[0] } else { wide[n - 1] };
        }
        // Halves until each has one course.
        let mut open = vec![(0.0, 1.0)];
        while let Some((s, e)) = open.pop() {
            let of = |t: f64| seen[((t * count as f64).round() as usize).clamp(1, count) - 1].1;
            let (a, b) = (*out.last().expect("the first"), of(e));
            let some: Vec<(f64, f64)> = seen.iter().filter(|p| p.0 > s && p.0 < e).map(|p| ((p.0 - s) / (e - s), p.1)).collect();
            let (c, far) = inner(a, b, &some);
            let mean = some.iter().map(|p| p.1).sum::<f64>() / some.len().max(1) as f64;
            if far > (0.1 * mean).max(0.15) && (e - s) * long > (3.0 * line.width).max(8.0) {
                let half = 0.5 * (s + e);
                open.push((half, e));
                open.push((s, half));
                continue;
            }
            let part = if (s, e) == (0.0, 1.0) { whole } else { whole.subsegment(s..e) };
            cut.push([part.p1, part.p2, if e == 1.0 { whole.p3 } else { part.p3 }]);
            out.extend([c[0], c[1], b]);
        }
    }
    let shares: Vec<f64> = out.iter().map(|w| w / line.width).collect();
    if shares.iter().all(|s| (s - 1.0).abs() < 0.1) {
        return None;
    }
    *curves = cut;
    Some(shares)
}
