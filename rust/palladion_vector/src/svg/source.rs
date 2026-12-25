//! The account of a source file: every element, attribute, declaration and selector is carried over,
//! known to draw nothing, or reported.
//!
//! usvg leaves out what it doesn't know without a word, so this reads the file on its own. Only what can
//! be drawn is held to it: a definition nothing refers to says nothing, and a hidden element only where it is kept.
use std::collections::{BTreeMap, HashMap, HashSet};

use usvg::roxmltree::{self, Node, NodeType};

use super::Report;
use super::document::Source;
use super::import::Names;

const SVG: &str = "http://www.w3.org/2000/svg";
const XLINK: &str = "http://www.w3.org/1999/xlink";
const XHTML: &str = "http://www.w3.org/1999/xhtml";
const MATHML: &str = "http://www.w3.org/1998/Math/MathML";
const INKSCAPE: &str = "http://www.inkscape.org/namespaces/inkscape";

/// Elements the importer carries.
const ELEMENTS: &[&str] = &[
    "a", "circle", "clipPath", "defs", "ellipse", "feBlend", "feColorMatrix", "feComponentTransfer",
    "feComposite", "feConvolveMatrix", "feDiffuseLighting", "feDisplacementMap", "feDistantLight",
    "feDropShadow", "feFlood", "feFuncA", "feFuncB", "feFuncG", "feFuncR", "feGaussianBlur", "feImage",
    "feMerge", "feMergeNode", "feMorphology", "feOffset", "fePointLight", "feSpecularLighting", "feSpotLight",
    "feTile", "feTurbulence", "filter", "g", "image", "line", "linearGradient", "marker", "mask", "path",
    "pattern", "polygon", "polyline", "radialGradient", "rect", "stop", "style", "svg", "switch", "symbol",
    "text", "textPath", "tref", "tspan", "use",
];

/// Elements that draw nothing, with everything in them.
const SILENT_ELEMENTS: &[&str] = &["cursor", "desc", "metadata", "title", "view"];

/// Elements drawn only where something refers to them.
const DEFINITIONS: &[&str] = &[
    "clipPath", "defs", "filter", "linearGradient", "marker", "mask", "pattern", "radialGradient", "symbol",
];

/// Properties the importer carries, as attributes and in CSS.
const PROPERTIES: &[&str] = &[
    "alignment-baseline", "background-color", "baseline-shift", "clip-path", "clip-rule", "color",
    "color-interpolation", "color-interpolation-filters", "display", "dominant-baseline", "fill",
    "fill-opacity", "fill-rule", "filter", "flood-color", "flood-opacity", "font-family", "font-kerning",
    "font-optical-sizing", "font-size", "font-stretch", "font-style", "font-variant",
    "font-variation-settings", "font-weight", "image-rendering", "isolation", "letter-spacing",
    "lighting-color", "marker-end", "marker-mid", "marker-start", "mask", "mask-type", "mix-blend-mode",
    "opacity", "overflow", "paint-order", "shape-rendering", "stop-color", "stop-opacity", "stroke",
    "stroke-dasharray", "stroke-dashoffset", "stroke-linecap", "stroke-linejoin", "stroke-miterlimit",
    "stroke-opacity", "stroke-width", "text-anchor", "text-decoration", "text-rendering", "transform",
    "transform-origin", "visibility", "word-spacing", "writing-mode",
];

