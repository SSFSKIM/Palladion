//! Palladion: a tree builder that refuses to build a tree deeper than
//! [`MAX_TREE_DEPTH`].
//!
//! The parser's own recursion is bounded by `MAX_DEPTH`, but attachments and infix
//! commands wrap the items before them without recursing (`x^a^b^c…`, `x''''…`), so a
//! flat input can still ask for a deep tree. rowan recurses along a tree in more than
//! one place (a node's drop frees its children; its node cache rehashes interned nodes
//! child by child), so such a tree cannot even be built safely, let alone handed on.
//! This builder knows the height of every node it holds; the first node that would
//! pass the limit is not built, and from then on nothing is, so the builder ends
//! holding only nodes within the limit.

use rowan::{GreenNode, GreenNodeBuilder, SyntaxKind};

/// Palladion: deepest tree the parser builds. The later passes (the emitter, the
/// spacing model, Typst itself) recurse along the tree.
pub const MAX_TREE_DEPTH: usize = 1200;

/// A place in the tree, from which a later node may wrap what follows it
#[derive(Debug, Clone, Copy)]
pub(crate) struct Checkpoint {
    inner: rowan::Checkpoint,
    /// The number of children (of all open nodes) before this place
    at: usize,
}

#[derive(Debug, Default)]
pub(crate) struct TreeBuilder {
    inner: GreenNodeBuilder<'static>,
    /// The height of each child of each open node, in tree order (a token's is 0)
    heights: Vec<usize>,
    /// Where each open node's children start in `heights`
    open: Vec<usize>,
    /// Set when a node would have been deeper than `MAX_TREE_DEPTH`
    too_deep: bool,
}

impl TreeBuilder {
    pub fn token(&mut self, kind: SyntaxKind, text: &str) {
        if !self.too_deep {
            self.heights.push(0);
            self.inner.token(kind, text);
        }
    }

    pub fn start_node(&mut self, kind: SyntaxKind) {
        if !self.too_deep {
            self.open.push(self.heights.len());
            self.inner.start_node(kind);
        }
    }

    pub fn checkpoint(&self) -> Checkpoint {
        Checkpoint { inner: self.inner.checkpoint(), at: self.heights.len() }
    }

    pub fn start_node_at(&mut self, checkpoint: Checkpoint, kind: SyntaxKind) {
        if !self.too_deep {
            self.open.push(checkpoint.at);
            self.inner.start_node_at(checkpoint.inner, kind);
        }
    }

    pub fn finish_node(&mut self) {
        if self.too_deep {
            return;
        }
        let first = self.open.pop().expect("a node is open");
        let height = 1 + self.heights[first..].iter().max().copied().unwrap_or(0);
        if height > MAX_TREE_DEPTH {
            self.too_deep = true;
            return;
        }
        self.heights.truncate(first);
        self.heights.push(height);
        self.inner.finish_node();
    }

    /// The finished tree, or `None` when it would have been deeper than
    /// `MAX_TREE_DEPTH`
    pub fn finish(self) -> Option<GreenNode> {
        (!self.too_deep).then(|| self.inner.finish())
    }
}
