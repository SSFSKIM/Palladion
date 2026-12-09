//! Layout trees: taffy flex and grid, whose leaves are measured by typesetting them in
//! the library (S2 section 8). Rounding is off, and each leaf reports its first baseline,
//! which taffy's own leaf layout drops (C1 FD13), as does a sized box that states one.
//! A leaf with a scale is set at the base em and magnified (Y6, version 5). The tree is
//! `boxtree`, taffy's own layout with each container's first baseline readable after it.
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

/// Whether node `i`'s box takes the width of its content (see `fits` in `solve`).
fn fits_content(nodes: &[Node], parent: Option<usize>, i: usize) -> bool {
    use taffy::{AlignItemsKeyword as K, Display, FlexDirection, Position};
    let s = &nodes[i].style;
    // auto, and the keywords that have the width measured as auto does (`fit-content`
    // without a limit, `min-content`, `max-content`); not a length, a percentage, a
    // limited fit-content or `stretch`, which give or bound it; no width bound; no ratio
    // that can carry a height or a height bound across to the width
    let w = s.size.width.into_raw();
    let measured = w.is_auto() || w.is_min_content() || w.is_max_content() || w.tag() == taffy::CompactLength::FIT_CONTENT_KEYWORD_TAG;
    let height_set = !s.size.height.is_auto() || !s.min_size.height.is_auto() || !s.max_size.height.is_auto();
    if !measured || !s.min_size.width.is_auto() || !s.max_size.width.is_auto() || (s.aspect_ratio.is_some() && height_set) {
        return false;
    }
    let stretched = |a: Option<taffy::AlignItems>| a.is_none_or(|a| matches!(a.keyword, K::Normal | K::Stretch));
    let auto_margin = s.margin.left.is_auto() || s.margin.right.is_auto();
    if s.position == Position::Absolute {
        return s.inset.left.is_auto() || s.inset.right.is_auto() || !stretched(s.justify_self);
    }
    let Some(p) = parent else { return false };
    let ps = &nodes[p].style;
    match ps.display {
        Display::Flex => {
            matches!(ps.flex_direction, FlexDirection::Column | FlexDirection::ColumnReverse)
                && (auto_margin || !stretched(Some(s.align_self.unwrap_or(ps.align_items))))
        }
        Display::Grid => auto_margin || !stretched(Some(s.justify_self.unwrap_or(ps.justify_items))),
        _ => false,
    }
}

/// A leaf's content set at a wrap width, once per key.
fn set_leaf(measured: &mut HashMap<Key, Typeset>, index: usize, leaf: &Leaf, wrap: Option<f32>) -> Result<Key, TsError> {
    let key = (index, wrap.map(f32::to_bits));
    if !measured.contains_key(&key) {
        measured.insert(key, typeset_leaf(leaf, wrap)?);
    }
    Ok(key)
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
        for v in it.transform.iter_mut().chain(&mut it.ink) {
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

/// The range of a leaf's scale (Y6): a scale moves a size by at most 2^16 either way. It
/// bounds the factor, not sums of sizes that are already large.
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
        t.measured = n.leaf.is_some() || n.baseline.is_some();
        tnodes.push(t);
    }
    // A text leaf whose box takes the width of its content (CSS's fit-content): its width
    // is not stated or bounded, and nothing stretches it: the cross axis of a column flex
    // that does not stretch it, a grid area that does not stretch it, or an absolute box
    // with a free side. Elsewhere its box's width is given, and the final setting breaks
    // at that width.
    let fits: Vec<bool> = (0..nodes.len()).map(|i| fits_content(&tnodes, nodes[i].parent, i)).collect();
    // Measured leaves, by node and wrap width; the first error stops the layout.
    let mut measured: HashMap<Key, Typeset> = HashMap::new();
    let mut error: Option<TsError> = None;
    let root_width = match tnodes[0].style.size.width {
        w if w.tag() == taffy::CompactLength::LENGTH_TAG => AvailableSpace::Definite(w.value()),
        _ => AvailableSpace::MaxContent,
    };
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
                let mut key = match set_leaf(&mut measured, index, leaf, wrap) {
                    Ok(k) => k,
                    Err(e) => {
                        error = Some(e);
                        return Size::ZERO;
                    }
                };
                // A box that takes the width of its content (`fits`), when that width is not
                // given, is as wide as the content reported here, and the final setting
                // below breaks the text at that width. When the content set at the wrap
                // comes out wider (an unbreakable piece overflows it, or the
                // min-content probe's wrap of 0), those are not the breaks the final setting
                // makes: CSS's fit-content box is max(min-content, available) wide and
                // breaks at that width. So the text is set once more at its own width, and
                // the size reported is that one setting's, as wide as its wrap. The second
                // setting is not repeated, whatever width its content comes out at.
                let mut reported = None;
                if let (None, Some(w), true) = (known.width, wrap, fits[index]) {
                    let own = measured[&key].content.width;
                    if own > w && own <= w + crate::text::wrap_slack(w) {
                        // within the slack the wrap gives every line: the box keeps the wrap's
                        // width, so the final pass makes this same setting
                        reported = Some(w);
                    } else if own > w {
                        reported = Some(own);
                        match set_leaf(&mut measured, index, leaf, Some(own)) {
                            Ok(k) => key = k,
                            Err(e) => {
                                error = Some(e);
                                return Size::ZERO;
                            }
                        }
                    }
                }
                let c = &measured[&key].content;
                // the box is as wide as the wrap the second setting was made at, so that the
                // final setting, made at the box's width, is that setting
                let cw = reported.unwrap_or(c.width);
                // the content as it will be set: magnified when the leaf has a scale
                let (w, h, d) = match node.scale {
                    Some(s) => (finite(cw * s), finite(c.height * s), finite(c.depth * s)),
                    None => (cw, c.height, c.depth),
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
                let key = set_leaf(&mut measured, i, leaf, wrap)?;
                let mut ts = measured.remove(&key).expect("set just above");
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
    // A container's first baseline is the one taffy computed for its final layout, by
    // CSS's rule (Y6); NaN when it computed none.
    for i in 0..nodes.len() {
        if !children[i].is_empty() && !hidden[i] {
            out[i].0.baseline = aligned[i].unwrap_or(f32::NAN);
        }
    }
    Ok(out)
}
