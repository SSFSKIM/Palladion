//! Shape operations on curves, and SVG import (Phase 1's `C2`, the part before `C12`).
//!
//! Paths are `kurbo::BezPath`: moves, lines, quadratic and cubic Béziers and closes in float64,
//! which is `PathData`'s layout (cpp/ir/schema/resources.fbs).
pub mod shape;
pub mod svg;
pub mod trace;
