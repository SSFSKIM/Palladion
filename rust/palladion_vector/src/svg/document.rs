//! The imported tree.
//!
//! Every definition (a gradient, its stops, a pattern, a clip, a mask, a filter) is a node of the tree that
//! nothing draws by itself, and every use of one is a [`Use`]: which node, and how its space maps onto
//! the user's. So a definition that twenty shapes share is one node, and an edit to it reaches them all.
//! This is the shape agreed for the package schema (the plan's section "The imported tree"); what evaluates
//! a use there is [`Document::gradient_map`] and its neighbours here.
use std::sync::Arc;

use kurbo::{Affine, BezPath, Point, Rect, Shape as _, Vec2};
pub use usvg::filtra_types as filter;

/// An index into [`Document::nodes`].
pub type NodeId = usize;

#[derive(Clone, Debug)]
pub struct Document {
    /// The picture's size, in the units of the root's parent space.
    pub size: [f64; 2],
    pub nodes: Vec<Node>,
    /// The group that holds everything drawn.
    pub root: NodeId,
    /// Every definition a drawn node uses, directly or through another definition.
    pub definitions: Vec<NodeId>,
}

#[derive(Clone, Debug)]
pub struct Node {
    pub kind: Kind,
    /// The element it came from; `None` where the import had to add a node (a part of an element that
    /// needs two, the parts of an embedded picture).
    pub source: Option<Source>,
    pub children: Vec<NodeId>,
    /// Maps the node's space into its parent's. The rest of these fields apply in the node's own space, in
    /// this order: filters, clip, mask, opacity, blend mode.
    pub place: Affine,
    pub filters: Vec<Use>,
    pub clip: Option<Use>,
    pub mask: Option<Use>,
    pub opacity: f64,
    pub blend: Blend,
    pub isolate: bool,
}

pub use usvg::BlendMode as Blend;

/// What the file calls a node.
#[derive(Clone, PartialEq, Debug, Default)]
pub struct Source {
    pub element: String,
    pub id: Option<String>,
    pub classes: Vec<String>,
    /// The name a drawing program shows: Inkscape's label, Illustrator's `data-name`, Affinity's id.
    pub label: Option<String>,
    /// Inkscape's `groupmode="layer"`.
    pub layer: bool,
    pub line: u32,
}

#[derive(Clone, Debug)]
pub enum Kind {
    Group,
    Path(Path),
    /// Its children are its outlines.
    Text(Text),
    Image(Image),
    // Definitions.
    Gradient(Gradient),
    /// The stops of one or more gradients; its children are [`Kind::Stop`]s.
    Stops,
    Stop(Stop),
    /// Its children are the tile's content, whose origin is the tile's top left corner.
    Pattern(Pattern),
    /// Keeps what lies in the union of its children's fills, each by its own rule. Its own `clip` cuts that
    /// union; a box in it is the box of what both clip.
    Clip,
    /// Keeps its children's picture, read as coverage. Its own `mask` applies too, by the same rule.
    Mask(Mask),
    Filter(Filter),
}

/// How a node uses a definition.
///
/// A gradient's or a pattern's space maps to the user's by `place * box * transform` for the gradient and
/// `place * transform * box` for the pattern, with `transform` the definition's own; a clip's by
/// `place * box`. `box` is the identity for [`Unit::Own`]. A mask and a pattern have two spaces: `unit` is the
/// region's or the tile's, `content` the content's. A filter's are its region's and its primitives'.
#[derive(Clone, Copy, PartialEq, Debug)]
pub struct Use {
    pub node: NodeId,
    pub place: Affine,
    pub unit: Unit,
    pub content: Unit,
    /// The box [`Unit::Box`] means, where it is not the user's own: text's, or that of the element whose
    /// paint `context-fill` repeats.
    pub frame: Option<Rect>,
}

#[derive(Clone, Copy, PartialEq, Eq, Debug)]
pub enum Unit {
    /// The user's own coordinates.
    Own,
    /// The unit square stretched over the user's bounding box ([`Document::bounds`]).
    Box,
}

#[derive(Clone, Debug)]
pub struct Path {
    pub outline: BezPath,
    pub fill: Option<Fill>,
    pub stroke: Option<Stroke>,
    pub stroke_first: bool,
    pub antialias: bool,
    pub visible: bool,
}

#[derive(Clone, PartialEq, Debug)]
pub struct Fill {
    pub paint: Paint,
    pub opacity: f64,
    pub even_odd: bool,
}

