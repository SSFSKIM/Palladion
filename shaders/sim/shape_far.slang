// How far a place in the scene is from the shapes that lie there, and how fast they go: for a scene G that has `shapes`, `shapeN`, their `poses` at each
// of `steps` parts of a step and the end, and the meshes' `grids`; and for its Shape, Pose and share().
float3 rows(float r[12], float3 x) {
    return float3(r[0] * x.x + r[1] * x.y + r[2] * x.z + r[3], r[4] * x.x + r[5] * x.y + r[6] * x.z + r[7], r[8] * x.x + r[9] * x.y + r[10] * x.z + r[11]);
}
/// A mesh's distances: everywhere at the corners of pieces of 8 cells, and at every cell's in the pieces near its skin.
float meshFar(Shape s, float3 x) {
    const float3 across = float3(s.across[0], s.across[1], s.across[2]), q = (x - of(s.low)) / s.cell, h = clamp(q, 0, across * 8);
    const uint3 n = uint3(s.across[0], s.across[1], s.across[2]), b = min(uint3(h) / 8, n - 1);
    float3 f = h - float3(b * 8);
    const uint fine = asuint(G.grids[s.table + b.x + n.x * (b.y + n.y * b.z)]);
    uint3 c = b, wide = n + 1;
    uint from = s.coarse;
    if (fine != NONE) c = min(uint3(f), 7), f -= float3(c), wide = 9, from = s.fine + 729 * fine;
    else f /= 8;
    float d = 0;
    for (int i = 0; i < 8; i++) {
        const int3 o = corner(i);
        const uint3 e = c + uint3(o);
        d += share(o, f) * G.grids[from + e.x + wide.x * (e.y + wide.y * e.z)];
    }
    return d + length(q - h) * s.cell;
}
/// How far a place in the scene is from a shape's skin, metres, below 0 inside.
float farFrom(uint k, uint when, float3 x) {
    const Shape s = G.shapes[k];
    Pose* p = G.poses + (min(when, G.steps) * G.shapeN + k);
    const float3 y = rows(p->own, x);
    float d;
    if (s.kind == 0) d = length(y) - s.size.x;
    else if (s.kind == 3) d = meshFar(s, y);
    else {
        const float3 q = s.kind == 1 ? float3(length(y.xy) - s.size.x, abs(y.z) - s.size.y, -1e9) : abs(y) - of(s.size);
        d = length(max(q, 0)) + min(max(q.x, max(q.y, q.z)), 0);
    }
    return d * p->scale;
}
float3 speedOf(uint k, uint when, float3 x) { return rows(G.poses[min(when, G.steps) * G.shapeN + k].rate, x); }
