//! A document in the terms the 2D function draws: fills and strokes whose paint is a colour, a gradient or a
//! picture, blurred or read from a file, and groups that fade, clip, mask and blend
//! (`docs/doperpowers/specs/2026-12-23-c2-paints-groups-effects-design.md`).
//!
//! The tree stays: a group keeps its place, and every item names the node it was made from. A filter is
//! evaluated by what its primitives mean, so programs that write the same shadow differently get the same
//! items. What the terms can't say is refused by name, and its node is not drawn.
use std::collections::hash_map::Entry;
use std::collections::{BTreeMap, HashMap};
use std::sync::Arc;

use kurbo::{Affine, BezPath, ParamCurve as _, ParamCurveArclen as _, PathEl, PathSeg, Rect, Shape as _, Vec2};

use super::document::*;
use super::noise;
use crate::shape::{FillRule, Op, Region, combine};

#[derive(Clone, Debug)]
pub struct Lowered {
    pub size: [f64; 2],
    pub items: Vec<Item>,
    pub refused: Vec<Remark>,
    /// Drawn, but not quite as the file says.
    pub altered: Vec<Remark>,
    /// Something was refused only because the document as a whole asks for too much.
    pub(super) limited: bool,
}

#[derive(Clone, PartialEq, Debug)]
pub struct Remark {
    pub what: String,
    pub node: NodeId,
}

#[derive(Clone, PartialEq, Debug)]
pub enum Item {
    Draw(Draw),
    Group(Group),
}

#[derive(Clone, PartialEq, Debug)]
pub struct Draw {
    pub node: NodeId,
    /// Maps its space into its parent's.
    pub place: Affine,
    pub outline: BezPath,
    pub ink: Ink,
    pub paint: Ground,
    pub opacity: f64,
    pub blend: Blend,
}

/// What of an outline is painted.
#[derive(Clone, PartialEq, Debug)]
pub enum Ink {
    Fill(FillRule),
    /// The width applies in the draw's own space, which no map above it stretches unevenly. Strokes with dashes
    /// or other joins, and those that are stretched, come as the fill of their outline.
    /// `widths` are shares of the width, one for each point of the outline.
    Stroke { width: f64, cap: Cap, join: Join, widths: Option<Widths> },
}

/// A paint with nothing left to look up.
#[derive(Clone, PartialEq, Debug)]
pub enum Ground {
    Color(Color),
    Gradient(Ramped),
    Pixels(Pixels),
    Soft(Soft),
}

#[derive(Clone, PartialEq, Debug)]
pub struct Ramped {
    /// The [`Kind::Gradient`] it is.
    pub node: NodeId,
    pub ends: Ends,
    /// Maps the space of the ends to the draw's own.
    pub place: Affine,
    pub spread: Spread,
    pub linear_light: bool,
    /// Two at least.
    pub stops: Ramp,
}

/// The pixels of a file, over the rectangle from the origin to `size`.
#[derive(Clone, PartialEq, Debug)]
pub struct Pixels {
    pub size: [f64; 2],
    /// Maps the space of that rectangle to the draw's own.
    pub place: Affine,
    /// `image/png`, `image/jpeg`, `image/gif` or `image/webp`.
    pub media_type: &'static str,
    pub data: Arc<Vec<u8>>,
    /// Pixels keep their edges when enlarged.
    pub pixelated: bool,
    /// Only their alpha counts, and this is its colour.
    pub tint: Option<Color>,
}

/// A picture of its own, blurred, read as a paint by the draw that shows it.
#[derive(Clone, PartialEq, Debug)]
pub struct Soft {
    /// In the draw's own space.
    pub content: Vec<Item>,
    /// Zero for a picture used as it is.
    pub sigma: [f64; 2],
    pub linear_light: bool,
    /// Only the content's alpha counts, and this is its colour.
    pub tint: Option<Color>,
    /// One minus the alpha. Only with a tint.
    pub inverse: bool,
}

#[derive(Clone, PartialEq, Debug)]
pub struct Group {
    pub node: NodeId,
    pub place: Affine,
    /// These apply in this order, in the group's own space.
    pub clip: Option<Region>,
    pub mask: Option<Cover>,
    pub opacity: f64,
    pub blend: Blend,
    pub isolate: bool,
    /// Not shown ([`Node::hidden`]): the picture around it is made as if it weren't there.
    pub hidden: bool,
    pub items: Vec<Item>,
}

/// A picture read as coverage.
#[derive(Clone, PartialEq, Debug)]
pub struct Cover {
    pub items: Vec<Item>,
    /// Its alpha, not its luminance times its alpha.
    pub alpha: bool,
    pub linear_light: bool,
}

/// A blurred picture ends this many widths of its blur outside its content.
const REACH: f64 = 4.0;
/// A blur in a blurred picture, and no deeper.
const DEEPEST: usize = 2;
/// Points and items that the filters of a document may make: a result that is read twice is there twice, so a few
/// lines of a file can ask for any number. The illustrations' most is 31,000.
const MOST: usize = 2_000_000;
/// Nodes and points of definitions that uses may lower again: some seconds of a crafted file.
const USES: usize = 200_000;
/// Pixels of a document's noises, which take a second for ten million.
const GRAINS: u64 = 1 << 27;
/// Dashes of one stroke.
const DASHES: f64 = 200_000.0;

impl Document {
    pub fn lower(&self) -> Lowered {
        super::deep(|| {
            let (refused, altered) = (Vec::new(), Vec::new());
            let size = |n: &Node| 1 + if let Kind::Path(p) = &n.kind { p.outline.elements().len() } else { 0 };
            let left = USES + self.nodes.iter().map(size).sum::<usize>();
            let mut l = Lower { doc: self, refused, altered, made: 0, left, noises: HashMap::new(), noise: 0, limited: false };
            let mut items = l.node(self.root, Affine::IDENTITY);
            // Else it is lowered again without what it hides (parts.rs).
            if !(l.limited && hides(&items)) {
                l.draw_noises(&mut items);
            }
            Lowered { size: self.size, items, refused: l.refused, altered: l.altered, limited: l.limited }
        })
    }
}

struct Lower<'a> {
    doc: &'a Document,
    refused: Vec<Remark>,
    altered: Vec<Remark>,
    /// Counted against [`MOST`].
    made: usize,
    /// Nodes and points that may still be met: a pattern or a mask is lowered again for each that uses it, so definitions
    /// that each use the next one twice ask for any number.
    left: usize,
    /// By the names their pictures have so far.
    noises: HashMap<Vec<u8>, Noise>,
    /// Counted against [`GRAINS`].
    noise: u64,
    limited: bool,
}

struct Noise {
    plan: noise::Plan,
    /// [`Lower::noise`] when it was first asked for.
    before: u64,
}

/// What of a primitive's result the later ones read.
#[derive(Clone, Copy, PartialEq, Eq, PartialOrd, Ord)]
enum Read {
    No,
    Alpha,
    All,
}

/// What a filter can't be lowered for.
type Refused = String;

/// Calls `f` with every picture of a file in the items.
fn each_pixels(items: &mut [Item], f: &mut impl FnMut(&mut Pixels)) {
    for item in items {
        match item {
            Item::Draw(d) => match &mut d.paint {
                Ground::Pixels(p) => f(p),
                Ground::Soft(s) => each_pixels(&mut s.content, f),
                Ground::Color(_) | Ground::Gradient(_) => {}
            },
            Item::Group(g) => {
                each_pixels(&mut g.items, f);
                g.mask.iter_mut().for_each(|m| each_pixels(&mut m.items, f));
            }
        }
    }
}

