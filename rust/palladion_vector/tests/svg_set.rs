//! A set of real files against a second reading of each: every element that draws has its node, in its
//! place under its named ancestors, and every definition it names is the one its node uses.
//!
//! `PLD_SVG_SET` names a directory; without it there is nothing to do. The files are not committed.
use std::collections::HashMap;
use std::path::{Path, PathBuf};

use palladion_vector::svg::{Fonts, Import, Kind, Node, NodeId, Paint, import};
use usvg::roxmltree::{self, Node as Element};

const XLINK: &str = "http://www.w3.org/1999/xlink";
const SHAPES: &[&str] = &["path", "rect", "circle", "ellipse", "line", "polyline", "polygon"];

/// What the source says about one element at one place in the drawing (`use` puts it at several).
struct Expected {
    element: String,
    id: Option<String>,
    classes: Vec<String>,
    line: u32,
    parent: Option<usize>,
    /// It draws something, so it has a node; a container may have none.
    draws: bool,
    /// The property and the id of the definition it names.
    refers: Vec<(&'static str, String)>,
}

#[derive(Clone, Default)]
struct Inherited {
    fill: Option<String>,
    stroke: Option<String>,
    hidden: bool,
}

struct Reading<'a, 'i> {
    ids: HashMap<&'a str, Element<'a, 'i>>,
    sheet: simplecss::StyleSheet<'a>,
    text: &'a str,
    out: Vec<Expected>,
}

#[derive(Clone, Copy)]
struct Css<'a, 'i>(Element<'a, 'i>);

impl simplecss::Element for Css<'_, '_> {
    fn parent_element(&self) -> Option<Self> {
        self.0.parent_element().map(Css)
    }
    fn prev_sibling_element(&self) -> Option<Self> {
        self.0.prev_sibling_element().map(Css)
    }
    fn has_local_name(&self, name: &str) -> bool {
        self.0.tag_name().name() == name
    }
    fn attribute_matches(&self, name: &str, op: simplecss::AttributeOperator) -> bool {
        self.0.attribute(name).is_some_and(|v| op.matches(v))
    }
    fn pseudo_class_matches(&self, _: simplecss::PseudoClass) -> bool {
        false
    }
}

fn named(value: &str) -> Option<String> {
    let inner = value.trim().strip_prefix("url(")?.split(')').next()?;
    Some(inner.trim_matches(['"', '\'', ' ']).strip_prefix('#')?.to_string())
}

impl<'a, 'i> Reading<'a, 'i> {
    fn value(&self, n: Element<'a, 'i>, name: &str) -> Option<&'a str> {
        let style = n.attribute("style").unwrap_or("");
        let inline = simplecss::DeclarationTokenizer::from(style).filter(|d| d.name == name).last();
        let ruled = || {
            let rules = self.sheet.rules.iter().filter(|r| r.selector.matches(&Css(n)));
            rules.flat_map(|r| &r.declarations).filter(|d| d.name == name).last().map(|d| d.value)
        };
        inline.map(|d| d.value).or_else(ruled).or_else(|| n.attribute(name)).map(str::trim)
    }

