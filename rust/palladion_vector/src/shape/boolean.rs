//! Union, intersection, subtraction and exclusive-or of any number of regions.
//!
//! The arrangement is `linesweeper`'s, a sweep over the Béziers themselves. Around it:
//! - The operands are scaled by a power of two (exactly) to about unit extent, and swept at `SWEEP`.
//!   The crate's error is far above its tolerance where curves coincide or run level, so the
//!   tolerance is set for the error wanted, not the reverse.
//! - Coincident curved boundaries leave contours of almost no width, and crossings leave edges of
//!   almost no length. A fill hides both and a stroke draws them, so both are removed.
//! - Points come from arithmetic and square roots alone, so every host computes the same bits.
//! - Every result is checked against the operands (`check.rs`). One that is wrong, or a panic in the
//!   crate, is tried again in another direction and at a looser tolerance, then comes back as an error.
use std::cell::RefCell;
use std::ops::{Add, AddAssign};
use std::panic::{AssertUnwindSafe, catch_unwind};
use std::sync::Once;

use kurbo::{Affine, BezPath, CubicBez, ParamCurve, ParamCurveDeriv, PathEl, PathSeg, Point, Rect, Shape as _, Vec2};
use linesweeper::topology::{Topology, WindingNumber};
use smallvec::SmallVec;

use super::check::{Crossings, holds};
use super::{Contour, Region, Shape, ShapeError, check_path};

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
/// A contour nowhere wider than this, of the extent, may be a sliver (`sliver`), and an edge shorter
/// than `EDGE` is collapsed. A shape as wide as a 4K frame has 0.04 px at `WIDTH`.
const WIDTH: f64 = 1e-5;
const EDGE: f64 = 1e-8;

/// Swaps x and y, exactly: the sweep then runs across the shapes instead of down them.
const TRANSPOSE: Affine = Affine::new([0.0, 1.0, 1.0, 0.0, 0.0, 0.0]);
const WRONG: &str = "the result does not match the shapes it came from";

/// A contour as the sweep gives it.
struct Found {
    path: BezPath,
    parent: Option<usize>,
    outer: bool,
}

/// Combines `operands`. No operand, or an operation nothing satisfies, gives an empty shape.
pub fn combine(op: Op, operands: &[Region]) -> Result<Shape, ShapeError> {
    for r in operands {
        check_path(&r.path)?;
    }
    arrange(operands.iter().map(|r| closed(&r.path)).collect(), |winding| {
        let mut within = operands.iter().enumerate().map(|(i, r)| r.rule.inside(winding(i)));
        match op {
            Op::Union => within.any(|x| x),
            Op::Intersect => within.all(|x| x),
            Op::Subtract => within.next() == Some(true) && !within.any(|x| x),
            Op::Xor => within.filter(|&x| x).count() % 2 == 1,
        }
    })
}

/// The region `path`, of finite points, winds more than zero times the way of positive area.
pub(super) fn positive(path: &BezPath) -> Result<Shape, ShapeError> {
    arrange(vec![closed(path)], |winding| winding(0) > 0)
}

