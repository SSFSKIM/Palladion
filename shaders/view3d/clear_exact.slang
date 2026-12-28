//! targets spirv
// What is seen in clear solids by many ways taken at random, each followed to its end however many faces it meets, and lit there by rays of
// its own: what engine.clear's other implementations are measured against. (cpp/render/clear/tests/also.cpp)
#include "clear.slang"

static const uint kFacesAtMost = 1024u;
struct Chance { uint s; [mutating] float one() { s = mixed(s); return unit(s); } [mutating] float2 two() { const float a = one(); return float2(a, one()); } };

// What one thing sends that a way ends on: its own light, its lamps each by a ray, and what comes from all round by the way that
// goes on from it, `round`, bent like any other, and sent back by what lies in the same clear body. What lamps throw through solids is the view's where it shows the place, and unbent else.
float3 sentFrom(Hit h, float3 from, float3 way, inout Chance by, float thin, out bool metal, out Met m, out float3 round, out float3 on) {
    round = 0.0, on = way;
    m = metAt(h, from, way, 0.0);
    metal = false;
    if (m.shown) return toLight(m.colour);
    const Lobe lobe = shapedLobe(m.s);
    const uint moment = g.frame->moment;
    metal = dot(lobe.reflected * lobe.bounces, float3(1)) > dot(lobe.matte, float3(1));
    float3 light = m.s.emitted;
    float3 thrown = 0.0;
    bool shown = false;
    if ((table()->has & 4u) != 0u) {
        const float3 place = inPicture(m.s.position);
        if (place.z > g.frame->near && inside(place.xy)) {
            const SeenAt w = g.seen[pixelOf(int2(place.xy))];
            shown = w.z != 0.0 && w.draw == h.draw && abs(w.z - place.z) < 0.01 * place.z;
            if (shown) thrown = table()->thrown.Load(int3(int2(place.xy), 0)).rgb;
        }
    }
    const uint2 mine = lampsFor(h.draw);
    for (uint k = 0; k < g.frame->lamps; ++k) {
        if (!hasLamp(mine, k)) continue;
        const LampLight one = lampLight<kLitLamps>(m.s, lobe, lamps()[k]);
        if (one.cosine <= 0.0) continue;
        const LampWay to = lampWay(lamps()[k], m.from, by.two());
        float3 comes = 1.0;
        if (hasLamp(g.frame->casting, k)) {
            if (dot(to.way, m.flat) <= 0.0) comes = 0.0;
            else if (shown) comes = firstOn(m.from, to.way, 0.0, to.far * 0.9999, moment).far < 1e9 ? 0.0 : 1.0;
            else comes = thin * straightThrough(m.from, to.way, to.far * 0.9999, moment);
        }
        light += comes * one.total();
    }
    {
        const float2 u = by.two();
        const float r = sqrt(u.x), a = 6.28318531 * u.y;
        on = normalize(mul(float3(r * cos(a), r * sin(a), sqrt(max(1.0 - u.x, 1e-6))), axesAbout(m.s.normal)));
        const float3 sends = metal ? lobe.matte : lobe.matte + lobe.reflected * lobe.bounces;  // a metal's way goes on by itself
        round = dot(on, m.flat) > 0.0 ? sends : float3(0.0);
        light += sends * fillAbout(m.s.position, m.s.normal) + lobe.matte * thrown;
    }
    return light;
}

