// What a kept layer's words are (coverage2d_pack.slang writes them), for both languages.
#pragma once
#define LAYER_TILE 16
#define LAYER_BORDER 3
#define LAYER_PITCH 22  // LAYER_TILE and a border on each side
#define LAYER_NEAR 16   // of 65535, a quarter of a 10-bit step: how far apart the values of LAYER_ONE are
#define LAYER_CURVE 40  // and how far off those of LAYER_EIGHTH: the overlay's halves alone are off by 16
// A tile's word: what it is, LAYER_OPAQUE, and from bit 4 the first of its words.
#define LAYER_EMPTY 0
#define LAYER_ONE 1
#define LAYER_EIGHTH 2
#define LAYER_FULL 3
#define LAYER_OPAQUE 8
// What each takes, so that every one of them starts at a multiple of four.
#define LAYER_ONE_WORDS 4
#define LAYER_EIGHTH_WORDS 20
#define LAYER_FULL_WORDS 488
// The pack pass's report: a bump counter's four, then the tiles of each kind.
#define LAYER_REPORT_WORDS 8
