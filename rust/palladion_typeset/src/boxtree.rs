//! The tree taffy lays out: `taffy::TaffyTree`'s own dispatch (taffy 0.16.1's `TaffyView`,
//! without rounding), rebuilt on taffy's low-level traits so that one hook can be added.
//!
//! The hook: a container whose first baseline the library reports from a sized box that
//! states one (Y6 version 5, `PLD_TS_NODE_BASELINE`) is aligned by that same baseline in
//! its parent, instead of by CSS's choice of item (the first baseline-aligned item of the
//! first line, else the first item, synthesized from its bottom edge). Every other node
//! is laid out exactly as `TaffyTree` lays it out, so a request that states no baseline
//! gets version 4's layout.
//!
//! Notice. This file is adapted from taffy 0.16.1 (MIT; the licence is
//! `boxtree-taffy-LICENSE.txt`, beside this file, from the v0.16.1 tag): `Tree`'s trait
//! impls and `child_layout` follow `TaffyView` and its `compute_child_layout` in taffy's
//! `src/tree/taffy_tree.rs`, with the structure of `examples/custom_tree_vec.rs`. What
//! changed: nodes are a `Vec` indexed by the request's node order instead of a slot map;
//! the measure function takes a node index; there is no rounding and no final layout
//! (the unrounded layout is the result); and the hook above. It mirrors that version:
//! when the taffy pin moves, re-read it against the new `TaffyView` (the test
//! `mirrors_the_pinned_taffy` fails until then).
use taffy::prelude::*;
use taffy::{
    BlockContext, Cache, CacheTree, DetailedGridInfo, DetailedLayoutInfo, LayoutInput, LayoutOutput, RunMode,
    compute_block_layout, compute_cached_layout, compute_flexbox_layout, compute_grid_layout, compute_hidden_layout,
    compute_oof_layout, compute_root_layout,
};

/// A node; its id is its index in the request.
pub(crate) struct Node {
    pub style: Style,
    pub children: Vec<NodeId>,
    /// For a container whose first baseline comes from a stated one: the child (index)
    /// it takes its first baseline from.
    pub baseline_from: Option<usize>,
    cache: Cache,
    layout: Layout,
    hoisted: Vec<NodeId>,
    detail: DetailedLayoutInfo,
    /// The first baseline of the node's latest full layout, in its border box.
    last_baseline: Option<f32>,
}

impl Node {
    pub fn new(style: Style) -> Self {
        Node {
            style,
            children: Vec::new(),
            baseline_from: None,
            cache: Cache::new(),
            layout: Layout::new(),
            hoisted: Vec::new(),
            detail: DetailedLayoutInfo::None,
            last_baseline: None,
        }
    }
}

/// The tree with the function that measures a childless node, by index.
pub(crate) struct Tree<M> {
    pub nodes: Vec<Node>,
    pub measure: M,
}

impl<M: FnMut(LayoutInput, usize, &Style) -> LayoutOutput> Tree<M> {
    pub fn compute(&mut self, root: usize, available: Size<AvailableSpace>) {
        compute_root_layout(self, NodeId::from(root), available);
    }

    /// A node's layout, relative to its parent.
    pub fn layout(&self, i: usize) -> &Layout {
        &self.nodes[i].layout
    }

    /// The first baseline a node was last aligned by, in its border box.
    pub fn first_baseline(&self, i: usize) -> Option<f32> {
        self.nodes[i].last_baseline
    }

    fn node(&self, id: NodeId) -> &Node {
        &self.nodes[usize::from(id)]
    }

    fn node_mut(&mut self, id: NodeId) -> &mut Node {
        &mut self.nodes[usize::from(id)]
    }

