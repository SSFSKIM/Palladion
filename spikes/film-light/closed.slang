// A path whose lamps are in closed form at every thing it meets: no chance in how much light a lamp brings, only in whether something stands before it. So a small bright image of
// a lamp in a polished thing is no longer found by a few ways of many. What a path stands for, a share of its pixel and of the lobes before, widens the lamps' images in what it
// meets by as much, so that more paths a pixel blur less.
namespace eng {
#include "engine_lamps.slang"
}
eng::Lamp engLamp(Lamp l) {
    eng::Lamp o = {};
    if (l.kind == 0.0) { o.kind = eng::kLampSun, o.at = l.at, o.size = 2.0 * sin(max(l.size, 1e-3) * 0.25), o.light = l.light; return o; }
    o.kind = eng::kLampRectangle, o.at = l.at, o.x = l.x, o.y = dot(cross(l.x, l.y), l.way) > 0.0 ? -l.y : l.y, o.light = l.light, o.flags = uint(l.flags) & 1u;
    return o;
}
struct Gives { float3 matte[kLamps], mirrored[kLamps]; float whole; };
void lampsGive(uint4* lobes, Surface at, float width, uint instant, out Gives o) {
    eng::Scattering s;
    s.position = at.at, s.normal = at.n, s.toEye = at.v, s.nv = max(dot(at.n, at.v), 1e-4), s.diffuse = any(at.s.matte > 0.0) ? 1.0 : 0.0, s.f0 = at.s.f0, s.width = width, s.emitted = 0.0;
    eng::LobeTableAt table = { lobes };
    eng::Lobe lobe = eng::lobeOf(s, table);
    lobe.matte = at.s.matte;
    o.whole = 0.0;
    [loop] for (uint k = 0; k < min(S->nlamps, kLamps); ++k) {
        const eng::LampLight l = eng::lampLight<6u>(s, lobe, engLamp(S->lamps[instant * S->nlamps + k]));
        o.matte[k] = l.diffusePart(), o.mirrored[k] = l.mirroredPart();
        o.whole += luminance(o.matte[k] + o.mirrored[k]);
    }
}
float seesLamp(Lamp l, Surface at, float2 u, uint slot, uint instant, uint moment) {
    const Towards t = towardsLamp(l, at.at, u);
    if (dot(t.way, at.n) <= 0.0) return 0.0;
    const float gl = dot(t.way, at.g);
    return open(S, slot, instant, moment, leaving(at, at.g), gl > 0.0 ? t.way : normalize(t.way - at.g * (gl - 1e-4)), t.reach * 0.9999);
}
// The point of a lamp nearest to a way, as towardsLamp's two numbers.
float2 nearestOf(Lamp l, float3 at, float3 way) {
    if (l.kind == 0.0) return float2(0.0);
    const float c = dot(way, l.way);
    float3 q;
    const float t = abs(c) > 1e-6 ? dot(l.at - at, l.way) / c : -1.0;
    if (t > 0.0) q = at + way * t - l.at;
    else { const float3 to = l.at - at; q = at + way * length(to) - l.at; }
    return saturate(float2(dot(q, l.x) / dot(l.x, l.x), dot(q, l.y) / dot(l.y, l.y)) * 0.5 + 0.5);
}
// How fast a surface's normal turns, by unit of length: over the edges of the triangle, their mean by the square.
float bendOf(uint instant, uint body, uint prim) {
    const Shape sh = S->shapes[S->wears[instant * S->nbodies + body]];
    const Pose m = S->poses[instant * S->nbodies + body];
    uint* i = S->indices + sh.firstIndex + 3u * prim;
    float3 at[3], n[3];
    [ForceUnroll] for (uint k = 0; k < 3u; ++k) { const Vertex v = S->vertices[sh.firstVertex + i[k]]; at[k] = placed(m, v.p), n[k] = normalize(turned(m, octahedral(v.normal))); }
    float sum = 0.0;
    [ForceUnroll] for (uint k = 0; k < 3u; ++k) { const float3 d = at[k] - at[(k + 1u) % 3u], e = n[k] - n[(k + 1u) % 3u]; sum += dot(e, e) / max(dot(d, d), 1e-12); }
    return sqrt(sum / 3.0);
}
// What the lamps bring to a surface: one part of one lamp, taken by its share in the whole, and one ray to a point of that lamp taken by its share in that part (of a few by chance).
float3 lampsSeen(Gives g, Surface q, float width, uint slot, uint instant, uint moment, inout Rng rng) {
    if (!(g.whole > 0.0)) return 0.0;
    const uint n = min(S->nlamps, kLamps);
    float u = rng.one() * g.whole, w = 0.0;
    uint k = 0u;
    bool shiny = false;
    [loop] for (; k < n; ++k) {
        w = luminance(g.matte[k]), u -= w;
        if (u < 0.0) break;
        w = luminance(g.mirrored[k]), u -= w;
        if (u < 0.0) { shiny = true; break; }
    }
    if (k >= n || !(w > 0.0)) return 0.0;
    const Lamp l = S->lamps[instant * S->nlamps + k];
    // Points spread over the lamp, and for what is mirrored those that the lobe's own ways meet: each by what it brings over how likely both together are to name it.
    Surface m = q;
    m.s.gloss = shiny ? 1.0 : 0.0, m.s.width = width;
    const float2 first = rng.two();
    float2 at = first;
    float all_ = 0.0, pick = rng.one();
    const uint tries = l.kind == 0.0 ? 1u : 4u;
    [loop] for (uint j = 0; j < (shiny && l.kind != 0.0 ? 2u * tries : tries); ++j) {
        float2 v = frac(first + float(j) * float2(0.7548776662, 0.5698402910));
        if (j >= tries) {
            const float3 way = directionFrom(m, 0.0, v);
            Towards x;
            if (!meetsLamp(l, q.at, way, x)) continue;
            v = nearestOf(l, q.at, way);
        }
        const Towards x = towardsLamp(l, q.at, v);
        const Answer a = answerOf(m, x.way);
        const float b = shiny ? luminance(a.mirrored) : max(dot(x.way, q.n), 0.0), by = b / (x.density + (shiny ? a.density : 0.0));
        if (!(by > 0.0)) continue;
        all_ += by;
        if (pick * all_ < by) at = v, pick = pick * all_ / by; else pick = (pick * all_ - by) / max(all_ - by, 1e-30);
    }
    if (tries > 1u && !(all_ > 0.0)) at = nearestOf(l, q.at, reflect(-q.v, q.n));
    return (shiny ? g.mirrored[k] : g.matte[k]) * (g.whole / w * seesLamp(l, q, at, slot, instant, moment));
}
// What comes along a way from a surface, but for the lamps that stand on it (bare: it goes through a clear thing, and they count). foot: how wide on the surface that is which
// this way stands for, half of it; cone: by how much wider with the way; share: of each lobe that it meets it stands for so much of the width.
float3 alongClosed(Cells c, Surface q, float3 way, bool bare, float3 absorbs, float foot, float cone, float share, uint slot, uint instant, uint moment, inout Rng rng, out float reach) {
    float3 light = 0.0, through = 1.0;
    uint followed = 1u;
    reach = 1e30;
    [loop] for (uint b = 1u; b < 24u; ++b) {
        const float gl = dot(way, q.g);
        const float3 bent = gl > 0.0 || bare ? way : normalize(way - q.g * (gl - 1e-4)), from = leaving(q, bare ? way : q.g);
        const Hit h = closest(S, slot, instant, moment, from, bent, 0.0, 1e30, false, rng);
        if (b == 1u) reach = h.t;
        if (bare) {
            if (all(absorbs == 0.0)) [loop] for (uint k = 0; k < min(S->nlamps, kLamps); ++k) { Towards t; if (meetsLamp(S->lamps[instant * S->nlamps + k], from, bent, t) && t.reach <= h.t) light += through * t.light; }
            if (h.any()) through *= exp(-absorbs * h.t);
        }
        if (!h.any()) { if ((S->choices & kSkyLight) != 0u) light += through * skyFrom(S->skies[instant], way); break; }
        foot += cone * h.t;
        q = surfaceOf(S, instant, h.body, h.prim, h.bary, -bent);
        light += through * q.emitted;
        if (q.clear > 0.0) {
            const float2 v = rng.two();
            const Onward on = onward(q, v, rng.one());
            through *= on.through, way = on.way, bare = true, absorbs = on.inside ? q.absorbs : 0.0;
            continue;
        }
        bare = false;
        const float spread = bendOf(instant, h.body, h.prim) * foot, width = min(sqrt(q.s.width * q.s.width + spread * spread + 0.25 * cone * cone), 1.0);
        Gives g;
        lampsGive(c.lobes, q, width, instant, g);
        light += through * lampsSeen(g, q, width, slot, instant, moment, rng);
        const float a = luminance(q.s.mirrored), whole = a + luminance(q.s.matte);
        if (!(whole > 0.0)) break;
        float3 round;
        if (c.steps > 0u && followed >= c.steps) { aroundAt(c, q, h, rng, round); light += through * round * (q.s.matte + q.s.mirrored); break; }
        // The matte part gives back what the cell got; the mirrored part looks on; one of the two by chance.
        const float gloss = a / whole;
        if (rng.one() < gloss) {
            Surface m = q;
            m.s.gloss = 1.0;
            way = directionFrom(m, 0.0, rng.two());
            const Answer r = answerOf(m, way);
            if (!(r.density > 0.0)) break;
            through *= r.mirrored / (r.density * gloss), ++followed;
            cone += 2.0 * spread + 2.0 * q.s.width * share;
        } else {
            through *= q.s.matte / (1.0 - gloss);
            if (aroundAt(c, q, h, rng, round) && (h.t > c.far * c.size || b >= 15u)) { light += through * round; break; }
            const float2 d = disc(rng.two());
            way = basisOf(q.n).outOf(float3(d, sqrt(max(1.0 - dot(d, d), 0.0))));
            cone += share;
        }
        // What hardly counts any more is followed by chance.
        if (b >= 2u) { const float stay = min(max(through.r, max(through.g, through.b)) * 4.0, 1.0); if (rng.one() >= stay) break; through /= stay; }
    }
    return light;
}
// All that a surface sends to the eye but what it gets from all round on its matte part, which the caller knows better. foot: half a pixel there; paths: how many share it; u: the first way's numbers.
float3 pathClosed(Cells c, Surface q, float bend, float foot, float paths, float2 u, uint slot, uint instant, uint moment, inout Rng rng) {
    const float share = c.blurs / sqrt(max(paths, 1.0));
    float reach;
    if (q.clear > 0.0) {
        const Onward on = onward(q, u, rng.one());
        return q.emitted + on.through * alongClosed(c, q, on.way, true, on.inside ? q.absorbs : 0.0, foot * share, 0.0, share, slot, instant, moment, rng, reach);
    }
    const float spread = bend * foot * share, width = min(sqrt(q.s.width * q.s.width + spread * spread), 1.0);
    Gives g;
    lampsGive(c.lobes, q, width, instant, g);
    const float3 light = q.emitted + lampsSeen(g, q, width, slot, instant, moment, rng);
    Surface m = q;
    m.s.gloss = 1.0;
    const float3 way = directionFrom(m, 0.0, u);
    const Answer r = answerOf(m, way);
    if (!(r.density > 0.0) || !(luminance(q.s.mirrored) > 0.0)) return light;
    return light + r.mirrored / r.density * alongClosed(c, q, way, false, 0.0, foot * share, 2.0 * spread + 2.0 * q.s.width * share, share, slot, instant, moment, rng, reach);
}