    fn visit(&mut self, n: Element<'a, 'i>, parent: Option<usize>, from: &Inherited, depth: usize) {
        let name = n.tag_name().name();
        let foreign = n.tag_name().namespace().is_some_and(|ns| ns != "http://www.w3.org/2000/svg");
        if !n.is_element() || foreign || depth > 200 || self.value(n, "display") == Some("none") {
            return;
        }
        let container = matches!(name, "g" | "a" | "svg" | "use" | "symbol" | "switch");
        if !(container || SHAPES.contains(&name) || matches!(name, "text" | "image")) {
            return;
        }
        // A symbol is drawn by what uses it.
        if name == "symbol" && !parent.is_some_and(|p| self.out[p].element == "use") {
            return;
        }
        let mut now = from.clone();
        for (property, slot) in [("fill", &mut now.fill), ("stroke", &mut now.stroke)] {
            match self.value(n, property) {
                None | Some("inherit") => {}
                Some(v) => *slot = Some(v.to_string()),
            }
        }
        match self.value(n, "visibility") {
            Some("visible") => now.hidden = false,
            Some("hidden" | "collapse") => now.hidden = true,
            _ => {}
        }
        let mut refers = Vec::new();
        for property in ["clip-path", "mask", "filter"] {
            refers.extend(self.value(n, property).and_then(named).map(|id| (property, id)));
        }
        if SHAPES.contains(&name) && has_extent(n, self) {
            refers.extend(now.fill.as_deref().and_then(named).map(|id| ("fill", id)));
            refers.extend(now.stroke.as_deref().and_then(named).map(|id| ("stroke", id)));
        }
        refers.retain(|(_, id)| self.ids.contains_key(id.as_str()));
        let painted = |p: &Option<String>, first: &str| p.as_deref().unwrap_or(first) != "none";
        let start = n.range().start;
        let expected = Expected {
            element: name.to_string(),
            id: n.attribute("id").map(|s| s.trim().to_string()).filter(|s| !s.is_empty()),
            classes: n.attribute("class").unwrap_or("").split_whitespace().map(str::to_string).collect(),
            line: self.text[..start].matches('\n').count() as u32 + 1,
            parent,
            draws: SHAPES.contains(&name)
                && !now.hidden
                && (painted(&now.fill, "black") || painted(&now.stroke, "none"))
                && has_extent(n, self),
            refers,
        };
        self.out.push(expected);
        let at = Some(self.out.len() - 1);
        if name == "use" {
            let target = n.attribute((XLINK, "href")).or_else(|| n.attribute("href"));
            if let Some(&to) = target.and_then(|t| self.ids.get(t.trim().strip_prefix('#')?)) {
                if !to.ancestors().any(|a| a == n) {
                    self.visit(to, at, &now, depth + 1);
                }
            }
        } else if name == "switch" {
            let takes = |c: &Element| {
                c.is_element()
                    && (matches!(c.tag_name().name(), "g" | "a" | "svg" | "use" | "switch" | "text" | "image")
                        || SHAPES.contains(&c.tag_name().name()))
                    && !c.has_attribute("requiredExtensions")
                    && c.attribute("systemLanguage").is_none_or(|l| l.split(',').any(|l| l.trim() == "en"))
            };
            n.children().find(takes).into_iter().for_each(|c| self.visit(c, at, &now, depth + 1));
        } else if container {
            n.children().for_each(|c| self.visit(c, at, &now, depth + 1));
        }
    }
}

/// Whether there is an outline to draw at all.
fn has_extent(n: Element, r: &Reading) -> bool {
    let number = |name: &str| {
        let v = n.attribute(name).unwrap_or("0");
        v.trim_end_matches(|c: char| c.is_alphabetic() || c == '%').parse::<f64>().unwrap_or(0.0)
    };
    let stroked = r.value(n, "stroke").is_some_and(|s| s != "none");
    match n.tag_name().name() {
        "rect" => number("width") > 0.0 && number("height") > 0.0,
        "circle" => number("r") > 0.0,
        "ellipse" => number("rx") > 0.0 && number("ry") > 0.0,
        "line" => stroked,
        "path" => kurbo::BezPath::from_svg(n.attribute("d").unwrap_or("")).map_or(true, |p| p.elements().len() > 1),
        _ => n.attribute("points").is_some_and(|p| p.split([' ', ',', '\n']).filter(|s| !s.trim().is_empty()).count() >= 4),
    }
}

/// The nodes below `root` that have a name, each with the nearest one above it. Markers are drawn with the
/// path that names them, which this reading leaves out.
fn sourced(i: &Import, root: NodeId) -> Vec<(NodeId, Option<NodeId>)> {
    let nodes = &i.document.nodes;
    let mut out = Vec::new();
    let mut stack: Vec<_> = nodes[root].children.iter().rev().map(|&c| (c, None)).collect();
    while let Some((id, above)) = stack.pop() {
        let mut now = above;
        if nodes[id].source.as_ref().is_some_and(|s| s.element == "marker") {
            continue;
        }
        if nodes[id].source.is_some() {
            out.push((id, above));
            now = Some(id);
        }
        stack.extend(nodes[id].children.iter().rev().map(|&c| (c, now)));
    }
    out
}

