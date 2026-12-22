//! Union, intersection, subtraction and exclusive-or of any number of regions.
//!
//! The arrangement is `linesweeper`'s, a sweep over the Béziers themselves. Around it:
//! - The operands are scaled by a power of two (exactly) to about unit extent, and swept at `SWEEP`.
//!   The crate's error is far above its tolerance where curves coincide or run level, so the
//!   tolerance is set for the error wanted, not the reverse.
//! - Coincident curved boundaries leave contours of almost no width, and crossings leave edges of
//!   almost no length. A fill hides both and a stroke draws them, so both are removed.
//! - Points come from arithmetic and square roots alone, so every host computes the same bits.
//! - A panic in the crate is tried again at a looser tolerance, then comes back as an error.
use std::cell::RefCell;
use std::ops::{Add, AddAssign};
use std::panic::{AssertUnwindSafe, catch_unwind};
use std::sync::Once;

use kurbo::{Affine, BezPath, ParamCurve, ParamCurveNearest, PathEl, PathSeg, Point, Rect, Shape as _};
use linesweeper::topology::{Topology, WindingNumber};
use smallvec::SmallVec;

use super::{Contour, Region, Shape, ShapeError, check};

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Op {
    /// Inside any operand.
    Union,
    /// Inside every operand.
    Intersect,
    /// Inside the first operand and none of the others.
    Subtract,
    /// Inside an odd number of operands.
    Xor,
}

/// The sweep's tolerance, of the operands' extent.
const SWEEP: f64 = 1e-10;
/// A contour narrower than this (twice its area over its length), of the extent, is removed, and an
/// edge shorter than `EDGE` is collapsed. A shape as wide as a 4K frame has 0.04 px at `WIDTH`.
const WIDTH: f64 = 1e-5;
const EDGE: f64 = 1e-8;

/// Combines `operands`. No operand, or an operation nothing satisfies, gives an empty shape.
pub fn combine(op: Op, operands: &[Region]) -> Result<Shape, ShapeError> {
    let mut paths = Vec::with_capacity(operands.len());
    for r in operands {
        check(&r.path)?;
        paths.push(closed(&r.path));
    }
    let bounds = paths.iter().filter(|p| !p.elements().is_empty()).map(|p| p.control_box()).reduce(|a, b| a.union(b));
    let Some(bounds) = bounds else { return Ok(Shape::default()) };
    let extent = bounds.width().max(bounds.height());
    let reach = [bounds.x0, bounds.y0, bounds.x1, bounds.y1].into_iter().fold(0.0, |m: f64, v| m.max(v.abs()));
    if !extent.is_finite() {
        return Err(ShapeError::NotFinite);
    }
    // Exact while no coordinate leaves float64's normal range.
    let exponent = (extent.to_bits() >> 52) as i32 - 1023;
    let scale = 2f64.powi(-exponent.clamp(-900, 900));
    if extent == 0.0 || !(reach * scale).is_finite() {
        return Ok(Shape::default());
    }
    for p in &mut paths {
        p.apply_affine(Affine::scale(scale));
    }
    // Far from the origin float64 itself is coarser than SWEEP.
    let far = reach * scale * f64::EPSILON * 64.0;
    let sweep = |tolerance: f64| {
        guarded(|| {
            let tagged = paths.iter().enumerate().map(|(i, p)| (p, i as u32));
            let topology = Topology::<Windings>::from_paths(tagged, tolerance.max(far)).map_err(|e| format!("{e:?}"))?;
            let inside = |w: &Windings| {
                let mut within = operands.iter().enumerate().map(|(i, r)| r.rule.inside(w.of(i)));
                match op {
                    Op::Union => within.any(|x| x),
                    Op::Intersect => within.all(|x| x),
                    Op::Subtract => within.next() == Some(true) && !within.any(|x| x),
                    Op::Xor => within.filter(|&x| x).count() % 2 == 1,
                }
            };
            let contours = topology.contours(inside);
            let swept = contours.contours().map(|c| (c.path.clone(), c.parent.map(|p| p.0))).collect();
            let mut shape = clean(swept, WIDTH.max(far * 16.0), EDGE.max(far * 16.0));
            order(&mut shape, &paths);
            Ok(shape)
        })
    };
    // On shapes full of cusps and doubled-back curves the sweep can lose its order and stop, about one
    // in a thousand of those; at another tolerance it seldom does.
    let mut shape = sweep(SWEEP).or_else(|_| sweep(SWEEP * 10.0)).or_else(|_| sweep(SWEEP * 100.0))?;
    for c in &mut shape.contours {
        c.path.apply_affine(Affine::scale(1.0 / scale));
    }
    Ok(shape)
}

