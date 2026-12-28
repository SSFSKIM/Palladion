// What arrives at a point of a painted surface (palladion.shader's Arriving), for gather_painted.slang, which writes it down for
// the kernels round the authors' code: no package's code knows how a frame keeps its lamps' shares or its light from all round.
// How much arrives is arriving.slang's to say. The includer has SHADED.
#pragma once
#define PAINTED_POINTS
#include "arriving.slang"

Lamp* lampsOf(Lit* lit) { return (Lamp*)(lit->camera + 1); }

// What a white matte surface sends of a lamp, all of it arriving.
float3 matteLight(Lamp lamp, float3 at, float3 normal, PixelOn pixel) {
    Scattering s = (Scattering)0;
    s.position = at, s.normal = s.toEye = normal, s.nv = 1.0, s.diffuse = 1.0, s.width = 1.0;
    Lobe lobe = (Lobe)0;
    lobe.matte = 1.0;
    return lampLight<kLitLamps>(s, lobe, lamp, pixel).diffusePart();
}

// `from`: where the eye sees it, which is not where it is lit, for one that states a place.
Scattering seenFrom(Look d, float3 at, float3 normal, float3 from, Footprint turns) {
    const float3 toEye = SHADED->step[0].camPos.w > 0.5 ? normalize(SHADED->step[0].camPos.xyz - from) : SHADED->step[0].camBack.xyz;
    Scattering s = metalRough(d.base.rgb, d.params.x, d.emission.w, 0.0, at, normal, toEye, specularOf(d));
    s.width = widthInPixel(s.width, turns);
    return s;
}

// All that arrives at surface `s` of pixel `p`, whose shader's point is `at`; `named`: the places of the lamps that its shader
// names among the frame's, kNoLamp for one that gives no light now. What `uses` has no bit of is left 0.
// Those lamps, of which the point has `lamps`, go to `to` at once. Where `spot` is a stated place, all of it but the light from all
// round is that place's, the same at every pixel of a mark: without slopes, but where it moves with the eye.
// Without `Longer` a share is what is kept for the surface, without a slope; `fits` is set where that isn't enough.
// `varied`: of a lamp whose shadow goes past within the shutter its least and greatest share. What is returned is of the least, and it
// takes how much more of all else there is at the greatest.
Arriving arrivingAt<let Longer : bool>(Lit* lit, int2 p, Surface s, MaterialPoint at, LitSpot spot, uint uses, uint named, uint* to, uint lamps, inout Varied varied, inout bool fits) {
    Arriving o = nothingArrives();
    // Of all lamps: 1 is what the strongest alone gives a surface square to it.
    if (spot.stated) at.normalX = at.normalY = 0.0;
    Near near = nearOf(lit);
    near.raw = !Longer && (uses & kAffineShares) != 0u;  // eval::kAffineShares. A moving shadow is always redone with Longer.
    float strongest = 0.0;
    uint2 mine = 0u;   // a bit for each lamp that is named
    float3 sum = 0.0;  // of the light by its luminance, and its slope
    const uint2 forIt = lampsFor(lit, drawOf(SHADED, s.triangle));
    const PixelOn pixel = spot.stated ? pointOn() : pixelOn(lit, at.position, s.flat);
    for (uint k = 0u; k < lit->lamps; ++k) {
        const uint4 which = uint4(named, named >> 8, named >> 16, named >> 24) & 255u;
        if (!hasLamp(forIt, k)) {  // as one that gives no light now
            [ForceUnroll] for (uint j = 0u; j < kMostLamps; ++j)
                if (j < lamps && which[j] == k) writeArrivingLamp(arrivingLamp(to, uses, j), Amount(0.0), 0.0, -spot.normal, -1.0);
            continue;
        }
        const Lamp lamp = spot.lamps(lit)[k];
        const float3 from = spot.from(lamp), way = toLampFrom(lamp, from), light = matteLight(lamp, from, way, pixel);
        const float strong = lightLuminance(light), facing = dot(spot.normal, way);
        const float falls = (uses & kUsesTogether) != 0u ? lightLuminance(matteLight(lamp, from, spot.normal, pixel)) : 0.0;
        strongest = max(strongest, strong);
        const bool named_here = any(which == k);
        if (named_here) mine |= lampBit(k);
        if (!named_here) o.unshaded += light;
        // The varied one is found here for all that reads it below, `together` or not.
        if (!named_here && !(Longer && k == varied.lamp) && (falls <= 0.0 || (uses & kUsesTogether) == 0u)) continue;
        // None of a lamp that sends nothing this way, such as a panel seen from behind: its shares are 1, as of all that is not asked.
        Amount share = strong > 0.0 ? lampShare<Longer>(lit, p, s, spot, near, k, fits) : Amount(0.0);
        const bool varies = Longer && k == varied.lamp;
        if (varies) {  // the mean says how long it gives which; its slope is theirs
            varied.goesFrom(share.value);
            varied.share = share = Amount(varied.low, share.slope);
        }
        if (falls > 0.0) {
            const float2 turns = float2(dot(at.normalX, way), dot(at.normalY, way)) * (facing > 0.0 ? strong : 0.0);
            sum += float3(falls * share.value, falls * share.slope + turns * share.value);
            if (varies) varied.together = Amount(falls, turns) * varied.more();
        }
        if (!named_here) continue;
        [ForceUnroll] for (uint j = 0u; j < kMostLamps; ++j)
            if (j < lamps && which[j] == k) writeArrivingLamp(arrivingLamp(to, uses, j), share, light, way, dot(spot.normal, way));
    }
    [ForceUnroll] for (uint j = 0u; j < kMostLamps; ++j)
        if (j < lamps && (named >> (8u * j) & 255u) == kNoLamp) writeArrivingLamp(arrivingLamp(to, uses, j), Amount(0.0), 0.0, -spot.normal, -1.0);
    const float one = strongest > 0.0 ? 1.0 / strongest : 0.0;
    o.together = Amount(sum.x * one, sum.yz * one), varied.together = varied.together * one;
    if ((uses & kUsesOpen) != 0u) o.open = openness<Longer>(lit, p, s, near, fits);
    if ((uses & kUsesAround) != 0u) o.around = aroundLight(lit, p, s, at.normal);
    if ((uses & (kUsesRest | kUsesHighlight | kUsesShine)) == 0u) return o;
    if ((uses & (kUsesHighlight | kUsesShine)) == 0u && countbits(mine.x) + countbits(mine.y) == lit->lamps) return o;
    const Look d = lookOf(chunkOf(SHADED, s.triangle));
    // As wide in the highlight as the pixel's own normals lie apart (widthInPixel): what is polished and bent holds still.
    const Footprint turns = { at.positionX, at.positionY, at.normalX, at.normalY };
    const Scattering own = seenFrom(d, spot.position, spot.normal, at.position, turns);
    if ((uses & kUsesRest) != 0u) o.rest = restLight(lit, p, s, spot, mine, own, varied);
    if ((uses & kUsesHighlight) != 0u) o.highlight = highlight(lit, p, s, spot, own, varied);
    if ((uses & kUsesShine) != 0u && one > 0.0) {
        const Scattering x = seenFrom(d, spot.position + at.positionX, normalize(spot.normal + at.normalX), at.position + at.positionX, turns),
                         y = seenFrom(d, spot.position + at.positionY, normalize(spot.normal + at.normalY), at.position + at.positionY, turns);
        o.shine = shine<Longer>(lit, p, s, spot, near, own, x, y, varied, fits) * one, varied.shine = varied.shine * one;
    }
    return o;
}

