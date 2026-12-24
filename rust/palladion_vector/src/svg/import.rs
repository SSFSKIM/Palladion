//! The document from usvg's tree and the definitions the patch keeps beside it.
use std::collections::HashMap;
use std::sync::Arc;

use kurbo::{Affine, BezPath, Point, Rect};
use usvg::tiny_skia_path::{PathSegment, Transform};
use usvg::{DefinitionKind, GradientEnds, ImageKind};

use super::document::*;

/// The source document's names for its elements, by element index.
pub(super) type Names = HashMap<u32, Source>;

struct Builder<'a> {
    nodes: Vec<Node>,
    definitions: Vec<NodeId>,
    names: &'a Names,
    /// The elements that hide themselves by `visibility`, in order.
    concealed: &'a [u32],
    /// What the file hides stays, as hidden nodes.
    parts: bool,
}

/// The definitions of one usvg tree. An embedded picture is a tree of its own.
struct Defs<'a> {
    source: &'a [usvg::Definition],
    made: Vec<Option<NodeId>>,
    stops: HashMap<u32, NodeId>,
    /// Elements of an embedded picture or a font's glyph are not the file's, so they have no names.
    named: bool,
    /// What is being made is the drawing, not a definition's content, and keeps its hidden parts.
    drawn: bool,
}

/// With `parts`, what the file hides is there as hidden nodes.
pub(super) fn document(tree: &usvg::Tree, names: &Names, parts: bool) -> Document {
    let mut b = Builder { nodes: Vec::new(), definitions: Vec::new(), names, concealed: tree.concealed(), parts };
    let root = b.tree(tree, true);
    if parts {
        b.settle(root);
    }
    let size = [wide(tree.size().width()), wide(tree.size().height())];
    Document { size, nodes: b.nodes, root, definitions: b.definitions }
}

