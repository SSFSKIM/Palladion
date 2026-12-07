//! Layout trees: taffy flex and grid, whose leaves are measured by typesetting them in
//! the library (S2 section 8). Rounding is off, and each leaf reports its first baseline,
//! which taffy's own leaf layout drops (C1 FD13), as does a sized box that states one.
//! A leaf with a scale is set at the base em and magnified (Y6, version 5).
use std::collections::HashMap;

use taffy::prelude::*;
use taffy::{LayoutInput, LayoutOutput, ResolveOrZero};

use crate::css;
use crate::{ErrorKind, LayoutBox, LayoutNode, Leaf, TsError, Typeset};

struct Ctx {
    index: usize,
}

/// Measured content of a leaf at a wrap width (em bits; `None`: unwrapped).
type Key = (usize, Option<u32>);

fn typeset_leaf(leaf: &Leaf, wrap: Option<f32>) -> Result<Typeset, TsError> {
    match leaf {
        Leaf::Math(tex) => crate::math::typeset(tex),
        Leaf::Text(t) => crate::text::typeset_at(t, wrap.map(f64::from)),
    }
}

/// A leaf's content set at the base em, magnified to `s` em of the tree: every length
/// times `s` in f32, which is what Y6 promises a scaled leaf is.
fn magnify(ts: &mut Typeset, s: f32) {
    let c = &mut ts.content;
    for v in [&mut c.width, &mut c.height, &mut c.depth].into_iter().chain(&mut c.ink) {
        *v *= s;
    }
    for it in &mut c.items {
        it.advance *= s;
        for v in &mut it.transform {
            *v *= s;
        }
    }
}

/// A width of the tree in a leaf's own em.
fn own_em(w: f32, scale: Option<f32>) -> f32 {
    scale.map_or(w, |s| w / s)
}

fn invalid(msg: impl Into<String>) -> TsError {
    TsError::new(ErrorKind::Invalid, msg)
}

/// Taffy lays a tree out recursively, one stack frame chain per level: deeper trees are
/// refused (a layout this deep is not a layout an author means).
pub const MAX_LAYOUT_DEPTH: usize = 64;