// Which lamp a point of a blurred frame has further records for: the one whose change matters most to it by how bright it is there. The
// others are held at their mean.
// How far a share goes is found by few rays. A slow change is less than one of them, so that a pixel says nothing and the next a
// sixteenth, and the edge of a colour would be torn by it: it is the mean of the surface's sixteen nearest. One that takes much of the
// light is what the pixel itself says, for next to it there may be none.
struct Goes {
    uint2 own, near[16];
    uint on;  // which of `near` are of the same surface
    GoesBy of(uint lamp) {
        GoesBy o = unpackedGoesBy(own, lamp);
        const float much = smoothstep(.25, .5, o.more());
        if (much >= 1.0) return o;
        float3 sum = float3(o.down, o.up, o.turning * o.more());
        [ForceUnroll] for (uint k = 0u; k < 16u; ++k) {
            if ((on >> k & 1u) == 0u) continue;
            const GoesBy v = unpackedGoesBy(near[k], lamp);
            sum += float3(v.down, v.up, v.turning * v.more());
        }
        sum /= float(1u + countbits(on));
        o.turning = lerp(sum.z / max(sum.x + sum.y, 1e-6), o.turning, much);
        o.down = lerp(sum.x, o.down, much), o.up = lerp(sum.y, o.up, much);
        return o;
    }
};
Goes goesAt(ShareChange c, uint2 own, int2 p, int2 last, uint on) {
    Goes o;
    o.own = own, o.on = on;
    [ForceUnroll] for (uint k = 0u; k < 16u; ++k) o.near[k] = c.first.Load(int3(clamp(p + ringAt(ringOf(k >> 3), k & 7u), 0, last), 0));
    return o;
}
Varied variedAt(Lit* lit, ShareChanges* c, int2 p, Surface s, LitSpot spot) {
    Varied o = variesNot();
    if (uint64_t(c) == 0u || spot.stated) return o;
    const uint2 forIt = lampsFor(lit, drawOf(SHADED, s.triangle));
    const PixelOn pixel = pixelOn(lit, spot.position, s.flat);
    float most = 0.0, all = 0.0;
    Near near = nearOf(lit);
    uint on = 0u, read = ~0u;
    Goes goes;
    for (uint k = 0u; k < lit->lamps; ++k) {
        const uint place = sharesPlace(lit, k);
        if (!hasLamp(forIt, k)) continue;
        const Lamp lamp = lampsOf(lit)[k];
        const float falls = lightLuminance(matteLight(lamp, spot.position, spot.normal, pixel));
        all += falls;
        if (place == 0u || falls <= 0.0) continue;
        const uint node = (place - 1u) / 3u;
        if (node >= c->nodes) continue;
        if (node != read) {
            if (!near.found) {
                near.found = true, near.plane = planeOf(lit->camera, p, s);
                uint index[8];
                [ForceUnroll] for (uint r = 0u; r < 2u; ++r) {
                    uint of = ringOn(lit->surfaces, near, p, ringOf(r), index);
                    [ForceUnroll] for (uint j = 0u; j < 8u; ++j) of &= index[j] == kFirstSurface ? ~0u : ~(1u << j);
                    on |= of << (8u * r);
                }
            }
            read = node, goes = goesAt(c->part[node], c->of(node, p, s), p, near.last, on);
        }
        const GoesBy by = goes.of((place - 1u) % 3u);
        if (by.more() * falls <= most) continue;
        most = by.more() * falls;
        o.lamp = k, o.by = by;
    }
    if (most <= .02 * all) o.lamp = kNoLamp;  // less than shows
    return o;
}
// What arrives while the varied lamp gives `at` of the way from its least to its greatest, `low` being what does at the least. Of a
// `turning` one all that goes through its share changes as much from a pixel to the next as it does within the shutter: a step over it
// is then the mean of what it is meanwhile.
Amount goneBy(Amount low, Amount more, float at, bool turning, float2 way) { return Amount(low.value + more.value * at, low.slope + more.slope * at + (turning ? way * more.value : 0.0)); }
Arriving goneBy(Arriving low, Varied v, float at, bool turning, float2 way) {
    Arriving o = low;
    o.together = goneBy(low.together, v.together, at, turning, way), o.shine = goneBy(low.shine, v.shine, at, turning, way);
    o.rest += v.rest * at, o.highlight += v.highlight * at;
    return o;
}
// Within the shutter a lamp gives its least for a while, its greatest for another, and goes evenly from the one to the other between them.
// How long each takes follows from its mean share and `turning`. `light`, which is of the least, is made the first of the three that lasts
// at all; the others lie beside, each a copy of the first's words but for what the varied lamp brings, and what is returned is where the next
// lies, for kNextWord. `named`: as arrivingAt has it.
uint writeWhile(ShareChanges* c, uint* points, uint* first, uint told, inout Arriving light, Varied v, uint named) {
    if (v.lamp == kNoLamp || v.more() <= 0.0) return 0u;
    const float between = min(v.by.turning, 2.0 * min(v.weight, 1.0 - v.weight)), most = v.weight - 0.5 * between, least = 1.0 - v.weight - 0.5 * between;
    const float size = length(v.share.slope);
    const float2 way = size > 1e-6 ? v.share.slope / size : float2(1.0, 0.0);
    const Arriving low = light;
    float all = 0.0;
    uint next = 0u, last = 0u;
    [ForceUnroll] for (uint k = 0u; k < 3u; ++k) {
        const float lasts = k == 0u ? least : k == 1u ? between : most;
        if (lasts < 1.0 / 128.0) continue;
        const Arriving now = goneBy(low, v, 0.5 * float(k), k == 1u, way);
        const Amount share = goneBy(v.share, Amount(v.more()), 0.5 * float(k), k == 1u, way);
        uint* to = first;
        if (all > 0.0) {
            uint place;
            InterlockedAdd(c->taken[0], 1u, place);
            all += lasts;
            if (place >= c->furtherRoom) continue;  // the frame is drawn again, with room for all that ask, so every one is counted
            const uint word = c->further + place * kFurtherStride;
            to = points + (word + 1u);
            points[word] = asuint(lasts / all);
            writeArriving(to, told, now, 0u);
            uint* mine = arrivingLamp(to, told, 0u);
            uint* its = arrivingLamp(first, told, 0u);
            for (uint j = 0u; j < 4u * (told >> 8 & 15u); ++j) mine[j] = its[j];
            if (last != 0u) points[last + 1u + kNextWord] = word;
            else next = word;
            last = word;
        } else {
            light = now, all = lasts;
        }
        [ForceUnroll] for (uint j = 0u; j < kMostLamps; ++j)
            if (j < (told >> 8 & 15u) && (named >> (8u * j) & 255u) == v.lamp) writeArrivingShare(arrivingLamp(to, told, j), share);
    }
    return next;
}
