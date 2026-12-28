//! A picture's nodes for an author who makes objects of them: those of a package (`nodes.rs`) without a scene, sized and
//! placed by what is drawn, each with the element it came from.
//!
//! The nodes are told as JSON, by the schema's names, and what paths and images refer to as plain numbers beside it.
use std::collections::{BTreeMap, HashMap, HashSet};
use std::sync::Arc;

use kurbo::{Affine, Rect, Shape as _};
use serde::Serialize;

use super::document::*;
use super::lower::*;
use super::nodes::{Data, Is, Made, Out, cap_name, join_name, mode, spread_name};
use super::{Fonts, Import, Unreadable, import_parts};

/// How large the drawing is to be, in the scene's units. The page doesn't count, nor do strokes, shadows and glows.
#[derive(Clone, Copy, PartialEq, Debug)]
pub enum Size {
    Width(f64),
    Height(f64),
    /// As high as Manim makes a file it is told nothing of, or that wide where the drawing has no height.
    Any,
}

const HEIGHT: f64 = 2.0;

/// The picture for `palladion.client.vector` to read, which says what each name means.
#[derive(Clone, PartialEq, Debug)]
pub struct Parts {
    pub json: String,
    pub verbs: Vec<u8>,
    pub points: Vec<f64>,
    /// Each image's pixels: red, green, blue and straight alpha, rows from the top.
    pub images: Vec<Vec<u8>>,
    /// The file that each of them was decoded from.
    pub files: Vec<Arc<Vec<u8>>>,
}

#[derive(Serialize)]
struct Picture<'a> {
    /// Left, bottom, right and top, in the units of the nodes; what is drawn has its middle at the origin.
    page: [f64; 4],
    drawing: [f64; 4],
    nodes: Vec<Node<'a>>,
    elements: Vec<Element<'a>>,
    /// Verbs and points of each outline, which lie one after another.
    outlines: Vec<[usize; 2]>,
    /// Of an outline whose stroke has one: its width at each point, as a share of the stroke's.
    #[serde(skip_serializing_if = "Vec::is_empty")]
    widths: Vec<(usize, Vec<f32>)>,
    images: Vec<[u32; 2]>,
    remarks: Vec<Remarked>,
}

fn no(v: &bool) -> bool {
    !v
}

fn normal(v: &&str) -> bool {
    *v == "Normal"
}

/// A field that isn't there has the schema's default.
#[derive(Serialize, Default)]
struct Node<'a> {
    kind: &'static str,
    /// -1 for the picture's root and for definitions.
    parent: i64,
    part: &'static str,
    type_name: &'a str,
    #[serde(skip_serializing_if = "Option::is_none")]
    key: Option<&'a str>,
    #[serde(skip_serializing_if = "Option::is_none")]
    label: Option<&'a str>,
    #[serde(skip_serializing_if = "Option::is_none")]
    element: Option<usize>,
    #[serde(skip_serializing_if = "no")]
    isolate: bool,
    #[serde(skip_serializing_if = "normal")]
    blend: &'static str,
    #[serde(skip_serializing_if = "no")]
    luminance: bool,
    #[serde(skip_serializing_if = "BTreeMap::is_empty")]
    properties: BTreeMap<&'static str, &'a [f64]>,
    #[serde(skip_serializing_if = "Option::is_none")]
    outline: Option<usize>,
    #[serde(skip_serializing_if = "no")]
    even_odd: bool,
    #[serde(skip_serializing_if = "Option::is_none")]
    cap: Option<&'static str>,
    #[serde(skip_serializing_if = "Option::is_none")]
    join: Option<&'static str>,
    #[serde(skip_serializing_if = "Option::is_none")]
    miter_limit: Option<f64>,
    #[serde(skip_serializing_if = "Option::is_none")]
    fill_paint: Option<(usize, [f64; 6])>,
    #[serde(skip_serializing_if = "Option::is_none")]
    stroke_paint: Option<(usize, [f64; 6])>,
    #[serde(skip_serializing_if = "Option::is_none")]
    stops: Option<usize>,
    #[serde(skip_serializing_if = "Option::is_none")]
    spread: Option<&'static str>,
    #[serde(skip_serializing_if = "no")]
    linear: bool,
    #[serde(skip_serializing_if = "Option::is_none")]
    source: Option<usize>,
    #[serde(skip_serializing_if = "no")]
    tinted: bool,
    #[serde(skip_serializing_if = "no")]
    inverse: bool,
    #[serde(skip_serializing_if = "Option::is_none")]
    image: Option<usize>,
    #[serde(skip_serializing_if = "no")]
    pixelated: bool,
}

