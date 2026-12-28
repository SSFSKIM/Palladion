//! A lowered picture as the nodes of a scene package (`cpp/ir/schema/package.fbs`).
//!
//! The tree stays, so a part is found by its id and moves about its own origin. The picture's own units and its
//! downward y stay behind: all is in the scene's units, y up, about the picture's centre. A node has a move, a turn
//! and a scale; what else a map does is handed down and ends in the points of paths and the places of paints.
//! A node that scales scales its strokes with it (StrokeScale), so a stroke's width is that of its own space.
use std::collections::{HashMap, HashSet};
use std::hash::{DefaultHasher, Hasher as _};
use std::sync::Arc;

use kurbo::{Affine, BezPath, PathEl, Point, Rect, Shape as _, Vec2};

use super::document::*;
use super::lower::*;
use super::pixels::decode;
use super::wire::{self, Table, Val};
use crate::shape::{FillRule, Region};

/// The scene that shows a picture by itself.
#[derive(Clone, Copy, PartialEq, Debug)]
pub struct Stage {
    /// In the scene's units. The picture is as large as fits.
    pub frame: [f64; 2],
    pub background: Color,
    pub frames: u32,
    /// Frames in a second.
    pub rate: u32,
}

/// An index into the nodes, or into the definitions, which follow them.
pub(super) type At = usize;

pub(super) struct Made {
    pub parent: Option<At>,
    pub key: Option<String>,
    pub type_name: String,
    pub label: Option<String>,
    /// The node of the document it has its name from.
    pub of: Option<NodeId>,
    pub part: &'static str,
    pub kind: Is,
    pub isolate: bool,
    pub blend: Blend,
    pub alpha: bool,
    pub properties: Vec<(&'static str, Vec<f64>)>,
}

#[derive(Clone, PartialEq, Debug)]
pub(super) enum Is {
    Group,
    Path(Form),
    StopList,
    Stop,
    /// A gradient of this list, its ends and whether they are circles'.
    Gradient { stops: At, circles: bool, spread: Spread, linear: bool },
    Soft { source: At, tinted: bool, inverse: bool, linear: bool },
    Image { data: u32, pixelated: bool, tinted: bool },
}

#[derive(Clone, PartialEq, Debug, Default)]
pub(super) struct Form {
    /// Absent for a whole blurred picture.
    pub outline: Option<u32>,
    pub even_odd: bool,
    pub stroke: Option<(Cap, Join)>,
    pub fill_paint: Option<(At, Affine)>,
    pub stroke_paint: Option<(At, Affine)>,
}

/// What one path shows: a fill, a stroke, or a fill below a stroke.
#[derive(Clone, Copy)]
struct Piece<'a> {
    first: &'a Draw,
    stroke: Option<&'a Draw>,
}

/// Where a list of items goes.
#[derive(Clone, Copy)]
struct Under {
    node: At,
    /// What of the file the node is.
    of: NodeId,
    /// Maps the items' space into the node's.
    carry: Affine,
    /// Maps the node's space into the frame's, or into that of the source it is in.
    within: Affine,
}

/// What a path or an image refers to.
#[derive(Clone, PartialEq, Debug)]
pub enum Data {
    /// `PathData`'s verbs, and its points as x and y in turn.
    /// `widths` has none, or one for each point.
    Path { verbs: Vec<u8>, points: Vec<f64>, widths: Vec<f32> },
    /// Red, green, blue and straight alpha, rows from the top.
    Image { width: u32, height: u32, pixels: Vec<u8> },
}

pub(super) struct Out<'a> {
    doc: &'a Document,
    /// The scene's units in one of the picture's.
    unit: f64,
    pub nodes: Vec<Made>,
    pub definitions: Vec<Made>,
    pub resources: Vec<Data>,
    /// Those of each hash.
    known: HashMap<u64, Vec<u32>>,
    defined: HashMap<(NodeId, String), At>,
    /// Of each stop list, whose it is.
    lists: Vec<(NodeId, Ramp, At)>,
    images: HashMap<(*const u8, usize), u32>,
    /// Of each image among the resources, the file that it was decoded from.
    pub files: HashMap<u32, Arc<Vec<u8>>>,
    /// Unpacked so far.
    pixels: u64,
    /// A picture was refused only for those before it.
    pub limited: bool,
    keys: HashSet<(At, String)>,
    pub refused: Vec<Remark>,
}

impl Document {
    /// The picture, alone in a scene, as a package `pld-ir build` finishes; and what isn't in it beside what the
    /// lowering refused.
    pub fn package(&self, lowered: &Lowered, stage: &Stage) -> (Vec<u8>, Vec<Remark>) {
        super::deep(|| {
            let [w, h] = lowered.size;
            let mut out = Out::new(self, (stage.frame[0] / w).min(stage.frame[1] / h));
            let scene = out.add(None, Is::Group, "Scene");
            out.art(Some(scene), lowered, Point::new(w / 2.0, h / 2.0));
            let resources: Vec<Vec<u8>> = out.resources.iter().map(Data::encoded).collect();
            let package = out.finish(stage, &resources);
            (wire::container(&package, &resources), std::mem::take(&mut out.refused))
        })
    }
}

