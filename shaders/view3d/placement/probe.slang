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

// Affine quantities (normal/w, world/w, 1/w). The two helper
// differences need not span unit axes at the interpolation positions.
// This moves only the lighting inputs. Keep depth, position and
// draw ID unchanged, including the original depth-plane derivatives.
VSOut transport(VSOut i, Plane p, float2 target, uint off) {
    float2 delta = floor(i.pos.xy) + target - p.at;
    float det = p.dx.x * p.dy.y - p.dy.x * p.dx.y;
    float energy = dot(p.dx,p.dx) + dot(p.dy,p.dy);
    if (abs(det) > max(0.0001, energy * .01) && isfinite(det)) {
        float2 uv = float2(delta.x*p.dy.y - delta.y*p.dy.x,
                           p.dx.x*delta.y - p.dx.y*delta.x) / det;
        float3 n = p.n + p.nx * uv.x + p.ny * uv.y;
        float4 w = p.w + p.wx * uv.x + p.wy * uv.y;
        float3 world = w.xyz / w.w;
        float mag = dot(n,n);
        if (all(abs(uv) <= 4) && w.w > 0 && all(isfinite(w)) && all(isfinite(world))
            && isfinite(mag) && mag > 1e-20) {
            i.world = world;
            i.nrm = n;
            return i;
        }
    }
    charge(off + 6, 1);
    return i;
}

VSOut placed(VSOut i, Plane p, uint mask, uint stored, uint off) {
    charge(off, 1);
    charge(off + 1, countbits(stored));
    if (mask != 15) charge(off + 2, 1);
    if (stored != mask) charge(off + 3, 1);
    observe(p, i, off);
    if (!mask) { charge(off + 6, 1); return i; }
    float2 sum = float2(0);
    [ForceUnroll] for (uint s = 0; s < 4; ++s)
        if ((mask & (1u << s)) != 0) sum += kSamplePos4[s];
    return transport(i, p, sum / float(countbits(mask)), off);
}

// Independent unit-grid control for lavapipe only: ordinary varyings
// evaluated at the centre. Do not use a mask centroid to select a lane.
VSOut sampleAt(VSOut i, Plane p, uint s, uint off) {
#ifdef SOLVED_LANE
    return transport(i, p, kSamplePos4[s], off);
#else
    float2 uv = kSamplePos4[s] - .5;
    float3 n = p.n + uv.x * p.nx + uv.y * p.ny;
    float4 w = p.w + uv.x * p.wx + uv.y * p.wy;
    float3 world = w.xyz / w.w;
    if (w.w > 0 && all(isfinite(world)) && all(isfinite(n)) && dot(n,n) > 1e-20) {
        i.world = world;
        i.nrm = n;
    } else charge(off + 6, 1);
    return i;
#endif
}
