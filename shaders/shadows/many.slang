// What a node of many lamps reads beside ShadowFrame, and how much each lamp may give a surface: which lamp a ray asks hangs
// on it, how bright anything is does not. Part of trace.slang, in MANY.
#include "many_arrives.slang"

static const uint kManySets = 8u;  // of things in lamps' way
// The things in each set's way, by a pass's table, for they have handles only as it is recorded: eight bytes each, first where a
// surface of a copy was (engine.copies), then what is solid by set, then what is glass.
uint* copiedIn(uint64_t* scenes) { return (uint*)scenes[0]; }
CastScene solidIn(uint64_t* scenes, uint set) { return ((CastScene*)(scenes + 1))[set]; }
CastScene glassIn(uint64_t* scenes, uint set) { return ((CastScene*)(scenes + 1 + kManySets))[set]; }
// ShadowFrame::reach leads here; frame.h's Many. The lamps follow, as CastLamps, at every moment where they turn.
struct ManyLamps {
    uint solids;        // of which of them there is one, a bit each
    uint gives;         // bytes from the frame to a ManyGives a lamp,
    uint things;        // to a ManyThing for each draw, and one more for what is of no one draw,
    uint chunks;        // and to view3d::chunk_draws' words
    uint lists, stake, edges, spare;  // bytes from `work` to its parts
    uint blocks, alone;  // and from the tables to theirs (ManyShares)
    uint aloneRoom;
    uint glasses;       // as `solids`
    uint was;           // bytes from the frame to a Was, of a second view that has its light from the first; else 0
    uint pad[3];
};
struct ManyGives {
    float light;     // pre-exposed: of a sun its illuminance, of a rectangle its luminance, of a ball the illuminance at one metre
    uint set;
    float2 cone;     // light/lamps.slang's Lamp::y of a ball that is held to one; else 0
    float2 parts;    // of its light what surfaces scatter, and what they mirror, of all that each could
};
struct ManyThing {
    uint2 lights;    // the lamps that light it
    uint2 behind;    // and those that it is asked about from behind, too: of one that answers light by colours of its own the ones its shader names
    uint looks;      // its matte part's brightness, how much it mirrors straight on, and its roughness: eight bits each
    uint tint;       // how coloured the light is that it scatters, beside what it mirrors: 0 to 255; and 256 for one that
                     // answers light by colours of its own, which is asked from a lamp's side (ShadowFrame::answers); and from bit 16
                     // on eight of how much it mirrors at a grazing look
};
ManyLamps* manyOf(ShadowFrame* f) { return (ManyLamps*)(uint64_t(f) + uint64_t(f->reach)); }
ManyGives givesOf(ShadowFrame* f, uint lamp) { return ((ManyGives*)(uint64_t(f) + uint64_t(manyOf(f)->gives)))[lamp]; }

ManyThing thingOf(ShadowFrame* f, uint triangle) {
    ManyLamps* m = manyOf(f);
    return ((ManyThing*)(uint64_t(f) + uint64_t(m->things)))[drawIn((uint*)(uint64_t(f) + uint64_t(m->chunks)), triangle)];
}