/// A map as a move, a turn, a scale, and the shear that goes before them.
fn parts(m: Affine) -> (Vec2, f64, [f64; 2], Affine) {
    let [a, b, c, d, ..] = m.as_coeffs();
    let wide = a.hypot(b);
    // A mirrored one is turned by less than a quarter.
    let wide = if m.determinant() < 0.0 && a < 0.0 { -wide } else { wide };
    let turn = (b / wide).atan2(a / wide);
    let lean = (a * c + b * d) / (wide * wide);
    let lean = if lean.abs() < 1e-9 { 0.0 } else { lean };
    (m.translation(), turn, [wide, m.determinant() / wide], Affine::new([1.0, 0.0, lean, 1.0, 0.0, 0.0]))
}

fn encoded(c: Color) -> Vec<f64> {
    [c.r, c.g, c.b].map(|v| f64::from(v) / 255.0).to_vec()
}

fn pairs(d: &Draw, s: &Draw) -> bool {
    let plain = |d: &Draw| d.blend == Blend::Normal && !matches!(d.paint, Ground::Soft(_));
    matches!((&d.ink, &s.ink), (Ink::Fill(_), Ink::Stroke { .. }))
        && (d.node, d.place) == (s.node, s.place)
        && plain(d)
        && plain(s)
        && d.outline == s.outline
}

impl Data {
    fn encoded(&self) -> Vec<u8> {
        let table = match self {
            Data::Path { verbs, points, widths } => {
                let mut fields = vec![("verbs", Val::Bytes(verbs.clone())), ("points", Val::F64s(points.clone()))];
                if !widths.is_empty() {
                    fields.push(("widths", Val::F32s(widths.clone())));
                }
                Table::new("PathData", fields)
            }
            Data::Image { width, height, pixels } => {
                let (width, height) = (Val::U32(*width), Val::U32(*height));
                Table::new("ImageData", [("width", width), ("height", height), ("pixels", Val::Bytes(pixels.clone()))])
            }
        };
        wire::finish(&table, None)
    }

    fn hash(&self) -> u64 {
        let mut h = DefaultHasher::new();
        match self {
            Data::Path { verbs, points, widths } => {
                h.write(verbs);
                widths.iter().for_each(|w| h.write_u32(w.to_bits()));
                points.iter().for_each(|p| h.write_u64(p.to_bits()));
            }
            Data::Image { width, height, pixels } => {
                h.write_u64(u64::from(*width) << 32 | u64::from(*height));
                h.write(pixels);
            }
        }
        h.finish()
    }
}

/// Pixels of all of a file's pictures together, half as many again as the largest camera's: a small file may hold any
/// number.
const PIXELS: u64 = 1 << 28;

impl<'a> Out<'a> {
    pub fn new(doc: &'a Document, unit: f64) -> Self {
        Out {
            doc,
            unit,
            nodes: Vec::new(),
            definitions: Vec::new(),
            resources: Vec::new(),
            known: HashMap::new(),
            defined: HashMap::new(),
            lists: Vec::new(),
            images: HashMap::new(),
            files: HashMap::new(),
            pixels: 0,
            limited: false,
            keys: HashSet::new(),
            refused: Vec::new(),
        }
    }

    /// The whole picture under `parent`, with `middle`, a point of the picture, at the origin.
    pub fn art(&mut self, parent: Option<At>, lowered: &Lowered, middle: Point) -> At {
        let [w, h] = lowered.size;
        let art = self.add(parent, Is::Group, "SVG");
        // As a browser shows a file: nothing in it blends with what lies below it.
        self.nodes[art].isolate = blends(&lowered.items);
        let (edge, middle) = (Rect::new(0.0, 0.0, w, h), self.up(Affine::translate(-middle.to_vec2())));
        if extent(&lowered.items).is_some_and(|all| !holds(edge, all)) {
            let cut = Region::new(edge.to_path(0.1), FillRule::NonZero);
            self.clip(art, "Edge", &cut, middle);
        }
        self.items(&lowered.items, Under { node: art, of: self.doc.root, carry: middle, within: Affine::IDENTITY });
        art
    }

    fn add(&mut self, parent: Option<At>, kind: Is, type_name: &str) -> At {
        self.nodes.push(Made::new(parent, kind, type_name));
        self.nodes.len() - 1
    }

    /// Names a node by the element it came from, unless what holds it has the name.
    fn name(&mut self, at: At, of: NodeId, above: NodeId) {
        let parent = self.nodes[at].parent.unwrap_or(0);
        let Some(source) = self.doc.nodes[of].source.as_ref().filter(|_| of != above) else { return };
        self.nodes[at].of = Some(of);
        self.nodes[at].type_name.clone_from(&source.element);
        self.nodes[at].label = source.label.clone().or_else(|| source.id.clone());
        if let Some(id) = source.id.clone().filter(|id| !id.is_empty()) {
            if self.keys.insert((parent, id.clone())) {
                self.nodes[at].key = Some(id);
            }
        }
    }

