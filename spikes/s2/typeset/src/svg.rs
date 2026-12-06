//! S2 spike: measure what `usvg` keeps when importing real SVG illustration sets into a
//! Palladion-style animatable node tree (ids, groups, flattening, drops). Never production code.
//!
//! `import` scans the source XML with roxmltree (what an author wrote), imports it with usvg
//! (what Palladion would get), walks the usvg tree into a minimal node tree, and diffs the two.

use std::cell::RefCell;
use std::collections::{BTreeMap, HashMap, HashSet};
use std::sync::{Arc, OnceLock};
use std::time::Instant;

use serde::Serialize;
use usvg::fontdb;

// ---------------------------------------------------------------------------------------------
// usvg warning capture (log crate -> thread-local buffer)

thread_local! {
    static LOG_BUF: RefCell<Vec<String>> = const { RefCell::new(Vec::new()) };
}

struct CaptureLogger;
impl log::Log for CaptureLogger {
    fn enabled(&self, m: &log::Metadata) -> bool {
        m.level() <= log::Level::Warn
    }
    fn log(&self, r: &log::Record) {
        if self.enabled(r.metadata()) {
            let msg = format!("{}: {}", r.level(), r.args());
            LOG_BUF.with(|b| b.borrow_mut().push(msg));
        }
    }
    fn flush(&self) {}
}
static LOGGER: CaptureLogger = CaptureLogger;

fn install_logger() {
    static ONCE: OnceLock<()> = OnceLock::new();
    ONCE.get_or_init(|| {
        if log::set_logger(&LOGGER).is_ok() {
            log::set_max_level(log::LevelFilter::Warn);
        }
    });
}

// ---------------------------------------------------------------------------------------------
// Fonts: system fonts + Typst bundled fonts, loaded once.

pub struct FontInfo {
    pub db: Arc<fontdb::Database>,
    pub faces: usize,
    pub load_ms: f64,
}

pub fn fonts() -> &'static FontInfo {
    static DB: OnceLock<FontInfo> = OnceLock::new();
    DB.get_or_init(|| {
        let t = Instant::now();
        let mut db = fontdb::Database::new();
        db.load_system_fonts();
        for data in typst_assets::fonts() {
            db.load_font_data(data.to_vec());
        }
        let faces = db.len();
        FontInfo { db: Arc::new(db), faces, load_ms: t.elapsed().as_secs_f64() * 1e3 }
    })
}

fn options() -> usvg::Options<'static> {
    let mut opt = usvg::Options { fontdb: fonts().db.clone(), ..Default::default() };
    // Untrusted input: never let an SVG make the importer read other files. External
    // `<image href="file">` is counted as dropped instead (data: URLs still resolve).
    opt.image_href_resolver.resolve_string = Box::new(|_, _| None);
    opt.resources_dir = None;
    opt
}

// ---------------------------------------------------------------------------------------------
// Minimal Palladion-style node tree

#[derive(Serialize, Debug)]
#[serde(tag = "kind")]
pub enum PNode {
    Group {
        #[serde(skip_serializing_if = "Option::is_none")]
        id: Option<String>,
        transform: [f32; 6],
        opacity: f32,
        clip: bool,
        mask: bool,
        filters: usize,
        children: Vec<PNode>,
    },
    Path {
        #[serde(skip_serializing_if = "Option::is_none")]
        id: Option<String>,
        fill: Option<&'static str>,
        stroke: Option<&'static str>,
        visible: bool,
    },
    Image {
        #[serde(skip_serializing_if = "Option::is_none")]
        id: Option<String>,
        format: &'static str,
    },
    Text {
        #[serde(skip_serializing_if = "Option::is_none")]
        id: Option<String>,
        flattened: bool,
        glyph_paths: usize,
        text: String,
    },
}

fn opt_id(s: &str) -> Option<String> {
    (!s.is_empty()).then(|| s.to_string())
}

fn paint_kind(p: &usvg::Paint) -> &'static str {
    match p {
        usvg::Paint::Color(_) => "color",
        usvg::Paint::LinearGradient(_) => "linear",
        usvg::Paint::RadialGradient(_) => "radial",
        usvg::Paint::Pattern(_) => "pattern",
    }
}

