// The opaque raster of engine.shutter's views (view3d/shutter.h) keeps, beside a sample's colour, which draw it is of: in
// the colour's alpha, as one of the normal halves, which no store rounds or flushes. Positive where the colour is radiance,
// negative where it is display-linear, and 0, which the clear leaves, where nothing is drawn. So the raster has one
// target where the stored view's has two.
#pragma once
#include "half16.slang"
#include "kept_depth.slang"
static const uint kCodedDraws = 30720u;  // the positive normal halves; view3d/shutter.h's
float drawCode(uint draw, bool display) {
    const float code = h2f(0x400u + draw);
    return display ? -code : code;
}
uint drawOf(float code) { return f2h(abs(code)) - 0x400u; }
