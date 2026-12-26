// A fold (abi.h): what gives each side of it a corner of its own. bind.py puts this into the fused module, in a namespace of its
// own after the seam's, and the flags pass runs it over the surfaces that are folded alone (node.cpp), a thread a sample of
// a step. The evaluate pass has worked the surface out once more for each side, a little way into the cells that lie there, for
// the normals; the fix-up pass has decided the normals and written the triangles. Here a side's corners get the places that
// the surface's own ones have, welded where it closes, so that they are one point; and each cell beside a fold gets the corners
// of its own side.
//
// Reads: positions and normals of the surface's own that this pass writes nowhere (a welded sample's position is its source's,
// which is no welded sample), the seam words, the sides' flags, and the triangles. Writes: the sides' positions, their flags,
// a side's normal where it has none, and the triangles. No thread reads what another writes.

// abi.h
static const uint kJobCount = 0, kJobGridU = 2, kJobGridV = 3, kJobOutA = 10, kJobOutF = 12, kJobOutI = 13, kJobOutS = 14, kJobFolds = 15;
static const uint kFlagNormalFallback = 1;

// Whether sample `k` along a way lies on a fold, by the bits from `words` on.
bool foldedAt(uint words, uint k) { return (gExpr.aux[words + (k >> 5u)] >> (k & 31u) & 1u) != 0u; }

void foldsAt(uint3 gid) {
    const uint i = gid.x, step = gid.y, count = gExpr.job[kJobCount];
    if (i >= count) return;
    const uint gu = gExpr.job[kJobGridU], gv = gExpr.job[kJobGridV], x = i % gu, y = i / gu;
    uint at = gExpr.job[kJobFolds];
    const uint folds = gExpr.aux[at], corners = gExpr.aux[at + 1u];  // the ways, and from side to side
    const uint a = gExpr.job[kJobOutA] + 6u * step * count, f = gExpr.job[kJobOutF] + step * count;

    const uint words = (gv + gu + seam::kGroup - 1u) / seam::kGroup, sw = gExpr.job[kJobOutS] + step * words;
    uint sb = 0u;
    for (uint w = 0u; w < words; ++w) sb |= gExpr.outw[sw + w];
    const bool cu = gu >= 3u && (sb & seam::kSeamOpenU) == 0u && (sb & seam::kSeamExtentU) != 0u;
    const bool cv = gv >= 3u && (sb & seam::kSeamOpenV) == 0u && (sb & seam::kSeamExtentV) != 0u;
    const uint from = a + 6u * ((cv && y + 1u == gv ? 0u : y * gu) + (cu && x + 1u == gu ? 0u : x)), own = a + 6u * i;
    for (uint k = 1u; k <= (folds == 3u ? 4u : 2u); ++k) {
        const uint to = own + 6u * k * corners, flag = f + k * corners + i;
        for (uint d = 0u; d < 3u; ++d) gExpr.outw[to + d] = gExpr.outw[from + d];
        if ((gExpr.outw[flag] & kFlagNormalFallback) != 0u)
            for (uint d = 3u; d < 6u; ++d) gExpr.outw[to + d] = gExpr.outw[own + d];
        gExpr.outw[flag] = 0u;  // a triangle that is there has no corner without a place
    }

    if (x + 1u >= gu || y + 1u >= gv) return;
    const uint wide = (gu + 31u) / 32u, columns = at + 2u + step * (wide + (gv + 31u) / 32u), rows = columns + wide;
    const uint cell = gExpr.job[kJobOutI] + 6u * (step * (gu - 1u) * (gv - 1u) + y * (gu - 1u) + x);
    for (uint t = 0u; t < 6u; t += 3u) {
        if (gExpr.outw[cell + t] == gExpr.outw[cell + t + 1u]) continue;  // left out
        for (uint n = t; n < t + 3u; ++n) {
            const uint corner = gExpr.outw[cell + n], cx = corner % gu, cy = corner / gu;
            const bool foldU = foldedAt(columns, cx), foldV = foldedAt(rows, cy);
            if (!foldU && !foldV) continue;
            // The side is where the cell lies; along a way that has no fold here, the same for every cell round the corner.
            const uint afterU = (foldU ? cx == x : cx + 1u < gu) ? 1u : 0u, afterV = (foldV ? cy == y : cy + 1u < gv) ? 1u : 0u;
            gExpr.outw[cell + n] = corner + (1u + (folds == 3u ? afterU + 2u * afterV : folds == 1u ? afterU : afterV)) * corners;
        }
    }
}