    fn set(&mut self, at: At, name: &'static str, value: impl Into<Vec<f64>>) {
        self.nodes[at].properties.push((name, value.into()));
    }

    /// A map of the picture's space as one of the scene's.
    fn up(&self, m: Affine) -> Affine {
        let k = self.unit;
        let [a, b, c, d, e, f] = m.as_coeffs();
        // Without a zero below zero.
        Affine::new([a, -b, -c, d, k * e, -k * f].map(|v| v + 0.0))
    }

    /// Puts a node where a map of the scene's space says, and gives what is left of the map to its content.
    fn place(&mut self, at: At, m: Affine) -> Affine {
        let (by, turn, scale, rest) = parts(m);
        if by != Vec2::ZERO {
            self.set(at, "Translation", [by.x, by.y, 0.0]);
        }
        if turn != 0.0 {
            self.set(at, "Angle", [turn]);
        }
        if scale != [1.0, 1.0] {
            self.set(at, "Scale", [scale[0], scale[1], 1.0]);
            let even = (scale[0] * scale[1]).abs().sqrt();
            if even != 1.0 {
                self.set(at, "StrokeScale", [even]);
            }
        }
        rest
    }

    fn resource(&mut self, data: Data) -> u32 {
        let alike = self.known.entry(data.hash()).or_default();
        if let Some(at) = alike.iter().find(|&&i| self.resources[i as usize] == data) {
            return *at;
        }
        let next = self.resources.len() as u32;
        alike.push(next);
        self.resources.push(data);
        next
    }

    /// A path of the picture's space, as it is in the scene's under `m`.
    fn path(&mut self, outline: &BezPath, widths: &[f32], m: Affine) -> u32 {
        let k = self.unit;
        let m = m * Affine::new([k, 0.0, 0.0, -k, 0.0, 0.0]);
        let (mut verbs, mut points) = (Vec::new(), Vec::new());
        let mut verb = |v, to: &[Point]| {
            verbs.push(v);
            points.extend(to.iter().map(|&p| m * p).flat_map(|p| [p.x, p.y]));
        };
        for el in outline.elements() {
            match *el {
                PathEl::MoveTo(p) => verb(0, &[p]),
                PathEl::LineTo(p) => verb(1, &[p]),
                PathEl::QuadTo(a, p) => verb(2, &[a, p]),
                PathEl::CurveTo(a, b, p) => verb(3, &[a, b, p]),
                PathEl::ClosePath => verb(4, &[]),
            }
        }
        self.resource(Data::Path { verbs, points, widths: widths.to_vec() })
    }

    fn clip(&mut self, of: At, type_name: &str, region: &Region, m: Affine) {
        let form = Form { outline: Some(self.path(&region.path, &[], m)), ..Form::default() };
        let form = Form { even_odd: region.rule == FillRule::EvenOdd, ..form };
        let at = self.add(Some(of), Is::Path(form), type_name);
        self.nodes[at].part = "Clip";
    }

    fn items(&mut self, items: &[Item], under: Under) {
        let shared = shared(items).filter(|_| parts(under.carry).3 == Affine::IDENTITY);
        let graphic = shared.as_ref().map_or(0..0, |s| s.graphic.clone());
        // The definitions of the pictures that show the graphic: it may come after them.
        let mut shown = Vec::new();
        let mut source = None;
        let mut i = 0;
        while i < items.len() {
            if graphic.start == i && !graphic.is_empty() {
                let node = self.add(Some(under.node), Is::Group, "Graphic");
                self.place(node, under.carry);
                let within = under.within * under.carry;
                self.items(&items[graphic.clone()], Under { node, carry: Affine::IDENTITY, within, ..under });
                source = Some(node);
                i = graphic.end;
                continue;
            }
            match &items[i] {
                Item::Group(g) => self.group(g, under),
                Item::Draw(d) => match (&d.paint, shared.iter().flat_map(|s| &s.pictures).find(|p| p.0 == i)) {
                    (Ground::Soft(s), Some(&(_, by, strength))) => {
                        let node = self.add(Some(under.node), Is::Group, "Picture");
                        self.name(node, d.node, under.of);
                        self.place(node, under.carry);
                        let (outline, by) = (self.up(d.place), self.up(Affine::translate(by)));
                        shown.push(self.picture(node, d, s, outline, by));
                        self.set(node, "FillOpacity", [strength]);
                    }
                    (Ground::Soft(s), _) => self.soft(d, s, under),
                    _ => {
                        let own = under.within * under.carry * self.up(d.place);
                        if let Some(piece) = piece(&items[i..], own) {
                            i += usize::from(piece.stroke.is_some());
                            self.draw(piece, under);
                        }
                    }
                },
            }
            i += 1;
        }
        for picture in shown {
            if let (Is::Soft { source: of, .. }, Some(node)) = (&mut self.definitions[picture].kind, source) {
                *of = node;
            }
        }
    }

