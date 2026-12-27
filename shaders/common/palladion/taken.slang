// What light loses on its way, in whole numbers, whose sum is the same in any order: 1 << 20 for each half, and 1 << 30 for all
// of it, which blocks as a wall does. rays/let_by.slang and the kernels round the authors' shaders (opacity_asks.slang) say it
// in the same words. Include as "palladion/taken.slang". A guard and not #pragma once: a kernel may meet it under two paths.
#ifndef PALLADION_TAKEN
#define PALLADION_TAKEN
static const uint kTakes = 1u << 20, kTakesAll = 1u << 30;
float lets(uint took) { return took == 0u ? 1.0 : exp2(-float(took) / float(kTakes)); }
// What a surface takes that covers this share of what lies behind it.
uint taken(float share) { return share > 0.998 ? kTakesAll : uint(-log2(1.0 - max(share, 0.0)) * float(kTakes) + 0.5); }
#endif
