//! S2: taffy Flexbox and CSS Grid named areas measuring typst text inside the library.
use std::collections::HashMap;
use std::time::Instant;

use serde::Serialize;
use taffy::prelude::*;
use typst::layout::{Frame, FrameItem};
use typst_layout::PagedDocument;

use crate::{emitter, equation_doc, Shared, PAGE_SETUP};

pub enum Leaf {
    Text(String),
    Math(String),
}

/// Typeset a text leaf at a given wrap width (None = max-content) and return the used
/// (width, height) in pt: width is the longest line actually set, not the wrap width.
fn measure_text(sh: &Shared, text: &str, wrap: Option<f32>) -> (f32, f32) {
    let body = match wrap {
        Some(w) => format!("#block(width: {}pt)[{}]", w.max(0.01), text),
        None => format!("#box[{}]", text),
    };
    let w = sh.world(format!("{PAGE_SETUP}{body}\n"));
    let doc = typst::compile::<PagedDocument>(&w).output.expect("text compiles");
    let f = &doc.pages()[0].frame;
    let mut x1 = 0f64;
    extent(f, 0.0, &mut x1);
    (x1 as f32, f.height().to_pt() as f32)
}

fn extent(f: &Frame, ox: f64, x1: &mut f64) {
    for (p, it) in f.items() {
        match it {
            FrameItem::Group(g) => extent(&g.frame, ox + p.x.to_pt(), x1),
            FrameItem::Text(t) => *x1 = x1.max(ox + p.x.to_pt() + t.width().to_pt()),
            _ => {}
        }
    }
}

fn measure_math(sh: &Shared, tex: &str) -> (f32, f32) {
    let c = emitter::convert_math_mapped(tex, true).expect("converts");
    let (doc, _) = equation_doc(&c.typst);
    let w = sh.world(doc);
    let d = typst::compile::<PagedDocument>(&w).output.expect("math compiles");
    let f = &d.pages()[0].frame;
    (f.width().to_pt() as f32, f.height().to_pt() as f32)
}

#[derive(Serialize)]
pub struct Placed {
    pub name: String,
    pub x: f32,
    pub y: f32,
    pub w: f32,
    pub h: f32,
}

#[derive(Serialize)]
pub struct DemoResult {
    pub scenario: String,
    pub container_width: f32,
    pub placed: Vec<Placed>,
    pub measure_calls: usize,
    pub typeset_calls: usize,
    pub measure_us: u64,
    pub layout_us: u64,
}

struct Ctx {
    name: String,
    leaf: Leaf,
}

fn run(sh: &Shared, scenario: &str, width: f32, mut tree: TaffyTree<Ctx>, root: NodeId, names: &[(NodeId, &str)]) -> DemoResult {
    let mut cache: HashMap<(String, Option<u32>), (f32, f32)> = HashMap::new();
    let mut calls = 0usize;
    let mut typeset = 0usize;
    let mut mus = 0u64;
    let t0 = Instant::now();
    tree.compute_layout_with_measure(
        root,
        Size { width: AvailableSpace::Definite(width), height: AvailableSpace::MaxContent },
        |inputs, _id, ctx, style| {
            taffy::compute_leaf_layout(inputs, style, |_, _| 0.0, |known, avail| {
                calls += 1;
                let Some(ctx) = ctx.as_deref() else { return Size::ZERO };
                if let Size { width: Some(w), height: Some(h) } = known {
                    return Size { width: w, height: h };
                }
                let wrap = known.width.or(match avail.width {
                    AvailableSpace::Definite(w) => Some(w),
                    AvailableSpace::MinContent => Some(0.01),
                    AvailableSpace::MaxContent => None,
                });
                let key = (ctx.name.clone(), wrap.map(|w| (w * 100.0) as u32));
                let t = Instant::now();
                let (w, h) = *cache.entry(key).or_insert_with(|| {
                    typeset += 1;
                    match &ctx.leaf {
                        Leaf::Text(s) => measure_text(sh, s, wrap),
                        Leaf::Math(s) => measure_math(sh, s),
                    }
                });
                mus += t.elapsed().as_micros() as u64;
                Size { width: known.width.unwrap_or(w), height: h }
            })
        },
    )
    .unwrap();
    let layout_us = t0.elapsed().as_micros() as u64;
    let mut placed = Vec::new();
    for (id, n) in names {
        let l = tree.layout(*id).unwrap();
        // absolute position: walk up parents
        let (mut x, mut y) = (l.location.x, l.location.y);
        let mut cur = *id;
        while let Some(p) = tree.parent(cur) {
            let pl = tree.layout(p).unwrap();
            x += pl.location.x;
            y += pl.location.y;
            cur = p;
        }
        placed.push(Placed { name: n.to_string(), x, y, w: l.size.width, h: l.size.height });
    }
    DemoResult { scenario: scenario.into(), container_width: width, placed, measure_calls: calls, typeset_calls: typeset, measure_us: mus, layout_us }
}