    /// `TaffyView::compute_child_layout`, with the hook.
    fn child_layout(&mut self, id: NodeId, inputs: LayoutInput, block_ctx: Option<&mut BlockContext<'_>>) -> LayoutOutput {
        if inputs.run_mode == RunMode::PerformHiddenLayout {
            return compute_hidden_layout(self, id);
        }
        let out = compute_cached_layout(self, id, inputs, |tree, id, inputs| {
            let i = usize::from(id);
            let has_children = !tree.nodes[i].children.is_empty();
            let mut output = match (tree.nodes[i].style.display, has_children) {
                (Display::None, _) => compute_hidden_layout(tree, id),
                (Display::Block, true) => compute_block_layout(tree, id, inputs, block_ctx),
                (Display::FlowRoot, true) => compute_block_layout(tree, id, inputs, None),
                (Display::Flex, true) => compute_flexbox_layout(tree, id, inputs),
                (Display::Grid, true) => compute_grid_layout(tree, id, inputs),
                (_, false) => (tree.measure)(inputs, i, &tree.nodes[i].style),
            };
            if inputs.run_mode == RunMode::PerformLayout {
                compute_oof_layout(tree, id, &mut output);
                // The hook: the child's first baseline where the child was just placed.
                if let Some(k) = tree.nodes[i].baseline_from {
                    let child = &tree.nodes[k];
                    output.baselines.first = child.last_baseline.map(|b| child.layout.location.y + b);
                }
            }
            output
        });
        if inputs.run_mode == RunMode::PerformLayout {
            self.node_mut(id).last_baseline = out.baselines.first;
        }
        out
    }
}

pub(crate) struct ChildIter<'a>(std::slice::Iter<'a, NodeId>);

impl Iterator for ChildIter<'_> {
    type Item = NodeId;
    fn next(&mut self) -> Option<NodeId> {
        self.0.next().copied()
    }
}

impl<M> TraversePartialTree for Tree<M> {
    type ChildIter<'a>
        = ChildIter<'a>
    where
        Self: 'a;

    fn child_ids(&self, id: NodeId) -> Self::ChildIter<'_> {
        ChildIter(self.nodes[usize::from(id)].children.iter())
    }

    fn child_count(&self, id: NodeId) -> usize {
        self.nodes[usize::from(id)].children.len()
    }

    fn get_child_id(&self, id: NodeId, index: usize) -> NodeId {
        self.nodes[usize::from(id)].children[index]
    }
}

impl<M> TraverseTree for Tree<M> {}

impl<M: FnMut(LayoutInput, usize, &Style) -> LayoutOutput> LayoutPartialTree for Tree<M> {
    type CoreContainerStyle<'a>
        = &'a Style
    where
        Self: 'a;

    type CustomIdent = String;

    fn get_core_container_style(&self, id: NodeId) -> Self::CoreContainerStyle<'_> {
        &self.node(id).style
    }

    fn set_unrounded_layout(&mut self, id: NodeId, layout: &Layout) {
        self.node_mut(id).layout = *layout;
    }

    fn resolve_calc_value(&self, _val: taffy::CalcHandle, _basis: f32) -> f32 {
        0.0
    }

    fn compute_child_layout(&mut self, id: NodeId, inputs: LayoutInput) -> LayoutOutput {
        self.child_layout(id, inputs, None)
    }
}

impl<M: FnMut(LayoutInput, usize, &Style) -> LayoutOutput> taffy::LayoutContainingBlock for Tree<M> {
    type OofItemStyle<'a>
        = &'a Style
    where
        Self: 'a;

    fn get_oof_item_style(&self, id: NodeId) -> Self::OofItemStyle<'_> {
        &self.node(id).style
    }

    fn clear_hoisted_children(&mut self, id: NodeId) {
        self.node_mut(id).hoisted.clear();
    }

    fn add_hoisted_children(&mut self, id: NodeId, hoisted: &[NodeId]) {
        self.node_mut(id).hoisted.extend_from_slice(hoisted);
    }

    fn get_detailed_layout_info(&self, id: NodeId) -> &DetailedLayoutInfo {
        &self.node(id).detail
    }
}

impl<M> CacheTree for Tree<M> {
    fn cache_get(&self, id: NodeId, inputs: &LayoutInput) -> Option<LayoutOutput> {
        self.nodes[usize::from(id)].cache.get(inputs)
    }

    fn cache_store(&mut self, id: NodeId, inputs: &LayoutInput, output: LayoutOutput) {
        self.nodes[usize::from(id)].cache.store(inputs, output)
    }

    fn cache_clear(&mut self, id: NodeId) {
        self.nodes[usize::from(id)].cache.clear();
    }
}

impl<M: FnMut(LayoutInput, usize, &Style) -> LayoutOutput> taffy::LayoutBlockContainer for Tree<M> {
    type BlockContainerStyle<'a>
        = &'a Style
    where
        Self: 'a;
    type BlockItemStyle<'a>
        = &'a Style
    where
        Self: 'a;

