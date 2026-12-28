// The see-through fragments of a view that outlive its lists, for the tiles where they go different ways (view3d/apart.slang writes them, shutter.slang's
// csParted reads them): a word for each of the view's tiles, 0 or one more than the place of the tile's words in the pool behind those; there a word for
// each of its 256 pixels, the first fragment << 5 | how many; and then the fragments, a pixel's nearest first.
#pragma once
static const uint kSheetWords = 3u, kSheetHeads = 256u;
static const uint kMostSheets = 16u;  // of a pixel; what lies behind those is left out
//   0  its way over the view's part of the shutter, as the lists of motions have one (distinct.slang)
//   1  its nearness as near1 has it, a half; and in the upper half its opacity, a half, with the share of the pixel that it covers
//   2  its straight colour (fragments.slang's packLight or packShown)