impl Lower<'_> {
    /// Draws those that are still in the items.
    fn draw_noises(&self, items: &mut [Item]) {
        if self.noises.is_empty() {
            return;
        }
        let mut asked = BTreeMap::new();
        each_pixels(items, &mut |p| {
            if let Some((name, noise)) = self.noises.get_key_value(&*p.data) {
                asked.insert(name, &noise.plan);
            }
        });
        let asked: Vec<(&Vec<u8>, &noise::Plan)> = asked.into_iter().collect();
        let draw = |some: &[(_, &noise::Plan)]| some.iter().map(|(_, plan)| Arc::new(plan.draw())).collect::<Vec<_>>();
        let made: Vec<Arc<Vec<u8>>> = std::thread::scope(|scope| {
            let each: Vec<_> = asked.chunks(asked.len().div_ceil(8).max(1)).map(|c| scope.spawn(|| draw(c))).collect();
            each.into_iter().flat_map(|t| t.join().unwrap_or_else(|fault| std::panic::resume_unwind(fault))).collect()
        });
        let drawn: HashMap<&Vec<u8>, Arc<Vec<u8>>> = asked.iter().map(|a| a.0).zip(made).collect();
        each_pixels(items, &mut |p| {
            if let Some(data) = drawn.get(&*p.data) {
                p.data = Arc::clone(data);
            }
        });
    }

    fn refuse(&mut self, what: impl Into<String>, node: NodeId) -> Vec<Item> {
        self.refused.push(Remark { what: what.into(), node });
        Vec::new()
    }

    /// A node's items in its parent's space, which `above` maps to the picture.
    fn node(&mut self, id: NodeId, above: Affine) -> Vec<Item> {
        let doc = self.doc;
        let node = &doc.nodes[id];
        let points = if let Kind::Path(p) = &node.kind { p.outline.elements().len() } else { 0 };
        if self.left <= points {
            if self.left > 0 {
                self.refuse("definitions used too many times", id);
            }
            (self.left, self.limited) = (0, true);
            return Vec::new();
        }
        self.left -= 1 + points;
        let to = above * node.place;
        if node.opacity == 0.0 || to.determinant() == 0.0 {
            return Vec::new();
        }
        let mut items = match &node.kind {
            Kind::Path(p) if p.visible => self.path(id, p, to),
            Kind::Path(_) => Vec::new(),
            Kind::Image(i) if i.visible => vec![image(id, i)],
            Kind::Image(_) => Vec::new(),
            _ => node.children.iter().flat_map(|&c| self.node(c, to)).collect(),
        };
        for f in node.filters.iter().filter_map(|u| doc.filter_in(u, id)) {
            let before = self.noise;
            items = match self.filtered(id, items, &f, to) {
                Ok(items) => items,
                Err(what) => {
                    self.noises.retain(|_, n| n.before < before);
                    self.noise = before;
                    return self.refuse(what, id);
                }
            };
        }
        if items.is_empty() {
            return items;
        }
        if !drawn(node.blend) {
            return self.refuse(format!("blend mode {}", node.blend), id);
        }
        if node.blend == Blend::PlusLighter {
            let what = "plus-lighter: adds light, and no alpha where nothing lies below";
            self.altered.push(Remark { what: what.into(), node: id });
        }
        let clip = match node.clip.as_ref().map(|u| doc.clip_region(&doc.clips(u, id))) {
            None => None,
            Some(Ok(region)) => region,
            Some(Err(e)) => return self.refuse(format!("clip: {e}"), id),
        };
        if clip.as_ref().is_some_and(|r| r.path.is_empty()) {
            return Vec::new();
        }
        let mask = match &node.mask {
            None => None,
            Some(u) => match doc.masks(u, id).map(|chain| self.cover(id, &chain, to)) {
                Some(Some(cover)) => Some(cover),
                _ => return Vec::new(),
            },
        };
        let (hidden, bare) = (node.hidden.is_some(), node.filters.is_empty());
        if let ([Item::Draw(d)], None, None, true) = (&mut items[..], &clip, &mask, bare) {
            if d.node == id && !hidden {
                (d.place, d.blend) = (node.place, node.blend);
                d.opacity *= node.opacity;
                return items;
            }
        }
        let (place, opacity, blend, isolate) = (node.place, node.opacity, node.blend, node.isolate);
        vec![Item::Group(Group { node: id, place, clip, mask, opacity, blend, isolate, hidden, items })]
    }

    /// The first of `chain`, and in its picture what the others keep of it. `None` where nothing passes.
    fn cover(&mut self, user: NodeId, chain: &[(NodeId, Rect, Affine)], to: Affine) -> Option<Cover> {
        let (&(id, region, content), rest) = chain.split_first()?;
        let doc = self.doc;
        let Kind::Mask(m) = &doc.nodes[id].kind else { return None };
        let before = self.refused.len();
        let items: Vec<Item> = doc.nodes[id].children.iter().flat_map(|&c| self.node(c, to * content)).collect();
        let mut items = cut(user, placed(user, content, items), region);
        if !rest.is_empty() {
            let mask = Some(self.cover(user, rest, to)?);
            items = vec![Item::Group(Group { mask, ..group(user, items) })];
        }
        if m.linear_light && !m.alpha {
            self.altered.push(Remark { what: "a mask's luminance in linear light, taken in encoded values".into(), node: user });
        }
        // A mask that lacks something would show or hide the wrong part.
        (!items.is_empty() && self.refused.len() == before)
            .then_some(Cover { items, alpha: m.alpha, linear_light: m.linear_light })
    }

    fn path(&mut self, id: NodeId, p: &Path, to: Affine) -> Vec<Item> {
        if !p.antialias {
            self.altered.push(Remark { what: "edges asked to be hard".into(), node: id });
        }
        let draw = |outline, ink, (paint, opacity)| {
            Item::Draw(Draw { node: id, place: Affine::IDENTITY, outline, ink, paint, opacity, blend: Blend::Normal })
        };
        let fill = p.fill.as_ref().and_then(|f| {
            let rule = if f.even_odd { FillRule::EvenOdd } else { FillRule::NonZero };
            if let Some(u) = self.pattern(&f.paint) {
                return self.tiled(id, u, Region::new(p.outline.clone(), rule), f.opacity, to);
            }
            Some(draw(p.outline.clone(), Ink::Fill(rule), self.paint(&f.paint, f.opacity, id)?))
        });
        let stroke = p.stroke.as_ref().and_then(|s| {
            if matches!(s.join, Join::MiterClip(_)) {
                self.altered.push(Remark { what: "miter-clip joins drawn as miter".into(), node: id });
            }
            let pattern = s.dash.iter().sum::<f64>().max(f64::MIN_POSITIVE) / s.dash.len().max(1) as f64;
            let (mut s, mut opacity) = (s.clone(), s.opacity);
            if !s.dash.is_empty() && p.outline.perimeter(1.0) / pattern > DASHES {
                self.altered.push(Remark { what: "dashes too fine to see, drawn as a fainter line".into(), node: id });
                let on: f64 = s.dash.iter().step_by(2).sum();
                opacity *= if s.dash.len() % 2 == 0 { on / s.dash.iter().sum::<f64>() } else { 0.5 };
                s.dash.clear();
            }
            let points = |el: &PathEl| match el {
                PathEl::MoveTo(_) | PathEl::LineTo(_) => 1,
                PathEl::QuadTo(..) => 2,
                PathEl::CurveTo(..) => 3,
                PathEl::ClosePath => 0,
            };
            if s.widths.as_ref().is_some_and(|w| w.len() != p.outline.elements().iter().map(points).sum::<usize>()) {
                self.altered.push(Remark { what: "data-widths that are not one for each point, drawn as an even stroke".into(), node: id });
                s.widths = None;
            }
            let (outline, ink) = stroked(&p.outline, &s, to);
            if s.widths.is_some() && matches!(ink, Ink::Fill(_)) {
                self.altered.push(Remark { what: "a dashed or stretched line's widths, drawn as an even stroke".into(), node: id });
            }
            if let Some(u) = self.pattern(&s.paint) {
                let Some(region) = silhouette(&[draw(outline, ink, (Ground::Color(BLACK), 1.0))]) else {
                    self.refuse("a pattern along a line of varying width", id);
                    return None;
                };
                return self.tiled(id, u, region, opacity, to);
            }
            Some(draw(outline, ink, self.paint(&s.paint, opacity, id)?))
        });
        let both = if p.stroke_first { [stroke, fill] } else { [fill, stroke] };
        both.into_iter().flatten().collect()
    }

    fn pattern<'a>(&self, paint: &'a Paint) -> Option<&'a Use> {
        let Paint::Server(u) = paint else { return None };
        matches!(self.doc.nodes[u.node].kind, Kind::Pattern(_)).then_some(u)
    }

    /// A region filled with a pattern: the tiles it reaches, in a group that it cuts out. A shape in one colour is one
    /// draw for all of them, whose pieces meet at the tiles' borders in the same outline, so that no border shows.
    fn tiled(&mut self, user: NodeId, u: &Use, within: Region, opacity: f64, to: Affine) -> Option<Item> {
        let doc = self.doc;
        let (tile, place, content) = doc.pattern_in(u, user)?;
        let (w, h) = (tile.width(), tile.height());
        if !(opacity > 0.0 && w > 0.0 && h > 0.0 && place.determinant() != 0.0) || within.path.is_empty() {
            return None;
        }
        let own = Affine::translate(tile.origin().to_vec2()) * content;
        let items: Vec<Item> = doc.nodes[u.node].children.iter().flat_map(|&c| self.node(c, to * place * own)).collect();
        let items = cut(user, placed(user, own, seen(&items)), tile);
        let ink = extent(&items)?;
        // Those tiles whose ink the region's box reaches.
        let all = place.inverse().transform_rect_bbox(within.path.bounding_box());
        let along = |lo: f64, hi: f64, (from, end): (f64, f64), size: f64| (((lo - end) / size + 1e-9).floor() + 1.0, ((hi - from) / size - 1e-9).ceil() - 1.0);
        let (c0, c1) = along(all.x0, all.x1, (ink.x0, ink.x1), w);
        let (r0, r1) = along(all.y0, all.y1, (ink.y0, ink.y1), h);
        let tiles = (c1 - c0 + 1.0).max(0.0) * (r1 - r0 + 1.0).max(0.0);
        if tiles == 0.0 {
            return None;
        }
        // As a float: a tile may be as small as its file likes.
        let asks = tiles * weight(&items) as f64;
        if !(asks <= (MOST - self.made.min(MOST)) as f64) {
            self.limited = true;
            self.refuse("a pattern of too many tiles", user);
            return None;
        }
        self.made += asks as usize;
        let steps = || (r0 as i64..=r1 as i64).flat_map(move |r| (c0 as i64..=c1 as i64).map(move |c| Vec2::new(c as f64 * w, r as f64 * h)));
        let items = match plain(&items, Affine::IDENTITY, 1.0, tile) {
            Some(draws) => draws
                .into_iter()
                .map(|d| {
                    let mut outline = BezPath::new();
                    steps().for_each(|by| outline.extend(Affine::translate(by) * &d.outline));
                    Item::Draw(Draw { outline, ..d })
                })
                .collect(),
            None => steps().flat_map(|by| placed(user, Affine::translate(by), items.clone())).collect(),
        };
        let items = placed(user, place, items);
        // What blends in a tile meets nothing outside it.
        let isolate = blends(&items);
        Some(Item::Group(Group { clip: Some(within), opacity, isolate, ..group(user, items) }))
    }

    /// The paint and its opacity; `None` where it paints nothing.
    fn paint(&mut self, paint: &Paint, opacity: f64, user: NodeId) -> Option<(Ground, f64)> {
        let u = match paint {
            Paint::Color(c) => return (opacity > 0.0).then_some((Ground::Color(*c), opacity)),
            Paint::Server(u) => u,
        };
        let Kind::Gradient(g) = &self.doc.nodes[u.node].kind else { return None };
        if let Some(s) = self.doc.solid(u.node) {
            let opacity = opacity * s.opacity;
            return (opacity > 0.0).then_some((Ground::Color(s.color), opacity));
        }
        let (ends, spread, linear_light) = (g.ends, g.spread, g.linear_light);
        let (place, stops) = (self.doc.gradient_map(u, user)?, self.doc.ramp(u.node));
        (!stops.is_empty()).then_some((Ground::Gradient(Ramped { node: u.node, ends, place, spread, linear_light, stops }), opacity))
    }

    /// [`Lower::filter`] of a graphic with hidden parts. Where they would change what is seen, they are left out.
    fn filtered(&mut self, id: NodeId, graphic: Vec<Item>, f: &Filter, to: Affine) -> Result<Vec<Item>, Refused> {
        if !hides(&graphic) {
            return self.filter(id, graphic, f, to);
        }
        let alone = self.filter(id, seen(&graphic), f, to)?;
        let said = (self.refused.len(), self.altered.len());
        let whole = self.filter(id, graphic, f, to);
        self.refused.truncate(said.0);
        self.altered.truncate(said.1);
        match whole {
            Ok(whole) if hides(&whole) && seen(&whole) == alone => Ok(whole),
            _ => {
                self.altered.push(Remark { what: "hidden parts under this filter, left out".into(), node: id });
                Ok(alone)
            }
        }
    }

    /// What a filter makes of its graphic. Both in the space of the filtered node, which `to` maps to the
    /// picture.
    fn filter(&mut self, id: NodeId, graphic: Vec<Item>, f: &Filter, to: Affine) -> Result<Vec<Item>, Refused> {
        use filter::{CompositeOperator as C, Input, Primitive as P};
        let r = f.region;
        let [x, y, w, h] = [r.x0, r.y0, r.width(), r.height()].map(|v| v as f32);
        let mut all = filter::Filter::new(filter::Rect::new(x, y, w, h));
        f.primitives.iter().for_each(|p| { all.push(p.clone()); });
        let regions = all.subregions();
        // Only what the last one reads is drawn, or refused.
        let mut read = vec![Read::No; f.primitives.len()];
        read.last_mut().into_iter().for_each(|r| *r = Read::All);
        for (i, p) in f.primitives.iter().enumerate().rev() {
            for (nth, input) in p.inputs.iter().enumerate().filter(|_| read[i] != Read::No).collect::<Vec<_>>() {
                if let Input::Result(at) = input {
                    let alpha = match &p.primitive {
                        P::Composite(c) => nth == 1 && matches!(c.operator, C::In | C::Out),
                        P::ColorMatrix(filter::ColorMatrix::Matrix(m)) => constant(m),
                        P::Offset(_) | P::GaussianBlur(_) | P::ComponentTransfer(_) => read[i] == Read::Alpha,
                        _ => false,
                    };
                    read[*at] = read[*at].max(if alpha { Read::Alpha } else { Read::All });
                }
            }
        }
        let graphic = cut(id, apart(id, graphic), f.region);
        let mut made: Vec<Vec<Item>> = Vec::new();
        for (i, p) in f.primitives.iter().enumerate() {
            if read[i] == Read::No {
                made.push(Vec::new());
                continue;
            }
            let input = |at: usize| match p.inputs.get(at) {
                Some(Input::SourceGraphic) => graphic.clone(),
                Some(Input::SourceAlpha) => recolored(&graphic, BLACK, false),
                Some(Input::Result(n)) => made[*n].clone(),
                None => Vec::new(),
            };
            let linear = p.color_interpolation != filter::ColorInterpolation::Srgb;
            // Subtracting colours is subtracting alphas where both have the same one, or nobody reads it.
            let alike = |a: &[Item], b: &[Item]| {
                read[i] == Read::Alpha || one_color(a).is_some_and(|c| one_color(b) == Some(c))
            };
            let mut merge = |below: Vec<Item>, above: Vec<Item>| {
                if linear && !below.is_empty() && !above.is_empty() {
                    self.altered.push(Remark { what: "layers of a filter merged in linear light".into(), node: id });
                }
                [below, above].concat()
            };
            let r = regions[i];
            let own = Rect::new(r.x.into(), r.y.into(), (r.x + r.width).into(), (r.y + r.height).into());
            let region = common(own, f.region).unwrap_or(Rect::ZERO);
            let items = match &p.primitive {
                P::Flood(v) => flood(id, region, v.color, v.opacity),
                P::Offset(v) => placed(id, Affine::translate((v.dx.into(), v.dy.into())), input(0)),
                P::GaussianBlur(v) => blurred(id, input(0), [v.std_dev_x, v.std_dev_y], linear)?,
                P::DropShadow(v) => {
                    let color = v.color;
                    let shadow = faded(id, recolored(&input(0), rgb(color, false), false), (color.a * v.opacity).into());
                    let moved = placed(id, Affine::translate((v.dx.into(), v.dy.into())), shadow);
                    merge(blurred(id, moved, [v.std_dev_x, v.std_dev_y], linear)?, input(0))
                }
                P::Merge(_) => (0..p.inputs.len()).map(input).reduce(merge).unwrap_or_default(),
                P::Blend(v) if v.mode == filter::BlendMode::Normal => merge(input(1), input(0)),
                P::Blend(v) => {
                    let blend = mode(v.mode).ok_or_else(|| format!("blend mode {}", v.mode.keyword()))?;
                    let above = vec![Item::Group(Group { blend, ..group(id, input(0)) })];
                    let items = merge(input(1), above);
                    vec![Item::Group(Group { isolate: true, ..group(id, items) })]
                }
                P::ColorMatrix(v) if turned(v, linear).is_some() => {
                    let (color, by) = turned(v, linear).unwrap_or((BLACK, 0.0));
                    complement(id, region, input(0), color, by)
                }
                P::ColorMatrix(v) => {
                    let items = input(0);
                    let mut remark = |what: &str| self.altered.push(Remark { what: what.into(), node: id });
                    if graded(&items) && matches!(v, filter::ColorMatrix::Matrix(m) if m[18] >= 100.0) {
                        remark("the hard outline of a soft picture");
                    }
                    let (items, near) = tinted(id, items, v, linear).ok_or("feColorMatrix")?;
                    if near {
                        remark("a colour matrix on layers that mix, applied to each");
                    }
                    items
                }
                P::ComponentTransfer(v) => {
                    let mut items = input(0);
                    let of = [&v.red, &v.green, &v.blue];
                    let through = |c: [f32; 3]| [0, 1, 2].map(|i| transferred(of[i], c[i]));
                    if read[i] == Read::All && of.iter().any(|f| !matches!(f, filter::TransferFunction::Identity)) {
                        let lines = of.iter().all(|f| straight(f));
                        let (made, near) = repainted(items, &through, linear, lines).ok_or("feComponentTransfer")?;
                        // A ramp takes the function at 16 places between two stops.
                        let steps = of.iter().any(|f| matches!(f, filter::TransferFunction::Discrete(t) if t.len() > 1));
                        if near || steps && ramps(&made) {
                            let what = "a function of each colour on layers that mix or a ramp, applied to their colours";
                            self.altered.push(Remark { what: what.into(), node: id });
                        }
                        items = made;
                    }
                    // A line's ends say all of it, and so do they of any function where nothing is half clear.
                    let ends = [0.0, 1.0].map(|a| transferred(&v.alpha, a));
                    let within = ends.iter().all(|v| (0.0..=1.0).contains(v));
                    let ends = ends.map(|v| f64::from(v.clamp(0.0, 1.0)));
                    // Where nothing is, the colour is what the functions make of black, and of a shape without
                    // half-covered parts nothing is left.
                    let [r, g, b] = through([0.0; 3]);
                    let free = rgb(filter::Color { r, g, b, a: 1.0 }, linear);
                    let alone = read[i] == Read::Alpha || hard(&items) || one_color(&items) == Some(free);
                    match ends {
                        _ if !(straight(&v.alpha) && within || hard(&items)) => return Err("feComponentTransfer".into()),
                        [0.0, by] => faded(id, items, by),
                        [by, 0.0] if alone => complement(id, region, items, free, by),
                        _ => return Err("feComponentTransfer".into()),
                    }
                }
                P::Composite(v) => match v.operator {
                    C::Over => merge(input(1), input(0)),
                    C::In => inside(id, input(0), input(1)),
                    C::Out => outside(id, input(0), input(1)),
                    // Of a shape without half-covered parts, what a blurred copy leaves of it.
                    C::Arithmetic { k1: 0.0, k2: -1.0, k3: 1.0, k4: 0.0 }
                        if hard(&input(1)) && alike(&input(0), &input(1)) =>
                    {
                        outside(id, input(1), input(0))
                    }
                    C::Arithmetic { k1: 0.0, k2: 1.0, k3: -1.0, k4: 0.0 }
                        if hard(&input(0)) && alike(&input(0), &input(1)) =>
                    {
                        outside(id, input(0), input(1))
                    }
                    o => return Err(format!("feComposite {}", o.keyword())),
                },
                P::Image(v) => {
                    let map = Affine::translate(own.origin().to_vec2()) * f.picture_map(i);
                    let before = self.refused.len();
                    let items = self.doc.nodes[v.group].children.iter().flat_map(|&c| self.node(c, to * map)).collect();
                    match self.refused.drain(before..).next() {
                        Some(inner) => return Err(inner.what),
                        None => placed(id, map, apart(id, items)),
                    }
                }
                P::Morphology(v) => return Err(format!("feMorphology {}", v.operator.keyword())),
                P::ConvolveMatrix(_) => return Err("feConvolveMatrix".into()),
                P::DiffuseLighting(_) => return Err("feDiffuseLighting".into()),
                P::SpecularLighting(_) => return Err("feSpecularLighting".into()),
                P::DisplacementMap(_) => return Err("feDisplacementMap".into()),
                P::Tile(_) => return Err("feTile".into()),
                P::Turbulence(_) if region.is_zero_area() => Vec::new(),
                P::Turbulence(v) => {
                    let [a, b, c, d, ..] = to.as_coeffs();
                    let (scale, side) = ([a.hypot(b), c.hypot(d)], self.doc.size[0].max(self.doc.size[1]));
                    let (noise, plan, soft) = noise::picture(v, linear, region, scale, side, read[i] == Read::Alpha);
                    if let Entry::Vacant(new) = self.noises.entry(noise.data.to_vec()) {
                        let before = self.noise;
                        self.noise += u64::from(plan.width) * u64::from(plan.height);
                        if self.noise > GRAINS {
                            self.limited = true;
                            return Err("noise of too many pixels".into());
                        }
                        new.insert(Noise { plan, before });
                    }
                    if let Some(by) = soft {
                        let what = format!("noise made for the file at {by:.1} times its size, and soft when drawn larger");
                        self.altered.push(Remark { what, node: id });
                    }
                    let (outline, ink) = (region.to_path(0.1), Ink::Fill(FillRule::NonZero));
                    let (place, paint) = (Affine::IDENTITY, Ground::Pixels(noise));
                    vec![Item::Draw(Draw { node: id, place, outline, ink, paint, opacity: 1.0, blend: Blend::Normal })]
                }
            };
            self.made += weight(&items);
            if self.made > MOST {
                self.limited = true;
                return Err("a filter of too many layers".into());
            }
            made.push(cut(id, items, region));
        }
        let mut items = made.pop().unwrap_or_default();
        turn(&mut items, None);
        Ok(items)
    }
}