/// A node that stands for part of the same element.
fn parts(nodes: &[Node], id: NodeId) -> Vec<NodeId> {
    let below = nodes[id].children.iter().filter(|&&c| nodes[c].source.is_none());
    std::iter::once(id).chain(below.flat_map(|&c| parts(nodes, c))).collect()
}

fn used(nodes: &[Node], id: NodeId, property: &str) -> Vec<NodeId> {
    let server = |p: Option<&Paint>| match p {
        Some(Paint::Server(u)) => vec![u.node],
        _ => vec![],
    };
    let of = |n: &Node| match (property, &n.kind) {
        ("clip-path", _) => n.clip.iter().map(|u| u.node).collect(),
        ("mask", _) => n.mask.iter().map(|u| u.node).collect(),
        ("filter", _) => n.filters.iter().map(|u| u.node).collect(),
        ("fill", Kind::Path(p)) => server(p.fill.as_ref().map(|f| &f.paint)),
        ("stroke", Kind::Path(p)) => server(p.stroke.as_ref().map(|s| &s.paint)),
        _ => vec![],
    };
    parts(nodes, id).into_iter().flat_map(|n| of(&nodes[n])).collect()
}

struct Tally {
    nodes: usize,
    uses: usize,
    wrong: Vec<String>,
}

fn compare(i: &Import, root: NodeId, expected: &[Expected], tally: &mut Tally) {
    let nodes = &i.document.nodes;
    let reported = |line: u32, code: &str| i.reports.iter().any(|r| r.code == code && r.lines.contains(&line));
    let mut at = 0;
    let mut place: HashMap<NodeId, usize> = HashMap::new();
    let mut matched = vec![false; expected.len()];
    let named = sourced(i, root);
    for &(id, _) in &named {
        let s = nodes[id].source.as_ref().unwrap();
        let same = |e: &Expected| {
            e.element == s.element && e.id == s.id && e.classes == s.classes && e.line == s.line
        };
        match expected[at..].iter().position(same) {
            Some(skip) => {
                place.insert(id, at + skip);
                matched[at + skip] = true;
                at += skip + 1;
            }
            None => tally.wrong.push(format!("node {id} {s:?} is out of place")),
        }
    }
    for (e, _) in expected.iter().zip(&matched).filter(|(e, m)| e.draws && !**m) {
        let mut up = Some(e);
        let mut excused = false;
        while let Some(a) = up {
            excused |= reported(a.line, "SVG_NOT_DRAWN");
            up = a.parent.map(|p| &expected[p]);
        }
        if !excused {
            tally.wrong.push(format!("<{}> {:?} on line {} has no node", e.element, e.id, e.line));
        }
    }
    for &(id, above) in &named {
        let Some(&at) = place.get(&id) else { continue };
        let e = &expected[at];
        let mut up = e.parent;
        while let Some(p) = up.filter(|&p| !matched[p]) {
            up = expected[p].parent;
        }
        if up != above.and_then(|a| place.get(&a).copied()) {
            tally.wrong.push(format!("node {id} is not under its parent"));
        }
        tally.nodes += 1;
        if nodes[id].kind.name() == "text" {
            continue;
        }
        for (property, wanted) in &e.refers {
            let ids: Vec<_> = used(nodes, id, property)
                .into_iter()
                .filter_map(|d| nodes[d].source.as_ref()?.id.clone())
                .collect();
            tally.uses += ids.contains(wanted) as usize;
            let excuses = ["SVG_VALUE_INVALID", "SVG_NOT_DRAWN", "SVG_REFERENCE_MISSING"];
            if !ids.contains(wanted) && !excuses.iter().any(|code| reported(e.line, code)) {
                tally.wrong.push(format!("line {}: {property} is {ids:?}, not {wanted}", e.line));
            }
        }
    }
}

