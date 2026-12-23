// Added for Palladion (PATCHES.md).

//! Path data as absolute moves, lines and curves.
//!
//! What `svgtypes::SimplifyingPathParser` gives, but with arcs worked out by `libm`. `kurbo` works them out by the
//! host's functions, whose last bits differ, and a coordinate that should be zero then differs in all its digits.

use std::f64::consts::{FRAC_PI_2, PI};

use kurbo::{Point, Vec2};
use svgtypes::{PathParser, PathSegment as S, SimplePathSegment as Simple};

/// Calls `emit` for each segment, up to the first error.
pub(crate) fn simplify(value: &str, mut emit: impl FnMut(Simple)) -> Result<(), svgtypes::Error> {
    let (mut start, mut at) = (Vec2::ZERO, Vec2::ZERO);
    let mut closed = false;
    // The last control point of the segment before, where the next one may mirror it.
    let (mut cubic, mut quadratic) = (None, None);
    let curve = |a: Vec2, b: Vec2, p: Vec2| Simple::CurveTo { x1: a.x, y1: a.y, x2: b.x, y2: b.y, x: p.x, y: p.y };

    for segment in PathParser::from(value) {
        let segment = segment?;
        let from = |abs: bool| if abs { Vec2::ZERO } else { at };
        // After a close, whatever isn't a move starts where the closed contour did.
        if closed && !matches!(segment, S::MoveTo { .. } | S::ClosePath { .. }) {
            emit(Simple::MoveTo { x: start.x, y: start.y });
            closed = false;
        }
        let mirror = |control: Option<Vec2>| control.map_or(at, |c| at * 2.0 - c);
        let (next_cubic, next_quadratic) = match segment {
            S::MoveTo { abs, x, y } => {
                at = from(abs) + Vec2::new(x, y);
                start = at;
                closed = false;
                emit(Simple::MoveTo { x: at.x, y: at.y });
                (None, None)
            }
            S::LineTo { .. } | S::HorizontalLineTo { .. } | S::VerticalLineTo { .. } => {
                at = match segment {
                    S::HorizontalLineTo { abs, x } => Vec2::new(from(abs).x + x, at.y),
                    S::VerticalLineTo { abs, y } => Vec2::new(at.x, from(abs).y + y),
                    S::LineTo { abs, x, y } => from(abs) + Vec2::new(x, y),
                    _ => at,
                };
                emit(Simple::LineTo { x: at.x, y: at.y });
                (None, None)
            }
            S::CurveTo { abs, x1, y1, x2, y2, x, y } => {
                let [a, b, p] = [(x1, y1), (x2, y2), (x, y)].map(|(x, y)| from(abs) + Vec2::new(x, y));
                emit(curve(a, b, p));
                at = p;
                (Some(b), None)
            }
            S::SmoothCurveTo { abs, x2, y2, x, y } => {
                let [b, p] = [(x2, y2), (x, y)].map(|(x, y)| from(abs) + Vec2::new(x, y));
                emit(curve(mirror(cubic), b, p));
                at = p;
                (Some(b), None)
            }
            S::Quadratic { abs, x1, y1, x, y } => {
                let [a, p] = [(x1, y1), (x, y)].map(|(x, y)| from(abs) + Vec2::new(x, y));
                emit(Simple::Quadratic { x1: a.x, y1: a.y, x: p.x, y: p.y });
                at = p;
                (None, Some(a))
            }
            S::SmoothQuadratic { abs, x, y } => {
                let (a, p) = (mirror(quadratic), from(abs) + Vec2::new(x, y));
                emit(Simple::Quadratic { x1: a.x, y1: a.y, x: p.x, y: p.y });
                at = p;
                (None, Some(a))
            }
            S::EllipticalArc { abs, rx, ry, x_axis_rotation, large_arc, sweep, x, y } => {
                let p = from(abs) + Vec2::new(x, y);
                let arc = kurbo::SvgArc {
                    from: at.to_point(),
                    to: p.to_point(),
                    radii: Vec2::new(rx, ry),
                    x_rotation: x_axis_rotation.to_radians(),
                    large_arc,
                    sweep,
                };
                // The last curve's end may be off from the arc's by rounding, and the next segment goes on from it.
                at = p;
                match arc_to_cubics(&arc, |a, b, p| {
                    at = p.to_vec2();
                    emit(curve(a.to_vec2(), b.to_vec2(), at));
                }) {
                    Some(()) => {}
                    None => emit(Simple::LineTo { x: p.x, y: p.y }),
                }
                (None, None)
            }
            S::ClosePath { .. } => {
                // One after another would break markers.
                if !closed {
                    emit(Simple::ClosePath);
                }
                closed = true;
                at = start;
                (None, None)
            }
        };
        (cubic, quadratic) = (next_cubic, next_quadratic);
    }
    Ok(())
}

