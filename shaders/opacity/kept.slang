// How much of a surface that a package's shader fades is there, worked out once by place on its triangles, for the many rays that
// ask how much light comes from all round (cpp/render/opacity/kept.h). csPlaces asks the shaders about every place
// (palladion/opacity_asks.slang); csKeep makes a byte of each answer. rays/kept.slang reads them, and says how the places lie.
#include "palladion/opacity_asks.slang"
#include "../rays/kept_places.slang"

struct PlacesPush {
    OpacityAsks* asks;
    uint draw, instance;  // the first of its instances
    uint at;              // its first place
    uint cells, shift, triangles;  // KeptRow's
    uint count, across;   // its places, and threads of a row
    uint moment, pad;
};
[[vk::push_constant]] ConstantBuffer<PlacesPush> gPlaces;

[shader("compute")]
[numthreads(64, 1, 1)]
void csPlaces(uint3 id : SV_DispatchThreadID) {
    const uint i = id.y * gPlaces.across + id.x, cells = gPlaces.cells;
    if (i >= gPlaces.count) return;
    const uint asked = asksOpacity(gPlaces.asks, gPlaces.draw);
    if (asked == 0u) return;
    const uint triangle = i / (cells * cells), copy = triangle / gPlaces.triangles;
    OpacityAsk e;
    e.word = gPlaces.at + i, e.triangle = triangle % gPlaces.triangles << gPlaces.shift, e.corner = middleOf(i % (cells * cells), cells);
    e.instance = gPlaces.instance + copy, e.look = 0u, e.wide = -1.0 / float(cells), e.way = float3(0, 0, 1), e.moment = gPlaces.moment;
    askOpacity(gPlaces.asks, asked, e);
}

struct KeepPush {
    uint* words;  // what each place takes
    uint* to;     // four places a word
    uint count, across;
};
[[vk::push_constant]] ConstantBuffer<KeepPush> gKeep;

[shader("compute")]
[numthreads(64, 1, 1)]
void csKeep(uint3 id : SV_DispatchThreadID) {
    const uint i = id.y * gKeep.across + id.x;
    if (i >= gKeep.count) return;
    uint o = 0u;
    [ForceUnroll] for (uint k = 0; k < 4u; ++k) o |= uint((1.0 - lets(min(gKeep.words[4u * i + k], kTakesAll))) * 255.0 + 0.5) << 8u * k;
    gKeep.to[i] = o;
}