[shader("compute")]
[numthreads(8, 8, 1)]
void csExact(uint3 t : SV_DispatchThreadID) {
    if (any(t.xy >= size())) return;
    const int2 p = int2(t.xy);
    const uint count = surfaceCount(fronts(), p), slot = g.ends[2u * pixelOf(p) + 1u], moment = g.frame->moment;
    if (count == 0u || slot == ~0u) return;
    [loop] for (uint k = 0; k < count; ++k) {
        const Surface f = surfaceAt(fronts(), p, k);
        if (k != 0u && f.index >= g.frame->room) break;
        const uint sum = k == 0u ? sumAt(kOwn, slot) : sumOfOther(f.index);
        float3 light = g.pass == 0u ? float3(0.0) : asfloat(uint3(g.sums[sum], g.sums[sum + 1u], g.sums[sum + 2u]));
        const Chunk chunk = chunkOf(SHADED, f.triangle);
        const uint body = solidOf(chunk.draw);
        const Placed stands = placeOf(chunk);
        const Corners c = cornersOf(f.triangle, chunk, stands);
        const SurfaceCamera eye = *camera();
        [loop] for (uint n = 0; n < g.frame->faces; ++n) {
            Chance by = { mixed(pixelOf(p) + mixed(g.pass * 4096u + n + mixed(k))) };
            uint s = uint(by.one() * float(countbits(f.samples))), bits = f.samples;
            [loop] for (; s > 0u; --s) bits &= bits - 1u;
            const float3 w = c.shares(float2(p) + kSurfaceSamples[firstbitlow(bits)] + (by.two() - 0.5) * 0.25, pictureSize()), held = max(w, 0.0) / max(dot(max(w, 0.0), 1.0), 1e-6);
            Face s_;
            s_.at = stands.point(drawnIn(body, c.point(w))), s_.flat = normalize(cross(stands.way(c.pb - c.pa), stands.way(c.pc - c.pa)) * stands.side), s_.n = normalize(stands.normal(c.normal(held)));
            if (any(w < -1e-4) && !asSeen(s_, body, moment)) s_.at = stands.point(drawnIn(body, c.point(held)));
            float3 v = eye.perspective != 0.0 ? normalize(eye.origin - s_.at) : -normalize(eye.ahead);
            if (dot(s_.flat, v) < 0.0) s_.flat = -s_.flat, s_.n = -s_.n;
            s_.within = false;
            uint which = body;
            Held in = { kNone };
            float3 through = 1.0, got = 0.0;
            bool bounced = false;  // it has ended, and brings what comes to that place from all round
            bool mirrored = false;
            [loop] for (uint j = 0; j < kFacesAtMost; ++j) {
                const Body r = g.bodies[which];
                Held here = in, then = in;
                if (s_.within) here = in.with(which, r.rank), then = here.without(which); else then = in.with(which, r.rank);
                const uint a = here.rules(), b = then.rules();
                float3 from, way;
                if (a == b) in = then, way = -v;
                else {
                    const float eta = (a == kNobody ? 1.0 : g.bodies[a].ior) / (b == kNobody ? 1.0 : g.bodies[b].ior);
                    float3 h = s_.n;
                    if (r.width > 0.0) {  // a slope that is seen from here (ways.slang's `taken`)
                        const float3x3 axes = axesAbout(s_.n);
                        const float3 e = mul(axes, v);
                        const float2 u = by.two();
                        const float3 stretched = normalize(float3(e.xy * r.width, max(e.z, 1e-4)));
                        const float z = (1.0 - u.y) * (1.0 + stretched.z) - stretched.z, side = sqrt(saturate(1.0 - z * z)), turn = 6.28318531 * u.x;
                        const float3 q = float3(side * cos(turn), side * sin(turn), z) + stretched;
                        h = normalize(mul(normalize(float3(q.xy * r.width, max(q.z, 1e-9))), axes));
                    }
                    const Turns w2 = turnsAt(s_.flat, v, eta, h);
                    if (by.one() < w2.share) way = w2.back, mirrored = true; else way = w2.on, in = then;
                }
                from = s_.at + s_.flat * ((dot(way, s_.flat) >= 0.0 ? 1.0 : -1.0) * slack(s_.at));
                bool asked = bounced, ended = false;
                [loop] for (uint mirrors = 0; mirrors < 8u; ++mirrors) {  // off metals
                    const Hit x = firstOn(from, way, 0.0, 1e6, moment);
                    if (in.rules() != kNobody && x.far < 1e9) through *= exp(-g.bodies[in.rules()].absorbs * x.far);
                    if (in.rules() == kNobody && !asked) {
                        const uint2 lit = lampsFor(g.bodies[body].draw);
                        for (uint l = 0; l < g.frame->lamps; ++l) {
                            LampWay to;
                            if (hasLamp(lit, l) && lampAlong(metAs(l, from), from, way, to) && to.far <= x.far) got += through * to.radiance;
                        }
                    }
                    if (x.far >= 1e9) { got += through * (bounced ? skyOver(way) : mirrored ? skyAlong(way) : beyond(way)), ended = true; break; }
                    which = solidOf(x.draw);
                    if (which != ~0u) { s_ = faceOf(g.bodies[which], x.triangle, x.corner, x.placed, -way), v = -way; break; }
                    if (bounced && in.rules() == kNobody) { ended = true; break; }
                    bool metal;
                    Met m;
                    float3 round, on;
                    got += through * sentFrom(x, from, way, by, in.rules() == kNobody ? 1.0 : 1.0 / (g.bodies[in.rules()].ior * g.bodies[in.rules()].ior), metal, m, round, on);
                    if (mirrors == 7u || (!metal && !(bright(round) > 0.0))) { ended = true; break; }
                    // Of a thing that both mirrors and scatters one of the two is followed.
                    const bool both = metal && bright(round) > 0.0;
                    if (!metal || (both && by.one() < 0.5)) { bounced = asked = true, through *= round * (both ? 2.0 : 1.0), way = on, from = m.from; continue; }
                    const Lobe lobe = lobeOf(m.s);
                    through *= lobe.reflected * lobe.bounces * (both ? 2.0 : 1.0);
                    mirrored = true, way = reflectFrom(way, m.s.normal, m.flat), from = m.s.position + m.flat * slack(m.s.position), asked = true;
                }
                if (ended || !(bright(through) > 1e-4)) break;
            }
            light += min(got, 2e3);
        }
        g.sums[sum] = asuint(light.x), g.sums[sum + 1u] = asuint(light.y), g.sums[sum + 2u] = asuint(light.z);
    }
}
[shader("compute")]
[numthreads(8, 8, 1)]
void csExactJoin(uint3 t : SV_DispatchThreadID) {
    if (any(t.xy >= size())) return;
    const int2 p = int2(t.xy);
    const uint count = surfaceCount(fronts(), p), slot = g.ends[2u * pixelOf(p) + 1u];
    float3 light = 0.0;
    const float by = 1.0 / float(g.pass * g.frame->faces);
    if (count != 0u && slot != ~0u) {
        light = asfloat(uint3(g.sums[sumAt(kOwn, slot)], g.sums[sumAt(kOwn, slot) + 1u], g.sums[sumAt(kOwn, slot) + 2u])) * by;
        [loop] for (uint k = 1u; k < count; ++k) {
            const uint index = table()->frontMore.Load(int3(p, 0)) + k - 1u, at = sumOfOther(index);
            if (index < g.frame->room) table()->rest[index] = packHalf4(float4(min(asfloat(uint3(g.sums[at], g.sums[at + 1u], g.sums[at + 2u])) * by, 6e4), 1.0));
        }
    }
    table()->light.Store(t.xy, float4(min(light, 6e4), count != 0u ? 1.0 : 0.0));
    table()->stands.Store(t.xy, 0u);
}
