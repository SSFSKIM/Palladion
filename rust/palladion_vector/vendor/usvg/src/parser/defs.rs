// Added for Palladion (PATCHES.md).

//! What the source document defines and names, kept beside the tree.
//!
//! The tree holds paint servers, clips, masks and filters as each use needs them: bounding boxes
//! multiplied in, stops merged or shifted, a gradient of one stop turned into its color. This module holds
//! each definition once, as it was written, and says which use refers to which.

use std::collections::HashMap;

use svgtypes::{Align, AspectRatio};

use super::converter::State;
use super::svgtree::SvgNode;
use crate::{
    Color, ColorInterpolation, Group, MaskType, NonZeroRect, Opacity, Rect, SpreadMethod, Transform,
    Units,
};

/// The index of an element in the XML document the tree was made from (`roxmltree::NodeId`).
pub type ElementIndex = u32;

/// The index of a definition in [`Tree::definitions`](crate::Tree::definitions).
pub type DefinitionIndex = usize;

/// A definition the drawing uses.
#[derive(Clone, Debug)]
pub struct Definition {
    /// The element that defines it. A filter function (`blur(2px)`) has the element it is written on.
    pub element: ElementIndex,
    /// What it defines.
    pub kind: DefinitionKind,
}

/// What a [`Definition`] defines. `boxed` fields say that numbers are fractions of the user's bounding
/// box, not lengths in the user's coordinates.
#[allow(missing_docs)]
#[derive(Clone, Debug)]
pub enum DefinitionKind {
    Gradient(Gradient),
    Pattern(PatternDef),
    Clip(ClipDef),
    Mask(MaskDef),
    Filter(FilterDef),
}

/// A gradient's ends.
#[allow(missing_docs)]
#[derive(Clone, Copy, PartialEq, Debug)]
pub enum GradientEnds {
    Linear { x1: f32, y1: f32, x2: f32, y2: f32 },
    Radial { cx: f32, cy: f32, r: f32, fx: f32, fy: f32, fr: f32 },
}

/// `linearGradient` or `radialGradient`, attributes it takes from other gradients through `href` included.
#[allow(missing_docs)]
#[derive(Clone, Debug)]
pub struct Gradient {
    pub ends: GradientEnds,
    pub boxed: bool,
    pub transform: Transform,
    pub spread: SpreadMethod,
    pub interpolation: ColorInterpolation,
    /// The gradient whose stops it uses: itself, or one it refers to.
    pub stops_from: ElementIndex,
    /// The stops as written, none merged, moved or left out.
    pub stops: Vec<SourceStop>,
}

/// A `stop`.
#[allow(missing_docs)]
#[derive(Clone, Copy, Debug)]
pub struct SourceStop {
    pub element: ElementIndex,
    /// Not clamped, and not raised to the stop's before it.
    pub offset: f32,
    pub color: Color,
    pub opacity: Opacity,
}

/// How a `viewBox` fits a rectangle.
#[derive(Clone, Copy, PartialEq, Debug)]
pub struct Fit {
    /// The `viewBox`.
    pub rect: NonZeroRect,
    /// Where the scaled box lies in the free space, each 0, 0.5 or 1. `None` stretches it instead.
    pub align: Option<[f32; 2]>,
    /// Cover the rectangle instead of fitting inside.
    pub slice: bool,
}

/// `pattern`. Its content's origin is the tile's top left corner.
#[allow(missing_docs)]
#[derive(Clone, Debug)]
pub struct PatternDef {
    pub tile: NonZeroRect,
    pub boxed: bool,
    pub content_boxed: bool,
    pub transform: Transform,
    /// Replaces the content's units when present.
    pub fit: Option<Fit>,
    pub content: Group,
}

/// `clipPath`. `transform` applies after the bounding box.
#[allow(missing_docs)]
#[derive(Clone, Debug)]
pub struct ClipDef {
    pub boxed: bool,
    pub transform: Transform,
    /// Its own `clip-path`. A bounding box in it is the box of what both clip.
    pub clip: Option<DefinitionIndex>,
    pub content: Group,
}

/// `mask`.
#[allow(missing_docs)]
#[derive(Clone, Debug)]
pub struct MaskDef {
    pub region: NonZeroRect,
    pub boxed: bool,
    pub content_boxed: bool,
    pub kind: MaskType,
    pub interpolation: ColorInterpolation,
    /// Its own `mask`, with the same rule for a bounding box as a clip's.
    pub mask: Option<DefinitionIndex>,
    pub content: Group,
}

/// `filter`, or one filter function.
#[allow(missing_docs)]
#[derive(Clone, Debug)]
pub struct FilterDef {
    pub region: NonZeroRect,
    pub boxed: bool,
    pub primitives_boxed: bool,
    /// The primitives with their own numbers. Its `region` repeats `region`.
    pub primitives: filtra_types::Filter<FilterImage>,
}

/// What an `feImage` draws, from its subregion's top left corner.
#[derive(Clone, Debug)]
pub struct FilterImage {
    #[allow(missing_docs)]
    pub content: Group,
    /// How a picture fits the subregion; `None` for an element of the document, which keeps its size.
    pub fit: Option<Fit>,
}

