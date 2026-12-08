//! A LaTeX equation: convert, compile, and read the frame into ink with provenance.
use std::collections::HashMap;
use std::ops::Range;

use kurbo::Affine;
use typst::{World, WorldExt};
use typst::layout::{Frame, FrameItem, Point};
use typst::syntax::{LinkedNode, Span};
use typst_layout::PagedDocument;

use crate::emitter::{self, ConvertFailure, SpanRec};
use crate::frame::{self, Output, RawItem};
use crate::syntax::{self, NONE};
use crate::world::{self, EM_PT, EqWorld, MATH_FAMILY, TEXT_FAMILY};
use crate::phases::{Phase, timed};
use crate::{ErrorKind, TsError, Typeset};

/// Inputs longer than this are refused (the longest real equation in S2's 32,046-string
/// corpus is a few kilobytes).
pub const MAX_SOURCE_BYTES: usize = 64 * 1024;

pub(crate) fn page_setup() -> String {
    format!(
        "#set page(width: auto, height: auto, margin: 0pt)\n#set par(leading: 0.3em)\n#set text(font: \"{TEXT_FAMILY}\", size: {EM_PT}pt)\n#show math.equation: set text(font: \"{MATH_FAMILY}\")\n"
    )
}

/// The equation document; returns it and the byte offset where the math starts.
pub(crate) fn equation_doc(typst_math: &str) -> (String, usize) {
    let head = format!("{}#import \"/prelude.typ\": *\n#box[$ ", page_setup());
    let off = head.len();
    (format!("{head}{typst_math} $]\n"), off)
}

pub(crate) fn compile(w: &EqWorld) -> Result<PagedDocument, TsError> {
    let warned = typst::compile::<PagedDocument>(w);
    warned.output.map_err(|errs| {
        let msg = errs.iter().map(|d| d.message.to_string()).collect::<Vec<_>>().join("; ");
        TsError::new(ErrorKind::Compile, msg)
    })
}

/// Span -> source range for every node of the main source, built once per equation
/// (Typst's own span lookup walks the tree per call).
pub(crate) fn span_table(w: &EqWorld) -> HashMap<Span, Range<usize>> {
    let mut spans = HashMap::new();
    let mut stack = vec![LinkedNode::new(w.main_source().root())];
    while let Some(n) = stack.pop() {
        spans.insert(n.span(), n.range());
        stack.extend(n.children());
    }
    spans
}

pub(crate) fn raw_box(typst_math: &str) -> Result<([f32; 3], Vec<(f32, f32)>), TsError> {
    let (doc, _) = equation_doc(typst_math);
    let w = world::shared().world(doc);
    let doc = compile(&w)?;
    let (eq, eq_pos) = find_eq_frame(&doc.pages()[0].frame);
    let origin = Point::new(eq_pos.x, eq_pos.y + eq.baseline());
    let mut raw = Vec::new();
    frame::collect(&doc.pages()[0].frame, Affine::IDENTITY, &Output { origin, em: EM_PT }, &mut raw)?;
    let b = [eq.width().to_pt() / EM_PT, eq.baseline().to_pt() / EM_PT, (eq.height() - eq.baseline()).to_pt() / EM_PT];
    Ok((b.map(|v| v as f32), raw.iter().map(|r| (r.transform[4] as f32, r.transform[5] as f32)).collect()))
}

