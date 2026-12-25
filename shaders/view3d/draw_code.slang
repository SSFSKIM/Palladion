// The opaque raster of engine.shutter's views (view3d/shutter.h) keeps, beside a sample's colour, which draw it is of: in
// the colour's alpha, as one of the normal halves, which no store rounds or flushes. Positive where the colour is radiance,
// negative where it is display-linear, and 0, which the clear leaves, where nothing is drawn. So the raster has one
// target where the stored view's has two.
#pragma once
#include "half16.slang"
static const uint kCodedDraws = 30720u;  // the positive normal halves; view3d/shutter.h's
float drawCode(uint draw, bool display) {
    const float code = h2f(0x400u + draw);
    return display ? -code : code;
}
// A thing that the two views of a shutter tell from every other: a draw, or one of the copies of it, by its place (Chunk).
uint thingOf(uint draw, uint place) { return place == draw ? draw : (1u << 29) + place; }
uint drawOf(float code) { return f2h(abs(code)) - 0x400u; }
// A depth as the textures of halves keep it. A perspective view's is about one over the distance, which a half tells apart
// as well far away as near by. An orthographic one's is near 1 for most of its range, where halves are coarse, and is kept
// as one over the distance too: `range` is (far - near) / near, and 0 for a perspective view.
float keptDepth(float z, float range) { return range > 0.0 ? 1.0 / (1.0 + (1.0 - z) * range) : z; }
float depthOf(float kept, float range) { return range > 0.0 ? 1.0 - (1.0 / kept - 1.0) / range : kept; }
