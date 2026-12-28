// Part of lens.slang, for a frame that has something in its air (lens_air.slang): what the air makes of light on its way to a place of the lens.
#include "air.slang"
BodyAt* viewBodies() { return (BodyAt*)refs()->bodies; }
AirShutter* airs() { return (AirShutter*)refs()->air; }
// One over how far off along the view a thing of this disc stands; 0 for what stands at no distance.
float nearOf(float c) { const float near = c / lens()->kr + lens()->focus; return near < 1e-5 * lens()->focus ? 0.0 : near; }

// Of light from one distance: what the air sends before it, how much of the place that has, and as a share of 1 the cover at which it was sent; what is
// left of what lies behind; the light that it shows as it is; and one less that of what lies over all as light over a picture (air.slang's AirSum).
struct AirLaid {
    float3 sent, plain, hides;
    float left, weight, open;
    // Over a thing's straight light, `its.a` how much of it isn't empty, and its colour that no light makes, `drawn.a` how much of it has none.
    // Returns what of the light's luminance is sent by places that something covers in part (Sum's none.y).
    float lay(inout float4 its, inout float4 drawn) {
        const float own = dot(its.rgb, kLuminance), rest = dot(hides, float3(0.2126, 0.7152, 0.0722));
        const float lit = rest * (left * (its.a - drawn.a) + weight), empty = rest * left * (1.0 - its.a);
        its = float4(hides * (left * its.rgb + sent), 1.0 - empty);
        drawn = float4(1.0 - hides * (1.0 - left * drawn.rgb - plain), 1.0 - lit - empty);
        return max(left * own * (1.0 - weight - left), 0.0) + dot(sent, kLuminance) * (1.0 - open);
    }
};
// `px`: of the view; `place`: of the lens and of the shutter, as Lens's `where`.
AirLaid airLaid(float2 px, float4 place, float near) {
    AirHead* air = airMomentAt(airs(), place.z);
    AirLine line;
    line.place = px - float(lens()->margin); line.lens = place.xy;
    const AirSum a = airSum(air, line, near > 0.0 ? 1.0 / near : airDistance(air, 0.0));
    AirLaid o;
    o.sent = a.light + a.adds; o.plain = a.plain; o.hides = a.hides;
    o.left = a.left; o.weight = a.weight; o.open = a.open;
    return o;
}

// What is in the air of a tile of the picture: whether anything; within how few px it changes there, seen through all of the lens; and by how many times
// that a layer spreads or goes, at the most.
struct AirTile { bool there; float fine, spreads; };
AirTile airTileOf(uint2 tile) {
    AirShutter* all = airs();
    AirHead* middle = airMoment(all, all->moments / 2u);
    AirLayer* layer = (AirLayer*)(middle + 1);
    AirRow* row = (AirRow*)(layer + middle->layers);
    AirNeed* needs = airNeeds(all);
    const uint words = airWords(middle);
    uint* bits = airBits(middle) + words * tileIndex(min(tile, tilesOfPicture() - 1u));
    const float2 at = (float2(tile) + 0.5) * float(kTile);
    AirTile o = { false, 1e4, 0.0 };
    [loop] for (uint w = 0; w < words; ++w) [loop] for (uint left = bits[w]; left != 0u; left &= left - 1u) {
        const uint k = 32u * w + firstbitlow(left), kind = layer[k].kind & AIR_KIND;
        o.there = true;
        if (kind == AIR_HAZE) continue;
        const AirNeed need = needs[k];
        float soft = need.soft, disc = 0.0;
        if (kind == AIR_BALL || kind == AIR_HALO) {
            // Where the line of sight comes nearest to its middle, in its own radii; of a halo, whose light falls from a point, that is how soft it is there.
            const AirRow r = row[k];
            const float2 q = at * middle->scale + middle->first;
            const float3 side = r.px * q.x + r.py * q.y, p = r.p + side, d = r.d + side * r.inv;
            const float t = -dot(p, d) / max(dot(d, d), 1e-20);
            disc = abs(lens()->kr * (1.0 / max(r.at + t, 1e-6) - lens()->focus));
            if (kind == AIR_HALO) soft = max(soft, length(p + t * d) * soft / max(layer[k].a, 1e-6) - 0.7072 * float(kTile) - disc - need.way);
        }
        o.fine = min(o.fine, sqrt(soft * soft + disc * disc));
        o.spreads = max(o.spreads, (2.0 * disc + need.way) / soft);
        if (kind == AIR_CONE || kind == AIR_SHAFT || kind == AIR_BODY) o.spreads = max(o.spreads, 4.0);
    }
    return o;
}