pub(crate) fn typeset(tex: &str) -> Result<Typeset, TsError> {
    if tex.len() > MAX_SOURCE_BYTES {
        return Err(TsError::new(
            ErrorKind::Limit,
            format!("input is {} bytes; the limit is {MAX_SOURCE_BYTES}", tex.len()),
        ));
    }
    let conv = timed(Phase::Convert, || emitter::convert(tex)).map_err(|e| match e {
        ConvertFailure::Limit(mitex_parser::ParseLimit::MacroBudget) => TsError::new(
            ErrorKind::Limit,
            format!(
                "macro expansion exceeded its budget ({} expansions, {} tokens or {} bytes)",
                mitex_parser::MAX_MACRO_EXPANSIONS,
                mitex_parser::MAX_EXPANDED_TOKENS,
                mitex_parser::MAX_EXPANDED_BYTES
            ),
        ),
        ConvertFailure::Limit(mitex_parser::ParseLimit::Depth) => TsError::new(
            ErrorKind::Limit,
            format!(
                "input nests deeper than {} levels, or its syntax tree deeper than {}",
                mitex_parser::MAX_DEPTH,
                mitex_parser::MAX_TREE_DEPTH
            ),
        ),
        ConvertFailure::Convert(msg) => TsError::new(ErrorKind::Convert, msg),
    })?;
    let tree = timed(Phase::Convert, || syntax::build(&conv.tree, &conv.offsets, &conv.ligatures, tex.len() as u32));
    let (doc, off) = equation_doc(&conv.typst);
    let sh = world::shared();
    let w = sh.world(doc);
    let doc = timed(Phase::Compile, || compile(&w))?;
    let page = &doc.pages()[0].frame;
    let (eq, eq_pos) = find_eq_frame(page);
    let origin = Point::new(eq_pos.x, eq_pos.y + eq.baseline());
    let mut raw = Vec::new();
    frame::collect(page, Affine::IDENTITY, &Output { origin, em: EM_PT }, &mut raw)?;

    Ok(timed(Phase::Provenance, || {
        let spans = span_table(&w);
        let index = MapIndex::new(&conv.map);
        let mut ts = Typeset::new(eq.width().to_pt() / EM_PT, eq.baseline().to_pt() / EM_PT, (eq.height() - eq.baseline()).to_pt() / EM_PT);
        let mut owners: HashMap<Span, Option<u32>> = HashMap::new();
        for item in raw {
            let (node, src) = match text_glyph(&w, &item, off, &index, &spans, &tree) {
                Some((node, src)) => (Some(node), Some(src)),
                None => {
                    let node = resolve(&w, &item, off, &index, &spans)
                        .and_then(|r| tree.lookup(r.l0, r.l1, &r.kind))
                        .or_else(|| {
                            // once per definition span: an equation may repeat a command
                            *owners.entry(item.span).or_insert_with(|| spec_command(&w, &item).and_then(|name| tree.command_owner(&name)))
                        });
                    (node, node.map(|n| (tree.nodes[n as usize].start, tree.nodes[n as usize].end)))
                }
            };
            ts.push(item, node.unwrap_or(NONE), src);
        }
        ts.content.syntax = tree.nodes;
        ts
    }))
}

/// The equation's frame: the first group on the page (the box holding the equation).
fn find_eq_frame(page: &Frame) -> (&Frame, Point) {
    for (p, it) in page.items() {
        if let FrameItem::Group(g) = it {
            return (&g.frame, *p);
        }
    }
    (page, Point::zero())
}

/// The innermost source-map record containing the item's span.
fn resolve<'a>(
    w: &EqWorld,
    item: &RawItem,
    off: usize,
    ix: &MapIndex<'a>,
    spans: &HashMap<Span, Range<usize>>,
) -> Option<&'a SpanRec> {
    let id = item.span.id()?;
    if id != w.main() {
        return None;
    }
    let r = spans.get(&item.span).cloned().or_else(|| w.range(item.span))?;
    if r.start < off {
        return None;
    }
    ix.innermost((r.start - off) as u32, (r.end - off) as u32)
}

/// The LaTeX command whose definition in mitex's specification made an item: the
/// `name: define-cmd(...)` entry whose text holds the item's span. Such an item (the
/// parentheses `\pmod` adds, the stroke of `\not`, the frame of `\boxed`) comes from no
/// token of the source.
fn spec_command(w: &EqWorld, item: &RawItem) -> Option<String> {
    let id = item.span.id()?;
    if id == w.main() {
        return None;
    }
    let at = w.range(item.span)?.start;
    let text = w.source(id).ok()?;
    let text = text.text().get(..at)?;
    // the entry the span lies in: the nearest line before it at the entries' indent of
    // two spaces, `  name: define-cmd(` (or `"name"`); a body's lines are indented more
    for line in text.rsplit('\n') {
        let t = line.trim_start();
        match line.len() - t.len() {
            2 => {
                let (key, rest) = t.split_once(':')?;
                let key = key.trim().trim_matches('"');
                let named = !key.is_empty() && key.chars().all(|c| c.is_ascii_alphabetic());
                return (named && rest.trim_start().starts_with("define-cmd(")).then(|| key.to_string());
            }
            n if n < 2 && !t.is_empty() => return None,
            _ => {}
        }
    }
    None
}