#[derive(Serialize)]
struct Element<'a> {
    name: &'a str,
    line: u32,
    #[serde(skip_serializing_if = "Option::is_none")]
    id: Option<&'a str>,
    #[serde(skip_serializing_if = "<[String]>::is_empty")]
    classes: &'a [String],
    #[serde(skip_serializing_if = "Option::is_none")]
    label: Option<&'a str>,
    #[serde(skip_serializing_if = "no")]
    layer: bool,
    /// What a text says.
    #[serde(skip_serializing_if = "Option::is_none")]
    text: Option<&'a str>,
}

/// Something of the file that the nodes don't have, or have otherwise.
#[derive(Serialize)]
struct Remarked {
    /// `refused`: the element isn't in the nodes. `altered`: it is, drawn otherwise. Else a code of
    /// `cpp/ir/diagnostics/c2.toml`.
    code: &'static str,
    /// The element, attribute or property.
    name: String,
    #[serde(skip_serializing_if = "Option::is_none")]
    id: Option<String>,
    text: String,
    lines: Vec<u32>,
    /// Only of what the file hides.
    #[serde(skip_serializing_if = "no")]
    hidden: bool,
}

/// The parts of an SVG file.
pub fn parts(data: &[u8], fonts: &Fonts, size: Size) -> Result<Parts, Unreadable> {
    let made = |import: &Import, all: bool| {
        let mut lowered = import.document.lower();
        if !all {
            let what = "hidden parts left out: with them the file holds more than an import may".into();
            lowered.altered.push(Remark { what, node: import.document.root });
        }
        super::deep(|| import.parts(&lowered, size))
    };
    let import = import_parts(data, fonts)?;
    let (parts, limited) = made(&import, true)?;
    // What is seen comes before what is hidden.
    if limited && import.document.nodes.iter().any(|n| n.hidden.is_some()) {
        return Ok(made(&super::import(data, fonts)?, false)?.0);
    }
    Ok(parts)
}