/// Its width applies in the path's own space, before any transform.
#[derive(Clone, PartialEq, Debug)]
pub struct Stroke {
    pub paint: Paint,
    pub opacity: f64,
    pub width: f64,
    /// Cuts the stroke alone, never the fill. Lengths of dashes and gaps in turn, an even number of them.
    pub dash: Vec<f64>,
    pub dash_offset: f64,
    pub cap: Cap,
    pub join: Join,
}

pub use usvg::LineCap as Cap;

#[derive(Clone, Copy, PartialEq, Debug)]
pub enum Join {
    /// Beyond the limit, a bevel.
    Miter(f64),
    /// Beyond the limit, cut off at it.
    MiterClip(f64),
    Round,
    Bevel,
}

#[derive(Clone, Copy, PartialEq, Debug)]
pub enum Paint {
    Color(Color),
    /// A [`Kind::Gradient`] or a [`Kind::Pattern`].
    Server(Use),
}

/// sRGB.
#[derive(Clone, Copy, PartialEq, Eq, Debug)]
pub struct Color {
    pub r: u8,
    pub g: u8,
    pub b: u8,
}

#[derive(Clone, PartialEq, Debug)]
pub struct Text {
    pub string: String,
    /// The box its paints and definitions use: of its glyphs' advances, not of their outlines.
    pub bounds: Rect,
}

/// A raster image over the rectangle from the origin to `size`.
#[derive(Clone, Debug)]
pub struct Image {
    pub size: [f64; 2],
    /// `image/png` and so on.
    pub media_type: &'static str,
    pub data: Arc<Vec<u8>>,
    /// Pixels keep their edges when enlarged.
    pub pixelated: bool,
    pub visible: bool,
}

#[derive(Clone, PartialEq, Debug)]
pub struct Gradient {
    pub ends: Ends,
    pub transform: Affine,
    pub spread: Spread,
    /// Interpolate in linear light instead of sRGB values. Colors are not multiplied by opacity first.
    pub linear_light: bool,
    /// A [`Kind::Stops`].
    pub stops: NodeId,
}

pub use usvg::SpreadMethod as Spread;

#[derive(Clone, Copy, PartialEq, Debug)]
pub enum Ends {
    Linear(Point, Point),
    /// A radius of zero paints everything in the last stop's color.
    Radial { center: Point, radius: f64, focus: Point, focus_radius: f64 },
}

/// An offset outside 0 to 1, or below that of a stop before it, counts as the nearest that isn't.
#[derive(Clone, Copy, PartialEq, Debug)]
pub struct Stop {
    pub offset: f64,
    pub color: Color,
    pub opacity: f64,
}

#[derive(Clone, PartialEq, Debug)]
pub struct Pattern {
    pub tile: Rect,
    pub transform: Affine,
    /// Fits the content into the tile, in place of the content's unit.
    pub fit: Option<Fit>,
}

/// A `viewBox`.
#[derive(Clone, Copy, PartialEq, Debug)]
pub struct Fit {
    pub rect: Rect,
    /// The share of the free space before the content on each axis; `None` stretches instead.
    pub align: Option<[f64; 2]>,
    pub cover: bool,
}

#[derive(Clone, PartialEq, Debug)]
pub struct Mask {
    /// Nothing outside it is kept.
    pub region: Rect,
    /// Coverage is the picture's alpha, not its luminance times its alpha.
    pub alpha: bool,
    /// Luminance is that of the linear values, not of the sRGB ones.
    pub linear_light: bool,
}

/// Its primitives in order, each reading the graphic or earlier results; the last one is the result.
/// Numbers are in the user's space, or fractions of its box where the use says so.
#[derive(Clone, PartialEq, Debug)]
pub struct Filter {
    pub region: Rect,
    /// An `Image` holds the group it draws.
    pub primitives: Vec<filter::Node<NodeId>>,
}

/// The stops of a gradient as they apply: offsets in 0 to 1 and never falling.
pub type Ramp = Vec<Stop>;

impl Document {
    /// The box of a node's content in the node's own space, as SVG defines it: of outlines without their
    /// strokes, whatever is hidden, clipped or filtered.
    pub fn bounds(&self, id: NodeId) -> Option<Rect> {
        let node = &self.nodes[id];
        match &node.kind {
            Kind::Path(p) => (!p.outline.is_empty()).then(|| p.outline.bounding_box()),
            Kind::Text(t) => Some(t.bounds),
            Kind::Image(i) => Some(Rect::new(0.0, 0.0, i.size[0], i.size[1])),
            _ => node
                .children
                .iter()
                .filter_map(|&c| Some(self.nodes[c].place.transform_rect_bbox(self.bounds(c)?)))
                .reduce(|a, b| a.union(b)),
        }
    }