fn count_paths(g: &usvg::Group) -> usize {
    g.children()
        .iter()
        .map(|n| match n {
            usvg::Node::Group(g) => count_paths(g),
            usvg::Node::Path(_) => 1,
            _ => 0,
        })
        .sum()
}

fn ts6(t: usvg::Transform) -> [f32; 6] {
    [t.sx, t.ky, t.kx, t.sy, t.tx, t.ty]
}

fn convert_group(g: &usvg::Group) -> PNode {
    PNode::Group {
        id: opt_id(g.id()),
        transform: ts6(g.transform()),
        opacity: g.opacity().get(),
        clip: g.clip_path().is_some(),
        mask: g.mask().is_some(),
        filters: g.filters().len(),
        children: g.children().iter().map(convert_node).collect(),
    }
}

fn convert_node(n: &usvg::Node) -> PNode {
    match n {
        usvg::Node::Group(g) => convert_group(g),
        usvg::Node::Path(p) => PNode::Path {
            id: opt_id(p.id()),
            fill: p.fill().map(|f| paint_kind(f.paint())),
            stroke: p.stroke().map(|s| paint_kind(s.paint())),
            visible: p.is_visible(),
        },
        usvg::Node::Image(i) => PNode::Image {
            id: opt_id(i.id()),
            format: match i.kind() {
                usvg::ImageKind::JPEG(_) => "jpeg",
                usvg::ImageKind::PNG(_) => "png",
                usvg::ImageKind::GIF(_) => "gif",
                usvg::ImageKind::WEBP(_) => "webp",
                usvg::ImageKind::SVG(_) => "svg",
            },
        },
        usvg::Node::Text(t) => {
            let glyph_paths = count_paths(t.flattened());
            PNode::Text {
                id: opt_id(t.id()),
                flattened: glyph_paths > 0,
                glyph_paths,
                text: t.chunks().iter().map(|c| c.text()).collect::<Vec<_>>().join(""),
            }
        }
    }
}

// ---------------------------------------------------------------------------------------------
// Report

#[derive(Serialize, Default, Debug)]
pub struct SourceStats {
    pub elements: u32,
    pub svg_ns_elements: u32,
    /// Elements outside the SVG namespace, by prefix (inkscape, sodipodi, rdf, cc, dc, i, x, ...).
    pub foreign_ns_elements: BTreeMap<String, u32>,
    pub by_tag: BTreeMap<String, u32>,
    pub with_id: u32,
    pub groups: u32,
    pub groups_with_id: u32,
    /// rect/circle/ellipse/line/polyline/polygon/path
    pub shapes: BTreeMap<String, u32>,
    pub uses: u32,
    pub symbols: u32,
    pub texts: u32,
    pub tspans: u32,
    pub text_paths: u32,
    pub style_elements: u32,
    pub class_attrs: u32,
    pub distinct_classes: u32,
    pub style_attrs: u32,
    pub filters: u32,
    pub filter_refs: u32,
    pub masks: u32,
    pub mask_refs: u32,
    pub clip_paths: u32,
    pub clip_refs: u32,
    pub patterns: u32,
    pub gradients: u32,
    pub markers: u32,
    pub marker_refs: u32,
    pub images_embedded: u32,
    pub images_external: u32,
    pub switches: u32,
    pub nested_svg: u32,
    pub animation: u32,
    pub foreign_objects: u32,
    pub scripts: u32,
    pub display_none: u32,
    pub display_none_subtree_elements: u32,
    pub unknown_svg_tags: BTreeMap<String, u32>,
    /// Author-facing names usvg never carries: `inkscape:label` (Inkscape layer/object names)
    /// and `data-name` (Illustrator layer names when ids were mangled).
    pub inkscape_labels: u32,
    pub inkscape_layers: u32,
    pub data_name_attrs: u32,
}

#[derive(Serialize, Default, Debug)]
pub struct TreeStats {
    pub nodes: u32,
    pub groups: u32,
    pub groups_with_id: u32,
    pub paths: u32,
    pub paths_invisible: u32,
    pub images: u32,
    pub texts: u32,
    pub texts_flattened: u32,
    pub glyph_paths: u32,
    pub max_depth: u32,
    pub clip_groups: u32,
    pub mask_groups: u32,
    pub filter_groups: u32,
    /// Ids that occur on more than one tree node.
    pub duplicate_ids: u32,
    pub res_linear_gradients: u32,
    pub res_radial_gradients: u32,
    pub res_patterns: u32,
    pub res_clip_paths: u32,
    pub res_masks: u32,
    pub res_filters: u32,
}