/// The region where `inside` holds, given how often each of `paths` winds there (once for a loop of
/// positive area).
fn arrange(mut paths: Vec<BezPath>, inside: impl Fn(&dyn Fn(usize) -> i32) -> bool) -> Result<Shape, ShapeError> {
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
    // Shapes far from the origin are worked on beside it. Every coordinate is then within a factor of two
    // of the one nearest zero, so taking that away is exact too.
    let aside = |lo: f64, hi: f64| if lo >= extent { lo } else if -hi >= extent { hi } else { 0.0 };
    let origin = Vec2::new(aside(bounds.x0, bounds.x1), aside(bounds.y0, bounds.y1));
    for p in &mut paths {
        p.apply_affine(Affine::translate(-origin));
        p.apply_affine(Affine::scale(scale));
        // Edges no longer than the sweep's tolerance, as an earlier operation's rounding leaves, only confuse it.
        let loops = p.elements().split_inclusive(|e| matches!(e, PathEl::ClosePath));
        *p = loops.flat_map(|l| collapse(&l.iter().copied().collect(), SWEEP)).collect();
    }
    // What the coordinates were rounded to before they came here.
    let far = reach * scale * f64::EPSILON * 64.0;
    let noise = (far * 16.0).min(1e-3);
    let crossings: Vec<Crossings> = paths.iter().map(Crossings::of).collect();
    let attempt = |tolerance: f64, turned: bool| {
        guarded(|| {
            let sideways: Vec<BezPath>;
            let swept = if turned {
                // Turned over, a path winds the other way until it is reversed.
                sideways = paths.iter().map(|p| TRANSPOSE * p.reverse_subpaths()).collect();
                &sideways
            } else {
                &paths
            };
            let tagged = swept.iter().enumerate().map(|(i, p)| (p, i as u32));
            let topology = Topology::<Windings>::from_paths(tagged, tolerance).map_err(|e| format!("{e:?}"))?;
            let contours = topology.contours(|w| inside(&|i| w.of(i)));
            let found = contours.contours().map(|c| {
                let path = if turned { TRANSPOSE * c.path.reverse_subpaths() } else { c.path.clone() };
                Found { path, parent: c.parent.map(|p| p.0), outer: c.outer }
            });
            let mut shape = clean(found.collect(), WIDTH.max(noise), EDGE.max(noise));
            order(&mut shape, &paths);
            // Millions of extents from the origin the rounding is as wide as the points stand from an edge.
            if far < 1e-7 && !holds(&crossings, &paths, &shape.path(), |w| inside(&|i| w[i])) {
                return Err(WRONG.into());
            }
            Ok(shape)
        })
    };
    // A sweep that loses its order at one tolerance or in one direction seldom does in the next.
    let mut result = attempt(SWEEP, false);
    for (tolerance, turned) in [(SWEEP, true), (SWEEP * 10.0, false), (SWEEP * 10.0, true), (SWEEP * 100.0, false)] {
        if result.is_ok() {
            break;
        }
        result = attempt(tolerance, turned);
    }
    let mut shape = result?;
    for c in &mut shape.contours {
        c.path.apply_affine(Affine::scale(1.0 / scale));
        c.path.apply_affine(Affine::translate(origin));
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

/// Drops slivers and edges without length. A contour around one that stays is not a sliver, whatever its
/// width: a hole must keep what it is a hole in. One whose edges are all without length goes, with what it
/// holds.
fn clean(swept: Vec<Found>, width: f64, edge: f64) -> Shape {
    let paths: Vec<BezPath> = swept.iter().map(|f| collapse(&f.path, edge)).collect();
    let mut keep: Vec<bool> = paths.iter().map(|p| !p.elements().is_empty() && !sliver(p, width)).collect();
    for i in 0..swept.len() {
        if keep[i] {
            let around: Vec<usize> = std::iter::successors(swept[i].parent, |&p| swept[p].parent).collect();
            keep[i] = around.iter().all(|&p| !paths[p].elements().is_empty());
            if keep[i] {
                around.iter().for_each(|&p| keep[p] = true);
            }
        }
    }
    let mut places = 0..;
    let index: Vec<Option<usize>> = keep.iter().map(|&k| if k { places.next() } else { None }).collect();
    let contours = swept.iter().zip(paths).zip(&keep).filter(|(_, k)| **k);
    let contours = contours.map(|((f, path), _)| Contour { path, parent: f.parent.and_then(|p| index[p]), hole: !f.outer });
    Shape { contours: contours.collect() }
}

/// Whether a contour is nowhere as wide as `width`, nor as a ten-thousandth of its own size: what two
/// boundaries leave that should coincide. A shape that is small beside the others is not one, nor is a
/// long tail with something at its end.
fn sliver(path: &BezPath, width: f64) -> bool {
    let size = path.control_box();
    let width = width.min(1e-4 * size.width().max(size.height()));
    // A point that far in from an edge is outside, wherever it is taken.
    let around = Crossings::of(path);
    let side = area(path).signum();
    path.segments().flat_map(|s| [0.25, 0.5, 0.75].map(|t| (s.to_cubic(), t))).all(|(c, t)| {
        let v = c.deriv().eval(t).to_vec2();
        let speed = v.dot(v).sqrt();
        speed == 0.0 || around.count(c.eval(t) + Vec2::new(-v.y, v.x) * (side * width / speed)) == 0
    })
}

/// The signed area, summed from the path's own start: far from the origin the plain sum loses it.
pub(super) fn area(path: &BezPath) -> f64 {
    let Some(PathEl::MoveTo(from)) = path.elements().first() else { return 0.0 };
    (Affine::translate(-from.to_vec2()) * path).area()
}

/// `path` (one closed contour) without edges shorter than `edge`: the edge before one ends where it ended.
pub(super) fn collapse(path: &BezPath, edge: f64) -> BezPath {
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
    const ON: f64 = 1e-5;
    const GROUP: usize = 8;
    let sources: Vec<PathSeg> = operands.iter().flat_map(|p| p.segments()).collect();
    // Boxes around the curves, around each eight of those, and so on: neighbours on a path are near each other.
    let mut boxes: Vec<Vec<Rect>> = vec![sources.iter().map(|s| s.bounding_box().inflate(ON, ON)).collect()];
    while boxes.last().unwrap().len() > GROUP {
        let around = |g: &[Rect]| g.iter().copied().reduce(|a, b| a.union(b)).unwrap();
        boxes.push(boxes.last().unwrap().chunks(GROUP).map(around).collect());
    }
    // The curve an edge runs along is the nearest one, and the first of those equally near; and where on
    // it, so that two edges of one curve keep its order.
    let source = |edge: &PathSeg| {
        let probes = [0.25, 0.5, 0.75].map(|t| edge.eval(t));
        let mut best = (f64::MAX, usize::MAX, 0.0);
        // The last pushed is the first in order.
        let mut rest: SmallVec<[(usize, usize); 64]> = (0..boxes.last().unwrap().len()).rev().map(|i| (boxes.len() - 1, i)).collect();
        while let Some((level, i)) = rest.pop() {
            if !probes.iter().all(|&p| boxes[level][i].contains(p)) {
                continue;
            }
            if level > 0 {
                let inner = i * GROUP..((i + 1) * GROUP).min(boxes[level - 1].len());
                rest.extend(inner.rev().map(|j| (level - 1, j)));
                continue;
            }
            let on = probes.map(|p| nearest(&sources[i].to_cubic(), p));
            let apart = on.iter().fold(0.0, |m: f64, n| m.max(n.1));
            if apart <= ON && apart < best.0 - 1e-8 {
                best = (apart, i, on[1].0);
            }
        }
        (best.1, best.2)
    };
    let by_key = |a: &(usize, f64), b: &(usize, f64)| a.0.cmp(&b.0).then(a.1.total_cmp(&b.1));
    let mut keyed: Vec<((usize, f64), usize)> = Vec::with_capacity(shape.contours.len());
    for (at, c) in shape.contours.iter_mut().enumerate() {
        let mut segs: Vec<PathSeg> = c.path.segments().collect();
        let keys = segs.iter().map(source);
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

/// The parameter of the point of `c` nearest to `q`, and how far it is. (kurbo's own goes through cosines,
/// whose last bits differ between hosts.)
fn nearest(c: &CubicBez, q: Point) -> (f64, f64) {
    let far = |t: f64| (c.eval(t) - q).hypot2();
    const STEPS: usize = 16;
    let at = |i: usize| i as f64 / STEPS as f64;
    let i = (0..=STEPS).min_by(|&a, &b| far(at(a)).total_cmp(&far(at(b)))).unwrap();
    let (mut lo, mut hi) = (at(i.saturating_sub(1)), at((i + 1).min(STEPS)));
    for _ in 0..40 {
        let third = (hi - lo) / 3.0;
        if far(lo + third) <= far(hi - third) { hi -= third } else { lo += third }
    }
    let t = 0.5 * (lo + hi);
    (t, far(t).sqrt())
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
