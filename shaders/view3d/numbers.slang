// The see-through fragments of a pixel as numbers. Each word is a triangle's number (shade.slang) with the samples that it
// shows in above it, or, where no sample is named, the place in the pool of a card's fragment, which keeps its colour. The
// first kNear of a pixel have places of their own, planes in blocks of 8 x 4 pixels; the others hang on a list in the pool.
#pragma once
static const uint kNear = 8u;  // abi.h's
static const uint kNumberBits = 28u;
uint numberPlace(uint2 p, uint width, uint k) { return 32u * (((p.y >> 2) * ((width + 7u) >> 3) + (p.x >> 3)) * kNear + k) + 8u * (p.y & 3u) + (p.x & 7u); }
uint numberWords(uint2 size) { return 32u * kNear * ((size.x + 7u) >> 3) * ((size.y + 3u) >> 2); }  // before the pool
