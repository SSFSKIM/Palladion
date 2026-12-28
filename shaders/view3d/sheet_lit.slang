// The light of a card that stands in the scene's light, where the view reads its picture: the drawing is matte paper of its colours,
// lit by the lamps' own functions, each lamp as far as it arrives there (sheet.slang), and by all of the light from all round.
#pragma once
#include "lamps_of.slang"
#include "sheet.slang"

struct SheetArrives : IArriving {
    LitSheets of;
    uint2 where;  // LampShares::where
    SheetSpot spot;
    bool asked;
    uint2 lamps() { return ~0u; }
    float2 share(uint lamp) {
        const uint place = asked && lamp < 8u ? lampPlace(where[lamp >> 2], lamp) : 0u;
        if (place == 0u) return 1.0;
        const uint node = (place - 1u) / 3u;
        return spot.share(of.shares[node].cells, of.shares[node].pixels, (place - 1u) % 3u);
    }
    bool own(out float3 normal) { normal = 0.0; return false; }  // shaded by the normal it was asked by
    Round around(Lit* lit, float up) { return allArrives(up); }
    float3 thrown(Lit* lit) { return 0.0; }  // what clear solids throw is known of the view's surfaces alone
    float4 mirrored(Lit* lit) { return 0.0; }
}
Sheet sheetOf(Lit* lit, uint card) { return ((Sheet*)lit->sheets.sheets)[card]; }
// `shown`: what the card's picture has there, display-linear light times alpha. Light that was added beyond the alpha is taken for
// colour of the paper too: it has no other light than the scene's.
float4 sheetLight(Sheet sheet, uint draw, uint2 p, float4 shown) {
    const float much = max(shown.a, max(shown.r, max(shown.g, shown.b)));
    if (!(much > 0.0)) return 0.0;
    Lit* lit = litOf(gRes.shaded);
    const Look d = cardOf(draw).look;
    float3 at, way;
    float depth;
    if (!sheetPoint(*lit->camera, sheet, float2(p) + .5, at, way, depth)) return float4(0.0, 0.0, 0.0, shown.a);
    const float3 toEye = -normalize(way), n = dot(way, sheet.normal) > 0.0 ? -sheet.normal : sheet.normal;
    const Scattering s = metalRough(toLight(shown.rgb / much), d.params.x, d.emission.w, d.emission.rgb, at, n, toEye, specularOf(d));
    SheetArrives arriving = {};
    arriving.of = lit->sheets, arriving.where = uint2(lit->shares.where[0], lit->shares.where[1]);
    arriving.asked = arriving.of.pixels != 0u;
    if (arriving.asked) arriving.spot = sheetSpot(sheet, (LightPlaces*)arriving.of.pixels, p);
    if (arriving.spot.own && arriving.spot.place.x >= arriving.of.room) arriving.asked = false;  // the frame is drawn again
    const float3 light = litLight(lit, s, n, gScene.step[0].env.rgb, 1.0 - d.params.z, draw, arriving);
    return float4(select(light >= 0.0, min(light * much, 65024.0), float3(0.0)), shown.a);
}