#[derive(Serialize, Default, Debug)]
pub struct IdStats {
    pub source_ids: u32,
    /// Distinct source ids present on a node of the main render tree.
    pub on_tree_nodes: u32,
    /// Present only on nodes inside clip/mask/pattern subtrees.
    pub on_resource_subtree_nodes: u32,
    /// Drawable elements (g/a/shapes/use/image/text/tspan/textPath/svg/switch).
    pub drawable: u32,
    pub drawable_survived: u32,
    /// Drawable elements in the rendered flow: not in defs/symbol/marker/clipPath/mask/pattern,
    /// not under display:none. The number an animator cares about.
    pub rendered_drawable: u32,
    pub rendered_drawable_survived: u32,
    /// Lost rendered-drawable ids, by `tag:reason`.
    pub rendered_drawable_lost: BTreeMap<String, u32>,
    /// Lost drawable ids outside the rendered flow, by `tag:context`.
    pub nonrendered_drawable_lost: BTreeMap<String, u32>,
    /// Paint servers / clip / mask / filter / marker / symbol ids, by `tag:fate`
    /// (`kept-as-resource` = id on a tree resource; `not-a-node` otherwise).
    pub resource_ids: BTreeMap<String, u32>,
    /// Ids on metadata/editor/other elements (never nodes), by tag.
    pub other_ids: BTreeMap<String, u32>,
    /// For surviving ids: nearest surviving-id ancestor in the tree equals the one in the source.
    pub ancestry_match: u32,
    pub ancestry_mismatch: u32,
    pub lost_examples: Vec<String>,
    pub ancestry_mismatch_examples: Vec<String>,
}

#[derive(Serialize, Default, Debug)]
pub struct GroupStats {
    pub source_g: u32,
    pub source_named_g: u32,
    /// Named `<g>`s in the rendered flow (not in defs/templates, not display:none).
    pub rendered_named_g: u32,
    pub rendered_named_g_survived: u32,
    pub tree_groups: u32,
    pub tree_named_groups: u32,
    /// Tree groups with no id: usvg-synthesized (transform/opacity/clip/filter carrier on a
    /// non-g element, root viewBox transform, marker/use internals, ids stripped in use copies).
    pub tree_anonymous_groups: u32,
}

#[derive(Serialize, Default, Debug)]
pub struct Flattened {
    pub shapes_to_paths: u32,
    pub use_instanced: u32,
    pub css_style_elements_resolved: u32,
    pub class_attrs_resolved: u32,
    pub text_to_paths: u32,
    pub marker_refs_to_paths: u32,
    pub nested_svg_to_groups: u32,
    pub switch_resolved: u32,
}

#[derive(Serialize, Default, Debug)]
pub struct Dropped {
    pub display_none_subtree_elements: u32,
    pub foreign_ns_elements: u32,
    pub metadata_title_desc: u32,
    pub scripts: u32,
    pub foreign_objects: u32,
    pub animation_elements: u32,
    pub unknown_svg_elements: u32,
    pub external_images: u32,
    pub images_not_imported: u32,
    pub texts_not_imported: u32,
    pub invisible_paths_kept: u32,
}

#[derive(Serialize, Default, Debug)]
pub struct Report {
    pub file: String,
    pub bytes: usize,
    pub xml_error: Option<String>,
    pub usvg_error: Option<String>,
    pub panic: Option<String>,
    pub warnings: Vec<String>,
    pub scan_ms: f64,
    pub usvg_ms: f64,
    pub walk_ms: f64,
    pub source: SourceStats,
    pub tree: TreeStats,
    pub ids: IdStats,
    pub groups: GroupStats,
    pub flattened: Flattened,
    pub dropped: Dropped,
    #[serde(skip_serializing_if = "Option::is_none")]
    pub node_tree: Option<PNode>,
}

impl Report {
    pub fn failed(&self) -> bool {
        self.xml_error.is_some() || self.usvg_error.is_some() || self.panic.is_some()
    }
}

