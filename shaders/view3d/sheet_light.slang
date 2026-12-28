// What the light at places on sheets makes of matte paper (sheet.slang's paperRecord): each lamp's as far as it arrives there, by the
// lamps' own functions, and all of the light from all round. For a frame with a shutter, whose kernels of the picture then need to know
// nothing of lamps. The places are light_place.slang's, asked by shadows/placed.slang.
import palladion.gpu.push;
#define VIEW_LIT_THROUGH
struct Shaded { uint pad; };  // a view's, which nothing here has
#include "half16.slang"
#include "lamps_of.slang"
#include "sheet.slang"

struct PaperFrame {
    float4 env;      // a light the same from all sides
    float4 eye[kSheetMoments];  // 0 for the fourth: the way that all is seen along
};                   // and then a Lit for each moment, whose lamps stand where they do then, in the light of one; of its sheets the shares are those of
                     // these places (LitSheets), a node each, or null
struct PaperPush {
    PaperFrame* frame;
    LightPlaces* places;
    uint4* to;
    uint* said;      // zeros: how many places there are, and the room
    uint room;       // places
    uint held;       // of those, for which all of the shares are there
};
[[vk::push_constant]] ConstantBuffer<PaperPush> g;
Lit* paperLit(uint moment) { return (Lit*)(g.frame + 1) + moment; }
uint* nodeShares(uint node) { return paperLit(0u)->sheets.shares[node].cells; }

struct PlaceArrives : IArriving {
    uint place;
    uint2 lamps() { return ~0u; }
    uint number(uint lamp) { return lamp < 8u ? lampPlace(paperLit(0u)->shares.where[lamp >> 2], lamp) : 0u; }
    float2 share(uint lamp) {
        const uint n = number(lamp);
        if (n == 0u) return 1.0;
        uint* shares = nodeShares((n - 1u) / 3u);
        return shares == nullptr ? 1.0 : placeShare(shares, place, (n - 1u) % 3u);
    }
    bool own(out float3 normal) { normal = 0.0; return false; }  // shaded by the normal it was asked by
    Round around(Lit* lit, float up) { return allArrives(up); }
    float3 thrown(Lit* lit) { return 0.0; }  // what clear solids throw is known of the view's surfaces alone
    float4 mirrored(Lit* lit) { return 0.0; }
}

// The way to the eye, on the side of the plane that is lit: over the shutter the eye may go through it.
float3 towardsPlace(float3 normal, float3 way) {
    const float into = dot(normal, way);
    return into >= 1e-3 ? way : normalize(way + normal * (2e-3 - into));
}

[shader("compute")]
[numthreads(64, 1, 1)]
void csPaper(uint3 id : SV_DispatchThreadID) {
    const uint i = id.x + 64u * kPlaceRow * id.y;
    if (i == 0u) g.said[0] = g.places->count, g.said[1] = g.room;
    if (i >= min(min(g.places->count, g.places->room), g.held)) return;
    const LightPlace p = placeList(g.places)[i];
    if (p.whose == kNoPlace) {
        g.to[i] = 0u;
        return;
    }
    const uint of = sheetMoment(p.whose), moment = of < kSheetMoments ? of : kSheetMoments / 2u;
    const float4 eye = g.frame->eye[moment];
    const float3 normal = fromOctahedral(p.normal, 16), toEye = eye.w != 0.0 ? normalize(eye.xyz - p.at) : -eye.xyz;
    PlaceArrives arriving;
    arriving.place = i;
    float3 sent[2];
    [loop] for (uint k = 0; k < 2u; ++k) {  // prepare.cpp's paper: rough, no metal
        const Scattering s = metalRough(float(k), 0.0, 1.0, 0.0, p.at, normal, towardsPlace(normal, toEye), 1.0);
        sent[k] = litLight(paperLit(moment), s, normal, g.frame->env.rgb, 1.0, sheetThing(p.whose), arriving);
    }
    uint edge = 0u;
    for (uint node = 0; node < 8u; ++node) {
        uint* shares = nodeShares(node);
        if (shares == nullptr) continue;
        const uint word = shares[2u * i + 1u];
        for (uint lamp = 0; lamp < 3u; ++lamp) {
            const uint one = edgeOfPlace(word, lamp);
            if (one != 0u && (edge == 0u || one < edge)) edge = one;
        }
    }
    g.to[i] = paperRecord(sent[0], max(sent[1] - sent[0], 0.0), edge | kAnswered);
}