/// Attributes the importer carries that CSS can't set.
const ATTRIBUTES: &[&str] = &[
    "amplitude", "azimuth", "baseFrequency", "bias", "clipPathUnits", "cx", "cy", "d", "diffuseConstant",
    "divisor", "dx", "dy", "edgeMode", "elevation", "exponent", "filterUnits", "fr", "fx", "fy",
    "gradientTransform", "gradientUnits", "height", "href", "id", "in", "in2", "intercept", "k1", "k2", "k3",
    "k4", "kernelMatrix", "kerning", "lengthAdjust", "limitingConeAngle", "markerHeight", "markerUnits",
    "markerWidth", "maskContentUnits", "maskUnits", "mode", "numOctaves", "offset", "operator", "order",
    "orient", "path", "pathLength", "patternContentUnits", "patternTransform", "patternUnits", "points",
    "pointsAtX", "pointsAtY", "pointsAtZ", "preserveAlpha", "preserveAspectRatio", "primitiveUnits", "r",
    "radius", "refX", "refY", "requiredExtensions", "requiredFeatures", "result", "rotate", "rx", "ry", "scale",
    "seed", "slope", "space", "specularConstant", "specularExponent", "spreadMethod", "startOffset",
    "stdDeviation", "stitchTiles", "surfaceScale", "systemLanguage", "tableValues", "targetX", "targetY",
    "textLength", "type", "values", "viewBox", "width", "x", "x1", "x2", "xChannelSelector", "y", "y1", "y2",
    "yChannelSelector", "z",
];

/// Attributes that never draw, or are read elsewhere here.
const SILENT_ATTRIBUTES: &[&str] = &[
    "attributeName", "baseProfile", "class", "contentScriptType", "contentStyleType", "crossorigin", "download",
    "externalResourcesRequired", "hreflang", "isolation", "lang", "media", "marker", "mix-blend-mode", "name",
    "ping", "referrerpolicy", "rel", "role", "style", "tabindex", "target", "version", "viewTarget",
    "xmlns", "zoomAndPan",
];

/// Properties that say nothing about a still picture, or only how carefully to draw it. How lines of text are
/// aligned means something only where text wraps, and what makes it wrap is reported by itself.
const SILENT_PROPERTIES: &[&str] = &[
    "backface-visibility", "box-sizing", "color-rendering", "cursor", "enable-background", "outline",
    "perspective", "perspective-origin", "pointer-events", "shape-image-threshold", "solid-color",
    "solid-opacity", "tab-size", "text-align", "text-align-last", "text-indent", "touch-action", "transform-style", "transition", "transition-delay",
    "transition-duration", "transition-property", "transition-timing-function", "user-select", "will-change",
];

/// Properties of text alone, by how their names begin.
const TEXT_PROPERTIES: &[&str] = &[
    "block-progression", "direction", "font", "glyph-orientation", "hanging-punctuation", "hyphens",
    "inline-size", "kerning", "line-height", "shape-", "tab-size", "text-", "unicode-bidi", "white-space",
    "word-", "writing-mode",
];

const TEXT_ELEMENTS: &[&str] = &["text", "textPath", "tref", "tspan"];

/// Values under which a property the importer doesn't carry changes nothing.
pub(super) const INITIAL: &[&str] = &["auto", "none", "normal", "initial", "unset", "0", "0px"];

/// Properties that can refer to a definition.
const REFERRING: &[&str] =
    &["clip-path", "fill", "filter", "marker", "marker-end", "marker-mid", "marker-start", "mask", "stroke"];

/// One property of an element: from an attribute, a rule of a stylesheet, or its `style`.
struct Declared<'a> {
    name: &'a str,
    value: &'a str,
    css: bool,
}

struct Account<'a, 'input> {
    xml: &'a roxmltree::Document<'input>,
    lines: Vec<usize>,
    /// Elements some reference names.
    referred: HashSet<&'a str>,
    /// The kind of element each id names.
    ids: HashMap<&'a str, &'a str>,
    sheets: Vec<simplecss::StyleSheet<'a>>,
    reports: &'a mut Reports,
    options: usvg::Options,
}