    fn get_block_container_style(&self, id: NodeId) -> Self::BlockContainerStyle<'_> {
        &self.node(id).style
    }

    fn get_block_child_style(&self, id: NodeId) -> Self::BlockItemStyle<'_> {
        &self.node(id).style
    }

    fn compute_block_child_layout(
        &mut self,
        id: NodeId,
        inputs: LayoutInput,
        block_ctx: Option<&mut BlockContext<'_>>,
    ) -> LayoutOutput {
        self.child_layout(id, inputs, block_ctx)
    }
}

impl<M: FnMut(LayoutInput, usize, &Style) -> LayoutOutput> taffy::LayoutFlexboxContainer for Tree<M> {
    type FlexboxContainerStyle<'a>
        = &'a Style
    where
        Self: 'a;
    type FlexboxItemStyle<'a>
        = &'a Style
    where
        Self: 'a;

    fn get_flexbox_container_style(&self, id: NodeId) -> Self::FlexboxContainerStyle<'_> {
        &self.node(id).style
    }

    fn get_flexbox_child_style(&self, id: NodeId) -> Self::FlexboxItemStyle<'_> {
        &self.node(id).style
    }
}

impl<M: FnMut(LayoutInput, usize, &Style) -> LayoutOutput> taffy::LayoutGridContainer for Tree<M> {
    type GridContainerStyle<'a>
        = &'a Style
    where
        Self: 'a;
    type GridItemStyle<'a>
        = &'a Style
    where
        Self: 'a;

    fn get_grid_container_style(&self, id: NodeId) -> Self::GridContainerStyle<'_> {
        &self.node(id).style
    }

    fn get_grid_child_style(&self, id: NodeId) -> Self::GridItemStyle<'_> {
        &self.node(id).style
    }

    fn set_detailed_grid_info(&mut self, id: NodeId, info: DetailedGridInfo) {
        self.node_mut(id).detail = DetailedLayoutInfo::Grid(Box::new(info));
    }
}

#[cfg(test)]
mod tests {
    //! The mirror against taffy itself: the pin it mirrors, and layouts without a stated
    //! baseline laid out through this tree and through `TaffyTree`, compared exactly.
    use super::*;
    use crate::css;

    #[test]
    fn mirrors_the_pinned_taffy() {
        let lock = include_str!("../Cargo.lock");
        let taffy = lock.split("[[package]]").find(|p| p.contains("\nname = \"taffy\"\n")).expect("taffy in Cargo.lock");
        let version = taffy.lines().find_map(|l| l.strip_prefix("version = ")).expect("its version");
        assert_eq!(
            version, "\"0.16.1\"",
            "boxtree.rs mirrors taffy 0.16.1's TaffyView: re-read it against the new version, then update this test"
        );
    }

    /// A childless node's measure, the same for both trees: a run of 1.5-em words that
    /// wraps to its available width, with a first baseline on two nodes of three.
    fn synth(inputs: LayoutInput, i: usize, style: &Style) -> LayoutOutput {
        let max = 1.5 * (1 + i % 4) as f32;
        let mut out = taffy::compute_leaf_layout(inputs, style, |_, _| 0.0, |known, avail| {
            let w = match avail.width {
                AvailableSpace::Definite(a) => a.clamp(1.5, max),
                AvailableSpace::MinContent => 1.5,
                AvailableSpace::MaxContent => max,
            };
            Size { width: known.width.unwrap_or(w), height: known.height.unwrap_or((max / w).ceil() * 1.2) }
        });
        if i % 3 != 0 {
            out.baselines.first = Some(0.9 + 0.25 * (i % 2) as f32);
        }
        out
    }