pub(crate) fn solve(nodes: &[LayoutNode]) -> Result<Vec<(LayoutBox, Option<Typeset>)>, TsError> {
    if nodes.is_empty() {
        return Err(invalid("a layout needs a root node"));
    }
    let mut children: Vec<Vec<usize>> = vec![Vec::new(); nodes.len()];
    let mut depth: Vec<usize> = vec![0; nodes.len()];
    for (i, n) in nodes.iter().enumerate() {
        match (i, n.parent) {
            (0, None) => {}
            (0, Some(_)) => return Err(invalid("node 0 is the root and has no parent")),
            (_, Some(p)) if p < i => {
                children[p].push(i);
                depth[i] = depth[p] + 1;
                if depth[i] > MAX_LAYOUT_DEPTH {
                    return Err(TsError::new(
                        ErrorKind::Limit,
                        format!("node {i} is {} levels deep; the limit is {MAX_LAYOUT_DEPTH}", depth[i]),
                    ));
                }
            }
            (_, _) => return Err(invalid(format!("node {i} must name an earlier node as its parent"))),
        }
    }
    for (i, n) in nodes.iter().enumerate() {
        if n.leaf.is_some() && !children[i].is_empty() {
            return Err(invalid(format!("node {i} has content and children")));
        }
        if let Some(s) = n.scale {
            if n.leaf.is_none() {
                return Err(invalid(format!("node {i}: a scale is a leaf's, and node {i} has no content")));
            }
            if !(s.is_finite() && s > 0.0) {
                return Err(invalid(format!("node {i}: scale {s} is not a positive finite number")));
            }
        }
        if let Some(b) = n.baseline {
            if n.leaf.is_some() || !children[i].is_empty() {
                return Err(invalid(format!("node {i}: a stated baseline is a sized box's (no content, no children)")));
            }
            if !b.is_finite() {
                return Err(invalid(format!("node {i}: baseline {b} em is not finite")));
            }
        }
    }
    let mut tree: TaffyTree<Ctx> = TaffyTree::new();
    tree.disable_rounding();
    let mut ids: Vec<NodeId> = Vec::with_capacity(nodes.len());
    // `display: none` hides a node and everything under it: no content, no baseline.
    let mut hidden: Vec<bool> = vec![false; nodes.len()];
    for (i, n) in nodes.iter().enumerate() {
        let style = css::style(n.style).map_err(|e| invalid(format!("node {i}: {e}")))?;
        hidden[i] = style.display == taffy::Display::None || n.parent.is_some_and(|p| hidden[p]);
        let id = if n.leaf.is_some() || n.baseline.is_some() {
            tree.new_leaf_with_context(style, Ctx { index: i })
        } else {
            tree.new_leaf(style)
        }
        .map_err(|e| invalid(format!("node {i}: {e}")))?;
        ids.push(id);
    }
    for (i, kids) in children.iter().enumerate() {
        if !kids.is_empty() {
            let kid_ids: Vec<NodeId> = kids.iter().map(|&k| ids[k]).collect();
            tree.set_children(ids[i], &kid_ids).map_err(|e| invalid(format!("node {i}: {e}")))?;
        }
    }

    // Measured leaves, by node and wrap width; the first error stops the layout.
    let mut measured: HashMap<Key, Typeset> = HashMap::new();
    let mut error: Option<TsError> = None;
    let root_width = match tree.style(ids[0]).map(|s| s.size.width) {
        Ok(w) if w.tag() == taffy::CompactLength::LENGTH_TAG => AvailableSpace::Definite(w.value()),
        _ => AvailableSpace::MaxContent,
    };
    tree.compute_layout_with_measure(
        ids[0],
        Size { width: root_width, height: AvailableSpace::MaxContent },
        |inputs: LayoutInput, _id, ctx: Option<&mut Ctx>, style: &taffy::Style| -> LayoutOutput {
            let Some(ctx) = ctx else { return taffy::compute_leaf_layout(inputs, style, |_, _| 0.0, |_, _| Size::ZERO) };
            let node = &nodes[ctx.index];
            let Some(leaf) = node.leaf.as_ref() else {
                // a sized box with a stated baseline
                let mut out = taffy::compute_leaf_layout(inputs, style, |_, _| 0.0, |_, _| Size::ZERO);
                out.baselines.first = node.baseline;
                return out;
            };
            let mut baseline = None;
            let mut out = taffy::compute_leaf_layout(inputs, style, |_, _| 0.0, |known, avail| {
                if error.is_some() {
                    return Size::ZERO;
                }
                // Text wraps at the content box, in this size pass as in the final setting
                // below: `avail` is already the content box (taffy subtracts padding and
                // border from a known or styled width), while `known` is the border box.
                // A scaled leaf wraps at that width in its own em.
                let wrap = match leaf {
                    Leaf::Math(_) => None,
                    Leaf::Text(_) => match avail.width {
                        AvailableSpace::Definite(w) => Some(own_em(w, node.scale)),
                        AvailableSpace::MinContent => Some(0.0),
                        AvailableSpace::MaxContent => None,
                    },
                };
                let key = (ctx.index, wrap.map(f32::to_bits));
                if !measured.contains_key(&key) {
                    match typeset_leaf(leaf, wrap) {
                        Ok(ts) => {
                            measured.insert(key, ts);
                        }
                        Err(e) => {
                            error = Some(e);
                            return Size::ZERO;
                        }
                    }
                }
                let c = &measured[&key].content;
                // the content as it will be set: magnified when the leaf has a scale
                let (w, h, d) = match node.scale {
                    Some(s) => (c.width * s, c.height * s, c.depth * s),
                    None => (c.width, c.height, c.depth),
                };
                baseline = Some(h);
                Size { width: known.width.unwrap_or(w), height: known.height.unwrap_or(h + d) }
            });
            let pad = style.padding.top.resolve_or_zero(inputs.parent_size.width, |_, _| 0.0)
                + style.border.top.resolve_or_zero(inputs.parent_size.width, |_, _| 0.0);
            out.baselines.first = baseline.map(|b| pad + b);
            out
        },
    )
    .map_err(|e| invalid(format!("layout: {e}")))?;
    if let Some(e) = error {
        return Err(e);
    }

    // Absolute boxes (parents precede children), then each leaf's content at its width.
    let mut out: Vec<(LayoutBox, Option<Typeset>)> = Vec::with_capacity(nodes.len());
    for (i, n) in nodes.iter().enumerate() {
        let l = tree.layout(ids[i]).map_err(|e| invalid(format!("node {i}: {e}")))?;
        let (px, py) = match n.parent {
            Some(p) => (out[p].0.left, out[p].0.top),
            None => (0.0, 0.0),
        };
        let left = px + l.location.x;
        let top = py + l.location.y;
        let mut b = LayoutBox {
            left,
            top,
            width: l.size.width,
            height: l.size.height,
            content_left: left + l.padding.left + l.border.left,
            baseline: f32::NAN,
            content: None,
        };
        let ts = match &n.leaf {
            Some(leaf) if !hidden[i] => {
                let wrap = match leaf {
                    Leaf::Math(_) => None,
                    Leaf::Text(_) => Some(own_em(l.content_box_width(), n.scale)),
                };
                let key = (i, wrap.map(f32::to_bits));
                let mut ts = match measured.remove(&key) {
                    Some(ts) => ts,
                    None => typeset_leaf(leaf, wrap)?,
                };
                if let Some(s) = n.scale {
                    magnify(&mut ts, s);
                }
                b.baseline = l.padding.top + l.border.top + ts.content.height;
                Some(ts)
            }
            None if !hidden[i] => {
                b.baseline = n.baseline.unwrap_or(f32::NAN);
                None
            }
            _ => None,
        };
        out.push((b, ts));
    }
    // A container's first baseline is that of its first child that has one.
    for i in (0..nodes.len()).rev() {
        if nodes[i].leaf.is_none() && !hidden[i] {
            if let Some(&k) = children[i].iter().find(|&&k| !out[k].0.baseline.is_nan()) {
                out[i].0.baseline = out[k].0.top + out[k].0.baseline - out[i].0.top;
            }
        }
    }
    Ok(out)
}
