// What a surface's linear plane holds, told to the host: one hash and three sums for each cell, of the words that one group writes there
// (a thread's are its 4x2 block's), so a cell has one writer: 128x4 pixels for a group of 32x2 threads, four times that for one of 32x8, 16x16 for a square
// that shades (outputs.h, RowCells). The host adds up the cells of each place and compares the sums of one picture and the
// next (fold_row_cells).
//
// A thread's part starts from its place in the picture and takes in its words one after another by a bijection of 64
// bits (pcg2d, Jarzynski and Olano 2020), so a word that changes alone always changes it. A cell is the sum of its parts.

uint2 cellMix(uint2 v) {
    v = v * 1664525u + 1013904223u;
    v.x += v.y * 1664525u;
    v.y += v.x * 1664525u;
    v ^= v >> 16;
    v.x += v.y * 1664525u;
    v.y += v.x * 1664525u;
    return v ^ (v >> 16);
}

// Sums in 10-bit codes, alongside the hash. The largest cell has 64 blocks of 4x2 (a group of 32x8 closes four
// cells separately), at most 512 Y and 128 Cb and Cr. Y needs 19 bits, Cr 17. Split each block's Cb sum at bit 5:
// each half fits in 6 bits, so even 64 of them fit in 12. The two words can then be added independently.
uint2 cellCodes(uint y, uint cb, uint cr) {
    return uint2(y | ((cb & 31u) << 19), cr | ((cb >> 5) << 17));
}
// Back together for the host. Even a whole place of 128x16 needs only 21, 19 and 19 bits, so the packed sums add
// without a carry from one channel into the next.
uint2 packedCodes(uint2 codes) {
    const uint cb = (codes.x >> 19) + ((codes.y >> 17) << 5);
    return uint2((codes.x & 0x7ffffu) | (cb << 21), (cb >> 11) | ((codes.y & 0x1ffffu) << 8));
}

// One round more after the last word: parts are added, and after a single round a small change of that word makes one of
// few differences, which another block's could cancel.
// A last block may write two columns past the even width. They stay in the hash, but are not samples of the picture.
uint4 cellPart(uint2 block, uint width, uint3 words) {
    const uint2 hash = cellMix(cellMix(cellMix(cellMix(block) ^ words.xy) ^ uint2(words.z, 0u)));
    if (block.x * 4u + 2u >= width) words &= 0xffffu;
    const uint2 pairs = (words.xy & 0x00ff00ffu) + ((words.xy >> 8) & 0x00ff00ffu);
    const uint both = pairs.x + pairs.y;
    const uint y = (both & 0xffffu) + (both >> 16);
    const uint cb = (words.z & 255u) + ((words.z >> 16) & 255u);
    const uint cr = ((words.z >> 8) & 255u) + (words.z >> 24);
    return uint4(hash, cellCodes(y * 4u, cb * 4u, cr * 4u));
}
uint4 cellPart10(uint2 block, uint width, uint2 words[3]) {
    const uint2 hash = cellMix(cellMix(cellMix(cellMix(cellMix(block) ^ words[0]) ^ words[1]) ^ words[2]));
    const bool whole = block.x * 4u + 2u < width;
    const uint2 pairs = (words[0] >> 6) + (words[1] >> 6);
    const uint both = pairs.x + (whole ? pairs.y : 0u);
    const uint cc = (words[2].x >> 6) + (whole ? words[2].y >> 6 : 0u);
    return uint4(hash, cellCodes((both & 0xffffu) + (both >> 16), cc & 0xffffu, cc >> 16));
}

// Who includes this names what its groups close: ROW_CELLS_ONE, ROW_CELLS_MANY, ROW_CELLS_PLANES. On Metal a kernel has all of
// its module's groupshared memory, and what stands beside these in a module of squares leaves no room for the others.
#ifdef ROW_CELLS_ONE
// Called by every thread of the group, whose first BLOCKS have a block each, those past the picture a part of 0.
// `cells`: null where nobody reads them.
groupshared uint4 cellParts[64];
void closeCell<let BLOCKS : uint>(uint2* cells, uint4 part, uint thread, uint cell) {
    if (thread < BLOCKS) cellParts[thread] = part;
    GroupMemoryBarrierWithGroupSync();
    // The first eight threads add disjoint columns. No thread waits on 64 shared reads in a row.
    if (thread < 8u) {
        uint4 column = part;
        for (uint k = 8u; k < BLOCKS; k += 8u) column += cellParts[thread + k];
        cellParts[thread] = column;
    }
    GroupMemoryBarrierWithGroupSync();
    if (thread != 0u || cells == nullptr) return;
    uint4 sum = uint4(0u);
    for (uint k = 0; k < 8u; ++k) sum += cellParts[k];
    cells[2u * cell] = sum.xy;
    cells[2u * cell + 1u] = packedCodes(sum.zw);
}
#endif

#ifdef ROW_CELLS_MANY
// The same for a group that holds CELLS of them, one below the other, its threads in rows: the cells below the first are
// `next` apart, and `there` is how many of them the picture has.
groupshared uint4 manyParts[256];
void closeCells<let BLOCKS : uint, let CELLS : uint>(uint2* cells, uint4 part, uint thread, uint cell, uint next, uint there) {
    manyParts[thread] = part;
    GroupMemoryBarrierWithGroupSync();
    if (thread < 8u * CELLS) {
        const uint first = BLOCKS * (thread / 8u) + thread % 8u;
        uint4 column = uint4(0u);
        for (uint k = 0; k < BLOCKS; k += 8u) column += manyParts[first + k];
        manyParts[first] = column;
    }
    GroupMemoryBarrierWithGroupSync();
    if (thread >= min(CELLS, there) || cells == nullptr) return;
    uint4 sum = uint4(0u);
    for (uint k = 0; k < 8u; ++k) sum += manyParts[BLOCKS * thread + k];
    const uint at = 2u * (cell + thread * next);
    cells[at] = sum.xy;
    cells[at + 1u] = packedCodes(sum.zw);
}
#endif

#ifdef ROW_CELLS_PLANES
// Two textures instead of a linear plane: a group is one square of 16x16, a thread one 2x2 block. There is no
// hash. Even a chunk starts at a square's top, so block gives the thread's place in its group too.
groupshared uint2 planeParts[64];
void closePlane(uint2* cells, uint3 codes, uint2 block, uint width) {
    const uint thread = (block.y & 7u) * 8u + (block.x & 7u);
    planeParts[thread] = cellCodes(codes.x, codes.y, codes.z);
    GroupMemoryBarrierWithGroupSync();
    if (thread != 0u) return;
    uint2 sum = uint2(0u);
    for (uint k = 0; k < 64; ++k) sum += planeParts[k];
    cells[block.y / 8u * ((width + 15u) / 16u) + block.x / 8u] = packedCodes(sum);
}
#endif