pub(super) const BLACK: Color = Color { r: 0, g: 0, b: 0 };
const WHITE: Color = Color { r: 255, g: 255, b: 255 };

/// Whether the matrix gives one colour, whatever it is given.
fn constant(m: &[f32; 20]) -> bool {
    (0..3).all(|row| m[5 * row..5 * row + 4] == [0.0; 4])
}

/// The items without what is hidden, and without groups that hold nothing else.
pub fn seen(items: &[Item]) -> Vec<Item> {
    let one = |item: &Item| match item {
        Item::Draw(d) => {
            let mut d = d.clone();
            if let Ground::Soft(s) = &mut d.paint {
                s.content = seen(&s.content);
            }
            Some(Item::Draw(d))
        }
        Item::Group(g) => {
            let items = if g.hidden { Vec::new() } else { seen(&g.items) };
            let mask = g.mask.as_ref().map(|m| Cover { items: seen(&m.items), ..m.clone() });
            (!items.is_empty()).then(|| Item::Group(Group { items, mask, ..g.clone() }))
        }
    };
    items.iter().filter_map(one).collect()
}

fn hides(items: &[Item]) -> bool {
    items.iter().any(|item| match item {
        Item::Draw(d) => matches!(&d.paint, Ground::Soft(s) if hides(&s.content)),
        Item::Group(g) => g.hidden || hides(&g.items),
    })
}

