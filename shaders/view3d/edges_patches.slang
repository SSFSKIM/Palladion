// The triangles beside one in a surface that is cut by the picture, whose patches have 16 x 16 cells each (exprnodes' patches.slang).
#pragma once
static const uint kPatchUnit = 24u;  // a base is 2^24 wide

// Which patch holds a place, by halving: the last one that begins no later on Z's curve.
uint patchAt(EdgePatches* s, uint2 at) {
    uint* patches = (uint*)(s + 1);
    uint* order = patches + 3u * s->count;
    uint from = 0u;
    for (uint n = s->count; n > 1u;) {
        const uint step = n / 2u;
        uint* p = patches + 3u * order[from + step];
        const uint2 first = uint2(p[1], p[2]) << (kPatchUnit - p[0]), differ = first ^ at;
        const bool by_u = differ.y < differ.x && differ.y < (differ.x ^ differ.y);  // in a higher bit than v
        if (by_u ? first.x <= at.x : first.y <= at.y) from += step, n -= step;
        else n = step;
    }
    return order[from];
}

// A triangle's sides: the one between its cell's two, the one along u, and the one along v.
static const uint kSlant = 0u, kAlongU = 1u, kAlongV = 2u;
// The triangle across a side of one, by its number in the surface; ~0 at the surface's end. The first of a cell has the lower and
// the right side, the second the upper and the left one.
uint acrossSide(EdgePatches* s, uint own, uint side) {
    if (side == kSlant) return own ^ 1u;
    const bool first = (own & 1u) == 0u, more = first == (side == kAlongV);  // whether it goes the way that u or v grows
    const uint cell = own >> 1u, patch = cell >> 8u, k = side == kAlongU ? 1u : 0u, second = first ? 1u : 0u;
    const uint2 at = uint2(cell & 15u, cell >> 4u & 15u);
    if (more ? at[k] < 15u : at[k] > 0u) {
        const uint by = k == 0u ? 1u : 16u;
        return 2u * (more ? cell + by : cell - by) + second;
    }
    // Where the side of one cell lies along several of a finer patch, their points have slid to its two ends, and the last of them
    // has all of it.
    uint* p = (uint*)(s + 1) + 3u * patch;
    const uint wide = kPatchUnit - 4u - p[0];
    uint2 place = (((uint2(p[1], p[2]) << 4u) + at + 1u) << wide) - 1u;
    const uint end = s->bases[k] << kPatchUnit;
    if (more ? place[k] + 1u == end : place[k] + 1u == 1u << wide) {
        if ((s->closed >> k & 1u) == 0u) return ~0u;
        place[k] = more ? 0u : end - 1u;
    } else {
        place[k] = more ? place[k] + 1u : place[k] - (1u << wide);
    }
    const uint other = patchAt(s, place);
    uint* q = (uint*)(s + 1) + 3u * other;
    const uint2 its = (place - (uint2(q[1], q[2]) << (kPatchUnit - q[0]))) >> (kPatchUnit - 4u - q[0]);
    return 2u * (other << 8u | its.y << 4u | its.x) + second;
}
// The same past those that have slid together until they are a line, and lead on from one side to another.
uint besideInPatch(EdgePatches* s, Mesh mesh, uint own, uint side) {
    uint at = own;
    for (uint k = 0u; k < 8u; ++k) {
        at = acrossSide(s, at, side);
        if (at == ~0u) return own;
        uint* corner = mesh.indices + 3u * at;
        const bool slanting = corner[1] - corner[0] == 18u;
        const float3 low = words3(mesh.vertices + 6u * corner[0]), high = words3(mesh.vertices + 6u * corner[slanting ? 1 : 2]), third = words3(mesh.vertices + 6u * corner[slanting ? 2 : 1]);
        const bool one = all(low == third), other = all(high == third), first = (at & 1u) == 0u;
        const bool along_u = first ? one : other, along_v = first ? other : one;
        if (all(low == high)) {
            if (one) return at;  // a point
            side = side == kAlongU ? kAlongV : kAlongU;
        } else if (along_u) side = side == kSlant ? kAlongV : kSlant;
        else if (along_v) side = side == kSlant ? kAlongU : kSlant;
        else return at;
    }
    return at;
}
uint3 besideInPatches(Numbered n, EdgePatches* s) {
    const Mesh mesh = ((Mesh*)(g.shaded + 1))[n.chunk.mesh];
    uint* corner = mesh.indices + 3u * n.own;
    const bool first = (n.own & 1u) == 0u;
    const uint slant = n.own ^ 1u, u = besideInPatch(s, mesh, n.own, kAlongU), v = besideInPatch(s, mesh, n.own, kAlongV);
    const uint middle = first ? v : u, other = first ? u : v;  // as in `beside`
    return n.first + (corner[1] - corner[0] == 18u ? uint3(slant, middle, other) : uint3(other, middle, slant));
}