/// A glyph set from characters that carry their own records (a text run's, emitter.rs):
/// its node and the source range of the characters it sets, one character or the cluster
/// a ligature covers. The glyph's place in its element's text narrows its span to those
/// characters. `None` for any other item, which `resolve` attributes by its span.
fn text_glyph(
    w: &EqWorld,
    item: &RawItem,
    off: usize,
    ix: &MapIndex<'_>,
    spans: &HashMap<Span, Range<usize>>,
    tree: &syntax::Tree,
) -> Option<(u32, (u32, u32))> {
    if item.text_range.is_empty() || item.span.id()? != w.main() {
        return None;
    }
    let r = spans.get(&item.span).cloned().or_else(|| w.range(item.span))?;
    let s = r.start + item.span_off as usize;
    let e = (s + item.text_range.len()).min(r.end);
    if r.start < off || s >= e {
        return None;
    }
    let (s, e) = ((s - off) as u32, (e - off) as u32);
    let first = ix.innermost(s, s + 1)?;
    let last = ix.innermost(e - 1, e)?;
    if std::ptr::eq(first, last) {
        if let Some(n) = tree.lookup(first.l0, first.l1, &first.kind) {
            return Some((n, (tree.nodes[n as usize].start, tree.nodes[n as usize].end)));
        }
    }
    if first.kind != "Char" || last.kind != "Char" {
        return None;
    }
    // a cluster: the innermost node that holds it
    let src = tree.chars_src(first.l0, last.l1)?;
    let node = ix.innermost_where(s, e, |r| tree.lookup(r.l0, r.l1, &r.kind))?;
    Some((node, src))
}

/// Innermost-containing-record index over the emitter's source map. The records form a
/// laminar family (nested or disjoint), so after sorting by (t0 asc, t1 desc, child last)
/// the innermost record containing [s, e) is on the parent chain of the last record whose
/// t0 <= s.
pub(crate) struct MapIndex<'a> {
    recs: Vec<&'a SpanRec>,
    parent: Vec<Option<usize>>,
}

impl<'a> MapIndex<'a> {
    pub(crate) fn new(map: &'a [SpanRec]) -> Self {
        let mut idx: Vec<usize> = (0..map.len()).collect();
        idx.sort_by(|&a, &b| {
            (map[a].t0, std::cmp::Reverse(map[a].t1), std::cmp::Reverse(a))
                .cmp(&(map[b].t0, std::cmp::Reverse(map[b].t1), std::cmp::Reverse(b)))
        });
        let recs: Vec<&SpanRec> = idx.iter().map(|&k| &map[k]).collect();
        let mut parent = vec![None; recs.len()];
        let mut stack: Vec<usize> = Vec::new();
        for k in 0..recs.len() {
            while let Some(&top) = stack.last() {
                if recs[top].t1 >= recs[k].t1 && recs[top].t0 <= recs[k].t0 {
                    break;
                }
                stack.pop();
            }
            parent[k] = stack.last().copied();
            stack.push(k);
        }
        MapIndex { recs, parent }
    }

    /// The first value `f` gives on the records containing [s, e), innermost first.
    pub(crate) fn innermost_where<T>(&self, s: u32, e: u32, f: impl Fn(&SpanRec) -> Option<T>) -> Option<T> {
        let n = self.recs.partition_point(|r| r.t0 <= s);
        let mut k = n.checked_sub(1);
        while let Some(i) = k {
            let r = self.recs[i];
            if r.t0 <= s && e <= r.t1 {
                if let Some(v) = f(r) {
                    return Some(v);
                }
            }
            k = self.parent[i];
        }
        None
    }

    pub(crate) fn innermost(&self, s: u32, e: u32) -> Option<&'a SpanRec> {
        let n = self.recs.partition_point(|r| r.t0 <= s);
        let mut k = n.checked_sub(1);
        while let Some(i) = k {
            let r = self.recs[i];
            if r.t0 <= s && e <= r.t1 {
                return Some(r);
            }
            k = self.parent[i];
        }
        None
    }
}
