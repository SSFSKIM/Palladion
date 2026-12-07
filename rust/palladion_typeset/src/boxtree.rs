//! The tree taffy lays out: `taffy::TaffyTree`'s own dispatch (taffy 0.16.1's `TaffyView`,
//! without rounding), rebuilt on taffy's low-level traits so that one hook can be added.
//!
//! The hook: a container whose first baseline the library reports from a sized box that
//! states one (Y6 version 5, `PLD_TS_NODE_BASELINE`) is aligned by that same baseline in
//! its parent, instead of by CSS's choice of item (the first baseline-aligned item of the
//! first line, else the first item, synthesized from its bottom edge). Every other node
//! is laid out exactly as `TaffyTree` lays it out, so a request that states no baseline
//! gets version 4's layout.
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
