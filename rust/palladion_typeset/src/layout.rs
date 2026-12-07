//! Layout trees: taffy flex and grid, whose leaves are measured by typesetting them in
//! the library (S2 section 8). Rounding is off, and each leaf reports its first baseline,
//! which taffy's own leaf layout drops (C1 FD13), as does a sized box that states one.
//! A leaf with a scale is set at the base em and magnified (Y6, version 5). The tree is
//! taffy's own, rebuilt in `boxtree` so that a container is aligned by a stated baseline
//! it reports.
use std::collections::HashMap;

use taffy::prelude::*;
use taffy::{LayoutInput, LayoutOutput, ResolveOrZero};

use crate::boxtree::{Node, Tree};
use crate::css;
use crate::{ErrorKind, LayoutBox, LayoutNode, Leaf, TsError, Typeset};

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

/// A wrap width of the tree in a leaf's own em; a width that overflows there (a tiny
/// scale) does not bound the leaf, which is set unwrapped.
fn own_em(w: f32, scale: Option<f32>) -> Option<f32> {
    match scale {
        None => Some(w),
        Some(s) => Some(w / s).filter(|q| q.is_finite()),
    }
}

/// A length magnified for the solver, kept finite (a huge scale saturates at the
/// largest float rather than handing taffy an infinity).
fn finite(v: f32) -> f32 {
    v.clamp(-f32::MAX, f32::MAX)
}

fn invalid(msg: impl Into<String>) -> TsError {
    TsError::new(ErrorKind::Invalid, msg)
}

/// The range of a leaf's scale (Y6): a scale can move a size by at most 2^16 either
/// way, so it cannot by itself overflow the sums a flex or grid container forms.
pub const MIN_SCALE: f32 = 1.0 / 65536.0;
pub const MAX_SCALE: f32 = 65536.0;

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
            if !(MIN_SCALE..=MAX_SCALE).contains(&s) {
                return Err(invalid(format!("node {i}: scale {s} is outside 1/65536 to 65536")));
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
    // `display: none` hides a node and everything under it: no content, no baseline.
    let mut hidden: Vec<bool> = vec![false; nodes.len()];
    let mut tnodes: Vec<Node> = Vec::with_capacity(nodes.len());
    for (i, n) in nodes.iter().enumerate() {
        let style = css::style(n.style).map_err(|e| invalid(format!("node {i}: {e}")))?;
        hidden[i] = style.display == taffy::Display::None || n.parent.is_some_and(|p| hidden[p]);
        let mut t = Node::new(style);
        t.children = children[i].iter().map(|&k| NodeId::from(k)).collect();
        tnodes.push(t);
    }
    // Where each visible node's reported first baseline comes from: its own (a leaf, a
    // stated one) or its first child's that has one. A container whose chain ends at a
    // stated baseline is aligned by it (`boxtree`).
    let mut stated: Vec<Option<bool>> = vec![None; nodes.len()];
    for i in (0..nodes.len()).rev() {
        if hidden[i] {
            continue;
        }
        stated[i] = if nodes[i].leaf.is_some() {
            Some(false)
        } else if nodes[i].baseline.is_some() {
            Some(true)
        } else {
            let first = children[i].iter().copied().find(|&k| stated[k].is_some());
            if let Some(k) = first.filter(|&k| stated[k] == Some(true)) {
                tnodes[i].baseline_from = Some(k);
            }
            first.and_then(|k| stated[k])
        };
    }

    // Measured leaves, by node and wrap width; the first error stops the layout.
    let mut measured: HashMap<Key, Typeset> = HashMap::new();
    let mut error: Option<TsError> = None;
    let root_width = match tnodes[0].style.size.width {
        w if w.tag() == taffy::CompactLength::LENGTH_TAG => AvailableSpace::Definite(w.value()),
        _ => AvailableSpace::MaxContent,
    };
    let by_stated: Vec<bool> = tnodes.iter().map(|t| t.baseline_from.is_some()).collect();
    let mut tree = Tree {
        nodes: tnodes,
        measure: |inputs: LayoutInput, index: usize, style: &taffy::Style| -> LayoutOutput {
            let node = &nodes[index];
            let Some(leaf) = node.leaf.as_ref() else {
                // a sized box, with its stated baseline if it has one
                let mut out = taffy::compute_leaf_layout(inputs, style, |_, _| 0.0, |_, _| Size::ZERO);
                if node.baseline.is_some() {
                    out.baselines.first = node.baseline;
                }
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
                        AvailableSpace::Definite(w) => own_em(w, node.scale),
                        AvailableSpace::MinContent => Some(0.0),
                        AvailableSpace::MaxContent => None,
                    },
                };
                let key = (index, wrap.map(f32::to_bits));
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
                    Some(s) => (finite(c.width * s), finite(c.height * s), finite(c.depth * s)),
                    None => (c.width, c.height, c.depth),
                };
                baseline = Some(h);
                let hd = if node.scale.is_some() { finite(h + d) } else { h + d };
                Size { width: known.width.unwrap_or(w), height: known.height.unwrap_or(hd) }
            });
            let pad = style.padding.top.resolve_or_zero(inputs.parent_size.width, |_, _| 0.0)
                + style.border.top.resolve_or_zero(inputs.parent_size.width, |_, _| 0.0);
            out.baselines.first = baseline.map(|b| pad + b);
            out
        },
    };
    tree.compute(0, Size { width: root_width, height: AvailableSpace::MaxContent });
    let layouts: Vec<taffy::Layout> = (0..nodes.len()).map(|i| *tree.layout(i)).collect();
    let aligned: Vec<Option<f32>> = (0..nodes.len()).map(|i| tree.first_baseline(i)).collect();
    if let Some(e) = error {
        return Err(e);
    }

    // Absolute boxes (parents precede children), then each leaf's content at its width.
    let mut out: Vec<(LayoutBox, Option<Typeset>)> = Vec::with_capacity(nodes.len());
    for (i, n) in nodes.iter().enumerate() {
        let l = &layouts[i];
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
                    Leaf::Text(_) => own_em(l.content_box_width(), n.scale),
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
    // A container's first baseline is that of its first child that has one; when that
    // comes from a stated baseline, it is exactly the one the container was aligned by.
    for i in (0..nodes.len()).rev() {
        if nodes[i].leaf.is_none() && !hidden[i] {
            if let (true, Some(b)) = (by_stated[i], aligned[i]) {
                out[i].0.baseline = b;
            } else if let Some(&k) = children[i].iter().find(|&&k| !out[k].0.baseline.is_nan()) {
                out[i].0.baseline = out[k].0.top + out[k].0.baseline - out[i].0.top;
            }
        }
    }
    Ok(out)
}