// ---------------------------------------------------------------------------------------------
// Source scan

const SVG_NS: &str = "http://www.w3.org/2000/svg";
const SHAPES: &[&str] = &["rect", "circle", "ellipse", "line", "polyline", "polygon", "path"];
const DRAWABLE: &[&str] = &[
    "g", "a", "rect", "circle", "ellipse", "line", "polyline", "polygon", "path", "use", "image",
    "text", "tspan", "textPath", "tref", "svg", "switch", "foreignObject",
];
const RESOURCE: &[&str] = &[
    "linearGradient", "radialGradient", "stop", "pattern", "clipPath", "mask", "filter", "marker",
    "symbol", "solidColor", "meshgradient", "hatch",
];
const ANIMATION: &[&str] = &["animate", "animateTransform", "animateMotion", "animateColor", "set", "mpath"];
const KNOWN_OTHER: &[&str] = &[
    "defs", "metadata", "title", "desc", "style", "script", "view", "cursor", "font", "font-face",
    "glyph", "missing-glyph", "hkern", "vkern", "color-profile", "font-face-src", "font-face-uri",
    "font-face-name", "font-face-format", "altGlyph", "altGlyphDef", "glyphRef",
];
/// Ancestors that take an element out of the rendered flow.
const NONRENDER_CTX: &[&str] = &["defs", "symbol", "marker", "clipPath", "mask", "pattern"];

struct SrcId {
    tag: String,
    /// Nearest non-rendered context ancestor (or `display:none`, `switch-branch`).
    ctx: Option<&'static str>,
    in_text: bool,
    in_switch: bool,
    root: bool,
    /// Ids of ancestors (closest first).
    ancestors: Vec<String>,
}

fn style_has(n: &roxmltree::Node, prop: &str, val: &str) -> bool {
    if n.attribute(prop) == Some(val) {
        return true;
    }
    n.attribute("style").is_some_and(|s| {
        s.split(';').any(|d| {
            let mut kv = d.splitn(2, ':');
            kv.next().map(str::trim) == Some(prop) && kv.next().map(str::trim) == Some(val)
        })
    })
}

fn style_mentions(n: &roxmltree::Node, prop: &str) -> bool {
    n.attribute(prop).is_some_and(|v| v != "none")
        || n.attribute("style").is_some_and(|s| {
            s.split(';').any(|d| {
                let mut kv = d.splitn(2, ':');
                kv.next().map(str::trim) == Some(prop) && kv.next().map(str::trim) != Some("none")
            })
        })
}

fn href<'a>(n: &roxmltree::Node<'a, '_>) -> Option<&'a str> {
    n.attribute(("http://www.w3.org/1999/xlink", "href")).or_else(|| n.attribute("href"))
}

fn ns_label(n: &roxmltree::Node) -> String {
    match n.tag_name().namespace() {
        None => "(none)".into(),
        Some(ns) => n.lookup_prefix(ns).map(str::to_string).unwrap_or_else(|| ns.to_string()),
    }
}

fn scan(doc: &roxmltree::Document, s: &mut SourceStats, ids: &mut HashMap<String, SrcId>) {
    let mut classes = HashSet::new();
    let mut id_stack: Vec<String> = Vec::new();
    scan_node(doc.root_element(), s, ids, &mut classes, &mut id_stack, None, false, false, false);
    s.distinct_classes = classes.len() as u32;
}