    fn group(&mut self, g: &Group, under: Under) {
        let m = under.carry * self.up(g.place);
        if m.determinant() == 0.0 {
            return;
        }
        let plain = g.clip.is_none() && g.mask.is_none();
        let own = |d: &Draw| under.within * m * self.up(d.place);
        let first = g.items.first().and_then(|i| if let Item::Draw(d) = i { piece(&g.items, own(d)) } else { None });
        if let Some(piece) = first {
            let all = g.items.len() == 1 + usize::from(piece.stroke.is_some());
            if plain && all && piece.first.node == g.node && piece.first.blend == Blend::Normal {
                let Some(node) = self.draw(piece, Under { carry: m, ..under }) else { return };
                self.fade(node, g.opacity, piece.stroke.is_some());
                self.nodes[node].blend = g.blend;
                self.hide(node, g.hidden);
                return;
            }
        }
        let node = self.add(Some(under.node), Is::Group, "Group");
        self.name(node, g.node, under.of);
        let rest = self.place(node, m);
        self.fade(node, g.opacity, !matches!(g.items[..], [Item::Draw(Draw { blend: Blend::Normal, .. })]));
        (self.nodes[node].blend, self.nodes[node].isolate) = (g.blend, g.isolate);
        self.hide(node, g.hidden);
        if let Some(region) = &g.clip {
            self.clip(node, "Clip", region, rest);
        }
        let inside = Under { node, of: g.node, carry: rest, within: under.within * m * rest.inverse() };
        self.items(&g.items, inside);
        if let Some(mask) = &g.mask {
            let at = self.add(Some(node), Is::Group, "Mask");
            self.nodes[at].part = "Mask";
            self.nodes[node].alpha = mask.alpha;
            self.items(&mask.items, Under { node: at, ..inside });
        }
    }

    /// Fades a node's picture; `several` things in it as one.
    fn fade(&mut self, at: At, opacity: f64, several: bool) {
        if opacity != 1.0 {
            self.set(at, if several { "LayerOpacity" } else { "Opacity" }, [opacity]);
        }
    }

    fn hide(&mut self, at: At, hidden: bool) {
        if hidden {
            self.set(at, "Visible", [0.0]);
        }
    }

    fn draw(&mut self, piece: Piece<'_>, under: Under) -> Option<At> {
        let d = piece.first;
        let m = under.carry * self.up(d.place);
        if m.determinant() == 0.0 {
            return None;
        }
        let node = self.add(Some(under.node), Is::Group, "Path");
        self.name(node, d.node, under.of);
        let rest = self.place(node, m);
        let (mut form, mut outline) = (Form::default(), &d.outline);
        let line = match &piece.stroke.unwrap_or(d).ink {
            Ink::Stroke { width, cap, join, widths } => Some((*width, *cap, *join, widths.as_deref())),
            Ink::Fill(_) => None,
        };
        let mut widths = None;
        let wide;
        if let (Some((width, cap, join, _)), None, false) = (line, piece.stroke, even(under.within * m)) {
            // Only where a source's own space is stretched: the lowering has seen to all others.
            let s = Stroke { paint: Paint::Color(BLACK), opacity: 1.0, width, dash: Vec::new(), dash_offset: 0.0, cap, join, widths: None };
            wide = stroked(&d.outline, &s, under.within * m).0;
            outline = &wide;
            self.fill(node, d, rest, &mut form);
        } else {
            if let Ink::Fill(rule) = &d.ink {
                form.even_odd = *rule == FillRule::EvenOdd;
                self.fill(node, d, rest, &mut form);
            }
            if let Some((width, cap, join, shares)) = line {
                widths = shares;
                let s = piece.stroke.unwrap_or(d);
                let (color, paint) = self.paint(&s.paint, rest, s.node)?;
                self.set(node, "StrokeColor", color);
                self.set(node, "StrokeOpacity", [s.opacity]);
                self.set(node, "StrokeWidth", [width * self.unit]);
                (form.stroke, form.stroke_paint) = (Some((cap, join)), paint);
            }
        }
        form.outline = Some(self.path(outline, widths.unwrap_or_default(), rest));
        if form.stroke.is_none() {
            self.set(node, "StrokeOpacity", [0.0]);
        }
        self.nodes[node].kind = Is::Path(form);
        self.nodes[node].blend = d.blend;
        Some(node)
    }

    fn fill(&mut self, node: At, d: &Draw, rest: Affine, form: &mut Form) {
        let paint = self.paint(&d.paint, rest, d.node);
        let opacity = if paint.is_some() { d.opacity } else { 0.0 };
        let (color, paint) = paint.unwrap_or((encoded(BLACK), None));
        self.set(node, "FillColor", color);
        self.set(node, "FillOpacity", [opacity]);
        form.fill_paint = paint;
    }
}

