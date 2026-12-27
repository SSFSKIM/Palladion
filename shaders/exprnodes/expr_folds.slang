// A fold (abi.h): what gives each side of it a corner of its own. bind.py puts this into the fused module, in a namespace of its
// own after the seam's, and the flags pass runs it over the surfaces that are folded alone (node.cpp), a thread a sample of
// a step. The evaluate pass has worked the surface out once more for each side, a little way into the cells that lie there, for
// the normals; the fix-up pass has decided the normals and written the triangles. Here a side's corners get the places that
// the surface's own ones have, welded where it closes, so that they are one point; and each cell beside a fold gets the corners
// of its own side.
//
// Reads: positions and normals of the surface's own that this pass writes nowhere (a welded sample's position is its source's,
// which is no welded sample), its flags, the seam words, the sides' flags, and the triangles. Writes: the sides' positions, their
// flags, a side's normal where it has none, and the triangles. No thread reads what another writes, but for the surface's own
// flags: the pass's first dispatch may write a sample's word again meanwhile, whose kFlagPosition, all that is read here, it leaves
// as it is.

// abi.h
static const uint kJobCount = 0, kJobGridU = 2, kJobGridV = 3, kJobOutA = 10, kJobOutF = 12, kJobOutI = 13, kJobOutS = 14;
// frame_data.h Record::folds, in words from the job, which the record begins with
static const uint kFolds = 25;
static const uint kFlagNormalFallback = 1, kFlagPosition = 4;

// Whether sample `k` along a way lies on a fold, by the bits from `words` on.
bool foldedAt(uint words, uint k) { return (gExpr.aux[words + (k >> 5u)] >> (k & 31u) & 1u) != 0u; }

// The normal of a side where the formulas give none, as where every fold runs into one point: from the triangles at the sample
// (x, y) that lie on that side, as exprFixup has it from all of them. `u`, `v`: before the sample along that way (-1), after it
// (1), or both (0). `cu`, `cv`: whether the range closes. Zero where there is no such triangle.
float3 normalOf(uint a, uint f, uint gu, uint gv, uint x, uint y, int u, int v, bool cu, bool cv) {
    const uint3 round = uint3(cu && x + 1u == gu ? 0u : x, cv && y + 1u == gv ? 0u : y, 0u);
    const float3 P = positionAt(a, round.y * gu + round.x);
    float3 sum = float3(0.0);
    for (int dv = -1; dv <= 1; dv += 2)
        for (int du = -1; du <= 1; du += 2) {
            const int2 to = int2(int(x) + du, int(y) + dv);
            if (du == -u || dv == -v || to.x < 0 || to.y < 0 || to.x >= int(gu) || to.y >= int(gv)) continue;
            const uint2 far = uint2(to), weld = uint2(cu && far.x + 1u == gu ? 0u : far.x, cv && far.y + 1u == gv ? 0u : far.y);
            if (((gExpr.outw[f + y * gu + x] | gExpr.outw[f + y * gu + far.x] | gExpr.outw[f + far.y * gu + x] | gExpr.outw[f + far.y * gu + far.x]) & kFlagPosition) != 0u) continue;
            const float3 X = positionAt(a, round.y * gu + weld.x) - P, D = positionAt(a, weld.y * gu + weld.x) - P, Y = positionAt(a, weld.y * gu + round.x) - P;
            sum += (crossOf(X, D) + crossOf(D, Y)) * float(du * dv);
        }
    sum *= orientation(true);
    const float m = max(abs(sum.x), max(abs(sum.y), abs(sum.z)));
    if (!(finite_(sum.x) && finite_(sum.y) && finite_(sum.z) && 0.0 < m)) return float3(0.0);
    const float3 n = sum / m;
    return n / sqrt(n.x * n.x + (n.y * n.y + n.z * n.z));
}

void foldsAt(uint3 gid) {
    const uint i = gid.x, step = gid.y, count = gExpr.job[kJobCount];
    if (i >= count) return;
    const uint gu = gExpr.job[kJobGridU], gv = gExpr.job[kJobGridV], x = i % gu, y = i / gu;
    const uint at = gExpr.job[kFolds];
    const uint folds = gExpr.aux[at], corners = gExpr.aux[at + 1u];  // the ways, and from side to side
    const uint wide = (gu + 31u) / 32u, columns = at + 2u + step * (wide + (gv + 31u) / 32u), rows = columns + wide;
    const bool onU = foldedAt(columns, x), onV = foldedAt(rows, y);

    // The sides of a sample on no fold keep what the evaluators left there: no triangle names them.
    if (onU || onV) {
        const uint a = gExpr.job[kJobOutA] + 6u * step * count, f = gExpr.job[kJobOutF] + step * count, own = a + 6u * i;
        // Nothing else reads a welded sample, so the seam words are looked through beside the last lines alone (cost.cpp counts it).
        uint sb = seam::kSeamOpenU | seam::kSeamOpenV;
        if (x + 2u >= gu || y + 2u >= gv) {
            const uint words = (gv + gu + seam::kGroup - 1u) / seam::kGroup, sw = gExpr.job[kJobOutS] + step * words;
            sb = 0u;
            for (uint w = 0u; w < words; ++w) sb |= gExpr.outw[sw + w];
        }
        const bool cu = gu >= 3u && (sb & seam::kSeamOpenU) == 0u && (sb & seam::kSeamExtentU) != 0u;
        const bool cv = gv >= 3u && (sb & seam::kSeamOpenV) == 0u && (sb & seam::kSeamExtentV) != 0u;
        const uint from = a + 6u * ((cv && y + 1u == gv ? 0u : y * gu) + (cu && x + 1u == gu ? 0u : x));
        for (uint k = 1u; k <= (folds == 3u ? 4u : 2u); ++k) {
            const uint to = own + 6u * k * corners, flag = f + k * corners + i;
            for (uint d = 0u; d < 3u; ++d) gExpr.outw[to + d] = gExpr.outw[from + d];
            if ((gExpr.outw[flag] & kFlagNormalFallback) != 0u) {
                const int after = int(k) - 1;
                const int u = onU ? 2 * (after & 1) - 1 : 0, v = onV ? 2 * (folds == 3u ? after >> 1 : after) - 1 : 0;
                const float3 n = normalOf(a, f, gu, gv, x, y, u, v, cu, cv);
                const bool has = any(n != float3(0.0));
                for (uint d = 0u; d < 3u; ++d) gExpr.outw[to + 3u + d] = has ? asuint(n[d]) : gExpr.outw[own + 3u + d];
            }
            gExpr.outw[flag] = 0u;  // a triangle that is there has no corner without a place
        }
    }

    if (x + 1u >= gu || y + 1u >= gv || !(onU || onV || foldedAt(columns, x + 1u) || foldedAt(rows, y + 1u))) return;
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