/// The items that aren't hidden themselves.
pub(super) fn shows(items: &[Item]) -> impl Iterator<Item = &Item> {
    items.iter().filter(|i| !matches!(i, Item::Group(g) if g.hidden))
}

/// Items and points of their outlines.
fn weight(items: &[Item]) -> usize {
    let one = |item: &Item| match item {
        Item::Draw(d) => {
            let inner = match &d.paint {
                Ground::Soft(s) => weight(&s.content),
                Ground::Gradient(g) => g.stops.len(),
                _ => 0,
            };
            1 + d.outline.elements().len() + inner
        }
        Item::Group(g) => {
            let clip = g.clip.as_ref().map_or(0, |c| c.path.elements().len());
            1 + clip + weight(&g.items) + g.mask.as_ref().map_or(0, |m| weight(&m.items))
        }
    };
    items.iter().map(one).sum()
}

/// Whether something in them blends with what lies below them.
pub(super) fn blends(items: &[Item]) -> bool {
    shows(items).any(|item| match item {
        Item::Draw(d) => d.blend != Blend::Normal,
        Item::Group(g) => {
            let own = g.isolate || g.mask.is_some() || g.opacity < 1.0;
            g.blend != Blend::Normal || (!own && blends(&g.items))
        }
    })
}

/// What a filter reads is a picture of its own: what blends in it meets nothing outside.
fn apart(node: NodeId, items: Vec<Item>) -> Vec<Item> {
    if !blends(&items) {
        return items;
    }
    vec![Item::Group(Group { isolate: true, ..group(node, items) })]
}

fn image(node: NodeId, i: &Image) -> Item {
    let Image { size, media_type, pixelated, .. } = *i;
    let picture = Pixels { size, place: Affine::IDENTITY, media_type, data: Arc::clone(&i.data), pixelated, tint: None };
    let (outline, ink) = (picture.frame().to_path(0.1), Ink::Fill(FillRule::NonZero));
    let (place, paint) = (Affine::IDENTITY, Ground::Pixels(picture));
    Item::Draw(Draw { node, place, outline, ink, paint, opacity: 1.0, blend: Blend::Normal })
}

impl Pixels {
    pub fn frame(&self) -> Rect {
        Rect::new(0.0, 0.0, self.size[0], self.size[1])
    }

    /// The format has no alpha.
    pub fn opaque(&self) -> bool {
        self.media_type == "image/jpeg"
    }
}

/// A group that does nothing to its items.
fn group(node: NodeId, items: Vec<Item>) -> Group {
    let (place, blend) = (Affine::IDENTITY, Blend::Normal);
    Group { node, place, clip: None, mask: None, opacity: 1.0, blend, isolate: false, hidden: false, items }
}

/// The modes the 2D function has.
fn drawn(blend: Blend) -> bool {
    use Blend::*;
    matches!(blend, Normal | PlusLighter | Screen | Multiply | Darken | Lighten | Overlay | SoftLight)
}

fn mode(m: filter::BlendMode) -> Option<Blend> {
    use filter::BlendMode as F;
    Some(match m {
        F::Normal => Blend::Normal,
        F::Screen => Blend::Screen,
        F::Multiply => Blend::Multiply,
        F::Darken => Blend::Darken,
        F::Lighten => Blend::Lighten,
        F::Overlay => Blend::Overlay,
        F::SoftLight => Blend::SoftLight,
        _ => return None,
    })
}

/// A colour of a filter; `linear` where its numbers are of linear light.
fn rgb(c: filter::Color, linear: bool) -> Color {
    let code = |v: f32| {
        let v = f64::from(v).clamp(0.0, 1.0);
        let v = match linear {
            false => v,
            true if v <= 0.0031308 => v * 12.92,
            true => 1.055 * v.powf(1.0 / 2.4) - 0.055,
        };
        (v * 255.0).round() as u8
    };
    Color { r: code(c.r), g: code(c.g), b: code(c.b) }
}