impl Import {
    /// And whether something isn't there only for how much the whole holds.
    fn parts(&self, lowered: &Lowered, size: Size) -> Result<(Parts, bool), Unreadable> {
        let doc = &self.document;
        let page = Rect::new(0.0, 0.0, lowered.size[0], lowered.size[1]);
        let seen = drawn(doc, &lowered.items).or_else(|| extent(&lowered.items));
        let seen = seen.map_or(page, |r| if r.overlaps(page) { r.intersect(page) } else { r });
        let of = |asked: f64, length: f64, name| match asked / length {
            k if k.is_finite() && k > 0.0 => Ok(k),
            _ => Err(Unreadable(format!("what it draws has no {name}, so none can be asked for"))),
        };
        let unit = match size {
            Size::Width(w) => of(w, seen.width(), "width")?,
            Size::Height(h) => of(h, seen.height(), "height")?,
            Size::Any => {
                let long = if seen.height() > 0.0 { seen.height() } else { seen.width() };
                if long > 0.0 { HEIGHT / long } else { 1.0 }
            }
        };
        let mut out = Out::new(doc, unit);
        out.art(None, lowered, seen.center());

        let mut elements = Vec::new();
        let mut places: HashMap<NodeId, usize> = HashMap::new();
        let mut element = |of: NodeId| {
            let source = doc.nodes[of].source.as_ref()?;
            Some(*places.entry(of).or_insert_with(|| {
                let text = if let Kind::Text(t) = &doc.nodes[of].kind { Some(&*t.string) } else { None };
                elements.push(Element {
                    name: &source.element,
                    line: source.line,
                    id: source.id.as_deref(),
                    classes: &source.classes,
                    label: source.label.as_deref(),
                    layer: source.layer,
                    text,
                });
                elements.len() - 1
            }))
        };
        let (mut verbs, mut points, mut outlines) = (Vec::new(), Vec::new(), Vec::new());
        let mut widths = Vec::new();
        let (mut images, mut files, mut sizes) = (Vec::new(), Vec::new(), Vec::new());
        // Each resource's place among those of its kind.
        let mut at = Vec::with_capacity(out.resources.len());
        for (k, data) in (0..).zip(std::mem::take(&mut out.resources)) {
            match data {
                Data::Path { verbs: v, points: p, widths: w } => {
                    if !w.is_empty() {
                        widths.push((outlines.len(), w));
                    }
                    at.push(outlines.len());
                    outlines.push([v.len(), p.len() / 2]);
                    verbs.extend(v);
                    points.extend(p);
                }
                Data::Image { width, height, pixels } => {
                    at.push(sizes.len());
                    sizes.push([width, height]);
                    images.push(pixels);
                    files.push(out.files.remove(&k).expect("an image is decoded from a file"));
                }
            }
        }

        let after = out.nodes.len();
        let own = out.nodes.iter().map(|n| (n, n.parent));
        let defined = out.definitions.iter().map(|n| (n, n.parent.map(|p| p + after)));
        let nodes = own.chain(defined).map(|(n, parent)| Node {
            parent: parent.map_or(-1, |p| p as i64),
            element: n.of.and_then(&mut element),
            ..node(n, after, &at)
        });
        let nodes = nodes.collect();

        let boxed = |r: Rect| {
            let (m, k) = (seen.center(), unit);
            [k * (r.x0 - m.x), k * (m.y - r.y1), k * (r.x1 - m.x), k * (m.y - r.y0)].map(|v| v + 0.0)
        };
        let remarks = self.remarks(lowered, &out.refused);
        let picture =
            Picture { page: boxed(page), drawing: boxed(seen), nodes, elements, outlines, widths, images: sizes, remarks };
        let json = serde_json::to_string(&picture).map_err(|e| Unreadable(e.to_string()))?;
        Ok((Parts { json, verbs, points, images, files }, lowered.limited || out.limited))
    }

    /// Each kind of thing once, with every line it stands on.
    fn remarks(&self, lowered: &Lowered, more: &[Remark]) -> Vec<Remarked> {
        let doc = &self.document;
        let mut hidden: HashSet<NodeId> = HashSet::new();
        for n in 0..doc.nodes.len() {
            if doc.nodes[n].hidden.is_some() && !hidden.contains(&n) {
                hidden.extend(doc.descendants(n));
            }
        }
        // The elements above a part that the file has no element for.
        let mut above: Vec<NodeId> = (0..doc.nodes.len()).collect();
        for n in doc.descendants(doc.root) {
            for &c in doc.nodes[n].children.iter().filter(|&&c| doc.nodes[c].source.is_none()) {
                above[c] = above[n];
            }
        }
        let mut out: Vec<Remarked> = Vec::new();
        let mut places: HashMap<(&str, &str, Option<&str>, &str, bool), usize> = HashMap::new();
        let refused = lowered.refused.iter().chain(more).map(|r| ("refused", r));
        for (code, r) in refused.chain(lowered.altered.iter().map(|r| ("altered", r))) {
            let source = doc.nodes[above[r.node]].source.as_ref();
            let (name, id) = source.map_or(("svg", None), |s| (&*s.element, s.id.as_deref()));
            let hidden = hidden.contains(&r.node);
            let at = *places.entry((code, name, id, &r.what, hidden)).or_insert_with(|| {
                let (id, text) = (id.map(String::from), r.what.clone());
                out.push(Remarked { code, name: name.into(), id, text, lines: Vec::new(), hidden });
                out.len() - 1
            });
            out[at].lines.push(source.map_or(1, |s| s.line));
        }
        let reports = self.reports.iter().map(|r| Remarked {
            code: r.code,
            name: r.name.clone(),
            id: None,
            text: r.text.clone(),
            lines: r.lines.clone(),
            hidden: false,
        });
        out.extend(reports);
        for r in &mut out {
            r.lines.sort_unstable();
            r.lines.dedup();
        }
        out
    }
}