/// Calls `emit` with the control points and the end of each cubic of an arc; `None` where it is a straight
/// line. The steps are `kurbo::Arc::from_svg_arc`'s and `to_cubic_beziers`' (0.13.2), at a tolerance of 0.1.
pub(crate) fn arc_to_cubics(arc: &kurbo::SvgArc, mut emit: impl FnMut(Point, Point, Point)) -> Option<()> {
    if arc.is_straight_line() {
        return None;
    }
    let (mut rx, mut ry) = (arc.radii.x.abs(), arc.radii.y.abs());
    let turn = libm::sincos(arc.x_rotation % (2.0 * PI));
    let (half, middle) = ((arc.from - arc.to) * 0.5, (arc.from.to_vec2() + arc.to.to_vec2()) * 0.5);
    let p = rotate(half, (-turn.0, turn.1));

    // Radii too small to reach both ends grow until they do.
    let reach = p.x * p.x / (rx * rx) + p.y * p.y / (ry * ry);
    if reach > 1.0 {
        rx *= reach.sqrt();
        ry *= reach.sqrt();
    }
    let (rxry, rxpy, rypx) = (rx * ry, rx * p.y, ry * p.x);
    let sum = rxpy * rxpy + rypx * rypx;
    let sign = if arc.large_arc == arc.sweep { -1.0 } else { 1.0 };
    let coe = sign * ((rxry * rxry - sum) / sum).abs().sqrt();
    let c = Vec2::new(coe * rxpy / ry, -coe * rypx / rx);
    let center = (rotate(c, turn) + middle).to_point();

    let angle = |x: f64, y: f64| libm::atan2(y / ry, x / rx);
    let first = angle(p.x - c.x, p.y - c.y);
    let mut sweep = (angle(-p.x - c.x, -p.y - c.y) - first) % (2.0 * PI);
    if arc.sweep && sweep < 0.0 {
        sweep += 2.0 * PI;
    } else if !arc.sweep && sweep > 0.0 {
        sweep -= 2.0 * PI;
    }

    let error = 0.1_f64.max(rx.max(ry) * 1e-12);
    let per_turn = libm::pow(1.1163 * (rx.max(ry) / error), 1.0 / 6.0).max(3.999_999);
    let n = (per_turn * sweep.abs() * (1.0 / (2.0 * PI))).ceil();
    let step = sweep / n;
    let arm = (4.0 / 3.0) * libm::tan((0.25 * step).abs()) * sweep.signum();
    let on = |angle: f64| {
        let (sin, cos) = libm::sincos(angle);
        rotate(Vec2::new(rx * cos, ry * sin), turn)
    };
    let (mut angle0, mut p0) = (first, on(first));
    for _ in 0..n as usize {
        let angle1 = angle0 + step;
        let p3 = on(angle1);
        let p1 = p0 + arm * on(angle0 + FRAC_PI_2);
        let p2 = p3 - arm * on(angle1 + FRAC_PI_2);
        emit(center + p1, center + p2, center + p3);
        (angle0, p0) = (angle1, p3);
    }
    Some(())
}

fn rotate(v: Vec2, (sin, cos): (f64, f64)) -> Vec2 {
    Vec2::new(v.x * cos - v.y * sin, v.x * sin + v.y * cos)
}

#[cfg(test)]
mod tests {
    use super::*;

    fn points(s: Simple) -> Vec<f64> {
        match s {
            Simple::MoveTo { x, y } | Simple::LineTo { x, y } => vec![x, y],
            Simple::CurveTo { x1, y1, x2, y2, x, y } => vec![x1, y1, x2, y2, x, y],
            Simple::Quadratic { x1, y1, x, y } => vec![x1, y1, x, y],
            Simple::ClosePath => vec![],
        }
    }

    /// Any data at all gives what svgtypes gives, but for the last digits of arcs: half of them where the radii
    /// only just reach both ends, and the center comes from the root of a difference near zero.
    #[test]
    fn simplifies_as_svgtypes_does() {
        let mut seed = 7_u64;
        let mut roll = |n: u64| {
            seed ^= seed << 13;
            seed ^= seed >> 7;
            seed ^= seed << 17;
            seed % n
        };
        for _ in 0..20_000 {
            let mut data = String::from("M5 7");
            for _ in 0..1 + roll(8) {
                let command = b"MLHVCSQTAZmlhvcsqtaz"[roll(20) as usize] as char;
                data.push(command);
                let count = match command.to_ascii_lowercase() {
                    'm' | 'l' | 't' => 2,
                    'h' | 'v' => 1,
                    'c' => 6,
                    's' | 'q' => 4,
                    'a' => 7,
                    _ => 0,
                };
                for i in 0..count {
                    let v = if count == 7 && (i == 3 || i == 4) { roll(2) as i64 } else { roll(60) as i64 - 20 };
                    data += &format!(" {v}");
                }
            }
            if roll(10) == 0 {
                data += " L 3 x";
            }
            let mut ours = Vec::new();
            let ours_ok = simplify(&data, |s| ours.push(s)).is_ok();
            let all: Vec<_> = svgtypes::SimplifyingPathParser::from(data.as_str()).collect();
            assert_eq!(ours_ok, all.iter().all(Result::is_ok), "{data}");
            let theirs: Vec<_> = all.into_iter().map_while(Result::ok).collect();
            assert_eq!(ours.len(), theirs.len(), "{data}");
            for (a, b) in ours.into_iter().zip(theirs) {
                assert_eq!(std::mem::discriminant(&a), std::mem::discriminant(&b), "{data}");
                for (a, b) in points(a).into_iter().zip(points(b)) {
                    assert!((a - b).abs() < 1e-5, "{data}: {a} {b}");
                }
            }
        }
    }
}