/// Pictures in a list that show what else is in it.
struct Shared {
    graphic: std::ops::Range<usize>,
    /// Of the list, with what the graphic moves by to get to its picture, and how strongly it shows it.
    pictures: Vec<(usize, Vec2, f64)>,
}

/// The items without the plain groups around them and the opacity they have as one: that, the map of the groups, and
/// what is left.
fn bare(items: &[Item]) -> (f64, Affine, Vec<Item>) {
    let (mut opacity, mut map, mut items) = (1.0, Affine::IDENTITY, items.to_vec());
    loop {
        if let [Item::Draw(Draw { opacity: o, .. }) | Item::Group(Group { opacity: o, .. })] = &mut items[..] {
            opacity *= std::mem::replace(o, 1.0);
        }
        match unplaced(&items) {
            Some((first, inner)) => (map, items) = (map * first, inner.to_vec()),
            None => return (opacity, map, items),
        }
    }
}

/// How many items are left of them then.
fn bare_len(mut items: &[Item]) -> usize {
    while let [Item::Group(g)] = items {
        let plain = Group { opacity: 1.0, items: Vec::new(), clip: None, mask: None, ..*g };
        match unplaced(&[Item::Group(plain)]) {
            Some(_) if g.clip.is_none() && g.mask.is_none() => items = &g.items,
            _ => break,
        }
    }
    items.len()
}

/// The shadows and glows of a graphic beside it: they are pictures of it, not of a copy, and follow it.
fn shared(items: &[Item]) -> Option<Shared> {
    /// Graphics that are looked at. Filters written to be a burden have thousands that could be.
    const TRIES: usize = 8;
    let soft = |i: usize| match &items[i] {
        Item::Draw(d @ Draw { paint: Ground::Soft(s), .. }) => Some((d, s)),
        _ => None,
    };
    let softs: Vec<usize> = (0..items.len()).filter(|&i| soft(i).is_some()).collect();
    let sizes: HashSet<usize> = softs.iter().filter_map(|&i| Some(bare_len(&soft(i)?.1.content))).collect();
    let after = softs.iter().map(|i| i + 1..items.len());
    let before = softs.iter().map(|&i| 0..i);
    let between = softs.windows(2).map(|w| w[0] + 1..w[1]);
    let mut graphics: Vec<_> = after.chain(before).chain(between).filter(|g| !g.is_empty()).collect();
    graphics.sort_by_key(|g| std::cmp::Reverse(g.len()));
    graphics.dedup();
    graphics.into_iter().filter(|g| sizes.contains(&bare_len(&items[g.clone()]))).take(TRIES).find_map(|graphic| {
        let (opacity, own_map, own) = bare(&items[graphic.clone()]);
        let shape = recolored(&own, BLACK, false);
        let shows = |&i: &usize| {
            let (d, s) = soft(i).filter(|_| !graphic.contains(&i))?;
            let same = if s.tint.is_some() { &shape } else { &own };
            if bare_len(&s.content) != same.len() {
                return None;
            }
            let (faded, map, content) = bare(&s.content);
            let strength = d.opacity * faded / opacity;
            // A picture blurred after another turn or stretch is another one.
            let (there, here) = (moved(d.place)? + map.translation(), own_map.translation());
            let turned = map.with_translation(Vec2::ZERO) != own_map.with_translation(Vec2::ZERO);
            (!turned && content == *same && strength <= 1.0).then_some((i, there - here, strength))
        };
        let pictures: Vec<_> = softs.iter().filter_map(shows).collect();
        (!pictures.is_empty()).then_some(Shared { graphic, pictures })
    })
}

/// The first draw of `items`, with the stroke that lies on it where one path has both. `own` maps its space to where a
/// stroke has one width all round.
fn piece(items: &[Item], own: Affine) -> Option<Piece<'_>> {
    let first = match items.first()? {
        Item::Draw(d) if !matches!(d.paint, Ground::Soft(_)) => d,
        _ => return None,
    };
    let stroke = match items.get(1) {
        Some(Item::Draw(s)) if pairs(first, s) && even(own) => Some(s),
        _ => None,
    };
    Some(Piece { first, stroke })
}

/// Whether a picture in a rectangle is all there.
fn whole(d: &Draw, s: &Soft) -> bool {
    let shown = d.outline.bounding_box();
    let all = extent(&s.content).map(|c| c.inflate(3.0 * s.sigma[0], 3.0 * s.sigma[1]));
    !s.inverse && d.outline == shown.to_path(0.1) && all.is_some_and(|all| holds(shown, all))
}

