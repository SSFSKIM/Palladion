// Included after the rebound geometry module. Test-only storage follows
// Report. No counter changes a colour or the pool judgement.
void charge(uint slot, uint count) {
    ((Atomic<uint>*)gScene.counter)[26 + slot].add(count);
}

struct Plane {
    float3 n, nx, ny;
    float4 w, wx, wy;
    float2 at, dx, dy;
};

Plane planeAt(VSOut i) {
    Plane p;
    p.n = i.nrm / i.clip.w;
    p.w = float4(i.world, 1.0) / i.clip.w;
    p.nx = ddx(p.n);
    p.ny = ddy(p.n);
    p.wx = ddx(p.w);
    p.wy = ddy(p.w);
    p.at = (i.clip.xy / i.clip.w * float2(.5, -.5) + .5) * float2(gScene.step[0].size.xy);
    p.dx = ddx(p.at);
    p.dy = ddy(p.at);
    return p;
}

void observe(Plane p, VSOut i, uint off) {
    float2 error = abs(p.at - (floor(i.pos.xy) + .5));
    if (any(error > .01)) charge(off + 4, 1);
    if (any(abs(p.dx - float2(1, 0)) > .01) || any(abs(p.dy - float2(0, 1)) > .01)) charge(off + 5, 1);
}

// Independent unit-grid control for lavapipe only: ordinary varyings
// evaluated at the centre. Do not use a mask centroid to select a lane.
VSOut sampleAt(VSOut i, Plane p, uint s, uint off) {
    float2 uv = kSamplePos4[s] - .5;
    float3 n = p.n + uv.x * p.nx + uv.y * p.ny;
    float4 w = p.w + uv.x * p.wx + uv.y * p.wy;
    float3 world = w.xyz / w.w;
    if (w.w > 0 && all(isfinite(world)) && all(isfinite(n)) && dot(n,n) > 1e-20) {
        i.world = world;
        i.nrm = n;
    } else charge(off + 6, 1);
    return i;
}
