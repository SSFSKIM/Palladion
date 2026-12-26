//! Operations on filled shapes whose results are curves, not polygons.
mod boolean;
mod check;
mod fillet;
mod offset;

pub use boolean::{Op, combine};
pub use fillet::{Corner, corners, fillet};
pub use offset::{Join, offset};

use kurbo::{BezPath, PathEl};

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum FillRule {
    NonZero,
    EvenOdd,
}

impl FillRule {
    pub fn inside(self, winding: i32) -> bool {
        match self {
            FillRule::NonZero => winding != 0,
            FillRule::EvenOdd => winding % 2 != 0,
        }
    }
}

/// A filled region: a path and the rule that fills it. An open subpath is closed by a line, as a
/// fill closes it.
#[derive(Clone, PartialEq, Debug)]
pub struct Region {
    pub path: BezPath,
    pub rule: FillRule,
}

impl Region {
    pub fn new(path: BezPath, rule: FillRule) -> Self {
        Region { path, rule }
    }
}

/// One closed contour of a result.
#[derive(Clone, Debug, PartialEq)]
pub struct Contour {
    pub path: BezPath,
    /// The contour directly around this one; a contour with an even number of ancestors bounds the
    /// region from outside, one with an odd number is a hole.
    pub parent: Option<usize>,
    pub hole: bool,
}

/// A result: closed contours that do not cross. Outer contours have positive area (kurbo's sign)
/// and holes negative, so both fill rules fill the same region. A region with nothing in it has no
/// contours and is not an error.
///
/// Contours are ordered, and each starts, by the operands' own curves: by the first input curve
/// (operands in order, then curves in order) that a contour runs along. While an input moves
/// without changing which curves bound the result, contours keep their places, so a morph or an
/// identity that pairs them by order does not jump.
#[derive(Clone, Debug, Default, PartialEq)]
pub struct Shape {
    pub contours: Vec<Contour>,
}

impl Shape {
    pub fn is_empty(&self) -> bool {
        self.contours.is_empty()
    }

    pub fn path(&self) -> BezPath {
        self.contours.iter().flat_map(|c| c.path.elements().iter().copied()).collect()
    }

    pub fn region(&self) -> Region {
        Region::new(self.path(), FillRule::NonZero)
    }

    /// Drops the contours with no more area than a square of side `size`, and with them what is inside.
    fn drop_small(&mut self, size: f64) {
        let small = |c: &Contour| boolean::area(&c.path).abs() <= size * size;
        let mut places = 0..;
        let index: Vec<Option<usize>> = self.contours.iter().map(|c| if small(c) { None } else { places.next() }).collect();
        self.contours = std::mem::take(&mut self.contours)
            .into_iter()
            .zip(&index)
            .filter(|(_, i)| i.is_some())
            .map(|(c, _)| Contour { parent: c.parent.and_then(|p| index[p]), ..c })
            .collect();
    }
}

#[derive(Clone, Debug, PartialEq, Eq)]
pub enum ShapeError {
    /// A coordinate or a parameter is NaN or infinite.
    NotFinite,
    /// A path has a segment before its first move.
    NoMove,
    /// Not one finite radius for each corner.
    Radii,
    /// Clips that use one another too many times.
    Nested,
    /// `SHAPE_OP_FAILED` (cpp/ir/diagnostics/c2.toml): no attempt gave a result that holds up against the operands; the message is the last one's.
    Internal(String),
}

impl std::fmt::Display for ShapeError {
    fn fmt(&self, f: &mut std::fmt::Formatter<'_>) -> std::fmt::Result {
        match self {
            ShapeError::NotFinite => f.write_str("a coordinate or parameter is not finite"),
            ShapeError::NoMove => f.write_str("a path draws before its first move"),
            ShapeError::Radii => f.write_str("a fillet takes one finite radius for each of the shape's corners"),
            ShapeError::Nested => f.write_str("clips in clips are used too many times"),
            ShapeError::Internal(m) => write!(f, "SHAPE_OP_FAILED: these shapes could not be combined ({m}); move or simplify one of them slightly"),
        }
    }
}

impl std::error::Error for ShapeError {}

fn check_path(path: &BezPath) -> Result<(), ShapeError> {
    if !path.is_finite() {
        return Err(ShapeError::NotFinite);
    }
    match path.elements().first() {
        None | Some(PathEl::MoveTo(_)) => Ok(()),
        Some(_) => Err(ShapeError::NoMove),
    }
}
