// What a lit view's cleaned pixels show: its surfaces have their light already, where a sample sees them, and light is dear.
// So a surface of a pixel is as the pixel's own samples have it, or as the nearest pixel's that show the same one, and
// nothing is lit again. A pass of its own looks for these, since a pixel's samples are gone once it is cleaned.
#include "lamps_of.slang"

// What sample `s` of a pixel has stored, without the film that lies over it.
Shown storedAt(int2 p, uint s) {
    const uint edge = gRes.outEdge.Load(p);
    float4 ow;
    float3 l;
    if (edge != 0u) {
        uint* w = gRes.store + 16u * (edge - 1u) + 4u * s;
        ow = float4(unpackHalf2(w[0]), unpackHalf2(w[1])), l = float3(unpackHalf2(w[2]), unpackHalf2(w[3]).x);
    } else {
        ow = gRes.outOW.Load(p), l = gRes.outS.Load(p).rgb;
    }
    if (gRes.entity.x != 0xffffffffu) {
        const float4 film = filmAt(p, int(s));
        const float by = 1.0 / max(1.0 - film.a, 1.0 / 256.0);
        ow = float4(ow.rgb * by, saturate((ow.w - film.a) * by)), l = max((l - film.rgb) * by, 0.0);
    }
    Shown o;
    o.radiant = ow.w > 0.5, o.light = o.radiant ? l : ow.rgb, o.seen = o.light;
    return o;
}
void look(inout Shown s) { if (s.radiant) s.seen = shownLight(s.light, gRes.edges->look); }
void samplesShown(int2 p, out Shown sample[4]) {
    sample[0] = storedAt(p, 0u), look(sample[0]);
    const bool one = gRes.outEdge.Load(p) == 0u;
    [ForceUnroll] for (uint s = 1; s < 4; ++s)
        if (one) sample[s] = sample[0];
        else sample[s] = storedAt(p, s), look(sample[s]);
}

// Of a share: which of the pixel's own samples see its surface; or its light, from another pixel. 0 where none has it near.
static const uint kLent = 16u, kRadiant = 32u;
bool lentLight(uint at, Shown sample[4], out uint by, out Shown shown) {
    const uint2 w = lightsOf(gRes.parts, gRes.room, gRes.edges->shares)[at];
    const uint how = w.y >> 16u;
    by = how & 15u;
    shown.light = 0.0, shown.seen = 0.0, shown.radiant = true;
    if (by != 0u) {
        float weights = 0.0, all = 0.0, lit = 0.0;
        [ForceUnroll] for (uint s = 0; s < 4; ++s) {
            if ((by >> s & 1u) == 0u) continue;
            const float weight = shownWeight(sample[s].light);
            shown.light += weight * sample[s].light, weights += weight, shown.seen += sample[s].seen, all += 1.0, lit += sample[s].radiant ? 1.0 : 0.0;
        }
        shown.light /= weights, shown.seen /= all, shown.radiant = lit > 0.0;
        return true;
    }
    if ((how & kLent) == 0u) return false;
    shown.light = float3(unpackHalf2(w.x), f16tof32(w.y & 0xffffu)), shown.seen = shown.light, shown.radiant = (how & kRadiant) != 0u;
    look(shown);
    return true;
}

uint2 lend(EdgeShare share, int2 p) {
    Lit* lit = litOf(gRes.shaded);
    SurfaceCamera* camera = lit->camera;
    StepUniforms* step = gRes.shaded->step;
    // Where it is, in the middle of its places, and which way it faces there.
    const Chunk chunk = chunkOf(gRes.shaded, share.triangle);
    const Placed place = placeOf(chunk);
    const Corners t = cornersOf(share.triangle, chunk, place);
    const float2 middle = middleOf(share.places);
    float3 w = max(t.shares(float2(p) + middle, pictureSize()), 0.0);
    w /= max(w.x + w.y + w.z, 1e-30);
    const float3 at = place.point(t.point(w));
    float3 normal = share.normal != 0u ? fromOctahedral(share.normal, 16) : normalize(place.normal(t.normal(w)));
    if (t.front == place.mirrored) normal = -normal;
    const float3 flat = normalize(place.normal(cross(t.pb - t.pa, t.pc - t.pa)));
    const float near = 1.5 * camera->pixel * (camera->perspective != 0.0 ? dot(step->camPos.xyz - at, step->camBack.xyz) : 1.0);
    uint own = 0u, whose = 0u;
    int2 from = p;
    float best = 1e9;
    const int2 size = int2(step->size.xy);
    for (int ring = 0; ring < 3 && own == 0u && best > 1e8; ++ring)
        for (int y = -ring; y <= ring; ++y)
            for (int x = -ring; x <= ring; ++x) {
                const int2 q = p + int2(x, y);
                if (max(abs(x), abs(y)) != ring || any(q < 0) || any(q >= size)) continue;
                const uint count = surfaceCount(lit->surfaces, q);
                for (uint k = 0; k < count; ++k) {
                    const Surface s = surfaceAt(lit->surfaces, q, k);
                    if (drawOf(gRes.shaded, s.triangle) != chunk.draw || dot(s.normal, normal) < 0.8 || abs(dot(surfacePoint(camera, q, s) - at, flat)) > near * float(1 + ring)) continue;
                    if (ring == 0) { own |= s.samples; continue; }
                    const float far = distance(float2(q) + s.place, float2(p) + middle);
                    if (far < best) best = far, from = q, whose = firstbitlow(s.samples);
                }
            }
    if (own != 0u) return uint2(0u, own << 16u);
    if (best > 1e8) return 0u;
    const Shown s = storedAt(from, whose);
    return uint2(packHalf2(s.light.r, s.light.g), f32tof16(s.light.b) | (kLent | (s.radiant ? kRadiant : 0u)) << 16u);
}

[shader("compute")]
[numthreads(64, 1, 1)]
void csLend(uint3 gid : SV_GroupID, uint lane : SV_GroupIndex) {
    const uint n = 64u * (gid.y * kEdgeRow + gid.x) + lane;
    if (n >= min(gRes.pixels->count, gRes.room)) return;
    const uint at = openPixel(n), part = partsOf(gRes.parts)[n], first = part & 0xfffffffu;
    for (uint k = 0; k < part >> 28u; ++k)
        lightsOf(gRes.parts, gRes.room, gRes.edges->shares)[first + k] = lend(sharesOf(gRes.parts, gRes.room)[first + k], int2(at & 0xffffu, at >> 16u));
}