impl Builder<'_> {
    fn add(&mut self, node: Node) -> NodeId {
        self.nodes.push(node);
        self.nodes.len() - 1
    }

    fn define(&mut self, node: Node) -> NodeId {
        let id = self.add(node);
        self.definitions.push(id);
        id
    }

    fn tree(&mut self, tree: &usvg::Tree, named: bool) -> NodeId {
        let source = tree.definitions();
        let made = vec![None; source.len()];
        let mut defs = Defs { source, made, stops: HashMap::new(), named, drawn: named && self.parts };
        let children = self.children(tree.root(), None, &mut defs);
        self.add(Node { children, ..Node::new(Kind::Group) })
    }

    fn source(&self, element: Option<u32>, defs: &Defs) -> Option<Source> {
        element.filter(|_| defs.named).and_then(|e| self.names.get(&e).cloned())
    }

    fn children(&mut self, group: &usvg::Group, parent: Option<u32>, defs: &mut Defs) -> Vec<NodeId> {
        let here = |n: &&usvg::Node| defs.drawn || !matches!(n, usvg::Node::Group(g) if g.is_hidden());
        let kept: Vec<_> = group.children().iter().filter(here).collect();
        kept.into_iter().map(|n| self.node(n, parent, defs)).collect()
    }

    /// The children of a definition's content.
    fn content(&mut self, group: &usvg::Group, defs: &mut Defs) -> Vec<NodeId> {
        let drawn = std::mem::replace(&mut defs.drawn, false);
        let children = self.children(group, None, defs);
        defs.drawn = drawn;
        children
    }

    /// Whether anything in the node is seen, and whether anything is not for its `visibility` alone. What is hidden
    /// inside it as a node of its own is neither.
    fn sight(&self, node: &Node) -> (bool, bool) {
        let (mut seen, mut unseen) = (false, false);
        let mut open = vec![node];
        while let Some(n) = open.pop() {
            match &n.kind {
                Kind::Path(p) => {
                    seen |= p.visible;
                    unseen |= !p.visible && (p.fill.is_some() || p.stroke.is_some());
                }
                Kind::Image(i) => {
                    seen |= i.visible;
                    unseen |= !i.visible;
                }
                _ => open.extend(n.children.iter().map(|&c| &self.nodes[c]).filter(|c| c.hidden.is_none())),
            }
        }
        (seen, unseen)
    }

    /// Hides a node of which nothing is seen as one, so that showing it shows all of it.
    fn conceal(&mut self, node: &mut Node) {
        if self.sight(node) != (false, true) {
            return;
        }
        node.hidden.get_or_insert(Hidden::Unseen);
        let show = |kind: &mut Kind| match kind {
            Kind::Path(p) => p.visible = p.fill.is_some() || p.stroke.is_some(),
            Kind::Image(i) => i.visible = true,
            _ => {}
        };
        show(&mut node.kind);
        let mut open = node.children.clone();
        while let Some(id) = open.pop() {
            if self.nodes[id].hidden.is_none() {
                show(&mut self.nodes[id].kind);
                open.extend(&self.nodes[id].children);
            }
        }
    }

    /// Hides what is still unseen under `root` part by part, and what has no opacity.
    fn settle(&mut self, root: NodeId) {
        let mut open = vec![root];
        while let Some(id) = open.pop() {
            if self.nodes[id].opacity == 0.0 {
                (self.nodes[id].opacity, self.nodes[id].hidden) = (1.0, self.nodes[id].hidden.or(Some(Hidden::Unseen)));
            }
            open.extend(&self.nodes[id].children);
            if matches!(self.nodes[id].kind, Kind::Path(_) | Kind::Image(_) | Kind::Text(_)) {
                let mut node = std::mem::replace(&mut self.nodes[id], Node::new(Kind::Group));
                self.conceal(&mut node);
                self.nodes[id] = node;
            }
        }
    }

    /// `parent` is the element of the node above: a part of the same element doesn't repeat its names.
    fn node(&mut self, node: &usvg::Node, parent: Option<u32>, defs: &mut Defs) -> NodeId {
        let element = match node {
            usvg::Node::Group(g) => g.element(),
            usvg::Node::Path(p) => p.element(),
            usvg::Node::Text(t) => Some(t.element()),
            usvg::Node::Image(_) => None,
        };
        let source = self.source(element.filter(|_| element != parent), defs);
        let mut made = match node {
            usvg::Node::Group(g) => self.group(g, defs),
            usvg::Node::Path(p) => self.path(p, defs),
            usvg::Node::Text(t) => self.text(t, defs),
            usvg::Node::Image(i) => self.image(i, defs.drawn),
        };
        made.source = source.or(made.source);
        let own = element.filter(|_| element != parent && defs.drawn);
        if own.is_some_and(|e| self.concealed.binary_search(&e).is_ok()) {
            self.conceal(&mut made);
        }
        self.add(made)
    }

    fn group(&mut self, g: &usvg::Group, defs: &mut Defs) -> Node {
        let children = self.children(g, g.element(), defs);
        let mut node = Node {
            place: affine(g.transform()),
            filters: g.filters().iter().map(|f| self.filter_use(f, defs)).collect(),
            clip: g.clip_path().map(|c| self.clip_use(c, defs)),
            mask: g.mask().map(|m| self.mask_use(m, defs)),
            opacity: wide(g.opacity().get()),
            blend: g.blend_mode(),
            isolate: g.isolate(),
            hidden: g.is_hidden().then_some(Hidden::Absent),
            children,
            ..Node::new(Kind::Group)
        };
        self.frame(&mut node, g);
        self.merge(node, g, defs)
    }

    /// The box of a cut picture is what it was cut to, not all of its content: the uses that go by a box
    /// say so.
    fn frame(&self, node: &mut Node, g: &usvg::Group) {
        let uses = node.filters.iter_mut().chain(&mut node.clip).chain(&mut node.mask);
        let mut boxed = uses.filter(|u| u.unit == Unit::Box || u.content == Unit::Box).peekable();
        if boxed.peek().is_none() {
            return;
        }
        let Some(theirs) = g.bounding_box().map(rect) else { return };
        let ours = node.children.iter().filter_map(|&c| bounds_in_parent(&self.nodes, c)).reduce(|a, b| a.union(b));
        let near = |a: f64, b: f64| (a - b).abs() <= 1e-3 * (theirs.width() + theirs.height());
        let same = ours.is_some_and(|o| {
            near(o.x0, theirs.x0) && near(o.y0, theirs.y0) && near(o.x1, theirs.x1) && near(o.y1, theirs.y1)
        });
        if !same {
            boxed.for_each(|u| u.frame = Some(theirs));
        }
    }

    /// usvg wraps an element that has a transform or an effect in a group; here both are one node, wherever
    /// that means the same.
    fn merge(&mut self, outer: Node, g: &usvg::Group, defs: &Defs) -> Node {
        let same = match g.children() {
            [usvg::Node::Group(c)] => c.element() == g.element(),
            [usvg::Node::Path(c)] => c.element() == g.element(),
            [usvg::Node::Text(c)] => Some(c.element()) == g.element(),
            [usvg::Node::Image(_)] => true,
            _ => false,
        };
        if !same || g.element().is_none() || !defs.named {
            return outer;
        }
        // The child was the last node made: definitions its uses needed come before it.
        let child = outer.children[0];
        let inner = &self.nodes[child];
        // An opacity is the same in any space.
        let anywhere = outer.filters.is_empty() && outer.clip.is_none() && outer.mask.is_none();
        let still = inner.place == Affine::IDENTITY || anywhere;
        if outer.has_effects() && (inner.has_effects() || !still) {
            return outer;
        }
        let inner = self.nodes[child].clone();
        // The slot stays, unreachable, and is swept at the end of the import.
        let (place, hidden) = (outer.place * inner.place, outer.hidden.or(inner.hidden));
        if outer.has_effects() {
            Node { place, hidden, kind: inner.kind, children: inner.children, source: inner.source, ..outer }
        } else {
            Node { place, hidden, ..inner }
        }
    }

    fn path(&mut self, p: &usvg::Path, defs: &mut Defs) -> Node {
        let own = p.bounding_box();
        let widths = p.element().and_then(|e| self.names.get(&e)).and_then(|s| s.widths.clone());
        let mut paint = |paint: &usvg::Paint, server: Option<&usvg::ServerUse>| match server {
            Some(s) if s.definition < defs.source.len() => {
                let mut u = self.definition_use(s.definition, defs);
                u.place = affine(s.place) * u.place;
                u.frame = s.bbox.filter(|b| Some(*b) != own).map(rect);
                Paint::Server(u)
            }
            _ => self.plain_paint(paint, defs),
        };
        let fill = p.fill().map(|f| Fill {
            paint: paint(f.paint(), f.server()),
            opacity: wide(f.server().map_or(f.opacity(), |s| s.opacity).get()),
            even_odd: f.rule() == usvg::FillRule::EvenOdd,
        });
        let stroke = p.stroke().map(|s| Stroke {
            widths,
            paint: paint(s.paint(), s.server()),
            opacity: wide(s.server().map_or(s.opacity(), |s| s.opacity).get()),
            width: wide(s.width().get()),
            dash: s.dasharray().unwrap_or_default().iter().map(|&d| wide(d)).collect(),
            dash_offset: wide(s.dashoffset()),
            cap: s.linecap(),
            join: match (s.linejoin(), wide(s.miterlimit().get())) {
                (usvg::LineJoin::Miter, limit) => Join::Miter(limit),
                (usvg::LineJoin::MiterClip, limit) => Join::MiterClip(limit),
                (usvg::LineJoin::Round, _) => Join::Round,
                (usvg::LineJoin::Bevel, _) => Join::Bevel,
            },
        });
        Node::new(Kind::Path(Path {
            outline: outline(p.data()),
            fill,
            stroke,
            stroke_first: p.paint_order() == usvg::PaintOrder::StrokeAndFill,
            antialias: p.rendering_mode().use_shape_antialiasing(),
            visible: p.is_visible(),
        }))
    }

    fn text(&mut self, t: &usvg::Text, defs: &mut Defs) -> Node {
        let string = t.chunks().iter().map(|c| c.text()).collect::<Vec<_>>().concat();
        let mut children = Vec::new();
        for part in t.flattened().children() {
            // Outlines carry the file's paints; a glyph drawn by the font itself is a tree of its own.
            let node = match part {
                usvg::Node::Path(p) => self.path(p, defs),
                part => {
                    let mut own =
                        Defs { source: &[], made: Vec::new(), stops: HashMap::new(), named: false, drawn: false };
                    let id = self.node(part, None, &mut own);
                    self.nodes[id].clone()
                }
            };
            children.push(self.add(node));
        }
        let bounds = rect(t.bounding_box());
        Node { children, ..Node::new(Kind::Text(Text { string, bounds })) }
    }

    fn image(&mut self, i: &usvg::Image, drawn: bool) -> Node {
        let (media_type, data) = match i.kind() {
            ImageKind::PNG(d) => ("image/png", d),
            ImageKind::JPEG(d) => ("image/jpeg", d),
            ImageKind::GIF(d) => ("image/gif", d),
            ImageKind::WEBP(d) => ("image/webp", d),
            ImageKind::SVG(tree) => return self.picture(tree, i.is_visible(), drawn),
        };
        Node::new(Kind::Image(Image {
            size: [wide(i.size().width()), wide(i.size().height())],
            media_type,
            data: Arc::clone(data),
            pixelated: matches!(
                i.rendering_mode(),
                usvg::ImageRendering::OptimizeSpeed | usvg::ImageRendering::Pixelated
            ),
            visible: i.is_visible(),
        }))
    }

    /// An embedded SVG file: its nodes, cut to its size and blended among themselves, as one picture.
    fn picture(&mut self, tree: &usvg::Tree, visible: bool, drawn: bool) -> Node {
        let root = self.tree(tree, false);
        let mut node = self.nodes[root].clone();
        if !visible && drawn {
            node.hidden = Some(Hidden::Unseen);
        } else if !visible {
            node.children.clear();
        }
        let blends = |id: &NodeId| self.nodes[*id].blend != Blend::Normal;
        let mut below = node.children.clone();
        while let Some(id) = below.pop() {
            node.isolate |= blends(&id);
            below.extend(&self.nodes[id].children);
        }
        let size = tree.size();
        let all = tree.root().abs_layer_bounding_box();
        // Less than anyone sees may stick out: a curve's end off by its last bit is no reason to cut.
        let slack = 1e-4 * size.width().max(size.height());
        let inside = all.is_none_or(|b| {
            b.left() >= -slack
                && b.top() >= -slack
                && b.right() <= size.width() + slack
                && b.bottom() <= size.height() + slack
        });
        if !inside && !tree.size_is_guessed() {
            let edge = Rect::new(0.0, 0.0, wide(size.width()), wide(size.height()));
            let fill = Fill { paint: Paint::Color(Color { r: 0, g: 0, b: 0 }), opacity: 1.0, even_odd: false };
            let edge = self.add(Node::new(Kind::Path(Path {
                outline: kurbo::Shape::to_path(&edge, 0.1),
                fill: Some(fill),
                stroke: None,
                stroke_first: false,
                antialias: true,
                visible: true,
            })));
            node.clip = Some(plain_use(self.define(Node { children: vec![edge], ..Node::new(Kind::Clip) })));
        }
        node
    }

    /// A paint that names no definition: a color, or a gradient a font's glyph made.
    fn plain_paint(&mut self, paint: &usvg::Paint, defs: &mut Defs) -> Paint {
        let (ends, base) = match paint {
            usvg::Paint::Color(c) => return Paint::Color(color(*c)),
            usvg::Paint::LinearGradient(g) => (linear(g.x1(), g.y1(), g.x2(), g.y2()), &**g as &usvg::BaseGradient),
            usvg::Paint::RadialGradient(g) => {
                (radial([g.cx(), g.cy(), g.r().get(), g.fx(), g.fy(), g.fr().get()]), &**g as &usvg::BaseGradient)
            }
            usvg::Paint::Pattern(p) => {
                let children = self.content(p.root(), defs);
                let kind = Kind::Pattern(Pattern {
                    tile: rect(p.rect().to_rect()),
                    transform: affine(p.transform()),
                    fit: None,
                });
                return Paint::Server(plain_use(self.define(Node { children, ..Node::new(kind) })));
            }
        };
        let stops = base.stops().iter().map(|s| Stop {
            offset: wide(s.offset().get()),
            color: color(s.color()),
            opacity: wide(s.opacity().get()),
        });
        let stops: Vec<NodeId> = stops.map(|s| self.add(Node::new(Kind::Stop(s)))).collect();
        let stops = self.define(Node { children: stops, ..Node::new(Kind::Stops) });
        Paint::Server(plain_use(self.define(Node::new(Kind::Gradient(Gradient {
            ends,
            transform: affine(base.transform()),
            spread: base.spread_method(),
            linear_light: base.color_interpolation() == usvg::ColorInterpolation::LinearRGB,
            stops,
        })))))
    }

    fn clip_use(&mut self, clip: &usvg::ClipPath, defs: &mut Defs) -> Use {
        match clip.definition() {
            Some(d) => self.definition_use(d, defs),
            None => {
                // The edges of a viewport: an inner `svg`, a `symbol`, a marker, an image that covers.
                let children = self.content(clip.root(), defs);
                plain_use(self.define(Node { children, ..Node::new(Kind::Clip) }))
            }
        }
    }

    fn mask_use(&mut self, mask: &usvg::Mask, defs: &mut Defs) -> Use {
        match mask.definition() {
            Some(d) => self.definition_use(d, defs),
            // It hides everything.
            None => plain_use(self.define(Node::new(Kind::Mask(Mask {
                region: Rect::ZERO,
                alpha: false,
                linear_light: false,
            })))),
        }
    }

    fn filter_use(&mut self, f: &usvg::filter::Filter, defs: &mut Defs) -> Use {
        self.definition_use(f.definition(), defs)
    }

    fn definition_use(&mut self, d: usize, defs: &mut Defs) -> Use {
        let node = self.definition(d, defs);
        let unit = |boxed| if boxed { Unit::Box } else { Unit::Own };
        let (place, first, content) = match &defs.source[d].kind {
            DefinitionKind::Gradient(g) => (Affine::IDENTITY, g.boxed, false),
            DefinitionKind::Pattern(p) => (Affine::IDENTITY, p.boxed, p.content_boxed),
            DefinitionKind::Clip(c) => (affine(c.transform), c.boxed, false),
            DefinitionKind::Mask(m) => (Affine::IDENTITY, m.boxed, m.content_boxed),
            DefinitionKind::Filter(f) => (Affine::IDENTITY, f.boxed, f.primitives_boxed),
        };
        Use { node, place, unit: unit(first), content: unit(content), frame: None }
    }

    /// The node of a definition, made at its first use. usvg refuses cycles, so what a definition uses
    /// never leads back to it.
    fn definition(&mut self, d: usize, defs: &mut Defs) -> NodeId {
        if let Some(id) = defs.made[d] {
            return id;
        }
        let def = &defs.source[d];
        let node = match &def.kind {
            DefinitionKind::Gradient(g) => Node::new(Kind::Gradient(Gradient {
                ends: match g.ends {
                    GradientEnds::Linear { x1, y1, x2, y2 } => linear(x1, y1, x2, y2),
                    GradientEnds::Radial { cx, cy, r, fx, fy, fr } => radial([cx, cy, r, fx, fy, fr]),
                },
                transform: affine(g.transform),
                spread: g.spread,
                linear_light: g.interpolation == usvg::ColorInterpolation::LinearRGB,
                stops: self.stops(g, defs),
            })),
            DefinitionKind::Pattern(p) => Node {
                children: self.content(&p.content, defs),
                ..Node::new(Kind::Pattern(Pattern {
                    tile: rect(p.tile.to_rect()),
                    transform: affine(p.transform),
                    fit: p.fit.as_ref().map(fit),
                }))
            },
            DefinitionKind::Clip(c) => Node {
                clip: c.clip.map(|d| self.definition_use(d, defs)),
                children: self.content(&c.content, defs),
                ..Node::new(Kind::Clip)
            },
            DefinitionKind::Mask(m) => Node {
                mask: m.mask.map(|d| self.definition_use(d, defs)),
                children: self.content(&m.content, defs),
                ..Node::new(Kind::Mask(Mask {
                    region: rect(m.region.to_rect()),
                    alpha: m.kind == usvg::MaskType::Alpha,
                    linear_light: m.interpolation == usvg::ColorInterpolation::LinearRGB,
                }))
            },
            DefinitionKind::Filter(f) => {
                let primitives = f.primitives.nodes().iter().map(|p| self.primitive(p, defs)).collect();
                Node::new(Kind::Filter(Filter { region: rect(f.region.to_rect()), primitives }))
            }
        };
        // A filter function belongs to the element it is written on, which has a node.
        let own = !matches!(&def.kind, DefinitionKind::Filter(_)) || self.is_filter(def.element, defs);
        let source = self.source(Some(def.element).filter(|_| own), defs);
        let id = self.define(Node { source, ..node });
        defs.made[d] = Some(id);
        id
    }

    fn is_filter(&self, element: u32, defs: &Defs) -> bool {
        defs.named && self.names.get(&element).is_some_and(|s| s.element == "filter")
    }

    fn stops(&mut self, g: &usvg::Gradient, defs: &mut Defs) -> NodeId {
        if let Some(&id) = defs.stops.get(&g.stops_from) {
            return id;
        }
        let mut children = Vec::new();
        for s in &g.stops {
            let stop = Stop {
                offset: wide(s.offset),
                color: color(s.color),
                opacity: wide(s.opacity.get()),
            };
            let source = self.source(Some(s.element), defs);
            children.push(self.add(Node { source, ..Node::new(Kind::Stop(stop)) }));
        }
        let source = self.source(Some(g.stops_from), defs);
        let id = self.define(Node { source, children, ..Node::new(Kind::Stops) });
        defs.stops.insert(g.stops_from, id);
        id
    }

    fn primitive(&mut self, p: &filter::Node<usvg::FilterImage>, defs: &mut Defs) -> filter::Node<Picture> {
        use filter::Primitive as P;
        let primitive = match &p.primitive {
            P::Image(i) => {
                let children = self.content(&i.content, defs);
                let group = self.add(Node { children, ..Node::new(Kind::Group) });
                P::Image(Picture { group, fit: i.fit.as_ref().map(fit) })
            }
            P::Blend(v) => P::Blend(v.clone()),
            P::ColorMatrix(v) => P::ColorMatrix(v.clone()),
            P::ComponentTransfer(v) => P::ComponentTransfer(v.clone()),
            P::Composite(v) => P::Composite(v.clone()),
            P::ConvolveMatrix(v) => P::ConvolveMatrix(v.clone()),
            P::DiffuseLighting(v) => P::DiffuseLighting(v.clone()),
            P::DisplacementMap(v) => P::DisplacementMap(v.clone()),
            P::DropShadow(v) => P::DropShadow(v.clone()),
            P::Flood(v) => P::Flood(v.clone()),
            P::GaussianBlur(v) => P::GaussianBlur(v.clone()),
            P::Merge(v) => P::Merge(v.clone()),
            P::Morphology(v) => P::Morphology(v.clone()),
            P::Offset(v) => P::Offset(v.clone()),
            P::SpecularLighting(v) => P::SpecularLighting(v.clone()),
            P::Tile(v) => P::Tile(v.clone()),
            P::Turbulence(v) => P::Turbulence(v.clone()),
            #[allow(unreachable_patterns)]
            _ => unreachable!("a filter primitive this crate doesn't know"),
        };
        let mut out = filter::Node::new(primitive, p.inputs.iter().copied());
        out.subregion = p.subregion;
        out.color_interpolation = p.color_interpolation;
        out
    }
}