#[allow(clippy::too_many_arguments)]
fn scan_node(
    n: roxmltree::Node,
    s: &mut SourceStats,
    ids: &mut HashMap<String, SrcId>,
    classes: &mut HashSet<String>,
    id_stack: &mut Vec<String>,
    ctx: Option<&'static str>,
    hidden: bool,
    in_text: bool,
    in_switch: bool,
) {
    s.elements += 1;
    let is_svg = n.tag_name().namespace() == Some(SVG_NS) || n.tag_name().namespace().is_none();
    let tag = n.tag_name().name();
    let self_hidden = style_has(&n, "display", "none");
    let hidden_here = hidden || self_hidden;
    if hidden_here {
        s.display_none_subtree_elements += 1;
    }
    if self_hidden && !hidden {
        s.display_none += 1;
    }
    let full_tag = if is_svg { tag.to_string() } else { format!("{}:{}", ns_label(&n), tag) };

    if is_svg {
        s.svg_ns_elements += 1;
        *s.by_tag.entry(tag.to_string()).or_default() += 1;
        match tag {
            "g" => s.groups += 1,
            "use" => s.uses += 1,
            "symbol" => s.symbols += 1,
            "text" => s.texts += 1,
            "tspan" => s.tspans += 1,
            "textPath" => s.text_paths += 1,
            "style" => s.style_elements += 1,
            "filter" => s.filters += 1,
            "mask" => s.masks += 1,
            "clipPath" => s.clip_paths += 1,
            "pattern" => s.patterns += 1,
            "linearGradient" | "radialGradient" => s.gradients += 1,
            "marker" => s.markers += 1,
            "switch" => s.switches += 1,
            "svg" if n.parent_element().is_some() => s.nested_svg += 1,
            "foreignObject" => s.foreign_objects += 1,
            "script" => s.scripts += 1,
            "image" => {
                if href(&n).is_some_and(|h| h.trim_start().starts_with("data:")) {
                    s.images_embedded += 1
                } else {
                    s.images_external += 1
                }
            }
            _ => {}
        }
        if SHAPES.contains(&tag) {
            *s.shapes.entry(tag.to_string()).or_default() += 1;
        }
        if ANIMATION.contains(&tag) {
            s.animation += 1;
        }
        if !(DRAWABLE.contains(&tag)
            || RESOURCE.contains(&tag)
            || ANIMATION.contains(&tag)
            || KNOWN_OTHER.contains(&tag)
            || tag.starts_with("fe"))
        {
            *s.unknown_svg_tags.entry(tag.to_string()).or_default() += 1;
        }
    } else {
        *s.foreign_ns_elements.entry(ns_label(&n)).or_default() += 1;
    }
    if let Some(c) = n.attribute("class") {
        s.class_attrs += 1;
        classes.extend(c.split_whitespace().map(str::to_string));
    }
    if n.has_attribute("style") {
        s.style_attrs += 1;
    }
    const INKSCAPE_NS: &str = "http://www.inkscape.org/namespaces/inkscape";
    s.inkscape_labels += n.has_attribute((INKSCAPE_NS, "label")) as u32;
    s.inkscape_layers += (n.attribute((INKSCAPE_NS, "groupmode")) == Some("layer")) as u32;
    s.data_name_attrs += n.has_attribute("data-name") as u32;
    if style_mentions(&n, "filter") {
        s.filter_refs += 1;
    }
    if style_mentions(&n, "mask") {
        s.mask_refs += 1;
    }
    if style_mentions(&n, "clip-path") {
        s.clip_refs += 1;
    }
    if ["marker", "marker-start", "marker-mid", "marker-end"].iter().any(|p| style_mentions(&n, p)) {
        s.marker_refs += 1;
    }

    let id = n.attribute("id").filter(|v| !v.is_empty());
    if let Some(id) = id {
        s.with_id += 1;
        if is_svg && tag == "g" {
            s.groups_with_id += 1;
        }
        let eff_ctx = if hidden_here { Some("display:none") } else { ctx };
        ids.entry(id.to_string()).or_insert_with(|| SrcId {
            tag: full_tag.clone(),
            ctx: eff_ctx,
            in_text,
            in_switch,
            root: n.parent_element().is_none(),
            ancestors: id_stack.iter().rev().cloned().collect(),
        });
        id_stack.push(id.to_string());
    }

    let child_ctx = if is_svg && NONRENDER_CTX.contains(&tag) {
        NONRENDER_CTX.iter().copied().find(|t| *t == tag)
    } else {
        ctx
    };
    let child_text = in_text || (is_svg && tag == "text");
    let child_switch = in_switch || (is_svg && tag == "switch");
    for c in n.children().filter(|c| c.is_element()) {
        scan_node(c, s, ids, classes, id_stack, child_ctx, hidden_here, child_text, child_switch);
    }
    if id.is_some() {
        id_stack.pop();
    }
}

// ---------------------------------------------------------------------------------------------
// Tree walk

#[derive(Default)]
struct Walk {
    /// id -> (count, nearest id'd ancestor in tree)
    ids: HashMap<String, (u32, Option<String>)>,
    sub_ids: HashSet<String>,
}