impl Out<'_> {
    /// Makes `at` the path that shows a picture, with what the draw's space and the picture's become in the node's. Its
    /// definition's source is still to be said.
    fn picture(&mut self, at: At, d: &Draw, s: &Soft, m: Affine, by: Affine) -> At {
        let Ink::Fill(rule) = d.ink else { unreachable!("a blurred picture shows in a fill") };
        let kind = Is::Soft { source: 0, tinted: s.tint.is_some(), inverse: s.inverse, linear: s.linear_light };
        let mut picture = Made::new(None, kind, "SoftPicture");
        picture.properties.push(("BlurSigma", s.sigma.map(|v| v * self.unit).to_vec()));
        self.definitions.push(picture);
        let picture = self.definitions.len() - 1;
        if let Some(c) = s.tint {
            self.set(at, "FillColor", encoded(c));
        }
        self.nodes[at].kind = Is::Path(Form {
            outline: if whole(d, s) { None } else { Some(self.path(&d.outline, &[], m)) },
            even_odd: rule == FillRule::EvenOdd,
            fill_paint: Some((picture, by)),
            ..Form::default()
        });
        self.set(at, "StrokeOpacity", [0.0]);
        self.nodes[at].blend = d.blend;
        picture
    }

    /// A picture of what nothing else shows.
    fn soft(&mut self, d: &Draw, s: &Soft, under: Under) {
        let m = under.carry * self.up(d.place);
        if m.determinant() == 0.0 {
            return;
        }
        let holder = self.add(Some(under.node), Is::Group, "Blur");
        self.name(holder, d.node, under.of);
        let rest = self.place(holder, m);
        let source = self.add(Some(holder), Is::Group, "Source");
        self.nodes[source].part = "Source";
        let own = Affine::IDENTITY;
        self.items(&s.content, Under { node: source, of: d.node, carry: own, within: own });
        let at = self.add(Some(holder), Is::Group, "Picture");
        let picture = self.picture(at, d, s, rest, rest);
        self.set(at, "FillOpacity", [d.opacity]);
        if let Is::Soft { source: of, .. } = &mut self.definitions[picture].kind {
            *of = source;
        }
    }

    /// A paint as a colour, or as a definition and the map of its space to the path's, which `rest` puts the draw's
    /// space into. `None`, and refused, for a picture that can't be read.
    fn paint(&mut self, paint: &Ground, rest: Affine, user: NodeId) -> Option<(Vec<f64>, Option<(At, Affine)>)> {
        match paint {
            Ground::Color(c) => Some((encoded(*c), None)),
            Ground::Gradient(g) => Some((encoded(BLACK), Some(self.gradient(g, rest)))),
            Ground::Pixels(p) => {
                let Some(data) = self.image(p) else {
                    self.refused.push(Remark { what: "an image that can't be read".into(), node: user });
                    return None;
                };
                let kind = Is::Image { data, pixelated: p.pixelated, tinted: p.tint.is_some() };
                let (at, _) = self.define(Made::new(None, kind, "ImagePaint"), self.doc.root);
                let [w, h] = p.size.map(|v| v * self.unit);
                let place = rest * self.up(p.place) * Affine::new([w, 0.0, 0.0, h, 0.0, -h]);
                Some((encoded(p.tint.unwrap_or(BLACK)), Some((at, place))))
            }
            Ground::Soft(_) => unreachable!("it has a node of its own"),
        }
    }

    /// The ends lie in the path's own space wherever its circles stay circles.
    fn gradient(&mut self, g: &Ramped, rest: Affine) -> (At, Affine) {
        let m = rest * self.up(g.place);
        let up = |p: Point| m * Point::new(self.unit * p.x, -self.unit * p.y);
        let (from, to, circles, place) = match g.ends {
            Ends::Linear(a, b) => {
                let (from, to) = (up(a), up(b));
                // A line across the gradient stays one, but no longer at a right angle: the end moves along it.
                let across = m * Point::new(-self.unit * (b.y - a.y), -self.unit * (b.x - a.x)) - m * Point::ORIGIN;
                let along = Vec2::new(-across.y, across.x);
                let by = if along.hypot2() > 0.0 { along * ((to - from).dot(along) / along.hypot2()) } else { to - from };
                ([from.x, from.y, 0.0], [from.x + by.x, from.y + by.y, 0.0], false, Affine::IDENTITY)
            }
            Ends::Radial { center, radius, focus, focus_radius } if even(m) => {
                let (from, to, scale) = (up(focus), up(center), self.unit * m.determinant().abs().sqrt());
                ([from.x, from.y, focus_radius * scale], [to.x, to.y, radius * scale], true, Affine::IDENTITY)
            }
            Ends::Radial { center, radius, focus, focus_radius } => {
                let k = self.unit;
                let end = |p: Point, r: f64| [k * p.x, -k * p.y, k * r];
                (end(focus, focus_radius), end(center, radius), true, m)
            }
        };
        let stops = self.stops(g.node, &g.stops);
        let kind = Is::Gradient { stops, circles, spread: g.spread, linear: g.linear_light };
        let mut made = Made::new(None, kind, if circles { "RadialGradient" } else { "LinearGradient" });
        made.properties = vec![("GradientFrom", from.to_vec()), ("GradientTo", to.to_vec())];
        let (at, new) = self.define(made, g.node);
        if new {
            self.title(at, g.node, "");
        }
        (at, place)
    }

    /// The stops of a gradient of the file. Those that the file shares stay shared.
    fn stops(&mut self, of: NodeId, ramp: &Ramp) -> At {
        let list = if let Kind::Gradient(g) = &self.doc.nodes[of].kind { g.stops } else { of };
        if let Some((.., at)) = self.lists.iter().find(|(l, r, _)| *l == list && r == ramp) {
            return *at;
        }
        self.definitions.push(Made::new(None, Is::StopList, "StopList"));
        let at = self.definitions.len() - 1;
        self.title(at, of, " stops");
        self.lists.push((list, ramp.clone(), at));
        for s in ramp {
            let mut stop = Made::new(Some(at), Is::Stop, "GradientStop");
            stop.properties =
                vec![("StopOffset", vec![s.offset]), ("FillColor", encoded(s.color)), ("Opacity", vec![s.opacity])];
            self.definitions.push(stop);
        }
        at
    }

    /// Names a definition by the one of the file it says, unless another has the name: a gradient that several shapes
    /// use in their own boxes is one for each.
    fn title(&mut self, at: At, of: NodeId, more: &str) {
        let Some(id) = self.doc.nodes[of].source.as_ref().and_then(|s| s.id.as_ref()).filter(|id| !id.is_empty()) else {
            return;
        };
        let name = format!("{id}{more}");
        self.definitions[at].of = Some(of);
        self.definitions[at].label = Some(name.clone());
        if self.keys.insert((At::MAX, name.clone())) {
            self.definitions[at].key = Some(name);
        }
    }

    /// One definition for all uses of `of` that would say the same, and whether it is new.
    fn define(&mut self, made: Made, of: NodeId) -> (At, bool) {
        let next = self.definitions.len();
        let at = *self.defined.entry((of, format!("{:?} {:?}", made.kind, made.properties))).or_insert(next);
        if at == next {
            self.definitions.push(made);
        }
        (at, at == next)
    }

    fn image(&mut self, p: &Pixels) -> Option<u32> {
        let file = (p.data.as_ptr(), p.data.len());
        if let Some(at) = self.images.get(&file) {
            return Some(*at);
        }
        let Some(image) = decode(p.media_type, &p.data, PIXELS - self.pixels) else {
            self.limited |= self.pixels > 0;
            return None;
        };
        self.pixels += u64::from(image.width) * u64::from(image.height);
        let at = self.resource(Data::Image { width: image.width, height: image.height, pixels: image.pixels });
        self.images.insert(file, at);
        self.files.entry(at).or_insert_with(|| Arc::clone(&p.data));
        Some(at)
    }

    fn finish(&mut self, stage: &Stage, resources: &[Vec<u8>]) -> Vec<u8> {
        let holder = self.nodes.len();
        if !self.definitions.is_empty() {
            self.add(Some(0), Is::Group, "Definitions");
        }
        let after = holder + 1;
        let own = self.nodes.iter().map(|n| n.table(n.parent.map_or(-1, |p| p as i32), after));
        let defined = self.definitions.iter().map(|n| n.table(n.parent.map_or(holder, |p| p + after) as i32, after));
        let nodes: Vec<Table> = own.chain(defined).collect();
        let ticks = i64::from(stage.frames) * FLICKS / i64::from(stage.rate);
        let times = ["min", "preferred", "max"].map(|name| (name, Val::I64(ticks)));
        let interval = Table::new("Interval", times);
        let timing = Table::new("Timing", [("intervals", Val::Tables(vec![interval])), ("root", Val::U32(0))]);
        let composition = Table::new("Composition", [
            ("nodes", Val::Tables(nodes)),
            ("timing", Val::Table(timing)),
            ("background", Val::Doubles(encoded(stage.background))),
            ("frame_size", Val::Doubles(stage.frame.to_vec())),
        ]);
        let entry = |r: &Vec<u8>| [("hash", Val::NoHash), ("size", Val::U64(r.len() as u64))];
        let entries = resources.iter().map(|r| Table::new("ResourceEntry", entry(r)));
        let package = Table::new("ScenePackage", [
            ("schema_version", Val::U32(wire::version())),
            ("frame_rate", Val::Rational(stage.rate.into(), 1)),
            ("composition", Val::Table(composition)),
            ("resources", Val::Tables(entries.collect())),
        ]);
        wire::finish(&package, Some(b"PLIR"))
    }
}