fn flood(node: NodeId, region: Rect, color: filter::Color, opacity: f32) -> Vec<Item> {
    let opacity = f64::from(color.a * opacity);
    let (place, blend, paint) = (Affine::IDENTITY, Blend::Normal, Ground::Color(rgb(color, false)));
    let (outline, ink) = (region.to_path(0.1), Ink::Fill(FillRule::NonZero));
    let draw = Item::Draw(Draw { node, place, outline, ink, paint, opacity, blend });
    if opacity > 0.0 { vec![draw] } else { Vec::new() }
}

/// What of a rectangle the items leave free, in one colour. It is kept as a picture until the filter is done:
/// [`turn`] has the reason.
fn complement(node: NodeId, region: Rect, items: Vec<Item>, color: Color, by: f64) -> Vec<Item> {
    if region.is_zero_area() || items.is_empty() {
        let [r, g, b] = [color.r, color.g, color.b].map(|v| f32::from(v) / 255.0);
        return flood(node, region, filter::Color { r, g, b, a: 1.0 }, if region.is_zero_area() { 0.0 } else { by as f32 });
    }
    let soft = Soft { content: items, sigma: [0.0; 2], linear_light: false, tint: Some(color), inverse: true };
    faded(node, shown(node, Affine::IDENTITY, region, soft), by)
}

/// The blur of what a shape leaves free is what its blur leaves free, but for the edges of the filter's region.
/// Where those don't show, the second is drawn: a picture as large as the shape, not as the region.
fn turn(items: &mut [Item], seen: Option<Rect>) {
    let within = |all: Option<Rect>, r: Rect| all.map_or(Some(r), |all| common(all, r));
    'items: for item in items {
        let place = match item {
            Item::Draw(d) => d.place,
            Item::Group(g) => g.place,
        };
        if place.determinant() == 0.0 {
            continue;
        }
        let mut seen = seen.map(|r| place.inverse().transform_rect_bbox(r));
        match item {
            Item::Group(g) => {
                let masked = g.mask.as_ref().map(|m| extent(&m.items).unwrap_or_default());
                for r in [g.clip.as_ref().map(|c| c.path.bounding_box()), masked].into_iter().flatten() {
                    let Some(both) = within(seen, r) else { continue 'items };
                    seen = Some(both);
                }
                turn(&mut g.items, seen);
                g.mask.iter_mut().for_each(|m| turn(&mut m.items, seen));
            }
            Item::Draw(d) => {
                let own = d.extent().and_then(|r| within(seen, r));
                let (Ground::Soft(s), Some(seen)) = (&mut d.paint, own) else { continue };
                let reach = seen.inflate(REACH * s.sigma[0], REACH * s.sigma[1]);
                turn(&mut s.content, Some(reach));
                let [Item::Draw(free)] = &mut s.content[..] else { continue };
                let region = free.outline.bounding_box();
                let plain = free.place == Affine::IDENTITY && free.opacity == 1.0 && free.outline == region.to_path(0.1);
                let Ground::Soft(shape) = &mut free.paint else { continue };
                let turned = shape.inverse && shape.sigma == [0.0; 2] && !s.inverse && s.tint.is_some();
                if plain && turned && holds(region, reach) {
                    s.content = std::mem::take(&mut shape.content);
                    s.inverse = true;
                }
            }
        }
    }
}

/// The items, all moved by one map. Its group is what [`blurred`] looks through.
fn placed(node: NodeId, map: Affine, items: Vec<Item>) -> Vec<Item> {
    if items.is_empty() || map == Affine::IDENTITY {
        return items;
    }
    let (map, items) = match unplaced(&items) {
        Some((first, items)) => (map * first, items.to_vec()),
        None => (map, items),
    };
    vec![Item::Group(Group { place: map, ..group(node, items) })]
}

/// The map and the items of a group that only maps.
pub(super) fn unplaced(items: &[Item]) -> Option<(Affine, &[Item])> {
    let [Item::Group(g)] = items else { return None };
    let plain = g.clip.is_none() && g.mask.is_none() && g.opacity == 1.0 && g.blend == Blend::Normal && !g.isolate && !g.hidden;
    plain.then_some((g.place, &g.items))
}

fn faded(node: NodeId, mut items: Vec<Item>, by: f64) -> Vec<Item> {
    if by <= 0.0 {
        return Vec::new();
    }
    let map = unplaced(&items).map(|(map, _)| map);
    match &mut items[..] {
        [] => {}
        _ if by == 1.0 => {}
        // One draw that is only moved stays that.
        [Item::Group(g)] if map.is_some() && matches!(g.items[..], [Item::Draw(_)]) => {
            g.items = faded(node, std::mem::take(&mut g.items), by);
        }
        [Item::Draw(d)] => d.opacity *= by,
        [Item::Group(g)] => g.opacity *= by,
        _ => return vec![Item::Group(Group { opacity: by, ..group(node, items) })],
    }
    items
}

/// The items' alpha in one colour. `full` makes everything they touch opaque.
pub(super) fn recolored(items: &[Item], color: Color, full: bool) -> Vec<Item> {
    let one = |item: &Item| match item {
        Item::Draw(d) => {
            let mut d = Draw { blend: Blend::Normal, ..d.clone() };
            d.paint = match d.paint {
                Ground::Color(_) => Ground::Color(color),
                Ground::Gradient(mut g) => {
                    if full {
                        g.stops = hardened(&g.stops, d.opacity);
                    }
                    g.stops.iter_mut().for_each(|s| s.color = color);
                    let opaque = g.stops.iter().all(|s| s.opacity == 1.0) && g.covers();
                    if opaque { Ground::Color(color) } else { Ground::Gradient(g) }
                }
                Ground::Pixels(p) if p.opaque() => Ground::Color(color),
                Ground::Pixels(p) => Ground::Pixels(Pixels { tint: Some(color), ..p }),
                Ground::Soft(s) => Ground::Soft(Soft { tint: Some(color), ..s }),
            };
            if full {
                d.opacity = 1.0;
            }
            Item::Draw(d)
        }
        Item::Group(g) => Item::Group(Group {
            blend: Blend::Normal,
            isolate: false,
            opacity: if full { 1.0 } else { g.opacity },
            items: recolored(&g.items, color, full),
            ..g.clone()
        }),
    };
    items.iter().map(one).collect()
}

/// A ramp that is opaque where this one, faded by `opacity`, shows at all, and clear where it doesn't.
fn hardened(stops: &[Stop], opacity: f64) -> Ramp {
    const SEEN: f64 = 0.5 / 127.0;
    let hard = |s: Stop| Stop { opacity: if s.opacity * opacity > SEEN { 1.0 } else { 0.0 }, ..s };
    let mut ramp: Ramp = stops.first().map(|&s| hard(s)).into_iter().collect();
    for w in stops.windows(2) {
        let (a, b) = (hard(w[0]), hard(w[1]));
        if a.opacity != b.opacity {
            let at = (SEEN / opacity - w[0].opacity) / (w[1].opacity - w[0].opacity);
            let offset = a.offset + (b.offset - a.offset) * at;
            ramp.extend([Stop { offset, ..a }, Stop { offset, ..b }]);
        }
        ramp.push(b);
    }
    ramp
}

impl Ramped {
    /// It has a colour everywhere.
    pub fn covers(&self) -> bool {
        match self.ends {
            Ends::Linear(a, b) => a != b,
            Ends::Radial { center, radius, focus, focus_radius } => center.distance(focus) + focus_radius < radius,
        }
    }
}

/// The colour all of the items have.
fn one_color(items: &[Item]) -> Option<Color> {
    let mut colors = shows(items).map(|item| match item {
        Item::Draw(d) if d.blend == Blend::Normal => match &d.paint {
            Ground::Color(c) => Some(*c),
            Ground::Gradient(g) => {
                let c = g.stops[0].color;
                g.stops.iter().all(|s| s.color == c).then_some(c)
            }
            Ground::Pixels(p) => p.tint,
            Ground::Soft(s) => s.tint,
        },
        Item::Group(g) if g.blend == Blend::Normal => one_color(&g.items),
        _ => None,
    });
    let first = colors.next()??;
    colors.all(|c| c == Some(first)).then_some(first)
}

/// Whether a gradient of several colours is in them.
fn ramps(items: &[Item]) -> bool {
    shows(items).any(|item| match item {
        Item::Draw(d) => match &d.paint {
            Ground::Gradient(g) => g.stops.iter().any(|s| s.color != g.stops[0].color),
            Ground::Soft(s) => s.tint.is_none() && ramps(&s.content),
            _ => false,
        },
        Item::Group(g) => ramps(&g.items),
    })
}

/// Opaque or clear at every point.
fn hard(items: &[Item]) -> bool {
    shows(items).all(|item| match item {
        Item::Draw(d) => {
            let paint = match &d.paint {
                Ground::Color(_) => true,
                Ground::Gradient(g) => {
                    let steps = |w: &[Stop]| w[0].opacity == w[1].opacity || w[0].offset == w[1].offset;
                    g.stops.iter().all(|s| matches!(s.opacity, 0.0 | 1.0)) && g.stops.windows(2).all(steps)
                }
                Ground::Pixels(p) => p.opaque(),
                Ground::Soft(_) => false,
            };
            paint && d.opacity == 1.0
        }
        Item::Group(g) => g.opacity == 1.0 && g.mask.is_none() && hard(&g.items),
    })
}