fn check(file: &Path, fonts: &Fonts) -> Tally {
    let mut tally = Tally { nodes: 0, uses: 0, wrong: Vec::new() };
    let text = std::fs::read_to_string(file).unwrap();
    let i = match import(text.as_bytes(), fonts) {
        Ok(i) => i,
        Err(e) => {
            tally.wrong.push(e.to_string());
            return tally;
        }
    };
    let options = roxmltree::ParsingOptions { allow_dtd: true, ..Default::default() };
    let xml = roxmltree::Document::parse_with_options(&text, options).unwrap();
    let css: String = xml.descendants().filter(|n| n.has_tag_name("style") || n.tag_name().name() == "style")
        .flat_map(|n| n.children().filter_map(|c| c.text()).map(str::to_string).collect::<Vec<_>>()).collect();
    // An id on two elements means the first.
    let mut ids: HashMap<&str, Element> = HashMap::new();
    for n in xml.descendants() {
        n.attribute("id").into_iter().for_each(|id| { ids.entry(id).or_insert(n); });
    }
    let mut r = Reading { ids, sheet: simplecss::StyleSheet::parse(&css), text: xml.input_text(), out: Vec::new() };
    r.visit(xml.root_element(), None, &Inherited::default(), 0);
    // A viewBox and the like may leave the root a node of its own.
    compare(&i, i.document.root, &r.out, &mut tally);
    for &d in &i.document.definitions {
        let node = &i.document.nodes[d];
        let id = node.source.as_ref().and_then(|s| s.id.as_deref());
        if !matches!(node.kind, Kind::Pattern(_) | Kind::Clip | Kind::Mask(_)) {
            continue;
        }
        let Some(&element) = id.and_then(|id| r.ids.get(id)) else { continue };
        if element.tag_name().name() != node.source.as_ref().unwrap().element {
            continue;
        }
        if element.children().any(|c| c.is_element()) {
            r.out.clear();
            element.children().for_each(|c| r.visit(c, None, &Inherited::default(), 0));
            if matches!(node.kind, Kind::Clip) {
                // Only outlines count there.
                r.out.iter_mut().for_each(|e| e.refers.retain(|(property, _)| *property == "clip-path"));
            }
            compare(&i, d, &r.out, &mut tally);
        }
    }
    tally
}

fn files(dir: &Path, out: &mut Vec<PathBuf>) {
    for entry in std::fs::read_dir(dir).unwrap().map(|e| e.unwrap().path()) {
        if entry.is_dir() {
            files(&entry, out);
        } else if entry.extension().is_some_and(|e| e == "svg") {
            out.push(entry);
        }
    }
}

#[test]
fn every_element_and_every_use_is_where_the_source_says() {
    let Some(dir) = std::env::var_os("PLD_SVG_SET") else { return };
    let mut all = Vec::new();
    files(Path::new(&dir), &mut all);
    all.sort();
    assert!(!all.is_empty());
    let next = std::sync::atomic::AtomicUsize::new(0);
    let totals = std::sync::Mutex::new((0, 0, Vec::new()));
    std::thread::scope(|scope| {
        for _ in 0..8 {
            std::thread::Builder::new()
                .stack_size(64 << 20)
                .spawn_scoped(scope, || {
                    let fonts = Fonts::new([]);
                    while let Some(file) = all.get(next.fetch_add(1, std::sync::atomic::Ordering::Relaxed)) {
                        let t = check(file, &fonts);
                        let mut totals = totals.lock().unwrap();
                        totals.0 += t.nodes;
                        totals.1 += t.uses;
                        let name = file.file_name().unwrap().to_string_lossy().into_owned();
                        totals.2.extend(t.wrong.into_iter().map(|w| format!("{name}: {w}")));
                    }
                })
                .unwrap();
        }
    });
    let (nodes, uses, wrong) = totals.into_inner().unwrap();
    println!("{} files, {nodes} nodes, {uses} uses, {} wrong", all.len(), wrong.len());
    assert!(wrong.is_empty(), "{}", wrong.join("\n"));
}