    /// Every node's layout through both trees, as text (Rust prints a float's shortest
    /// round-trip form, so equal text is an equal value, the sign of zero included).
    fn both(tree: &[(Option<usize>, String)]) -> (Vec<String>, Vec<String>) {
        let styles: Vec<Style> = tree.iter().map(|(_, s)| css::style(s).unwrap_or_else(|e| panic!("{s}: {e}"))).collect();
        let mut kids: Vec<Vec<usize>> = vec![Vec::new(); tree.len()];
        for (i, (p, _)) in tree.iter().enumerate() {
            if let Some(p) = p {
                kids[*p].push(i);
            }
        }
        let root_width = match styles[0].size.width {
            w if w.tag() == taffy::CompactLength::LENGTH_TAG => AvailableSpace::Definite(w.value()),
            _ => AvailableSpace::MaxContent,
        };
        let space = Size { width: root_width, height: AvailableSpace::MaxContent };

        let mut ours = Tree { nodes: styles.iter().cloned().map(Node::new).collect(), measure: synth };
        for (i, k) in kids.iter().enumerate() {
            ours.nodes[i].children = k.iter().map(|&k| NodeId::from(k)).collect();
        }
        ours.compute(0, space);

        let mut theirs: TaffyTree<usize> = TaffyTree::new();
        theirs.disable_rounding();
        let ids: Vec<NodeId> = styles
            .iter()
            .enumerate()
            .map(|(i, s)| if kids[i].is_empty() { theirs.new_leaf_with_context(s.clone(), i) } else { theirs.new_leaf(s.clone()) }.unwrap())
            .collect();
        for (i, k) in kids.iter().enumerate() {
            if !k.is_empty() {
                theirs.set_children(ids[i], &k.iter().map(|&k| ids[k]).collect::<Vec<_>>()).unwrap();
            }
        }
        theirs
            .compute_layout_with_measure(ids[0], space, |inputs, _, ctx: Option<&mut usize>, style| synth(inputs, *ctx.unwrap(), style))
            .unwrap();
        let a = (0..tree.len()).map(|i| format!("{:?}", ours.layout(i))).collect();
        let b = ids.iter().map(|&id| format!("{:?}", theirs.layout(id).unwrap())).collect();
        (a, b)
    }

    fn t(nodes: &[(Option<usize>, &str)]) -> Vec<(Option<usize>, String)> {
        nodes.iter().map(|&(p, s)| (p, s.to_string())).collect()
    }

    #[test]
    fn written_layouts_match_taffy_exactly() {
        let cases = [
            t(&[(None, "display: block; width: 20em"), (Some(0), ""), (Some(0), "margin: 1em 0em"), (Some(0), "display: block; padding: 0.5em"), (Some(3), "")]),
            t(&[
                (None, "display: grid; grid-template-columns: 5em 5em; grid-template-rows: 2em 2em; position: relative"),
                (Some(0), "position: absolute; grid-column: 2; grid-row: 2; left: 0em; top: 0em; width: 1em; height: 1em"),
                (Some(0), ""),
                (Some(0), "grid-column: 1 / 3"),
            ]),
            t(&[(None, "display: flex; align-items: baseline"), (Some(0), "display: flex"), (Some(1), "width: 1em; height: 1em"), (Some(1), ""), (Some(0), "")]),
            t(&[
                (None, "display: grid; grid-template-columns: auto auto; align-items: baseline"),
                (Some(0), "display: flex; flex-direction: column"),
                (Some(1), ""),
                (Some(1), ""),
                (Some(0), ""),
            ]),
            t(&[(None, "display: flex; flex-direction: column; width: 30em; height: 20em"), (Some(0), "width: 50%; margin: 1em; padding: 0.5em"), (Some(0), "flex-grow: 1")]),
            t(&[
                (None, "display: flex; flex-wrap: wrap-reverse; gap: 0.5em 1em; justify-content: space-between; width: 12em"),
                (Some(0), ""),
                (Some(0), ""),
                (Some(0), ""),
                (Some(0), ""),
            ]),
            t(&[(None, "display: flex"), (Some(0), "width: 4em; aspect-ratio: 2"), (Some(0), "")]),
            t(&[(None, "display: flex; gap: 1em"), (Some(0), "display: none"), (Some(1), ""), (Some(0), "")]),
            t(&[(None, "display: flex; align-items: flex-start; width: 40em"), (Some(0), "max-width: 6em"), (Some(0), "min-width: 12em"), (Some(0), "flex-shrink: 0; flex-basis: 8em")]),
            t(&[(None, "display: flex; width: 10em; height: 5em; position: relative"), (Some(0), "position: absolute; right: 1em; bottom: 1em"), (Some(0), "")]),
            t(&[
                (None, "display: grid; grid-template-columns: 1fr minmax(4em, 2fr) auto; grid-auto-flow: row dense; grid-auto-rows: minmax(1em, auto); gap: 0.5em; width: 24em"),
                (Some(0), "grid-column: span 2"),
                (Some(0), ""),
                (Some(0), ""),
                (Some(0), "justify-self: center; align-self: end"),
            ]),
        ];
        for (n, tree) in cases.iter().enumerate() {
            let (a, b) = both(tree);
            assert_eq!(a, b, "case {n}");
        }
    }

