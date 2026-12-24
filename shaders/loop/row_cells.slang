// What a surface's linear plane holds, told to the host: one hash for each cell, of the words that one group writes there
// (a thread's are its 4x2 block's), so a cell has one writer: 128x4 pixels for a group of 32x2 threads, four times that for one of 32x8, 16x16 for a square
// that shades (outputs.h, RowCells). The host adds the cells of a band of rows and compares the sums of one picture and the
// next (fold_row_cells).
//
// A thread's part starts from its place in the picture and takes in its words one after another by a bijection of 64
// bits (pcg2d, Jarzynski and Olano 2020), so a word that changes alone always changes it. A cell is the sum of its parts.
groupshared uint2 cellParts[64];

uint2 cellMix(uint2 v) {
    v = v * 1664525u + 1013904223u;
    v.x += v.y * 1664525u;
    v.y += v.x * 1664525u;
    v ^= v >> 16;
    v.x += v.y * 1664525u;
    v.y += v.x * 1664525u;
    return v ^ (v >> 16);
}
// One round more after the last word: parts are added, and after a single round a small change of that word makes one of
// few differences, which another block's could cancel.
uint2 cellPart(uint2 block, uint3 words) {
    return cellMix(cellMix(cellMix(cellMix(block) ^ words.xy) ^ uint2(words.z, 0u)));
}
uint2 cellPart10(uint2 block, uint2 words[3]) {
    return cellMix(cellMix(cellMix(cellMix(cellMix(block) ^ words[0]) ^ words[1]) ^ words[2]));
}

// Called by every thread of the group, whose first BLOCKS have a block each, those past the picture a part of 0.
// `cells`: null where nobody reads them.
void closeCell<let BLOCKS : uint>(uint2* cells, uint2 part, uint thread, uint cell) {
    if (thread < BLOCKS) cellParts[thread] = part;
    GroupMemoryBarrierWithGroupSync();
    if (thread != 0u || cells == nullptr) return;
    uint2 sum = uint2(0u);
    for (uint k = 0; k < BLOCKS; ++k) sum += cellParts[k];
    cells[cell] = sum;
}

// The same for a group that holds CELLS of them, one below the other, its threads in rows: the cells below the first are
// `next` apart, and `there` is how many of them the picture has.
groupshared uint2 manyParts[256];
void closeCells<let BLOCKS : uint, let CELLS : uint>(uint2* cells, uint2 part, uint thread, uint cell, uint next, uint there) {
    manyParts[thread] = part;
    GroupMemoryBarrierWithGroupSync();
    if (thread >= min(CELLS, there) || cells == nullptr) return;
    uint2 sum = uint2(0u);
    for (uint k = 0; k < BLOCKS; ++k) sum += manyParts[BLOCKS * thread + k];
    cells[cell + thread * next] = sum;
}