/// A second.
const FLICKS: i64 = 705_600_000;

impl Made {
    fn new(parent: Option<At>, kind: Is, type_name: &str) -> Made {
        Made {
            parent,
            key: None,
            type_name: type_name.into(),
            label: None,
            of: None,
            part: "Content",
            kind,
            isolate: false,
            blend: Blend::Normal,
            alpha: true,
            properties: Vec::new(),
        }
    }

    /// The node in the package, where the definitions begin at `after`.
    fn table(&self, parent: i32, after: usize) -> Table {
        let mut properties = self.properties.clone();
        properties.sort_by_key(|(name, _)| wire::number("PropertyId", name));
        let property = |(name, values): (&'static str, Vec<f64>)| {
            let value = Table::new("Constant", [("values", Val::F64s(values))]);
            Table::new("Property", [("id", Val::Enum(name)), ("value", Val::Union(value))])
        };
        let mut fields = vec![
            ("parent", Val::I32(parent)),
            ("type_name", Val::Text(self.type_name.clone())),
            ("kind", Val::Union(self.kind.table(after))),
            ("properties", Val::Tables(properties.into_iter().map(property).collect())),
            ("part", Val::Enum(self.part)),
            ("isolate", Val::Bool(self.isolate)),
            ("blend", Val::Enum(mode(self.blend))),
            ("mask_kind", Val::Enum(if self.alpha { "Alpha" } else { "Luminance" })),
        ];
        fields.extend(self.key.clone().map(|k| ("key", Val::Text(k))));
        fields.extend(self.label.clone().map(|l| ("label", Val::Text(l))));
        Table::new("Node", fields)
    }
}

