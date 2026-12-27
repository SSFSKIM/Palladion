# Surfaces that touch

> Which of two surfaces is in front where they lie in one place: a box on a floor, a poster on a wall, two boxes with level tops. Owned by `3d-light`; neighbour of [what 3D light is](2026-12-24-3d-light-definition.md). The engine and the exact renderer follow it from the 53rd landing on.

**Why there is a rule.** Two surfaces that an author puts in one plane never have the same depth in numbers: their corners are placed by different transforms and rounded, and by a raster rounded once more to 1/256 of a pixel. Told apart by those last bits, which one is seen changed from pixel to pixel and from frame to frame. A glass box on a floor flickered along its bottom in 17 of 47 frames of a slow camera, sharp and blurred alike, and was steady a tenth of a millimetre above the floor.

**The rule.**

1. *Two surfaces touch* where they are no further apart in depth than the depth changes over 1/256 of a pixel (`|dz/dx| + |dz/dy|`, of either: two in one plane have one slope), or than 2⁻¹⁸ of the depth, where the numbers that places are kept in end first. Measured so it is one bound for every distance, size and slant: what is seen clear of a surface, by a fiftieth of a pixel at two degrees, does not touch it.
2. *Of two that touch, the later draw is in front*, whatever they are: see-through on opaque or on see-through, opaque on opaque. The order of adding is the author's word for what lies on what. A card is a draw at its place in the scene, and so is each copy of a thing, by its row.
3. *Within one draw depth alone tells.* A thin plate far away has its two sides nearer to each other than the bound.
4. *It is not handed on.* Surfaces are put in order by depth first; what touches the nearest makes a group with it, and only inside a group the draws say the order. In a stack of sheets, each touching the next, the last does not come to the front.
5. *Rays begin past what touches.* A ray from a surface that is seen starts a tenth of a pixel towards the eye, or a fiftieth past it on its other side, both more than the bound, and never less than the floats are worth. So a floor under a box is asked for its light from inside the box, not from between the two.

**What follows.** A thing that comes to rest on another does it without a jump, if it was added after what it lands on: its underside is seen through it on the last frame of its way as on the first of its rest. Added before, a glass thing loses its underside at that frame, as the rule says.

**Bodies that bend light** are an exception to 2 *(choice; `C9` and `3d-light`)*: light always leaves such a body before it meets what touches it from outside, whatever the order, since a glass box on a table has air under it. What a clear thing wets, a pool's floor, a stone, lies *in* it: let the water reach a little into it. Two clear bodies that share a face are joined.

**Where it lies in the engine.** `touching` in `shaders/tier1/tier1_depth.slang` is the bound, and nothing else has a number of its own for it; `shaders/tier1/tier1_held.slang` is rules 2 to 4 for a pixel's list, one text for every kernel that orders one (Metal's tile pass has it in `tile_fold.metal`). A raster of opaque surfaces draws all of them once more over its own depth, which it does not write again, with the bound as the raster's bias: the last draw within it stays (`raster_step::touching`). It is done so, and not by a search for coplanar faces before the frame, because a formula, a skin, a flow and copies move their surfaces on the GPU, and because the raster itself rounds. COST

**What it does not do yet.**
- Copies are drawn after everything that stands once. So a copy that touches an opaque thing is in front of it also where that thing was added later.
- Among see-through copies of one thing depth alone tells.
