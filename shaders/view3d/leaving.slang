// The light that leaves a thing which a ray has met towards where the ray began: what it glows with, what it sends on of its lamps, and
// what it sends on of all that comes to it from round, along one path that goes on from thing to thing until chance ends it. Nothing that
// a build has measured is in it, and no view is asked. mirror.slang includes this where rays, lamps and lobes are known.
//
// A lamp's light leaves a thing by its whole look towards the next, not as if it were matte: what is rough and lit aslant sends it
// forward, and a path that spreads it evenly has too much beside the thing and too little beyond.
//
// Where the path has come by a wide way, the small bright spot of a lamp on something polished is met by few rays, each a dot in the
// picture. So its gloss is there no narrower than `least`, and gives as much light as its own. What that costs is the edge of what a
// polished thing throws on a matte one: a caustic is blurred by about that angle.
#pragma once

// Of a fill's light where a thing shuts its way so much comes back in that thing's colour wherever it stands, and the rest where that is open to the
// fill itself.
static const float kShutFill = .5;
float leastFor(uint rays) { return .4 * sqrt(min(sqrt(1024.0 / float(max(rays, 1u))), 1.0)); }  // from a thousand on less and less

// How much of the sky comes along a way to what is matte: all of one that casts no shadow, whatever stands there.
float skyThrough(Hit h) { return g.frame->open != 0u ? 1.0 : h.through; }

// Of what lights a thing, one lamp drawn by how much it gives, and whether that arrives.
float3 lampsLeaving(Met m, Lobe lobe, uint draw, float least, uint moment, inout Numbers u) {
    const uint2 mine = g.frame->lights != 0u ? lampsThatLight(words() + g.frame->lights, draw) : uint2(~0u);
    Scattering dull = m.s;
    dull.width = max(dull.width, least);
    Lobe wide = lobeOf(dull);
    const float3 gain = lobe.reflected * lobe.bounces / max(wide.reflected * wide.bounces, 1e-6);
    shapeLobe(wide, dull, lobes());
    const float of = u.next().x;
    float sum = 0.0;
    uint which = ~0u;
    float3 kept = 0.0;
    for (uint k = 0u; k < g.frame->lamps; ++k) {
        if (!hasLamp(mine, k)) continue;
        LampLight one = lampLight<kLitLamps>(dull, wide, lamps()[k]);
        if (one.cosine <= 0.0) continue;
        one.mirrored *= gain;
        const float3 all = one.total();
        const float weighs = dot(all, float3(1));
        if (weighs <= 0.0) continue;
        sum += weighs;
        if (frac(of + float(k) * .618034) * sum < weighs) which = k, kept = all / weighs;
    }
    if (which == ~0u) return 0.0;
    const uint cast = castsBy(which);
    return kept * sum * (cast == 0u ? 1.0 : lampOpen(lamps()[which], which, cast - 1u, m, dull, dot(lobe.matte, float3(1.0 / 3.14159265)), u, moment));
}

// `shone`: whether who asks has the light of what `shines` already.
// `h`: what a ray from `from` along `way` met, as wide as `width` (a lobe's: 1 is a matte one's). `least`: leastFor the rays that share the place.
float3 leaving(Hit h, float3 from, float3 way, float width, float least, uint moment, bool shone, inout Numbers u) {
    const GlintLight c = *(GlintLight*)sky(), seen = glinting();
    const bool measured = seen.fill.w > 0.0;  // the fill is shut out as the build has it (eval/sent_light.cpp, kShut), and else by how near things are
    float3 light = 0.0, part = h.before;
    for (uint step = 0u; step < 64u; ++step) {
        const Met m = metAt(h, from, way, h.far * width, true);
        const Lobe lobe = lobeOf(m.s);
        light += part * ((step == 0u && shone && shines(h.draw) ? float3(0.0) : m.s.emitted * thrown(h.draw, width)) + lampsLeaving(m, lobe, h.draw, min(least, width), moment, u));
        const float matte = dot(lobe.matte, float3(1)), glint = dot(lobe.reflected * lobe.bounces, float3(1));
        if (matte + glint <= 1e-6) break;
        if (step == 0u && measured) light += part * (lobe.matte + lobe.reflected * lobe.bounces) * seen.fill.rgb * kShutFill;
        const float mirrors = glint <= 1e-4 * matte ? 0.0 : matte <= 1e-4 * glint ? 1.0 : clamp(glint / (matte + glint), .1, .9);
        const float2 of = u.next(), a = u.next();
        float3 to, next;
        const bool glossy = of.x < mirrors;
        if (glossy) {
            float density;
            if (!wayOf(mirrorsOf(m.s, m.flat), m.s, a, to, next, density)) break;
            next *= lobe.bounces / mirrors, width = max(width, m.s.width);
        } else {
            const float r = sqrt(a.x), turn = 6.28318531 * a.y;
            to = above(normalize(mul(float3(r * cos(turn), r * sin(turn), sqrt(max(1.0 - a.x, 1e-6))), openFrame(m.s.normal))), m.flat);
            next = lobe.matte / (1.0 - mirrors), width = 1.0;
        }
        next *= 1.0 - m.shut;
        from = m.from, way = to, h = hitOf(from, way, moment, glossy ? m.s.width : .3);
        light += part * next * ((glossy ? skyAlong(seen, way, width, 1.0) * h.through : skyAlong(c, way) * skyThrough(h)) + (measured ? seen.fill.rgb * (step == 0u ? (1.0 - kShutFill) * h.through : 0.0) : c.fill.rgb * h.fill));
        if (h.far >= 1e6) break;
        next *= h.before;
        const float stays = min(max(next.r, max(next.g, next.b)), 1.0);
        if (of.y >= stays) break;
        part *= next / stays;
    }
    return light;
}