pub(super) fn mode(blend: Blend) -> &'static str {
    match blend {
        Blend::Normal => "Normal",
        Blend::PlusLighter => "PlusLighter",
        Blend::Screen => "Screen",
        Blend::Multiply => "Multiply",
        Blend::Darken => "Darken",
        Blend::Lighten => "Lighten",
        Blend::Overlay => "Overlay",
        Blend::SoftLight => "SoftLight",
        Blend::ColorDodge => "ColorDodge",
        Blend::ColorBurn => "ColorBurn",
        Blend::HardLight => "HardLight",
        Blend::Difference => "Difference",
        Blend::Exclusion => "Exclusion",
        Blend::Hue => "Hue",
        Blend::Saturation => "Saturation",
        Blend::Color => "Color",
        Blend::Luminosity => "Luminosity",
    }
}

pub(super) fn spread_name(spread: Spread) -> &'static str {
    match spread {
        Spread::Pad => "Pad",
        Spread::Reflect => "Reflect",
        Spread::Repeat => "Repeat",
    }
}

pub(super) fn cap_name(cap: Cap) -> &'static str {
    match cap {
        Cap::Butt => "Butt",
        Cap::Round => "Round",
        Cap::Square => "Square",
    }
}

/// And the miter's limit.
pub(super) fn join_name(join: Join) -> (&'static str, f64) {
    match join {
        Join::Miter(limit) | Join::MiterClip(limit) => ("Miter", limit),
        Join::Round => ("Round", 4.0),
        Join::Bevel => ("Bevel", 4.0),
    }
}

impl Is {
    fn table(&self, after: usize) -> Table {
        let at = |definition: At| Val::U32((definition + after) as u32);
        let light = |linear: bool| Val::Enum(if linear { "Linear" } else { "Encoded" });
        match self {
            Is::Group => Table::new("Group", []),
            Is::StopList => Table::new("StopList", []),
            Is::Stop => Table::new("GradientStop", []),
            Is::Gradient { stops, circles, spread, linear } => {
                let fields = [("stops", at(*stops)), ("spread", Val::Enum(spread_name(*spread))), ("interpolation", light(*linear))];
                Table::new(if *circles { "RadialGradient" } else { "LinearGradient" }, fields)
            }
            Is::Soft { source, tinted, inverse, linear } => Table::new("SoftPicture", [
                ("source", Val::U32(*source as u32)),
                ("tinted", Val::Bool(*tinted)),
                ("inverse", Val::Bool(*inverse)),
                ("interpolation", light(*linear)),
            ]),
            Is::Image { data, pixelated, tinted } => Table::new("ImagePaint", [
                ("data", Val::Resource(*data)),
                ("pixelated", Val::Bool(*pixelated)),
                ("tinted", Val::Bool(*tinted)),
            ]),
            Is::Path(form) => {
                let mut fields = vec![("fill_rule", Val::Enum(if form.even_odd { "EvenOdd" } else { "NonZero" }))];
                if let Some(data) = form.outline {
                    fields.push(("source", Val::Union(Table::new("PathResource", [("data", Val::Resource(data))]))));
                }
                if let Some((cap, join)) = form.stroke {
                    let (cap, (join, limit)) = (cap_name(cap), join_name(join));
                    fields.extend([("cap", Val::Enum(cap)), ("join", Val::Enum(join)), ("miter_limit", Val::F64(limit))]);
                }
                for (name, paint) in [("fill_paint", form.fill_paint), ("stroke_paint", form.stroke_paint)] {
                    let Some((definition, place)) = paint else { continue };
                    let mut paint = vec![("node", at(definition))];
                    if place != Affine::IDENTITY {
                        paint.push(("place", Val::Doubles(place.as_coeffs().to_vec())));
                    }
                    fields.push((name, Val::Table(Table::new("PaintUse", paint))));
                }
                Table::new("Path2D", fields)
            }
        }
    }
}
