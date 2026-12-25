// What arrives at a point of a painted surface (palladion.shader's Arriving), for gather_painted.slang, which writes it down for
// the kernels round the authors' code: no package's code knows how a frame keeps its lamps' shares or its light from all round.
// How much arrives is arriving.slang's to say. The includer has SHADED.
#pragma once
#define PAINTED_POINTS
#include "arriving.slang"

static const uint kUsesTogether = 1u << 16, kUsesOpen = 1u << 17, kUsesAround = 1u << 18, kUsesRest = 1u << 19, kUsesHighlight = 1u << 20, kUsesUnshaded = 1u << 21, kUsesShine = 1u << 22;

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
    Scattering s = metalRough(d.base.rgb, d.params.x, d.emission.w, 0.0, at, normal, toEye);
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
    float strongest = 0.0;
    uint mine = 0u;    // a bit for each lamp that is named
    float3 sum = 0.0;  // of the light by its luminance, and its slope
    const uint2 forIt = lampsFor(lit, drawOf(SHADED, s.triangle));
    const PixelOn pixel = pixelOn(lit, at.position, s.flat);
    for (uint k = 0u; k < lit->lamps; ++k) {
        const uint4 which = uint4(named, named >> 8, named >> 16, named >> 24) & 255u;
        if (!hasLamp(forIt, k)) {  // as one that gives no light now
            [ForceUnroll] for (uint j = 0u; j < kMostLamps; ++j)
                if (j < lamps && which[j] == k) writeArrivingLamp(to, j, Amount(0.0), 0.0, -spot.normal, -1.0);
            continue;
        }
        const Lamp lamp = lampsOf(lit)[k];
        const float3 from = spot.from(lamp), way = toLampFrom(lamp, from), light = matteLight(lamp, from, way, pixel);
        const float strong = lightLuminance(light), facing = dot(spot.normal, way), falls = lightLuminance(matteLight(lamp, from, spot.normal, pixel));
        strongest = max(strongest, strong);
        const bool named_here = any(which == k);
        mine |= named_here ? 1u << k : 0u;
        if (!named_here) o.unshaded += light;
        if (!named_here && (falls <= 0.0 || (uses & kUsesTogether) == 0u)) continue;
        // None of a lamp that sends nothing this way, such as a panel seen from behind: its shares are 1, as of all that is not asked.
        Amount share = strong > 0.0 ? lampShare<Longer>(lit, p, s, spot, near, k, fits) : Amount(0.0);
        const bool varies = Longer && k == varied.lamp;
        if (varies) {  // the mean says how long it gives which; its slope is theirs
            varied.weight = saturate((share.value - varied.low) / varied.more());
            if (varied.weight < 1.0 / 512.0) varied.high = varied.low;
            if (varied.weight > 511.0 / 512.0) varied.low = varied.high;
            varied.share = share = Amount(varied.low, share.slope);
        }
        if (falls > 0.0) {
            const float2 turns = float2(dot(at.normalX, way), dot(at.normalY, way)) * (facing > 0.0 ? strong : 0.0);
            sum += float3(falls * share.value, falls * share.slope + turns * share.value);
            if (varies) varied.together = Amount(falls, turns) * varied.more();
        }
        if (!named_here) continue;
        [ForceUnroll] for (uint j = 0u; j < kMostLamps; ++j)
            if (j < lamps && which[j] == k) writeArrivingLamp(to, j, share, light, way, dot(spot.normal, way));
    }
    [ForceUnroll] for (uint j = 0u; j < kMostLamps; ++j)
        if (j < lamps && (named >> (8u * j) & 255u) == kNoLamp) writeArrivingLamp(to, j, Amount(0.0), 0.0, -spot.normal, -1.0);
    const float one = strongest > 0.0 ? 1.0 / strongest : 0.0;
    o.together = Amount(sum.x * one, sum.yz * one), varied.together = varied.together * one;
    if ((uses & kUsesOpen) != 0u) o.open = openness<Longer>(lit, p, s, near, fits);
    if ((uses & kUsesAround) != 0u) o.around = aroundLight(lit, p, s, at.normal);
    if ((uses & (kUsesRest | kUsesHighlight | kUsesShine)) == 0u) return o;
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

// Which lamp a point of a blurred frame has its second record for: the one whose change matters most to it by how bright it is there. The
// others are held at their mean.
Varied variedAt(Lit* lit, ShareChanges* c, int2 p, Surface s, LitSpot spot) {
    Varied o = variesNot();
    if (uint64_t(c) == 0u || spot.stated) return o;
    const uint2 forIt = lampsFor(lit, drawOf(SHADED, s.triangle));
    const PixelOn pixel = pixelOn(lit, spot.position, s.flat);
    float most = 0.0, all = 0.0;
    for (uint k = 0u; k < lit->lamps; ++k) {
        const uint place = sharesPlace(lit, k);
        if (!hasLamp(forIt, k)) continue;
        const Lamp lamp = lampsOf(lit)[k];
        const float falls = lightLuminance(matteLight(lamp, spot.position, spot.normal, pixel));
        all += falls;
        if (place == 0u || falls <= 0.0) continue;
        const uint node = (place - 1u) / 3u;
        if (node >= c->nodes) continue;
        const float2 share = float2(c->of(node, p, s) >> (10u * ((place - 1u) % 3u)) & 1023u) * (1.0 / 1023.0);
        if ((share.y - share.x) * falls <= most) continue;
        most = (share.y - share.x) * falls;
        o.lamp = k, o.low = share.x, o.high = share.y;
    }
    if (most <= .02 * all) o.lamp = kNoLamp;  // less than shows
    return o;
}
// The second record of what arrives, beside the first one's words, of which it is a copy but for what the varied lamp brings: where it
// lies, for the first's kSecondWord. `named`: as arrivingAt has it.
uint writeSecond(ShareChanges* c, uint* points, uint* first, Arriving at, Varied v, uint named, uint lamps) {
    if (v.lamp == kNoLamp || v.more() <= 0.0) return 0u;
    uint place;
    InterlockedAdd(c->taken[0], 1u, place);
    if (place >= c->secondRoom) return 0u;  // the frame is drawn again
    const uint word = c->seconds + place * kSecondStride;
    uint* to = points + word;
    to[0] = asuint(v.weight);
    at.together = at.together + v.together, at.shine = at.shine + v.shine, at.rest += v.rest, at.highlight += v.highlight;
    writeArriving(to + 1u, at, 0u);
    for (uint j = 0u; j < lamps; ++j) {
        [ForceUnroll] for (uint k = 0u; k < 4u; ++k) to[1u + kArrivingWords + 4u * j + k] = first[kArrivingWords + 4u * j + k];
        if ((named >> (8u * j) & 255u) == v.lamp) writeArrivingShare(to + 1u, j, Amount(v.high, v.share.slope));
    }
    return word;
}