fn walk(g: &usvg::Group, depth: u32, anc: Option<&str>, st: &mut TreeStats, w: &mut Walk) {
    st.max_depth = st.max_depth.max(depth);
    for n in g.children() {
        st.nodes += 1;
        let id = n.id();
        if !id.is_empty() {
            let e = w.ids.entry(id.to_string()).or_insert((0, anc.map(str::to_string)));
            e.0 += 1;
        }
        let next_anc = if id.is_empty() { anc } else { Some(id) };
        match n {
            usvg::Node::Group(c) => {
                st.groups += 1;
                if !id.is_empty() {
                    st.groups_with_id += 1;
                }
                st.clip_groups += c.clip_path().is_some() as u32;
                st.mask_groups += c.mask().is_some() as u32;
                st.filter_groups += !c.filters().is_empty() as u32;
                walk(c, depth + 1, next_anc, st, w);
            }
            usvg::Node::Path(p) => {
                st.paths += 1;
                st.paths_invisible += !p.is_visible() as u32;
            }
            usvg::Node::Image(_) => st.images += 1,
            usvg::Node::Text(t) => {
                st.texts += 1;
                let gp = count_paths(t.flattened()) as u32;
                st.glyph_paths += gp;
                st.texts_flattened += (gp > 0) as u32;
            }
        }
    }
}

fn collect_sub_ids(g: &usvg::Group, out: &mut HashSet<String>) {
    for n in g.children() {
        if !n.id().is_empty() {
            out.insert(n.id().to_string());
        }
        if let usvg::Node::Group(c) = n {
            collect_sub_ids(c, out);
        }
    }
}

// ---------------------------------------------------------------------------------------------
// Entry points

pub fn import(path: &std::path::Path) -> Report {
    match std::fs::read(path) {
        Ok(data) => import_data(&path.display().to_string(), &data, false),
        Err(e) => Report { file: path.display().to_string(), xml_error: Some(format!("read: {e}")), ..Default::default() },
    }
}