/// Every subpath closed, without moves that draw nothing and edges of no length.
fn closed(path: &BezPath) -> BezPath {
    let mut out = BezPath::new();
    let mut open = false; // the subpath has drawn
    let (mut start, mut at) = (Point::ZERO, Point::ZERO);
    let finish = |out: &mut BezPath, open: &mut bool| {
        if std::mem::take(open) {
            out.close_path();
        }
    };
    for &el in path.elements() {
        let (points, end): (&[Point], Point) = match &el {
            PathEl::MoveTo(p) => {
                finish(&mut out, &mut open);
                (start, at) = (*p, *p);
                continue;
            }
            PathEl::ClosePath => {
                finish(&mut out, &mut open);
                at = start;
                continue;
            }
            PathEl::LineTo(p) => (&[*p], *p),
            PathEl::QuadTo(a, p) => (&[*a, *p], *p),
            PathEl::CurveTo(a, b, p) => (&[*a, *b, *p], *p),
        };
        if points.iter().all(|&p| p == at) {
            continue;
        }
        if !open {
            // A subpath may continue from a close's start without a move of its own.
            start = at;
            out.move_to(at);
            open = true;
        }
        out.push(el);
        at = end;
    }
    finish(&mut out, &mut open);
    out
}

/// Drops contours without width and edges without length, and rebuilds the nesting without them.
fn clean(swept: Vec<(BezPath, Option<usize>)>, width: f64, edge: f64) -> Shape {
    let kept: Vec<Option<BezPath>> = swept
        .iter()
        .map(|(path, _)| {
            let path = collapse(path, edge);
            let solid = 2.0 * path.area().abs() > width * polygon_length(&path);
            solid.then_some(path)
        })
        .collect();
    let mut index = vec![None; kept.len()];
    let mut n = 0;
    for (i, k) in kept.iter().enumerate() {
        if k.is_some() {
            index[i] = Some(n);
            n += 1;
        }
    }
    let ancestor = |i: usize| {
        let mut p = swept[i].1;
        while let Some(q) = p.filter(|&q| index[q].is_none()) {
            p = swept[q].1;
        }
        p.and_then(|q| index[q])
    };
    let parents: Vec<_> = (0..kept.len()).map(ancestor).collect();
    let mut contours = Vec::with_capacity(n);
    for (path, parent) in kept.into_iter().zip(parents) {
        let Some(path) = path else { continue };
        let hole = path.area() < 0.0;
        contours.push(Contour { path, parent, hole });
    }
    Shape { contours }
}

/// The length of a path's control polygon: at least the path's, and close to it for a sliver. (kurbo's
/// own arc length is NaN for a quadratic whose control point is one of its ends.)
fn polygon_length(path: &BezPath) -> f64 {
    path.segments().map(|s| seg_points(&s).windows(2).map(|w| w[0].distance(w[1])).sum::<f64>()).sum()
}

/// `path` (one closed contour) without edges shorter than `edge`: the edge before one ends where it ended.
fn collapse(path: &BezPath, edge: f64) -> BezPath {
    let mut segs: Vec<PathSeg> = Vec::new();
    let mut lead: Option<Point> = None; // where the contour began, when its first edges went
    for seg in path.segments() {
        let from = seg.start();
        let tiny = seg_points(&seg).iter().all(|p| p.distance(from) <= edge);
        match (tiny, segs.last_mut()) {
            (false, _) => segs.push(seg),
            (true, Some(last)) => set_end(last, seg.end()),
            (true, None) => lead = lead.or(Some(from)),
        }
    }
    let Some(first) = segs.first().map(|s| s.start()) else { return BezPath::new() };
    if lead.is_some() {
        set_end(segs.last_mut().unwrap(), first);
    }
    loop_path(&segs)
}

fn loop_path(segs: &[PathSeg]) -> BezPath {
    let mut out = BezPath::new();
    out.move_to(segs[0].start());
    for s in segs {
        out.push(s.as_path_el());
    }
    // A last line back to the start is the close's own.
    if let Some(PathSeg::Line(l)) = segs.last()
        && l.p1 == segs[0].start()
        && segs.len() > 1
    {
        out.pop();
    }
    out.close_path();
    out
}

fn seg_points(seg: &PathSeg) -> SmallVec<[Point; 4]> {
    match seg {
        PathSeg::Line(l) => SmallVec::from_slice(&[l.p0, l.p1]),
        PathSeg::Quad(q) => SmallVec::from_slice(&[q.p0, q.p1, q.p2]),
        PathSeg::Cubic(c) => SmallVec::from_slice(&[c.p0, c.p1, c.p2, c.p3]),
    }
}

fn set_end(seg: &mut PathSeg, end: Point) {
    match seg {
        PathSeg::Line(l) => l.p1 = end,
        PathSeg::Quad(q) => q.p2 = end,
        PathSeg::Cubic(c) => c.p3 = end,
    }
}

