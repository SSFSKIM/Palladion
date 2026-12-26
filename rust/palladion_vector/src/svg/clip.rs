//! What a clip keeps, as outlines and as one region.
use kurbo::Affine;

use super::document::*;
use crate::shape::{FillRule, Op, Region, ShapeError, combine};

/// Clips that all apply, each with the map from its space to the space they are asked for in.
pub type Clips = Vec<(NodeId, Affine)>;

/// Outlines in one clip that have clips of their own. Clips that each use the next one twice ask for any number.
const NESTED: usize = 4096;

/// An outline in a clip: its [`Kind::Path`] node, its map into the clip's space, and the clips that groups
/// around it and the outline itself bring, in the clip's space.
#[derive(Clone, Debug)]
pub struct ClipPart {
    pub node: NodeId,
    pub place: Affine,
    pub clips: Clips,
}

impl Document {
    /// The clips a use brings: the one it names, that one's own, and so on, in the user's space. One whose
    /// box has no extent is left out.
    pub fn clips(&self, u: &Use, user: NodeId) -> Clips {
        let mut clips = Clips::new();
        let mut next = Some(u);
        while let Some(u) = next {
            clips.extend(self.box_map(u.unit, u.frame, user).map(|b| (u.node, u.place * b)));
            next = self.nodes[u.node].clip.as_ref();
        }
        clips
    }

    /// The outlines whose union a [`Kind::Clip`] keeps. Its own clip is not in them.
    pub fn clip_parts(&self, clip: NodeId) -> Vec<ClipPart> {
        let mut parts = Vec::new();
        let below = |id: NodeId, place: Affine, clips: &Clips| {
            self.nodes[id].children.iter().rev().map(|&c| (c, place, clips.clone())).collect::<Vec<_>>()
        };
        let mut stack = below(clip, Affine::IDENTITY, &Clips::new());
        while let Some((id, place, mut clips)) = stack.pop() {
            let node = &self.nodes[id];
            let place = place * node.place;
            if let Some(u) = &node.clip {
                clips.extend(self.clips(u, id).into_iter().map(|(n, m)| (n, place * m)));
            }
            match &node.kind {
                Kind::Path(p) => {
                    if p.visible {
                        parts.push(ClipPart { node: id, place, clips });
                    }
                }
                _ => stack.extend(below(id, place, &clips)),
            }
        }
        parts
    }

    /// The region that all of `clips` keep, for a renderer that takes one outline; `None` where there are
    /// none. It holds while nothing in them moves; the tree stays as it was.
    pub fn clip_region(&self, clips: &[(NodeId, Affine)]) -> Result<Option<Region>, ShapeError> {
        self.region(clips, &mut { NESTED })
    }

    fn region(&self, clips: &[(NodeId, Affine)], left: &mut usize) -> Result<Option<Region>, ShapeError> {
        let mut kept: Option<Region> = None;
        for &(clip, map) in clips {
            let mut union = Vec::new();
            for part in self.clip_parts(clip) {
                let Kind::Path(p) = &self.nodes[part.node].kind else { continue };
                let rule = match &p.fill {
                    Some(f) if f.even_odd => FillRule::EvenOdd,
                    _ => FillRule::NonZero,
                };
                let mut region = Region::new(map * part.place * p.outline.clone(), rule);
                let around: Clips = part.clips.iter().map(|&(n, m)| (n, map * m)).collect();
                if !around.is_empty() {
                    *left = left.checked_sub(1).ok_or(ShapeError::Nested)?;
                }
                if let Some(around) = self.region(&around, left)? {
                    region = combine(Op::Intersect, &[region, around])?.region();
                }
                union.push(region);
            }
            let union = match union.len() {
                1 => union.remove(0),
                _ => combine(Op::Union, &union)?.region(),
            };
            kept = Some(match kept {
                Some(kept) => combine(Op::Intersect, &[kept, union])?.region(),
                None => union,
            });
        }
        Ok(kept)
    }
}