    /// What a use's boxed numbers mean for its user. `None` where the user has no extent in some
    /// direction, and what is boxed can't be drawn.
    pub fn box_map(&self, unit: Unit, frame: Option<Rect>, user: NodeId) -> Option<Affine> {
        match unit {
            Unit::Own => Some(Affine::IDENTITY),
            Unit::Box => {
                let b = frame.or_else(|| self.bounds(user))?;
                (b.width() > 0.0 && b.height() > 0.0).then(|| {
                    Affine::new([b.width(), 0.0, 0.0, b.height(), b.x0, b.y0])
                })
            }
        }
    }

    /// Maps a gradient's own space (its ends') to its user's.
    pub fn gradient_map(&self, u: &Use, user: NodeId) -> Option<Affine> {
        let Kind::Gradient(g) = &self.nodes[u.node].kind else { return None };
        Some(u.place * self.box_map(u.unit, u.frame, user)? * g.transform)
    }

    /// The stops a gradient uses.
    pub fn ramp(&self, gradient: NodeId) -> Ramp {
        let Kind::Gradient(g) = &self.nodes[gradient].kind else { return Ramp::new() };
        let mut last = 0.0;
        let stops = self.nodes[g.stops].children.iter().filter_map(|&s| match self.nodes[s].kind {
            Kind::Stop(s) => Some(s),
            _ => None,
        });
        stops
            .map(|s| {
                last = s.offset.clamp(last, 1.0);
                Stop { offset: last, ..s }
            })
            .collect()
    }

    /// The uses a node makes, of every kind of definition.
    pub fn uses(&self, id: NodeId) -> Vec<&Use> {
        let node = &self.nodes[id];
        let mut uses: Vec<&Use> = node.filters.iter().chain(&node.clip).chain(&node.mask).collect();
        if let Kind::Path(p) = &node.kind {
            let paints = p.fill.iter().map(|f| &f.paint).chain(p.stroke.iter().map(|s| &s.paint));
            uses.extend(paints.filter_map(|p| match p {
                Paint::Server(u) => Some(u),
                Paint::Color(_) => None,
            }));
        }
        uses
    }

    /// The nodes under `from`, itself first, in the order they are drawn.
    pub fn descendants(&self, from: NodeId) -> Vec<NodeId> {
        let (mut stack, mut out) = (vec![from], Vec::new());
        while let Some(id) = stack.pop() {
            out.push(id);
            stack.extend(self.nodes[id].children.iter().rev());
        }
        out
    }

    /// The first drawn node of that id.
    pub fn find(&self, id: &str) -> Option<NodeId> {
        self.descendants(self.root).into_iter().find(|&n| {
            self.nodes[n].source.as_ref().and_then(|s| s.id.as_deref()) == Some(id)
        })
    }
}

impl Node {
    pub fn new(kind: Kind) -> Self {
        Node {
            kind,
            source: None,
            children: Vec::new(),
            place: Affine::IDENTITY,
            filters: Vec::new(),
            clip: None,
            mask: None,
            opacity: 1.0,
            blend: Blend::Normal,
            isolate: false,
        }
    }

    /// Whether it changes its content by anything but where it lies.
    pub fn has_effects(&self) -> bool {
        self.opacity != 1.0
            || self.isolate
            || self.blend != Blend::Normal
            || self.clip.is_some()
            || self.mask.is_some()
            || !self.filters.is_empty()
    }
}

impl Fit {
    /// Maps the content's space to a tile of this size at the origin.
    pub fn map(&self, width: f64, height: f64) -> Affine {
        let (sx, sy) = (width / self.rect.width(), height / self.rect.height());
        let (sx, sy, at) = match self.align {
            None => (sx, sy, Vec2::ZERO),
            Some([ax, ay]) => {
                let s = if self.cover { sx.max(sy) } else { sx.min(sy) };
                let free = Vec2::new(width - s * self.rect.width(), height - s * self.rect.height());
                (s, s, Vec2::new(free.x * ax, free.y * ay))
            }
        };
        Affine::new([sx, 0.0, 0.0, sy, at.x - sx * self.rect.x0, at.y - sy * self.rect.y0])
    }
}