const PARA: &str = "The derivative measures how fast a quantity changes: zoom in far enough on a smooth curve and it looks like a straight line whose slope is the derivative.";
const EQ: &str = r"f'(x) = \lim_{h \to 0} \frac{f(x+h) - f(x)}{h}";

pub fn demos(sh: &Shared) -> Vec<DemoResult> {
    let mut out = Vec::new();
    for width in [480.0f32, 240.0] {
        // Flexbox: a wrapping row holding an equation, a paragraph and a short label.
        let mut t: TaffyTree<Ctx> = TaffyTree::new();
        let eq = t.new_leaf_with_context(Style::default(), Ctx { name: "eq".into(), leaf: Leaf::Math(EQ.into()) }).unwrap();
        let para = t.new_leaf_with_context(Style { flex_grow: 1.0, flex_shrink: 1.0, flex_basis: length(160.0), ..Default::default() },
            Ctx { name: "para".into(), leaf: Leaf::Text(PARA.into()) }).unwrap();
        let label = t.new_leaf_with_context(Style::default(), Ctx { name: "label".into(), leaf: Leaf::Text("Definition".into()) }).unwrap();
        let root = t.new_with_children(Style {
            display: Display::Flex, flex_direction: FlexDirection::Row, flex_wrap: FlexWrap::Wrap,
            gap: Size { width: length(12.0), height: length(8.0) }, align_items: AlignItems::FLEX_START,
            size: Size { width: length(width), height: auto() }, ..Default::default()
        }, &[label, eq, para]).unwrap();
        out.push(run(sh, "flex-row-wrap", width, t, root, &[(label, "label"), (eq, "eq"), (para, "para")]));

        // Grid with named areas: "title title" / "eq note" / "eq caption".
        let mut t: TaffyTree<Ctx> = TaffyTree::new();
        let area = |n: &str| Line { start: GridPlacement::NamedLine(n.into(), 0), end: GridPlacement::NamedLine(n.into(), 0) };
        let mk = |t: &mut TaffyTree<Ctx>, n: &str, leaf: Leaf| t.new_leaf_with_context(
            Style { grid_row: area(n), grid_column: area(n), ..Default::default() }, Ctx { name: n.into(), leaf }).unwrap();
        let title = mk(&mut t, "title", Leaf::Text("*The derivative as a limit*".into()));
        let eqn = mk(&mut t, "eq", Leaf::Math(EQ.into()));
        let note = mk(&mut t, "note", Leaf::Text(PARA.into()));
        let cap = mk(&mut t, "caption", Leaf::Math(r"h \to 0".into()));
        let areas = vec![
            taffy::GridTemplateArea { name: "title".into(), row_start: 1, row_end: 2, column_start: 1, column_end: 3 },
            taffy::GridTemplateArea { name: "eq".into(), row_start: 2, row_end: 4, column_start: 1, column_end: 2 },
            taffy::GridTemplateArea { name: "note".into(), row_start: 2, row_end: 3, column_start: 2, column_end: 3 },
            taffy::GridTemplateArea { name: "caption".into(), row_start: 3, row_end: 4, column_start: 2, column_end: 3 },
        ];
        let root = t.new_with_children(Style {
            display: Display::Grid,
            grid_template_areas: Some(taffy::GridTemplateAreas { areas: areas.into_iter().collect(), row_count: 3, column_count: 2 }),
            grid_template_columns: vec![auto(), fr(1.0)],
            gap: Size { width: length(16.0), height: length(8.0) },
            size: Size { width: length(width), height: auto() }, ..Default::default()
        }, &[title, eqn, note, cap]).unwrap();
        out.push(run(sh, "grid-named-areas", width, t, root, &[(title, "title"), (eqn, "eq"), (note, "note"), (cap, "caption")]));
    }
    out
}