    /// A small deterministic generator (xorshift), for trees of CSS written for this test.
    struct Rng(u64);

    impl Rng {
        fn next(&mut self) -> u64 {
            self.0 ^= self.0 << 13;
            self.0 ^= self.0 >> 7;
            self.0 ^= self.0 << 17;
            self.0
        }
        fn pick<'a>(&mut self, xs: &[&'a str]) -> &'a str {
            xs[(self.next() % xs.len() as u64) as usize]
        }
        fn chance(&mut self, percent: u64) -> bool {
            self.next() % 100 < percent
        }
    }

    fn container(r: &mut Rng) -> String {
        let mut s = vec![r.pick(&["display: flex", "display: grid", "display: block", "display: flex; flex-direction: column"]).to_string()];
        let options: [&[&str]; 9] = [
            &["flex-wrap: wrap", "flex-wrap: wrap-reverse", "flex-wrap: nowrap"],
            &["align-items: baseline", "align-items: flex-start", "align-items: center", "align-items: stretch", "align-items: end"],
            &["justify-content: space-between", "justify-content: center", "justify-content: flex-end"],
            &["gap: 0.5em", "gap: 1em 0.25em", "row-gap: 0.75em"],
            &["padding: 0.5em", "padding: 0em 1em", "padding: 0.1em 0.4em"],
            &["width: 12em", "width: 7.5em", "width: 60%", "max-width: 9em"],
            &["height: 6em", "min-height: 3em"],
            &["grid-template-columns: 1fr 2fr", "grid-template-columns: auto minmax(2em, 1fr) 3em", "grid-template-columns: repeat(3, 1fr)"],
            &["position: relative", "margin: 0.5em", "align-content: space-around"],
        ];
        for o in options {
            if r.chance(35) {
                s.push(r.pick(o).to_string());
            }
        }
        s.join("; ")
    }

    fn item(r: &mut Rng) -> String {
        let options: [&[&str]; 8] = [
            &["flex-grow: 1", "flex-grow: 2; flex-shrink: 0", "flex-basis: 4em", "flex-basis: 0em; flex-grow: 1"],
            &["align-self: baseline", "align-self: center", "align-self: flex-end", "justify-self: end"],
            &["width: 3em", "width: 40%", "min-width: 5em", "max-width: 2em"],
            &["height: 2em", "aspect-ratio: 1.5", "max-height: 1em"],
            &["margin: 0.25em", "margin: 0em 1em 0em 0em", "margin: 0em auto", "padding: 0.3em"],
            &["position: absolute; top: 0.5em; left: 1em", "position: absolute; right: 0em; bottom: 0em", "position: relative; top: 0.2em"],
            &["grid-column: span 2", "grid-row: 2", "grid-column: 1 / 3"],
            &["display: none", "top: 0.3em"],
        ];
        let mut s = Vec::new();
        for o in options {
            if r.chance(20) {
                s.push(r.pick(o).to_string());
            }
        }
        s.join("; ")
    }

    #[test]
    fn generated_layouts_match_taffy_exactly() {
        let mut r = Rng(0x9e37_79b9_7f4a_7c15);
        for n in 0..400 {
            let mut tree: Vec<(Option<usize>, String)> = vec![(None, container(&mut r))];
            let mut containers = vec![0usize];
            for _ in 0..(2 + r.next() % 10) {
                let parent = containers[(r.next() % containers.len() as u64) as usize];
                let mut style = item(&mut r);
                if containers.len() < 4 && r.chance(30) {
                    let c = container(&mut r);
                    style = if style.is_empty() { c } else { format!("{style}; {c}") };
                    containers.push(tree.len());
                }
                tree.push((Some(parent), style));
            }
            let (a, b) = both(&tree);
            assert_eq!(a, b, "generated tree {n}: {tree:?}");
        }
    }
}