fn plain_use(node: NodeId) -> Use {
    Use { node, place: Affine::IDENTITY, unit: Unit::Own, content: Unit::Own, frame: None }
}

/// The shortest decimal that reads as this number, which is what the file says: usvg keeps `0.1` as
/// 0.100000001, and in f64 that would no longer be a tenth.
fn wide(v: f32) -> f64 {
    let exact = f64::from(v);
    if exact.fract() == 0.0 || !exact.is_finite() { exact } else { v.to_string().parse().unwrap_or(exact) }
}

fn affine(t: Transform) -> Affine {
    Affine::new([t.sx, t.ky, t.kx, t.sy, t.tx, t.ty].map(wide))
}

fn rect(r: usvg::Rect) -> Rect {
    let [x0, y0, x1, y1] = [r.left(), r.top(), r.right(), r.bottom()].map(wide);
    Rect::new(x0, y0, x1, y1)
}

fn fit(f: &usvg::Fit) -> Fit {
    let align = f.align.map(|[x, y]| [wide(x), wide(y)]);
    Fit { rect: rect(f.rect.to_rect()), align, cover: f.slice }
}

fn color(c: usvg::Color) -> Color {
    Color { r: c.red, g: c.green, b: c.blue }
}

fn point(x: f32, y: f32) -> Point {
    Point::new(wide(x), wide(y))
}

fn linear(x1: f32, y1: f32, x2: f32, y2: f32) -> Ends {
    Ends::Linear(point(x1, y1), point(x2, y2))
}

fn radial([cx, cy, r, fx, fy, fr]: [f32; 6]) -> Ends {
    Ends::Radial {
        center: point(cx, cy),
        radius: wide(r.max(0.0)),
        focus: point(fx, fy),
        focus_radius: wide(fr.max(0.0)),
    }
}

fn outline(p: &usvg::tiny_skia_path::Path) -> BezPath {
    let at = |p: usvg::tiny_skia_path::Point| point(p.x, p.y);
    let mut out = BezPath::new();
    for s in p.segments() {
        match s {
            PathSegment::MoveTo(p) => out.move_to(at(p)),
            PathSegment::LineTo(p) => out.line_to(at(p)),
            PathSegment::QuadTo(a, p) => out.quad_to(at(a), at(p)),
            PathSegment::CubicTo(a, b, p) => out.curve_to(at(a), at(b), at(p)),
            PathSegment::Close => out.close_path(),
        }
    }
    out
}