/// Reports, each once, with all its lines.
#[derive(Default)]
pub(super) struct Reports(BTreeMap<(&'static str, String, String), Vec<u32>>);

impl Reports {
    pub(super) fn add(&mut self, code: &'static str, name: &str, text: impl Into<String>, line: u32) {
        let lines = self.0.entry((code, name.to_string(), text.into())).or_default();
        if lines.last() != Some(&line) && !lines.contains(&line) {
            lines.push(line);
        }
    }

    /// Adds another file's reports; `inside` stands for all its lines when it is a picture embedded here.
    pub(super) fn take(&mut self, other: Reports, inside: Option<u32>) {
        for ((code, name, text), lines) in other.0 {
            match inside {
                Some(line) => {
                    let text = format!("{text}{}in an embedded picture", if text.is_empty() { "" } else { ", " });
                    self.add(code, &name, text, line);
                }
                None => lines.into_iter().for_each(|line| self.add(code, &name, text.clone(), line)),
            }
        }
    }

    pub(super) fn finish(self) -> Vec<Report> {
        let reports = self.0.into_iter().map(|((code, name, text), lines)| Report { code, name, text, lines });
        reports.collect()
    }
}

fn is_svg(node: &Node) -> bool {
    node.is_element() && matches!(node.tag_name().namespace(), None | Some(SVG))
}

fn line_starts(text: &str) -> Vec<usize> {
    std::iter::once(0).chain(text.match_indices('\n').map(|(i, _)| i + 1)).collect()
}

fn line_at(lines: &[usize], at: usize) -> u32 {
    lines.partition_point(|&start| start <= at) as u32
}

/// The names of every SVG element.
pub(super) fn names(xml: &roxmltree::Document) -> Names {
    let lines = line_starts(xml.input_text());
    let text = |s: &str| Some(s.trim().to_string()).filter(|s| !s.is_empty());
    xml.descendants()
        .filter(is_svg)
        .map(|n| {
            let label = n
                .attribute((INKSCAPE, "label"))
                .or_else(|| n.attribute("data-name"))
                .or_else(|| {
                    n.attributes()
                        .find(|a| a.name() == "id" && a.namespace().is_some_and(|ns| ns.contains("serif.com")))
                        .map(|a| a.value())
                });
            let source = Source {
                element: n.tag_name().name().to_string(),
                id: n.attribute("id").and_then(text),
                classes: n
                    .attribute("class")
                    .map(|c| c.split_whitespace().map(str::to_string).collect())
                    .unwrap_or_default(),
                label: label.and_then(text),
                layer: n.attribute((INKSCAPE, "groupmode")) == Some("layer"),
                line: line_at(&lines, n.range().start),
                widths: n.attribute("data-widths").map(|v| {
                    let all: Result<Vec<f32>, _> = v.split_whitespace().map(str::parse).collect();
                    all.ok().filter(|all| all.iter().all(|w| (0.0..=f32::MAX).contains(w))).unwrap_or_default().into()
                }),
            };
            (n.id().get(), source)
        })
        .collect()
}

/// What `url(...)` holds, for each in a value.
fn urls(value: &str) -> impl Iterator<Item = &str> {
    value.split("url(").skip(1).filter_map(|rest| {
        let inner = rest.split(')').next()?;
        Some(inner.trim().trim_matches(['"', '\'']).trim())
    })
}

fn href<'a>(node: Node<'a, '_>) -> Option<&'a str> {
    let named = |ns| node.attributes().find(move |a| a.name() == "href" && a.namespace() == ns);
    named(None).or_else(|| named(Some(XLINK))).map(|a| a.value().trim())
}

/// Byte offset of `part`, a piece of `whole`.
fn offset_in(whole: &str, part: &str) -> usize {
    part.as_ptr() as usize - whole.as_ptr() as usize
}

/// The part of a list of declarations after the first one that can't be read, which usvg drops.
fn unread(text: &str) -> Option<&str> {
    let mut at = 0;
    for d in simplecss::DeclarationTokenizer::from(text) {
        at = offset_in(text, d.value) + d.value.len();
        if d.important {
            at += text[at..].find("important").map_or(0, |i| i + "important".len());
        }
    }
    let mut rest = text[at..].trim_start_matches(|c: char| c == ';' || c.is_whitespace());
    while let Some(comment) = rest.strip_prefix("/*") {
        rest = comment.split_once("*/").map_or("", |(_, after)| after);
        rest = rest.trim_start_matches(|c: char| c == ';' || c.is_whitespace());
    }
    (!rest.is_empty()).then_some(rest)
}

fn shorten(text: &str) -> String {
    let text = text.split_whitespace().collect::<Vec<_>>().join(" ");
    match text.char_indices().nth(60) {
        Some((at, _)) => format!("{}...", &text[..at]),
        None => text,
    }
}

/// The text of every stylesheet in the file, with where each begins. Only these lines are looked up for
/// a rule, so a sheet cut into pieces by comments counts from its first piece.
pub(super) fn style_texts(xml: &roxmltree::Document) -> Vec<(usize, String)> {
    xml.descendants()
        .filter(|n| n.is_element() && n.tag_name().name() == "style")
        .filter(|n| n.attribute("type").is_none_or(|t| t.is_empty() || t.eq_ignore_ascii_case("text/css")))
        .map(|n| {
            let start = n.first_child().map_or(n.range().start, |c| c.range().start);
            (start, n.children().filter(|c| c.is_text()).filter_map(|c| c.text()).collect())
        })
        .collect()
}

pub(super) fn account<'a>(
    xml: &'a roxmltree::Document,
    styles: &'a [(usize, String)],
    options: usvg::Options,
    reports: &'a mut Reports,
) {
    let mut account = Account {
        xml,
        lines: line_starts(xml.input_text()),
        referred: HashSet::new(),
        ids: HashMap::new(),
        sheets: styles.iter().map(|(_, text)| simplecss::StyleSheet::parse(text)).collect(),
        reports,
        options,
    };
    account.collect_references(styles);
    account.collect_ids();
    for (start, text) in styles {
        account.sheet(*start, text);
    }
    let has_text = xml.descendants().any(|n| is_svg(&n) && n.tag_name().name() == "text");
    for child in xml.root().children() {
        if let NodeType::PI = child.node_type() {
            if child.pi().is_some_and(|p| p.target == "xml-stylesheet") {
                let line = account.line(child);
                account.reports.add("SVG_REFERENCE_EXTERNAL", "xml-stylesheet", "a stylesheet outside the file", line);
            }
        }
    }
    account.walk(xml.root_element(), true, has_text);
}

impl<'a, 'input> Account<'a, 'input> {
    fn line(&self, node: Node) -> u32 {
        line_at(&self.lines, node.range().start)
    }

    /// An id on two elements means the first.
    fn collect_ids(&mut self) {
        for n in self.xml.descendants().filter(is_svg) {
            let Some(id) = n.attribute("id") else { continue };
            if !self.ids.contains_key(id) {
                self.ids.insert(id, n.tag_name().name());
            } else if self.referred.contains(id) {
                let line = self.line(n);
                self.reports.add("SVG_ID_REPEATED", "id", format!("#{}", shorten(id)), line);
            }
        }
    }

    fn collect_references(&mut self, styles: &'a [(usize, String)]) {
        let mut texts: Vec<&str> = styles.iter().map(|(_, text)| text.as_str()).collect();
        for n in self.xml.descendants().filter(is_svg) {
            self.referred.extend(href(n).and_then(|h| h.strip_prefix('#')));
            texts.extend(n.attributes().map(|a| a.value()).filter(|v| v.contains("url(")));
        }
        self.referred.extend(texts.into_iter().flat_map(urls).filter_map(|u| u.strip_prefix('#')));
    }

    /// The rules usvg can't read. What a rule declares is accounted for at the elements it matches.
    fn sheet(&mut self, start: usize, text: &str) {
        let first = line_at(&self.lines, start);
        let lines = line_starts(text);
        let mut at = 0;
        let bytes = text.as_bytes();
        while at < text.len() {
            let rest = &text[at..];
            let skip = rest.len() - rest.trim_start().len();
            if skip > 0 {
                at += skip;
                continue;
            }
            if rest.starts_with("/*") {
                at += rest.find("*/").map_or(rest.len(), |i| i + 2);
                continue;
            }
            // A statement: up to `;`, or a block with whatever blocks are in it.
            let line = first + line_at(&lines, at) - 1;
            let open = rest.find(['{', ';']).map_or(text.len(), |i| at + i);
            let prelude = text[at..open].trim();
            let mut end = open;
            if bytes.get(open) == Some(&b'{') {
                let mut depth = 0;
                while end < text.len() {
                    match bytes[end] {
                        b'{' => depth += 1,
                        b'}' => depth -= 1,
                        _ => {}
                    }
                    if depth == 0 {
                        break;
                    }
                    end += 1;
                }
            }
            let block = text.get(open + 1..end).unwrap_or("");
            at = (end + 1).min(text.len()).max(at + 1);
            while !text.is_char_boundary(at) {
                at += 1;
            }
            if let Some(rule) = prelude.strip_prefix('@') {
                let name = format!("@{}", rule.split(|c: char| !c.is_alphanumeric() && c != '-').next().unwrap_or(""));
                if name == "@charset" {
                    continue;
                }
                if name == "@import" || urls(block).any(|u| !u.starts_with('#')) {
                    self.reports.add("SVG_REFERENCE_EXTERNAL", &name, shorten(prelude), line);
                } else {
                    self.reports.add("SVG_UNSUPPORTED", &name, shorten(prelude), line);
                }
                continue;
            }
            for selector in prelude.split(',') {
                if simplecss::Selector::parse(selector.trim()).is_none() {
                    self.reports.add("SVG_UNSUPPORTED", "a selector", shorten(selector), line);
                }
            }
            if let Some(rest) = unread(block) {
                self.reports.add("SVG_VALUE_INVALID", "a rule", format!("not read from {}", shorten(rest)), line);
            }
        }
    }

    fn walk(&mut self, node: Node<'a, 'input>, active: bool, has_text: bool) {
        // Not recursion: a file can nest deeper than a stack.
        let mut stack = vec![(node, active)];
        while let Some((node, above)) = stack.pop() {
            if !node.is_element() {
                continue;
            }
            let name = node.tag_name().name();
            let line = self.line(node);
            if !is_svg(&node) {
                let ns = node.tag_name().namespace().unwrap_or("");
                if above && (ns == XHTML || ns == MATHML) {
                    self.reports.add("SVG_UNSUPPORTED", name, "an element of another language", line);
                }
                continue;
            }
            if SILENT_ELEMENTS.contains(&name) {
                continue;
            }
            let declared = self.declared(node);
            let last = |wanted: &str| declared.iter().rev().find(|d| d.name == wanted).map(|d| d.value.trim());
            // Drawn where it stands, or drawn where something refers to it.
            let referred = node.attribute("id").is_some_and(|id| self.referred.contains(id));
            let hidden = last("display") == Some("none") && !self.options.keep_hidden || DEFINITIONS.contains(&name);
            let mut active = referred || (above && !hidden);
            if active && !usvg::passes_conditions(node, &self.options) {
                let text = "not drawn: it asks for a language, a feature or an extension that isn't there";
                self.reports.add("SVG_NOT_DRAWN", name, text, line);
                active = false;
            }
            if active && !ELEMENTS.contains(&name) {
                self.reports.add("SVG_UNSUPPORTED", name, "an element", line);
                continue;
            }
            if name == "style" {
                self.style_element(node, line);
                continue;
            }
            if active {
                self.element(node, &declared, line, has_text);
            }
            if name == "switch" {
                // The first branch that passes is drawn, of those usvg knows.
                let mut open = active;
                for child in node.children().filter(is_svg) {
                    let known = ELEMENTS.contains(&child.tag_name().name());
                    let passes = open && usvg::passes_conditions(child, &self.options);
                    // Browsers no longer read `requiredFeatures`, so they draw this branch.
                    let featured = child.has_attribute("requiredFeatures")
                        && !child.has_attribute("requiredExtensions")
                        && !child.has_attribute("systemLanguage");
                    let missed = open && if passes { !known } else { featured };
                    if missed && !SILENT_ELEMENTS.contains(&child.tag_name().name()) {
                        let (name, line) = (child.tag_name().name(), self.line(child));
                        self.reports.add("SVG_UNSUPPORTED", name, "an element; its switch draws another branch", line);
                    }
                    let takes = passes && known;
                    open &= !takes;
                    if known {
                        stack.push((child, takes));
                    }
                }
                continue;
            }
            let from = stack.len();
            stack.extend(node.children().map(|c| (c, active)));
            stack[from..].reverse();
        }
    }

    fn style_element(&mut self, node: Node, line: u32) {
        let kind = node.attribute("type").unwrap_or("");
        if !kind.is_empty() && !kind.eq_ignore_ascii_case("text/css") {
            self.reports.add("SVG_UNSUPPORTED", "style", format!("a stylesheet of type {kind}"), line);
        }
        let media = node.attribute("media").unwrap_or("").trim();
        if !matches!(media, "" | "all" | "screen") {
            self.reports.add("SVG_UNSUPPORTED", "media", format!("{media}; the sheet is used anyway"), line);
        }
    }

    /// An element's properties, a later one winning over an earlier (but for `!important`).
    fn declared(&self, node: Node<'a, 'input>) -> Vec<Declared<'a>> {
        let mut out: Vec<Declared<'a>> = node
            .attributes()
            .filter(|a| a.namespace().is_none() || a.namespace() == Some(SVG))
            .map(|a| Declared { name: a.name(), value: a.value(), css: false })
            .collect();
        for rule in self.sheets.iter().flat_map(|s| &s.rules) {
            if rule.selector.matches(&Selected(node)) {
                out.extend(rule.declarations.iter().map(|d| Declared { name: d.name, value: d.value, css: true }));
            }
        }
        let style = node.attribute("style").unwrap_or("");
        out.extend(
            simplecss::DeclarationTokenizer::from(style).map(|d| Declared { name: d.name, value: d.value, css: true }),
        );
        out
    }

    fn element(&mut self, node: Node<'a, 'input>, declared: &[Declared<'a>], line: u32, has_text: bool) {
        let name = node.tag_name().name();
        if let Some(rest) = unread(node.attribute("style").unwrap_or("")) {
            self.reports.add("SVG_VALUE_INVALID", "style", format!("not read from {}", shorten(rest)), line);
        }
        if name != "a" {
            if let Some(target) = href(node) {
                self.reference("href", target, line);
            }
        }
        // Text's properties are written on everything, by Inkscape above all.
        let text = has_text
            && (TEXT_ELEMENTS.contains(&name)
                || matches!(name, "svg" | "g" | "a" | "switch" | "symbol" | "use")
                    && node.descendants().any(|n| is_svg(&n) && n.tag_name().name() == "text"));
        for d in declared {
            let value = d.value.trim();
            if REFERRING.contains(&d.name) {
                for target in urls(value) {
                    self.reference(d.name, target, line);
                }
            }
            if self.is_accounted(name, d, value, text) {
                continue;
            }
            self.reports.add("SVG_UNSUPPORTED", d.name, shorten(value), line);
        }
    }

    fn is_accounted(&self, element: &str, d: &Declared, value: &str, text: bool) -> bool {
        let name = d.name;
        // Read by usvg, but not in every place.
        match (element, name) {
            ("feGaussianBlur", "edgeMode") => return value == "none",
            ("pattern", "overflow") => return value != "visible",
            (_, "background-color") => return element == "svg" || INITIAL.contains(&value) || value == "transparent",
            _ => {}
        }
        if name == "font" {
            return !text || svgtypes::FontShorthand::from_str(value).is_ok();
        }
        if TEXT_PROPERTIES.iter().any(|p| name.starts_with(p)) && !text {
            return true;
        }
        if PROPERTIES.contains(&name) {
            return true;
        }
        if d.css {
            if name == "marker" || name.starts_with('-') || SILENT_PROPERTIES.contains(&name) {
                return true;
            }
        } else {
            let silent = ATTRIBUTES.contains(&name)
                || SILENT_ATTRIBUTES.contains(&name)
                || SILENT_PROPERTIES.contains(&name)
                || ["data-", "aria-", "on", "xmlns"].iter().any(|p| name.starts_with(p));
            if silent {
                return true;
            }
        }
        INITIAL.contains(&value)
            || matches!(
                (name, value),
                ("transform-box", "view-box")
                    | ("color-profile", "sRGB")
                    | ("direction", "ltr")
                    | ("line-height", _)
                    | ("text-orientation", "mixed")
                    | ("text-overflow", "clip")
                    | ("text-decoration-line", "none")
                    | ("text-decoration-style", "solid")
                    | ("text-decoration-color", "currentColor" | "currentcolor" | "#000000" | "#000" | "black")
                    | ("block-progression", "tb")
                    | ("mask-mode", "match-source")
                    | ("mask-composite", "add")
            )
    }

    fn reference(&mut self, name: &str, target: &str, line: u32) {
        let fits = |kind: &str| match name {
            "clip-path" => kind == "clipPath",
            "mask" | "filter" => kind == name,
            "fill" | "stroke" => matches!(kind, "linearGradient" | "radialGradient" | "pattern"),
            "href" => true,
            _ => kind == "marker",
        };
        match target.strip_prefix('#') {
            Some(id) if self.ids.contains_key(id) => {
                let kind = self.ids[id];
                if !fits(kind) {
                    let text = format!("#{} is a <{kind}>", shorten(id));
                    self.reports.add("SVG_REFERENCE_MISSING", name, text, line);
                }
            }
            Some(id) => self.reports.add("SVG_REFERENCE_MISSING", name, format!("#{}", shorten(id)), line),
            None if target.starts_with("data:") => {}
            None if target.is_empty() => self.reports.add("SVG_REFERENCE_MISSING", name, "an empty address", line),
            None => self.reports.add("SVG_REFERENCE_EXTERNAL", name, shorten(target), line),
        }
    }
}

#[derive(Clone, Copy)]
struct Selected<'a, 'input>(Node<'a, 'input>);

impl simplecss::Element for Selected<'_, '_> {
    fn parent_element(&self) -> Option<Self> {
        self.0.parent_element().map(Selected)
    }

    fn prev_sibling_element(&self) -> Option<Self> {
        self.0.prev_sibling_element().map(Selected)
    }

    fn has_local_name(&self, name: &str) -> bool {
        self.0.tag_name().name() == name
    }

    fn attribute_matches(&self, name: &str, operator: simplecss::AttributeOperator) -> bool {
        self.0.attribute(name).is_some_and(|value| operator.matches(value))
    }

    fn pseudo_class_matches(&self, class: simplecss::PseudoClass) -> bool {
        matches!(class, simplecss::PseudoClass::FirstChild) && self.prev_sibling_element().is_none()
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    /// The tables say what usvg reads. This holds them to its sources, so an upgrade can't change that
    /// unseen.
    #[test]
    fn tables_match_what_usvg_reads() {
        let dir = "vendor/usvg/src/parser"; // from the crate's directory, where its tests run
        let names = std::fs::read_to_string(format!("{dir}/svgtree/names.rs")).unwrap();
        let spelled: HashMap<&str, &str> = names
            .match_indices("AId::")
            .filter_map(|(at, _)| {
                let ident = names[at + 5..].split(|c: char| !c.is_alphanumeric()).next()?;
                let line = names[..at].rsplit('\n').next()?;
                Some((ident, line.split('"').nth(1)?))
            })
            .collect();
        assert!(spelled.len() > 200, "{}", spelled.len());
        let mut read = HashSet::new();
        for file in std::fs::read_dir(dir).unwrap().map(|f| f.unwrap().path()) {
            if file.extension().is_none_or(|e| e != "rs") {
                continue;
            }
            let text = std::fs::read_to_string(&file).unwrap();
            for part in text.split("AId::").skip(1) {
                let ident = part.split(|c: char| !c.is_alphanumeric()).next().unwrap();
                read.extend(spelled.get(ident).copied());
            }
        }
        read.insert("space"); // by svgtree/text.rs
        let carried: HashSet<&str> = PROPERTIES.iter().chain(ATTRIBUTES).copied().collect();
        let mut wrong: Vec<_> = read.symmetric_difference(&carried).collect();
        wrong.sort();
        assert!(wrong.is_empty(), "{wrong:?}");
    }

    #[test]
    fn reads_what_a_list_of_declarations_leaves() {
        assert_eq!(unread("fill:red; stroke : blue !important ; /* x */"), None);
        assert_eq!(unread(""), None);
        assert_eq!(unread("fill:red; 3x: y; stroke: blue"), Some("3x: y; stroke: blue"));
    }
}