/// Opaque wherever they are.
fn solid(items: &[Item]) -> bool {
    shows(items).all(|item| match item {
        Item::Draw(d) => {
            let covers = match &d.paint {
                Ground::Color(_) => true,
                Ground::Pixels(p) => p.opaque(),
                _ => false,
            };
            covers && d.opacity == 1.0
        }
        Item::Group(g) => g.opacity == 1.0 && g.mask.is_none() && solid(&g.items),
    })
}

/// How many blurred pictures lie in one another.
fn depth(items: &[Item]) -> usize {
    let one = |item: &Item| match item {
        Item::Draw(d) => match &d.paint {
            Ground::Soft(s) => usize::from(s.sigma != [0.0; 2]) + depth(&s.content),
            _ => 0,
        },
        Item::Group(g) => depth(&g.items).max(g.mask.as_ref().map_or(0, |m| depth(&m.items))),
    };
    shows(items).map(one).max().unwrap_or(0)
}

/// Whether something in them has an alpha that only its pixels know.
fn graded(items: &[Item]) -> bool {
    shows(items).any(|item| match item {
        Item::Draw(d) => match &d.paint {
            Ground::Pixels(p) => !p.opaque(),
            p => matches!(p, Ground::Soft(_)),
        },
        Item::Group(g) => graded(&g.items) || g.mask.as_ref().is_some_and(|m| !m.alpha || !hard(&m.items)),
    })
}

impl Draw {
    /// A box around what it paints, in its own space.
    fn extent(&self) -> Option<Rect> {
        let widest = |widths: &Option<Widths>| widths.iter().flat_map(|w| w.iter()).fold(1.0f32, |a, &b| a.max(b));
        let more = match &self.ink {
            Ink::Fill(_) => 0.0,
            Ink::Stroke { width, join: Join::Miter(limit), widths, .. } => width * f64::from(widest(widths)) / 2.0 * limit.max(2f64.sqrt()),
            Ink::Stroke { width, widths, .. } => width * f64::from(widest(widths)) / 2.0 * 2f64.sqrt(),
        };
        (!self.outline.is_empty()).then(|| self.outline.bounding_box().inflate(more, more))
    }
}

/// A box around everything the items paint.
pub(super) fn extent(items: &[Item]) -> Option<Rect> {
    let one = |item: &Item| match item {
        Item::Draw(d) => d.extent().map(|r| d.place.transform_rect_bbox(r)),
        Item::Group(g) => {
            let mut all = extent(&g.items)?;
            if let Some(clip) = &g.clip {
                all = common(all, clip.path.bounding_box())?;
            }
            Some(g.place.transform_rect_bbox(all))
        }
    };
    shows(items).filter_map(one).reduce(|a, b| a.union(b))
}

fn common(a: Rect, b: Rect) -> Option<Rect> {
    let r = Rect::new(a.x0.max(b.x0), a.y0.max(b.y0), a.x1.min(b.x1), a.y1.min(b.y1));
    (r.x1 > r.x0 && r.y1 > r.y0).then_some(r)
}

/// Whether `a` holds all of `b`, but for what a file's rounded numbers leave out.
pub(super) fn holds(a: Rect, b: Rect) -> bool {
    let little = 1e-4 * b.width().max(b.height());
    let a = a.inflate(little, little);
    a.x0 <= b.x0 && a.y0 <= b.y0 && a.x1 >= b.x1 && a.y1 >= b.y1
}

/// What of the items lies in a rectangle.
fn cut(node: NodeId, mut items: Vec<Item>, region: Rect) -> Vec<Item> {
    let Some(all) = extent(&items) else { return Vec::new() };
    if holds(region, all) {
        return items;
    }
    let Some(left) = common(all, region) else { return Vec::new() };
    // A blurred picture's rectangle only gets smaller.
    let map = unplaced(&items).map(|(map, _)| map);
    let inner = match (map, &mut items[..]) {
        (Some(_), [Item::Group(g)]) => &mut g.items[..],
        (_, items) => items,
    };
    if let [Item::Draw(Draw { place, outline, paint: Ground::Soft(_), .. })] = inner {
        if let Some(by) = moved(map.unwrap_or_default() * *place).filter(|_| *outline == outline.bounding_box().to_path(0.1)) {
            *outline = (left - by).to_path(0.1);
            return items;
        }
    }
    let clip = Some(Region::new(region.to_path(0.1), FillRule::NonZero));
    vec![Item::Group(Group { clip, ..group(node, items) })]
}

/// How far a map that only moves does.
pub(super) fn moved(map: Affine) -> Option<Vec2> {
    (map.with_translation(Vec2::ZERO) == Affine::IDENTITY).then_some(map.translation())
}

/// The draw that shows a picture in a rectangle of `place`'s space.
fn shown(node: NodeId, place: Affine, region: Rect, soft: Soft) -> Vec<Item> {
    let (outline, ink) = (region.to_path(0.1), Ink::Fill(FillRule::NonZero));
    let (paint, opacity, blend) = (Ground::Soft(soft), 1.0, Blend::Normal);
    vec![Item::Draw(Draw { node, place, outline, ink, paint, opacity, blend })]
}

/// A single blurred picture, moved at most, that nothing cuts short, or not where `seen` lies.
fn whole(items: &[Item], seen: Option<Rect>) -> Option<(Vec2, &Draw, &Soft)> {
    let [Item::Draw(d)] = items else { return None };
    let (Ground::Soft(s), Some(by)) = (&d.paint, moved(d.place)) else { return None };
    let content = extent(&s.content)?;
    let all = content.inflate(3.0 * s.sigma[0], 3.0 * s.sigma[1]);
    let all = seen.map_or(Some(all), |seen| common(all, seen - by));
    let shown = d.outline.bounding_box();
    let short = all.is_some_and(|all| !holds(shown, all)) || d.outline != shown.to_path(0.1);
    (!s.inverse && d.blend == Blend::Normal && !short).then_some((by, d, s))
}

fn blurred(node: NodeId, items: Vec<Item>, sigma: [f32; 2], linear_light: bool) -> Result<Vec<Item>, Refused> {
    let sigma = sigma.map(|s| f64::from(s).max(0.0));
    if items.is_empty() || sigma == [0.0; 2] {
        return Ok(items);
    }
    // One blur after another is one wider blur.
    if let Some((by, d, s)) = whole(&items, None).filter(|(_, _, s)| s.tint.is_some() || s.linear_light == linear_light) {
        let sigma = [0, 1].map(|i| s.sigma[i].hypot(sigma[i]));
        let all = extent(&s.content).unwrap_or_default().inflate(REACH * sigma[0], REACH * sigma[1]);
        let made = shown(node, Affine::translate(by), all, Soft { sigma, ..s.clone() });
        return Ok(faded(node, made, d.opacity));
    }
    // The blur of what is moved is the blur, moved: many shadows share one picture.
    let (place, content) = match unplaced(&items) {
        Some((map, inner)) if moved(map).is_some() => (map, inner.to_vec()),
        _ => (Affine::IDENTITY, items),
    };
    if depth(&content) >= DEEPEST {
        return Err("a blur of a blur of a blur".into());
    }
    let Some(all) = extent(&content) else { return Ok(Vec::new()) };
    let all = all.inflate(REACH * sigma[0], REACH * sigma[1]);
    // So do shadows of any colour and strength.
    let tint = one_color(&content);
    let mut content = if tint.is_some() { recolored(&content, BLACK, false) } else { content };
    let opacity = match &mut content[..] {
        [Item::Draw(Draw { opacity, .. }) | Item::Group(Group { opacity, .. })] => std::mem::replace(opacity, 1.0),
        _ => 1.0,
    };
    if let Some((Affine::IDENTITY, inner)) = unplaced(&content) {
        content = inner.to_vec();
    }
    Ok(faded(node, shown(node, place, all, Soft { content, sigma, linear_light, tint, inverse: false }), opacity))
}