/// Whether the node itself draws something in them.
fn draws(items: &[Item], id: NodeId) -> bool {
    items.iter().any(|item| match item {
        Item::Draw(d) => d.node == id,
        Item::Group(g) => draws(&g.items, id),
    })
}

/// The box of the outlines that are seen, without their strokes and blurred pictures of them.
fn drawn(doc: &Document, items: &[Item]) -> Option<Rect> {
    let one = |item: &Item| match item {
        Item::Draw(Draw { paint: Ground::Soft(_), .. }) => None,
        Item::Draw(d) => {
            let mut all = (!d.outline.is_empty()).then(|| d.outline.bounding_box())?;
            // A dashed stroke, or one that is stretched, is the fill of its own outline.
            if let Kind::Path(p) = &doc.nodes[d.node].kind {
                let own = p.outline.bounding_box();
                if p.stroke.is_some() && all.contains_rect(own) {
                    all = own;
                }
            }
            Some(d.place.transform_rect_bbox(all))
        }
        Item::Group(g) => {
            let mut all = match &doc.nodes[g.node].kind {
                // A pattern's tiles, whose size is their shape's.
                Kind::Path(p) if !draws(&g.items, g.node) => p.outline.bounding_box(),
                _ => drawn(doc, &g.items)?,
            };
            if let Some(clip) = &g.clip {
                let clip = clip.path.bounding_box();
                all = all.overlaps(clip).then(|| all.intersect(clip))?;
            }
            Some(g.place.transform_rect_bbox(all))
        }
    };
    shows(items).filter_map(one).reduce(|a, b| a.union(b))
}

/// A node but for its parent and its element. Definitions begin at `after`, and `at` has the places of the resources.
fn node<'a>(n: &'a Made, after: usize, at: &[usize]) -> Node<'a> {
    let all = Node {
        part: n.part,
        type_name: &n.type_name,
        key: n.key.as_deref(),
        label: n.label.as_deref(),
        isolate: n.isolate,
        blend: mode(n.blend),
        luminance: !n.alpha,
        properties: n.properties.iter().map(|(name, values)| (*name, &values[..])).collect(),
        ..Node::default()
    };
    let place = |&(definition, m): &(usize, Affine)| (definition + after, m.as_coeffs());
    match &n.kind {
        Is::Group => Node { kind: "Group", ..all },
        Is::StopList => Node { kind: "StopList", ..all },
        Is::Stop => Node { kind: "GradientStop", ..all },
        Is::Gradient { stops, circles, spread, linear } => Node {
            kind: if *circles { "RadialGradient" } else { "LinearGradient" },
            stops: Some(stops + after),
            spread: Some(spread_name(*spread)),
            linear: *linear,
            ..all
        },
        Is::Soft { source, tinted, inverse, linear } => Node {
            kind: "SoftPicture",
            source: Some(*source),
            tinted: *tinted,
            inverse: *inverse,
            linear: *linear,
            ..all
        },
        Is::Image { data, pixelated, tinted } => {
            Node { kind: "ImagePaint", image: Some(at[*data as usize]), pixelated: *pixelated, tinted: *tinted, ..all }
        }
        Is::Path(form) => {
            let ends = form.stroke.map(|(cap, join)| (cap_name(cap), join_name(join)));
            Node {
                kind: "Path2D",
                outline: form.outline.map(|o| at[o as usize]),
                even_odd: form.even_odd,
                cap: ends.map(|e| e.0),
                join: ends.map(|e| e.1.0),
                miter_limit: ends.map(|e| e.1.1),
                fill_paint: form.fill_paint.as_ref().map(place),
                stroke_paint: form.stroke_paint.as_ref().map(place),
                ..all
            }
        }
    }
}