/// `keep_tree` attaches the converted Palladion node tree to the report.
pub fn import_data(name: &str, data: &[u8], keep_tree: bool) -> Report {
    install_logger();
    let opt = options();
    let mut r = Report { file: name.to_string(), bytes: data.len(), ..Default::default() };

    // (a) source scan
    let t = Instant::now();
    let text = match std::str::from_utf8(data) {
        Ok(t) => t,
        Err(e) => {
            r.xml_error = Some(format!("utf8: {e}"));
            return r;
        }
    };
    let xml_opt = roxmltree::ParsingOptions { allow_dtd: true, ..Default::default() };
    let mut src_ids = HashMap::new();
    match roxmltree::Document::parse_with_options(text, xml_opt) {
        Ok(doc) => scan(&doc, &mut r.source, &mut src_ids),
        Err(e) => {
            r.xml_error = Some(e.to_string());
            return r;
        }
    }
    r.scan_ms = t.elapsed().as_secs_f64() * 1e3;

    // (b) usvg import
    LOG_BUF.with(|b| b.borrow_mut().clear());
    let t = Instant::now();
    let res = std::panic::catch_unwind(std::panic::AssertUnwindSafe(|| usvg::Tree::from_data(data, &opt)));
    r.usvg_ms = t.elapsed().as_secs_f64() * 1e3;
    r.warnings = LOG_BUF.with(|b| std::mem::take(&mut *b.borrow_mut()));
    let tree = match res {
        Ok(Ok(tree)) => tree,
        Ok(Err(e)) => {
            r.usvg_error = Some(e.to_string());
            return r;
        }
        Err(p) => {
            r.panic = Some(
                p.downcast_ref::<String>().cloned().or_else(|| p.downcast_ref::<&str>().map(|s| s.to_string())).unwrap_or_default(),
            );
            return r;
        }
    };

    // (c) walk into the node tree
    let t = Instant::now();
    let node_tree = convert_group(tree.root());
    let mut w = Walk::default();
    walk(tree.root(), 0, None, &mut r.tree, &mut w);
    for c in tree.clip_paths() {
        collect_sub_ids(c.root(), &mut w.sub_ids);
    }
    for m in tree.masks() {
        collect_sub_ids(m.root(), &mut w.sub_ids);
    }
    for p in tree.patterns() {
        collect_sub_ids(p.root(), &mut w.sub_ids);
    }
    r.walk_ms = t.elapsed().as_secs_f64() * 1e3;
    if keep_tree {
        r.node_tree = Some(node_tree);
    }

    let ts = &mut r.tree;
    ts.duplicate_ids = w.ids.values().filter(|(c, _)| *c > 1).count() as u32;
    ts.res_linear_gradients = tree.linear_gradients().len() as u32;
    ts.res_radial_gradients = tree.radial_gradients().len() as u32;
    ts.res_patterns = tree.patterns().len() as u32;
    ts.res_clip_paths = tree.clip_paths().len() as u32;
    ts.res_masks = tree.masks().len() as u32;
    ts.res_filters = tree.filters().len() as u32;
    let mut resource_ids: HashSet<&str> = HashSet::new();
    resource_ids.extend(tree.linear_gradients().iter().map(|x| x.id()));
    resource_ids.extend(tree.radial_gradients().iter().map(|x| x.id()));
    resource_ids.extend(tree.patterns().iter().map(|x| x.id()));
    resource_ids.extend(tree.clip_paths().iter().map(|x| x.id()));
    resource_ids.extend(tree.masks().iter().map(|x| x.id()));
    resource_ids.extend(tree.filters().iter().map(|x| x.id()));

    // (d) id / group diff
    let ids = &mut r.ids;
    let groups = &mut r.groups;
    ids.source_ids = src_ids.len() as u32;
    let mut sorted: Vec<_> = src_ids.iter().collect();
    sorted.sort_by(|a, b| a.0.cmp(b.0));
    for (id, si) in sorted {
        let on_tree = w.ids.contains_key(id.as_str());
        ids.on_tree_nodes += on_tree as u32;
        ids.on_resource_subtree_nodes += (!on_tree && w.sub_ids.contains(id.as_str())) as u32;
        let tag = si.tag.as_str();
        if si.root {
            // The root <svg> is the asset itself, never a node.
            *ids.other_ids.entry(format!("{tag}(root)")).or_default() += 1;
        } else if DRAWABLE.contains(&tag) {
            ids.drawable += 1;
            ids.drawable_survived += on_tree as u32;
            let rendered = si.ctx.is_none();
            if tag == "g" && rendered {
                groups.rendered_named_g += 1;
                groups.rendered_named_g_survived += on_tree as u32;
            }
            if rendered {
                ids.rendered_drawable += 1;
                ids.rendered_drawable_survived += on_tree as u32;
                if !on_tree {
                    let reason = if si.in_switch {
                        "switch-branch"
                    } else if matches!(tag, "tspan" | "textPath" | "tref") {
                        "text-subelement"
                    } else if tag == "text" {
                        "text-not-imported"
                    } else if si.in_text {
                        "inside-text"
                    } else if matches!(tag, "foreignObject") {
                        "unsupported"
                    } else if w.sub_ids.contains(id.as_str()) {
                        "only-in-resource-subtree"
                    } else {
                        // degenerate geometry (moveto-only path, zero/invalid rect size),
                        // invalid clip/mask/filter reference, or CSS display:none.
                        "dropped-by-usvg"
                    };
                    *ids.rendered_drawable_lost.entry(format!("{tag}:{reason}")).or_default() += 1;
                    if ids.lost_examples.len() < 12 {
                        ids.lost_examples.push(format!("{id} <{tag}> {reason}"));
                    }
                }
            } else if !on_tree {
                let c = si.ctx.unwrap_or("?");
                *ids.nonrendered_drawable_lost.entry(format!("{tag}:in-{c}")).or_default() += 1;
            }
        } else if RESOURCE.contains(&tag) || tag.starts_with("fe") {
            let fate = if resource_ids.contains(id.as_str()) { "kept-as-resource" } else { "not-a-node" };
            *ids.resource_ids.entry(format!("{tag}:{fate}")).or_default() += 1;
        } else {
            *ids.other_ids.entry(tag.to_string()).or_default() += 1;
        }
        if on_tree {
            let src_anc = si.ancestors.iter().find(|a| w.ids.contains_key(a.as_str()));
            let tree_anc = &w.ids[id.as_str()].1;
            if src_anc == tree_anc.as_ref() {
                ids.ancestry_match += 1;
            } else {
                ids.ancestry_mismatch += 1;
                if ids.ancestry_mismatch_examples.len() < 8 {
                    ids.ancestry_mismatch_examples.push(format!("{id}: source {src_anc:?} tree {tree_anc:?}"));
                }
            }
        }
    }
    let s = &r.source;
    groups.source_g = s.groups;
    groups.source_named_g = s.groups_with_id;
    groups.tree_groups = r.tree.groups;
    groups.tree_named_groups = r.tree.groups_with_id;
    groups.tree_anonymous_groups = r.tree.groups - r.tree.groups_with_id;

    r.flattened = Flattened {
        shapes_to_paths: s.shapes.iter().filter(|(k, _)| k.as_str() != "path").map(|(_, v)| v).sum(),
        use_instanced: s.uses,
        css_style_elements_resolved: s.style_elements,
        class_attrs_resolved: s.class_attrs,
        text_to_paths: r.tree.texts_flattened,
        marker_refs_to_paths: s.marker_refs,
        nested_svg_to_groups: s.nested_svg,
        switch_resolved: s.switches,
    };
    r.dropped = Dropped {
        display_none_subtree_elements: s.display_none_subtree_elements,
        foreign_ns_elements: s.foreign_ns_elements.values().sum(),
        metadata_title_desc: ["metadata", "title", "desc"].iter().map(|t| s.by_tag.get(*t).copied().unwrap_or(0)).sum(),
        scripts: s.scripts,
        foreign_objects: s.foreign_objects,
        animation_elements: s.animation,
        unknown_svg_elements: s.unknown_svg_tags.values().sum(),
        external_images: s.images_external,
        images_not_imported: (s.images_embedded + s.images_external).saturating_sub(r.tree.images),
        texts_not_imported: s.texts.saturating_sub(r.tree.texts),
        invisible_paths_kept: r.tree.paths_invisible,
    };
    r
}

