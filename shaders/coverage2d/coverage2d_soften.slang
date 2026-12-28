// A blurred picture's softer ones, each from one that is there already (soft.h CellsJob::sharper; soft.cpp's `softened` has the same sums, so
// the cells are the CPU's). A cell of it is 1 << halved cells of that one along each side, and the mean about its middle of every third.
//   softenAlong   that one's cells to `mid`, a word a cell for an alpha, two for a colour: as wide as this picture, as high as that one
//   softenAcross  `mid` to the cells as paint_layout.h has them

#define SOFTEN_PAIRS 32
struct Soften {
    uint* from_;
    uint* to_;
    uint width, height;   // this one's
    uint across, down;    // that one's
    int shift_x, shift_y; // where its first cell begins in that one
    uint halved;
    uint how;             // the pairs of cells | 1 << 16 for a colour, else an alpha alone
    uint weights[SOFTEN_PAIRS / 2];  // of a pair's each, from the middle out, two to a word, 2^-16
};
[[vk::push_constant]] ConstantBuffer<Soften> g;

uint pairs() { return g.how & 0xFFFFu; }
bool colours() { return (g.how >> 16) != 0u; }
uint weightOf(uint n) { return (g.weights[n / 2u] >> (16u * (n & 1u))) & 0xFFFFu; }
uint4 wide(uint2 c) { return uint4(c.x & 0xFFFFu, c.x >> 16, c.y & 0xFFFFu, c.y >> 16); }
uint2 narrow(uint4 c) { return uint2(c.x | (c.y << 16), c.z | (c.w << 16)); }
// The cell after its middle, and those of the n-th pair.
int middleOf(uint at, int shift) { return (int(at << g.halved) + shift) + int(1u << (g.halved - 1u)); }

[shader("compute")]
[numthreads(64, 1, 1)]
void softenAlong(uint3 group : SV_GroupID, uint lane : SV_GroupIndex) {
    const uint x = 64u * group.x + lane, y = group.y;
    if (x >= g.width) return;
    const int middle = middleOf(x, g.shift_x);
    const uint n = pairs();
    if (colours()) {
        uint2* row = (uint2*)g.from_ + y * g.across;
        uint4 sum = 32768u;
        [loop] for (uint k = 0u; k < n; ++k) {
            const uint after = uint(middle + int(1u + 3u * k)), before = uint(middle - int(2u + 3u * k)), w = weightOf(k);
            if (after < g.across) sum += wide(row[after]) * w;
            if (before < g.across) sum += wide(row[before]) * w;
        }
        ((uint2*)g.to_)[y * g.width + x] = narrow(sum >> 16);
        return;
    }
    uint* row = g.from_ + y * ((g.across + 1u) / 2u);
    uint sum = 32768u;
    [loop] for (uint k = 0u; k < n; ++k) {
        const uint after = uint(middle + int(1u + 3u * k)), before = uint(middle - int(2u + 3u * k)), w = weightOf(k);
        if (after < g.across) sum += ((row[after / 2u] >> (16u * (after & 1u))) & 0xFFFFu) * w;
        if (before < g.across) sum += ((row[before / 2u] >> (16u * (before & 1u))) & 0xFFFFu) * w;
    }
    g.to_[y * g.width + x] = sum >> 16;
}

[shader("compute")]
[numthreads(64, 1, 1)]
void softenAcross(uint3 group : SV_GroupID, uint lane : SV_GroupIndex) {
    const uint x = 64u * group.x + lane, y = group.y, n = pairs();
    const int middle = middleOf(y, g.shift_y);
    if (colours()) {
        if (x >= g.width) return;
        uint2* column = (uint2*)g.from_ + x;
        uint4 sum = 32768u;
        [loop] for (uint k = 0u; k < n; ++k) {
            const uint after = uint(middle + int(1u + 3u * k)), before = uint(middle - int(2u + 3u * k)), w = weightOf(k);
            if (after < g.down) sum += wide(column[after * g.width]) * w;
            if (before < g.down) sum += wide(column[before * g.width]) * w;
        }
        ((uint2*)g.to_)[y * g.width + x] = narrow(sum >> 16);
        return;
    }
    const uint words = (g.width + 1u) / 2u;
    if (x >= words) return;
    uint* column = g.from_ + 2u * x;
    const bool both = 2u * x + 1u < g.width;
    uint2 sum = 32768u;
    [loop] for (uint k = 0u; k < n; ++k) {
        const uint after = uint(middle + int(1u + 3u * k)), before = uint(middle - int(2u + 3u * k)), w = weightOf(k);
        if (after < g.down) sum += uint2(column[after * g.width], both ? column[after * g.width + 1u] : 0u) * w;
        if (before < g.down) sum += uint2(column[before * g.width], both ? column[before * g.width + 1u] : 0u) * w;
    }
    g.to_[y * words + x] = (sum.x >> 16) | ((both ? sum.y >> 16 : 0u) << 16);
}
