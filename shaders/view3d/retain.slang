// Only transparent meshes. No opaque test or card coverage; retain every
// contender, including same-draw coplanar ones. Colour may decide the tie.
void retain(VSOut i, bool front, uint coverage, DepthPlane dp) {
    uint m = coverage & 15u;
    if (m == 0 || culled(i.draw, front)) return;
    uint b = bumpTakeGuarded(gScene.counter, 11u);
    if (bumpRefused(b)) return;
    uint2 p = uint2(i.pos.xy);
    uint pixel = p.y * gScene.step.size.x + p.x;
    uint id = b / 11u + 1u;
    gScene.nodes[b] = gScene.heads[pixel].exchange(id);
    gScene.heads[gScene.step.size.x * gScene.step.size.y + pixel].add(1u);
    gScene.nodes[b + 1] = asuint(depthAt(dp, float2(p) + 0.5));
    gScene.nodes[b + 2] = asuint(dp.slope.x);
    gScene.nodes[b + 3] = asuint(dp.slope.y);
    gScene.nodes[b + 4] = (i.draw << 16) | (front ? 16u : 0u) | m;
    for (uint k = 0; k < 3; ++k) {
        gScene.nodes[b + 5 + k] = asuint(i.world[k]);
        gScene.nodes[b + 8 + k] = asuint(i.nrm[k]);
    }
}