/// Hand-written file an animator would target by id: nested named groups, a `<use>` of a named
/// symbol, CSS classes, text with a named tspan.
pub const SELFTEST_SVG: &str = r##"<svg xmlns="http://www.w3.org/2000/svg" xmlns:xlink="http://www.w3.org/1999/xlink" viewBox="0 0 200 200">
  <style>.skin { fill: #f2c39b } .shirt { fill: #3366cc; stroke: #112244 }</style>
  <defs>
    <linearGradient id="sky"><stop offset="0" stop-color="#9cf"/><stop offset="1" stop-color="#fff"/></linearGradient>
    <symbol id="star" viewBox="0 0 10 10"><path id="star-shape" d="M5 0 L6 4 L10 4 L7 6 L8 10 L5 7 L2 10 L3 6 L0 4 L4 4 Z" fill="gold"/></symbol>
  </defs>
  <rect id="background" width="200" height="200" fill="url(#sky)"/>
  <g id="character">
    <g id="body"><rect id="torso" class="shirt" x="80" y="80" width="40" height="60"/></g>
    <g id="arm" transform="rotate(10 120 85)">
      <rect id="upper-arm" class="shirt" x="120" y="85" width="30" height="10"/>
      <g id="hand"><circle id="palm" class="skin" cx="155" cy="90" r="6"/></g>
    </g>
    <g id="head"><circle id="face" class="skin" cx="100" cy="60" r="18"/></g>
    <g id="empty-group"/>
    <g id="plain-wrapper"><g id="inner"><ellipse id="eye" cx="94" cy="56" rx="2" ry="3"/></g></g>
  </g>
  <use id="star-1" xlink:href="#star" x="20" y="20" width="20" height="20"/>
  <use id="star-2" href="#star" x="160" y="20" width="20" height="20"/>
  <use id="torso-copy" href="#torso" x="-60"/>
  <text id="caption" x="100" y="185" text-anchor="middle" font-family="New Computer Modern" font-size="14">Hello <tspan id="word">world</tspan></text>
  <g id="hidden-layer" style="display:none"><rect id="hidden-rect" width="10" height="10"/></g>
  <path id="invisible" d="M0 0 L10 10" fill="none" stroke="none"/>
</svg>
"##;
