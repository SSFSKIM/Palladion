#pragma once
// The picture at a place of the pixel, and a pixel's from its four, the one copy: what the light, its cover and what shows
// without a look come to on the screen. The including kernel has `float3 toneMap(float3)`, the view transform to linear light.
//
// Light is averaged over the shutter, the picture over the pixel's area (root I4, "The picture at a place of the pixel"). So
// each of the pixel's four 3D samples keeps means of its own over the steps of a run, and the view runs on those.
//
// One place's sums over the instants of a run, or an instant's own values.
struct Parts {
    float4 ow;  // O: what shows there without the view, the background and in-world content; and W: how much the scene covers
    float4 s;   // S: the scene's light; and C: at each instant W times the light's luminance
};
float luminanceOf(float3 light) { return dot(light, float3(0.2126, 0.7152, 0.0722)); }
// An instant's, with its C: the one place that says what C is. The light of surfaces counts by the cover W, in which a shown
// thing before them (a card, an unlit pane) has taken its share and a lit half-opaque one has not. A density sends more
// light than it covers: `stored` is C where the view keeps one (the eighth half of a sample's record), 0 where it doesn't.
Parts placeWith(float4 ow, float3 s, float stored = 0.0) {
    return { ow, float4(s, stored > 0.0 ? stored : ow.w * luminanceOf(s)) };
}
void gather(inout Parts to, Parts p, float share = 1.0) { to.ow += share * p.ow; to.s += share * p.s; }

// The picture there from the sums over `m` instants. `o` is the cover at which the light was sent. Where a thing was there
// for a part of the time and nothing shows behind it, that is the thing's own, and all of the exposure goes through the view
// as before a black wall; before what shows by itself, the thing covers it for its share of the time; k is between the two.
// Where nothing changed o is W, and opacity stays opacity.
float3 placePicture(Parts p, float m) {
    const float3 shown = p.ow.xyz / m;
    const float W = p.ow.w / m, y = luminanceOf(p.s.xyz);
    const float o = y > 0.0 ? saturate(p.s.w / y) : W;
    float3 k = float3(1);
    if (abs(o - W) > 1.0 / 65536.0) k = saturate(shown / max(1.0 - W, 1.0 / 65536.0));
    float3 r = shown;
    // The two covers in turn, the second one seldom, by one copy of the view.
    [loop] for (uint i = 0; i < 2u; ++i) {
        const float3 part = i == 0u ? k * W : (1.0 - k) * o;
        if (any(part > 0.0)) r += part * toneMap(p.s.xyz / (i == 0u ? p.ow.w : o * m));
    }
    return r;
}

// A pixel's places: all as the first unless they are apart.
struct Places {
    Parts at[4];
    bool apart;
};
Places everywhere(Parts p) {
    Places all;
    all.apart = false;
    all.at[0] = p;
    [ForceUnroll] for (uint j = 1; j < 4; ++j) all.at[j] = { float4(0), float4(0) };
    return all;
}
Parts placeAt(Places p, uint j) {
    if (j == 0u || !p.apart) return p.at[0];
    if (j == 1u) return p.at[1];
    if (j == 2u) return p.at[2];
    return p.at[3];
}
void gather(inout Places to, Places p, float share = 1.0) {
    if (p.apart && !to.apart) {
        [ForceUnroll] for (uint j = 1; j < 4; ++j) to.at[j] = to.at[0];
        to.apart = true;
    }
    gather(to.at[0], p.at[0], share);
    if (!to.apart) return;
    [ForceUnroll] for (uint j = 1; j < 4; ++j) {
        if (p.apart) gather(to.at[j], p.at[j], share);
        else gather(to.at[j], p.at[0], share);
    }
}
// Whether two places' light can go through the view as one: it differs by so little that the view is a straight line there.
// Two triangles of one surface mostly are; and where the scene covers neither, what shows is a sum anyway.
bool together(Parts a, Parts b, float m) {
    if (abs(a.ow.w - b.ow.w) > m / 1024.0) return false;
    if (a.ow.w == 0.0 && all(a.s.xyz == 0.0) && all(b.s.xyz == 0.0)) return true;
    return all(abs(a.s.xyz - b.s.xyz) <= max(max(a.s.xyz, b.s.xyz) / 8.0, m / 1024.0)) && all(abs(a.ow.xyz - b.ow.xyz) <= m / 256.0);
}
// The pixel's, `q` being the places' shares: the view once for each different surface among them.
float3 pixelPicture(Places p, float4 q, float m) {
    float3 sum = float3(0);
    uint left = 15u;
    [loop] while (left != 0u) {
        const uint had = left;
        Parts some = p.at[0];
        float share = 1.0;
        left = 0u;
        if (p.apart) {
            const Parts first = placeAt(p, firstbitlow(had));
            some = { float4(0), float4(0) };
            share = 0.0;
            left = had;
            [ForceUnroll] for (uint j = 0; j < 4; ++j)
                if ((had >> j & 1u) != 0u && ((1u << j) == (had & (0u - had)) || together(first, p.at[j], m))) {
                    gather(some, p.at[j], q[j]);
                    share += q[j];
                    left &= ~(1u << j);
                }
            if (had == 15u && left == 0u) share = 1.0;  // but for a rounding
        }
        if (share > 0.0) sum += share * placePicture(some, share * m);
    }
    return sum;
}