/// The paint server a fill or a stroke names.
#[derive(Clone, Copy, PartialEq, Debug)]
pub struct ServerUse {
    /// The gradient or pattern.
    pub definition: DefinitionIndex,
    /// The fill's or stroke's own opacity, without what a gradient of one stop added.
    pub opacity: Opacity,
    /// Applied after everything the definition says. Not the identity only for `context-fill` and
    /// `context-stroke`, whose paint lies in another element's coordinates.
    pub place: Transform,
    /// The bounding box that was used, for a definition that needs one.
    pub bbox: Option<Rect>,
}

/// What a [`Note`] says happened.
#[derive(Clone, Copy, PartialEq, Eq, Hash, Debug)]
pub enum NoteKind {
    /// A value of the property `name` isn't valid and its default was used.
    Value,
    /// Something named in the text wasn't drawn or wasn't applied.
    Skipped,
}

/// Something in the source that didn't reach the tree.
#[allow(missing_docs)]
#[derive(Clone, PartialEq, Eq, Hash, Debug)]
pub struct Note {
    pub element: ElementIndex,
    pub kind: NoteKind,
    /// The attribute or property, or empty.
    pub name: String,
    pub text: String,
}

/// Definitions met so far.
#[derive(Default)]
pub(crate) struct Definitions {
    pub(crate) list: Vec<Definition>,
    by_element: HashMap<ElementIndex, Vec<(Option<Viewport>, DefinitionIndex)>>,
}

/// The bits of a viewport's numbers.
type Viewport = [u32; 4];

fn viewport(state: &State) -> Viewport {
    let v = state.view_box;
    [v.x(), v.y(), v.width(), v.height()].map(f32::to_bits)
}

/// Only an element with an id can be referred to, and copies made by `use` have none, so an element is enough
/// of a key; except that a share of the viewport (`width="100%"`) means another length for a user in another
/// viewport, which then has a definition of its own.
impl Definitions {
    /// Of a paint server, which the converter makes once for all users.
    pub(crate) fn find(&self, node: SvgNode) -> Option<DefinitionIndex> {
        Some(self.by_element.get(&node.element())?.first()?.1)
    }

    pub(crate) fn add(&mut self, node: SvgNode, kind: DefinitionKind) -> DefinitionIndex {
        self.insert(node, None, kind)
    }

    pub(crate) fn find_in(&self, node: SvgNode, state: &State) -> Option<DefinitionIndex> {
        let all = self.by_element.get(&node.element())?;
        let &(of, found) = all.iter().find(|(v, _)| v.is_none_or(|v| v == viewport(state)))?;
        if of.is_some() {
            // What uses this one depends on the viewport too.
            let reads = &node.document().viewport_reads;
            reads.set(reads.get() + 1);
        }
        Some(found)
    }

    /// `before` is the document's count of viewport reads when the conversion of `node` began.
    pub(crate) fn add_in(
        &mut self,
        node: SvgNode,
        state: &State,
        before: u64,
        kind: DefinitionKind,
    ) -> DefinitionIndex {
        let depends = node.document().viewport_reads.get() > before;
        self.insert(node, depends.then(|| viewport(state)), kind)
    }

    fn insert(&mut self, node: SvgNode, of: Option<Viewport>, kind: DefinitionKind) -> DefinitionIndex {
        let index = self.add_unnamed(node, kind);
        self.by_element.entry(node.element()).or_default().push((of, index));
        index
    }

    pub(crate) fn add_unnamed(&mut self, node: SvgNode, kind: DefinitionKind) -> DefinitionIndex {
        self.list.push(Definition { element: node.element(), kind });
        self.list.len() - 1
    }
}

/// A boxed rectangle in the coordinates of its box; `None` where that is too large or too small for a number.
pub(crate) fn in_box(r: NonZeroRect, bbox: NonZeroRect) -> Option<NonZeroRect> {
    let (x, y) = (r.x() * bbox.width() + bbox.x(), r.y() * bbox.height() + bbox.y());
    NonZeroRect::from_xywh(x, y, r.width() * bbox.width(), r.height() * bbox.height())
}

pub(crate) fn is_boxed(units: Units) -> bool {
    units == Units::ObjectBoundingBox
}

pub(crate) fn fit(rect: NonZeroRect, aspect: AspectRatio) -> Fit {
    let align = match aspect.align {
        Align::None => None,
        Align::XMinYMin => Some([0.0, 0.0]),
        Align::XMidYMin => Some([0.5, 0.0]),
        Align::XMaxYMin => Some([1.0, 0.0]),
        Align::XMinYMid => Some([0.0, 0.5]),
        Align::XMidYMid => Some([0.5, 0.5]),
        Align::XMaxYMid => Some([1.0, 0.5]),
        Align::XMinYMax => Some([0.0, 1.0]),
        Align::XMidYMax => Some([0.5, 1.0]),
        Align::XMaxYMax => Some([1.0, 1.0]),
    };
    Fit { rect, align, slice: aspect.slice }
}