// A surface as lamps' light meets it.
struct Skin {
    float3 at, normal, toEye;
    float nv, matte, mirrors, edge, width;  // `width`: the lobe's, the square of the roughness
    float tint;
    uint2 lights, behind;
    float2 gets;  // of the lamp looked at now, ManyGives::parts
};
Skin skinOf(ShadowFrame* f, Surface s, float3 at) {
    const ManyThing t = thingOf(f, s.triangle);
    Skin o;
    o.at = at, o.normal = s.normal;
    o.toEye = f->camera.perspective != 0.0 ? normalize(f->camera.origin - at) : -normalize(f->camera.ahead);
    o.nv = max(dot(o.normal, o.toEye), 1e-3);
    o.matte = float(t.looks & 255u) * (1.0 / 255.0), o.mirrors = float(t.looks >> 8 & 255u) * (1.0 / 255.0);
    const float rough = float(t.looks >> 16 & 255u) * (1.0 / 255.0);
    o.width = max(rough * rough, .002), o.tint = float(t.tint & 255u) * (1.0 / 255.0), o.edge = float(t.tint >> 16) * (1.0 / 255.0);
    o.lights = s.lit ? t.lights : 0u, o.behind = t.behind, o.gets = 1.0;
    return o;
}
// What it sends to the eye of light from `way`, for each unit of it: scattered (x) and mirrored (y). `wide`: how much of the
// unit sphere's radius the light spreads over, which the lobe is widened by and lowered.
float2 sends(Skin s, float3 way, float wide) {
    const float3 h = normalize(way + s.toEye);
    const float a = saturate(s.width + .5 * wide), nh = saturate(dot(s.normal, h)), nl = saturate(dot(s.normal, way));
    const float d = nh * nh * (a * a - 1.0) + 1.0, g = 1.0 - saturate(dot(s.toEye, h)), g2 = g * g;
    return .3183099 * s.gets * float2(s.matte, s.width * s.width / (d * d) * .5 / max(lerp(2.0 * nl * s.nv, nl + s.nv, s.width), .01) * (s.mirrors + (s.edge - s.mirrors) * g2 * g2 * g));
}
// What a cone lets go along `way` from its middle, unit.
float lets(ManyGives g, float3 way, float3 axis) {
    if (g.cone.x <= 0.0) return 1.0;
    const float3 off = way - axis;
    const float t = saturate((g.cone.x - dot(off, off)) / max(g.cone.y, 1e-9));
    return t * t * (3.0 - 2.0 * t);
}
// Nearly what a lamp gives it towards the eye were nothing in its way, pre-exposed, of the two each; 0 only where that is
// nothing.
float2 partsOf(ShadowFrame* f, uint lamp, CastLamp l, Skin s) {
    if (!hasLamp(s.lights, lamp)) return 0.0;
    const ManyGives g = givesOf(f, lamp);
    s.gets = g.parts;
    if (hasLamp(s.behind, lamp) && dot(l.kind == kCastSun ? -l.away : l.at - s.at, s.normal) < 0.0) s.normal = -s.normal;
    if (l.kind == kCastSun) {
        const float up = dot(s.normal, -l.away) + max(l.halfU, l.halfV);
        return up <= 0.0 ? 0.0 : g.light * min(up, 1.0) * sends(s, -l.away, max(l.halfU, l.halfV));
    }
    const float3 to = l.at - s.at;
    const float real2 = max(dot(to, to), 1e-30);
    if (l.kind == kCastBall) {
        const float r2 = max(real2, l.halfU * l.halfU * 1.02), one = rsqrt(r2);
        const float up = dot(s.normal, to) * one + l.halfU * one;
        if (up <= 0.0) return 0.0;
        const float3 way = to * rsqrt(real2);
        return g.light / r2 * lets(g, -way, l.away) * min(up, 1.0) * sends(s, way, l.halfU * one);
    }
    float leaves = -dot(l.away, to);
    if (l.kind == kCastTwoSided) leaves = abs(leaves);
    if (leaves <= 0.0) return 0.0;
    const float area = 4.0 * l.halfU * l.halfV, square = real2 + area * .3183099, one = rsqrt(square);
    const float up = (dot(s.normal, to) + abs(dot(s.normal, l.u)) * l.halfU + abs(dot(s.normal, l.v)) * l.halfV) * one;
    if (up <= 0.0) return 0.0;
    // Its place nearest to where the surface mirrors the eye.
    const float3 goes = s.normal * (2.0 * dot(s.normal, s.toEye)) - s.toEye;
    const float along = dot(goes, l.away), t = dot(to, l.away);
    const float3 off = goes * (abs(t) / max(abs(along), .05 * abs(t) * one + 1e-4)) - to;
    const float3 near = to + l.u * clamp(dot(off, l.u), -l.halfU, l.halfU) + l.v * clamp(dot(off, l.v), -l.halfV, l.halfV);
    return g.light * area * leaves * one / square * min(up, 1.0) * sends(s, normalize(near), max(l.halfU, l.halfV) * one);
}
float mayGive(ShadowFrame* f, uint lamp, CastLamp l, Skin s) {
    const float2 v = partsOf(f, lamp, l, s);
    return v.x + v.y;
}
// The same of an even surface that is all matte: smooth from pixel to pixel, for what is counted in parts of it.
float evenly(CastLamp l, float3 at, float3 normal) {
    if (l.kind == kCastSun) return max(dot(normal, -l.away), .1);
    const float3 to = l.at - at;
    const float size = max(l.halfU, l.halfV), square = max(dot(to, to), size * size);
    return max(dot(normal, to) * rsqrt(square), .1) / square * (l.kind == kCastBall ? 1.0 : 4.0 * l.halfU * l.halfV);
}
// Whether the lamp can give anything that shows, `least` or more, within a box; `most`: the greatest that sends() is there.
bool reaches(ShadowFrame* f, uint lamp, CastLamp l, float3 low, float3 high, float most, float least) {
    if (l.kind == kCastSun) return true;
    const ManyGives g = givesOf(f, lamp);
    const float3 d = max(max(low - l.at, l.at - high), 0.0), middle = (low + high) * .5 - l.at, half = (high - low) * .5;
    const float size = max(l.halfU, l.halfV), square = max(dot(d, d), size * size);
    if (g.light * (l.kind == kCastBall ? 1.0 : 4.0 * l.halfU * l.halfV) * most < least * square) return false;
    if (l.kind == kCastTwoSided) return true;
    const float along = dot(middle, l.away);
    if (l.kind == kCastRectangle) return along + dot(abs(l.away), half) > 0.0;
    if (g.cone.x <= 0.0 || g.cone.x >= 2.0) return true;
    const float cosine = 1.0 - .5 * g.cone.x, sine = sqrt(max(1.0 - cosine * cosine, 0.0));
    return cosine * sqrt(max(dot(middle, middle) - along * along, 0.0)) - along * sine <= length(half) * 1.1;
}
// Of the ray asked now: whose surface it leaves, and whether its lamp's set has either of the two scenes.
static Skin sSkin;
static bool sSolid, sGlass;