/// A colour matrix whose alpha needs the alpha alone, and whether the result is only near. One applied to a stack
/// of layers is one applied to each, since a layer's share of a pixel is a matter of alpha, as long as the layers mix
/// in the matrix's own light and no colour is cut off at full strength.
fn tinted(node: NodeId, items: Vec<Item>, matrix: &filter::ColorMatrix, linear: bool) -> Option<(Vec<Item>, bool)> {
    use filter::ColorMatrix as M;
    let turn = |keep: [f32; 9], cos: [f32; 9], sin: [f32; 9], degrees: f32| {
        let (s, c) = degrees.to_radians().sin_cos();
        let mut m = M::IDENTITY;
        (0..9).for_each(|i| m[i / 3 * 5 + i % 3] = keep[i] + c * cos[i] + s * sin[i]);
        m
    };
    const LUMA: [f32; 9] = [0.213, 0.715, 0.072, 0.213, 0.715, 0.072, 0.213, 0.715, 0.072];
    const REST: [f32; 9] = [0.787, -0.715, -0.072, -0.213, 0.285, -0.072, -0.213, -0.715, 0.928];
    const TURN: [f32; 9] = [-0.213, -0.715, 0.928, 0.143, 0.140, -0.283, -0.787, 0.715, 0.072];
    let m = match matrix {
        M::Matrix(m) => *m,
        M::Saturate(s) => turn(LUMA, REST.map(|v| v * s), [0.0; 9], 0.0),
        M::HueRotate(by) => turn(LUMA, REST, TURN, *by),
        M::LuminanceToAlpha => return None,
    };
    if m == M::IDENTITY || matches!(matrix, M::Saturate(1.0) | M::HueRotate(0.0)) {
        return Some((items, false));
    }
    if m[15..18] != [0.0; 3] || m[19] != 0.0 {
        return None;
    }
    let (items, near) = if constant(&m) {
        let color = rgb(filter::Color { r: m[4], g: m[9], b: m[14], a: 1.0 }, linear);
        // What drawing programs write to get a shape without its soft edges and its opacity.
        if m[18] >= 100.0 {
            return Some((recolored(&items, color, true), false));
        }
        (recolored(&items, color, false), false)
    } else {
        if [m[3], m[8], m[13]] != [0.0; 3] {
            return None;
        }
        let of = |v: [f32; 3], row: usize| (0..3).map(|i| m[5 * row + i] * v[i]).sum::<f32>() + m[5 * row + 4];
        repainted(items, &|c| [0, 1, 2].map(|row| of(c, row)), linear, true)?
    };
    (m[18] <= 1.0).then(|| (faded(node, items, m[18].into()), near))
}

/// The colour of a matrix that turns the alpha round and gives everything one colour, and its strength.
fn turned(matrix: &filter::ColorMatrix, linear: bool) -> Option<(Color, f64)> {
    let filter::ColorMatrix::Matrix(m) = matrix else { return None };
    let round = m[15..18] == [0.0; 3] && m[18] == -m[19] && m[19] > 0.0 && m[19] <= 1.0;
    let color = rgb(filter::Color { r: m[4], g: m[9], b: m[14], a: 1.0 }, linear);
    (round && constant(m)).then_some((color, m[19].into()))
}

/// The items with every colour put through `f`, in linear light or encoded values, and whether that is only near, as it
/// is where colours mix and `f` is no line.
fn repainted(
    mut items: Vec<Item>,
    f: &impl Fn([f32; 3]) -> [f32; 3],
    linear: bool,
    line: bool,
) -> Option<(Vec<Item>, bool)> {
    let cut_off = std::cell::Cell::new(!line);
    let through = |c: Color| {
        let [r, g, b] = f([c.r, c.g, c.b].map(|v| light(v, linear)));
        let over = [r, g, b].iter().any(|v| !(-0.01..=1.01).contains(v));
        cut_off.set(cut_off.get() || over);
        rgb(filter::Color { r, g, b, a: 1.0 }, linear)
    };
    if !mapped(&mut items, &through) {
        return None;
    }
    // Layers mix in encoded values, a blurred picture in its own light.
    let near = !hard(&items) && mixes(&items, &|light| cut_off.get() || light != linear);
    Some((items, near))
}

fn straight(f: &filter::TransferFunction) -> bool {
    use filter::TransferFunction as T;
    match f {
        T::Table(t) => t.len() <= 2,
        T::Discrete(t) => t.len() <= 1,
        T::Gamma { exponent, .. } => *exponent == 1.0,
        T::Identity | T::Linear { .. } => true,
    }
}

/// A function of `feComponentTransfer`.
fn transferred(f: &filter::TransferFunction, v: f32) -> f32 {
    use filter::TransferFunction as T;
    match f {
        T::Identity => v,
        T::Table(t) | T::Discrete(t) if t.is_empty() => v,
        T::Table(t) => {
            let last = t.len() - 1;
            let at = v * last as f32;
            let from = (at as usize).min(last);
            t[from] + (at - from as f32) * (t[(from + 1).min(last)] - t[from])
        }
        T::Discrete(t) => t[((v * t.len() as f32) as usize).min(t.len() - 1)],
        T::Linear { slope, intercept } => slope * v + intercept,
        T::Gamma { amplitude, exponent, offset } => amplitude * v.powf(*exponent) + offset,
    }
}

/// Whether colours mix in the items in a light that `wrong` names (true: linear).
fn mixes(items: &[Item], wrong: &impl Fn(bool) -> bool) -> bool {
    let soft = |item: &Item| match item {
        Item::Draw(d) => match &d.paint {
            Ground::Soft(s) if s.tint.is_none() => wrong(s.linear_light) || mixes(&s.content, wrong),
            _ => false,
        },
        Item::Group(g) => mixes(&g.items, wrong),
    };
    (shows(items).nth(1).is_some() && wrong(false)) || shows(items).any(soft)
}

/// The number of an sRGB code, or that of its light.
fn light(code: u8, linear: bool) -> f32 {
    let v = f32::from(code) / 255.0;
    match linear {
        false => v,
        true if v <= 0.04045 => v / 12.92,
        true => ((v + 0.055) / 1.055).powf(2.4),
    }
}

/// Puts every colour of the items through `f`. False where something in them blends, and the colours don't add.
fn mapped(items: &mut [Item], f: &impl Fn(Color) -> Color) -> bool {
    items.iter_mut().all(|item| match item {
        Item::Group(g) => g.blend == Blend::Normal && mapped(&mut g.items, f),
        Item::Draw(d) => {
            match &mut d.paint {
                Ground::Color(c) => *c = f(*c),
                Ground::Pixels(Pixels { tint: Some(c), .. }) => *c = f(*c),
                Ground::Pixels(_) => return false,
                Ground::Soft(Soft { tint: Some(c), .. }) => *c = f(*c),
                Ground::Soft(s) => return d.blend == Blend::Normal && mapped(&mut s.content, f),
                Ground::Gradient(g) => g.stops = finer(&g.stops).map(|s| Stop { color: f(s.color), ..s }).collect(),
            }
            d.blend == Blend::Normal
        }
    })
}

/// The same ramp with stops between its stops, which a map of colours that is no line needs.
fn finer(stops: &[Stop]) -> impl Iterator<Item = Stop> {
    const PARTS: u32 = 16;
    let between = |a: Stop, b: Stop| {
        let parts = if a.offset < b.offset && a.color != b.color { PARTS } else { 1 };
        (0..parts).map(move |i| {
            let t = f64::from(i) / f64::from(parts);
            let mix = |p: f64, q: f64| p + (q - p) * t;
            let code = |p: u8, q: u8| mix(p.into(), q.into()).round() as u8;
            let color = Color { r: code(a.color.r, b.color.r), g: code(a.color.g, b.color.g), b: code(a.color.b, b.color.b) };
            Stop { offset: mix(a.offset, b.offset), color, opacity: mix(a.opacity, b.opacity) }
        })
    };
    let pairs: Vec<Stop> = stops.windows(2).flat_map(|w| between(w[0], w[1])).collect();
    pairs.into_iter().chain(stops.last().copied())
}

/// `items` where `by` is.
fn inside(node: NodeId, items: Vec<Item>, by: Vec<Item>) -> Vec<Item> {
    let Some(all) = extent(&by) else { return Vec::new() };
    if let [Item::Draw(d)] = &items[..] {
        // A flood over all of it colours it.
        if let (Ground::Color(c), Ink::Fill(_), Some(_)) = (&d.paint, &d.ink, moved(d.place)) {
            let r = d.outline.bounding_box();
            if d.outline == r.to_path(0.1) && holds(r + d.place.translation(), all) {
                return faded(node, recolored(&by, *c, false), d.opacity);
            }
        }
        // A shape in one colour through a paint over all of it has that paint, in its colour.
        if let ([Item::Draw(over)], Ground::Color(c), &Ink::Fill(rule)) = (&by[..], &d.paint, &d.ink) {
            let paint = recolored(std::slice::from_ref(&Item::Draw(over.clone())), *c, false);
            let [Item::Draw(over)] = &paint[..] else { unreachable!("a draw stays one") };
            if let Some(made) = through(over, d.place * d.outline.clone(), rule, d.opacity) {
                return vec![made];
            }
        }
    }
    // And a paint inside shapes is the same.
    let (map, inner) = unplaced(&items).unwrap_or((Affine::IDENTITY, &items));
    if let ([Item::Draw(over)], Some(_)) = (inner, moved(map)) {
        let over = Draw { place: map * over.place, ..over.clone() };
        let shape = match &by[..] {
            [Item::Draw(Draw { place, outline, ink: Ink::Fill(rule), paint: Ground::Color(_), opacity, .. })] => {
                Some((*place * outline.clone(), *rule, *opacity))
            }
            _ if solid(&by) => silhouette(&by).map(|r| (r.path, r.rule, 1.0)),
            _ => None,
        };
        if let Some(made) = shape.and_then(|(shape, rule, opacity)| through(&over, shape, rule, opacity)) {
            return vec![made];
        }
    }
    masked(node, items, by)
}

/// A shape with the paint of a rectangle that holds all of it.
fn through(over: &Draw, shape: BezPath, rule: FillRule, opacity: f64) -> Option<Item> {
    let (r, by) = (over.outline.bounding_box(), moved(over.place)?);
    let whole = over.outline == r.to_path(0.1) && matches!(over.ink, Ink::Fill(_)) && over.blend == Blend::Normal;
    (whole && holds(r + by, shape.bounding_box())).then(|| {
        let (outline, ink) = (Affine::translate(-by) * shape, Ink::Fill(rule));
        Item::Draw(Draw { outline, ink, opacity: over.opacity * opacity, ..over.clone() })
    })
}