/// Orders contours, and turns each to start, by the first input curve it runs along (`Shape`).
fn order(shape: &mut Shape, operands: &[BezPath]) {
    struct Source {
        seg: PathSeg,
        near: Rect,
    }
    const ON: f64 = 1e-5;
    let sources: Vec<Source> = operands
        .iter()
        .flat_map(|p| p.segments())
        .map(|seg| Source { seg, near: seg.bounding_box().inflate(ON, ON) })
        .collect();
    // The first curve an edge runs along, and where on it, so that two edges of one curve keep its order.
    let source = |edge: &PathSeg| {
        let probes = [0.25, 0.5, 0.75].map(|t| edge.eval(t));
        let along = |s: &Source| {
            probes.iter().all(|&p| s.near.contains(p) && s.seg.nearest(p, 1e-9).distance_sq <= ON * ON)
        };
        sources.iter().position(along).map(|i| (i, sources[i].seg.nearest(probes[1], 1e-9).t))
    };
    let by_key = |a: &(usize, f64), b: &(usize, f64)| a.0.cmp(&b.0).then(a.1.total_cmp(&b.1));
    let mut keyed: Vec<((usize, f64), usize)> = Vec::with_capacity(shape.contours.len());
    for (at, c) in shape.contours.iter_mut().enumerate() {
        let mut segs: Vec<PathSeg> = c.path.segments().collect();
        let keys = segs.iter().map(|s| source(s).unwrap_or((usize::MAX, 0.0)));
        let (key, first) = keys.zip(0..).min_by(|a, b| by_key(&a.0, &b.0)).unwrap();
        segs.rotate_left(first);
        c.path = loop_path(&segs);
        keyed.push((key, at));
    }
    keyed.sort_by(|a, b| by_key(&a.0, &b.0));
    let mut place = vec![0; keyed.len()];
    for (new, &(_, old)) in keyed.iter().enumerate() {
        place[old] = new;
    }
    let mut old: Vec<Option<Contour>> = std::mem::take(&mut shape.contours).into_iter().map(Some).collect();
    shape.contours = keyed.iter().map(|&(_, i)| old[i].take().unwrap()).collect();
    for c in &mut shape.contours {
        c.parent = c.parent.map(|p| place[p]);
    }
}

/// Winding numbers by operand; an operand past the end has 0. Trailing zeros are never stored, so
/// that equality is by value.
#[derive(Clone, Debug, Default, PartialEq, Eq)]
struct Windings(SmallVec<[i32; 4]>);

impl Windings {
    fn of(&self, operand: usize) -> i32 {
        self.0.get(operand).copied().unwrap_or(0)
    }
}

impl AddAssign for Windings {
    fn add_assign(&mut self, o: Self) {
        if self.0.len() < o.0.len() {
            self.0.resize(o.0.len(), 0);
        }
        for (a, b) in self.0.iter_mut().zip(&o.0) {
            *a += b;
        }
        while self.0.last() == Some(&0) {
            self.0.pop();
        }
    }
}

impl Add for Windings {
    type Output = Self;
    fn add(mut self, o: Self) -> Self {
        self += o;
        self
    }
}

impl WindingNumber for Windings {
    type Tag = u32;
    fn single(tag: u32, positive: bool) -> Self {
        let mut w = SmallVec::from_elem(0, tag as usize + 1);
        w[tag as usize] = if positive { 1 } else { -1 };
        Windings(w)
    }
    fn of_tag(&self, tag: u32) -> Self {
        let mut w = Windings::default();
        if self.of(tag as usize) != 0 {
            w = Windings::single(tag, true);
            w.0[tag as usize] = self.of(tag as usize);
        }
        w
    }
}

thread_local! {
    /// Some while `guarded` runs on this thread: what a panic said and where.
    static CAUGHT: RefCell<Option<String>> = const { RefCell::new(None) };
}

/// Runs `f`, returning a panic as an error and keeping it off stderr.
fn guarded<T>(f: impl FnOnce() -> Result<T, String>) -> Result<T, ShapeError> {
    static HOOK: Once = Once::new();
    HOOK.call_once(|| {
        let before = std::panic::take_hook();
        std::panic::set_hook(Box::new(move |info| {
            let ours = CAUGHT.with_borrow_mut(|c| c.as_mut().map(|text| *text = info.to_string()).is_some());
            if !ours {
                before(info);
            }
        }));
    });
    CAUGHT.set(Some(String::new()));
    let result = catch_unwind(AssertUnwindSafe(f));
    let caught = CAUGHT.take().unwrap_or_default();
    match result {
        Ok(r) => r.map_err(ShapeError::Internal),
        Err(_) => Err(ShapeError::Internal(caught)),
    }
}