fn masked(node: NodeId, items: Vec<Item>, by: Vec<Item>) -> Vec<Item> {
    if items.is_empty() || by.is_empty() {
        return Vec::new();
    }
    let mask = Some(Cover { items: by, alpha: true, linear_light: false });
    vec![Item::Group(Group { mask, ..group(node, items) })]
}

/// The one region that solid items cover, while nothing in them moves.
fn silhouette(items: &[Item]) -> Option<Region> {
    let one = |item: &Item| match item {
        Item::Draw(d) => {
            let region = match &d.ink {
                &Ink::Fill(rule) => Region::new(d.outline.clone(), rule),
                Ink::Stroke { widths: Some(_), .. } => return None,
                &Ink::Stroke { width, cap, join, widths: None } => {
                    let size = d.outline.bounding_box();
                    let fine = 1e-4 * size.width().max(size.height()).max(width);
                    let outline = kurbo::stroke(&d.outline, &style(width, cap, join), &Default::default(), fine);
                    Region::new(outline, FillRule::NonZero)
                }
            };
            Some(Region::new(d.place * region.path, region.rule))
        }
        Item::Group(g) => {
            let mut region = silhouette(&g.items)?;
            if let Some(clip) = &g.clip {
                region = combine(Op::Intersect, &[region, clip.clone()]).ok()?.region();
            }
            Some(Region::new(g.place * region.path, region.rule))
        }
    };
    let mut all = shows(items).map(one).collect::<Option<Vec<_>>>()?;
    match all.len() {
        1 => all.pop(),
        _ => Some(combine(Op::Union, &all).ok()?.region()),
    }
}

/// What of a tile's items lies in the tile, as fills placed by nothing, where all are shapes in one colour each that only
/// lie over one another.
fn plain(items: &[Item], map: Affine, opacity: f64, tile: Rect) -> Option<Vec<Draw>> {
    let mut out = Vec::new();
    for item in shows(items) {
        match item {
            Item::Draw(d) if matches!(d.paint, Ground::Color(_)) && d.blend == Blend::Normal => {
                let whole = Draw { place: map * d.place, ..d.clone() };
                let mut region = silhouette(&[Item::Draw(whole)])?;
                if !holds(tile, region.path.bounding_box()) {
                    let frame = Region::new(tile.to_path(0.1), FillRule::NonZero);
                    region = combine(Op::Intersect, &[region, frame]).ok()?.region();
                }
                let (place, ink, opacity) = (Affine::IDENTITY, Ink::Fill(region.rule), opacity * d.opacity);
                out.extend((!region.path.is_empty()).then(|| Draw { place, ink, opacity, outline: region.path, ..d.clone() }));
            }
            Item::Draw(_) => return None,
            // The tile's own border, by which the pieces are cut here.
            Item::Group(g) if g.clip.as_ref().is_none_or(|c| map * g.place == Affine::IDENTITY && c.path == tile.to_path(0.1)) => {
                let alone = g.opacity == 1.0 || matches!(g.items[..], [Item::Draw(_)]);
                if g.mask.is_some() || g.blend != Blend::Normal || !alone {
                    return None;
                }
                out.extend(plain(&g.items, map * g.place, opacity * g.opacity, tile)?);
            }
            Item::Group(_) => return None,
        }
    }
    Some(out)
}

/// `items` where `by` is not.
fn outside(node: NodeId, items: Vec<Item>, by: Vec<Item>) -> Vec<Item> {
    let Some(all) = extent(&items) else { return items };
    if by.is_empty() {
        return items;
    }
    // A clip costs less than a mask.
    if solid(&by) {
        let frame = Region::new(all.to_path(0.1), FillRule::NonZero);
        let rest = silhouette(&by).and_then(|r| combine(Op::Subtract, &[frame, r]).ok());
        if let Some(rest) = rest {
            let clip = Some(rest.region());
            return if rest.is_empty() { Vec::new() } else { vec![Item::Group(Group { clip, ..group(node, items) })] };
        }
    }
    let (by, soft) = match whole(&by, Some(all)) {
        Some((by, d, s)) if d.opacity == 1.0 => (by, Soft { inverse: true, tint: Some(WHITE), ..s.clone() }),
        _ => {
            let soft = Soft { content: by, sigma: [0.0; 2], linear_light: false, tint: Some(WHITE), inverse: true };
            (Vec2::ZERO, soft)
        }
    };
    // Shapes in one colour are drawn again with that paint; anything else is masked with it.
    let shape = match &items[..] {
        [Item::Draw(Draw { place, outline, ink: Ink::Fill(rule), paint: Ground::Color(c), opacity, .. })] => {
            Some((*place * outline.clone(), *rule, *c, *opacity))
        }
        _ => one_color(&items).filter(|_| solid(&items)).and_then(|c| {
            let region = silhouette(&items)?;
            Some((region.path, region.rule, c, 1.0))
        }),
    };
    if let Some((outline, rule, color, opacity)) = shape {
        let outline = Affine::translate(-by) * outline;
        let (place, paint) = (Affine::translate(by), Ground::Soft(Soft { tint: Some(color), ..soft }));
        let blend = Blend::Normal;
        return vec![Item::Draw(Draw { node, place, outline, ink: Ink::Fill(rule), paint, opacity, blend })];
    }
    let rest = shown(node, Affine::translate(by), all - by, soft);
    masked(node, items, rest)
}

/// Whether a map keeps every shape's proportions.
pub(super) fn even(m: Affine) -> bool {
    let [a, b, c, d, ..] = m.as_coeffs();
    let little = 1e-6 * a.hypot(b);
    let same = |p: f64, q: f64| (p - q).abs() <= little;
    (same(a, d) && same(b, -c)) || (same(a, -d) && same(b, c))
}

fn style(width: f64, cap: Cap, join: Join) -> kurbo::Stroke {
    let cap = match cap {
        Cap::Butt => kurbo::Cap::Butt,
        Cap::Round => kurbo::Cap::Round,
        Cap::Square => kurbo::Cap::Square,
    };
    let (join, limit) = match join {
        Join::Miter(limit) | Join::MiterClip(limit) => (kurbo::Join::Miter, limit),
        Join::Round => (kurbo::Join::Round, 4.0),
        Join::Bevel => (kurbo::Join::Bevel, 4.0),
    };
    kurbo::Stroke::new(width).with_caps(cap).with_join(join).with_miter_limit(limit)
}

/// The way a segment of some length leaves its start.
fn leaves(s: PathSeg) -> Vec2 {
    let points = s.to_cubic();
    [points.p1, points.p2, points.p3].into_iter().find(|p| *p != points.p0).map_or(Vec2::ZERO, |p| p - points.p0)
}

/// Whether the renderer would draw some end of the path otherwise: it joins an open one whose ends meet, and draws none
/// that has no length.
fn seamed(path: &BezPath, s: &Stroke) -> bool {
    let differ = |out: Vec2, back: Vec2| {
        let turned = out.cross(back).abs() > 1e-3 * out.hypot() * back.hypot() || out.dot(back) < 0.0;
        turned && (s.cap, s.join) != (Cap::Round, Join::Round)
    };
    let open = |part: BezPath| {
        let segments: Vec<PathSeg> = part.segments().filter(|s| s.arclen(1e-3) > 0.0).collect();
        match (&segments[..], part.elements().last()) {
            (_, Some(PathEl::ClosePath)) => false,
            ([], _) => s.cap == Cap::Square && part.elements().len() > 1,
            ([first, ..], _) => {
                let last = segments.last().unwrap_or(first);
                first.start() == last.end() && differ(leaves(*first), -leaves(last.reverse()))
            }
        }
    };
    let mut parts: Vec<BezPath> = Vec::new();
    for &el in path.elements() {
        match (el, parts.last_mut()) {
            (PathEl::MoveTo(_), _) | (_, None) => parts.push(BezPath::from_vec(vec![el])),
            (_, Some(part)) => part.push(el),
        }
    }
    parts.into_iter().any(open)
}

/// What is drawn of a stroke: the path itself, or the outline of its stroke to fill.
pub(super) fn stroked(path: &BezPath, s: &Stroke, to: Affine) -> (BezPath, Ink) {
    if even(to) && s.dash.is_empty() && !matches!(s.join, Join::MiterClip(_)) && !seamed(path, s) {
        return (path.clone(), Ink::Stroke { width: s.width, cap: s.cap, join: s.join, widths: s.widths.clone() });
    }
    let mut style = style(s.width, s.cap, s.join);
    if !s.dash.is_empty() {
        style = style.with_dashes(s.dash_offset, s.dash.iter().copied());
    }
    let [a, b, c, d, ..] = to.as_coeffs();
    let fine = 0.01 / a.hypot(b).max(c.hypot(d));
    (kurbo::stroke(path, &style, &Default::default(), fine), Ink::Fill(FillRule::NonZero))
}
