//! targets spirv
// What is round the paths of a node of engine.light_sum (traced.slang): which places of eight by eight pixels get its samples, and by
// how much the picture may be off once it has them (traced_state.slang).
//
// By how much: the mean over a pixel's samples has a spread that the samples themselves tell, and what the picture shows of it is a
// step of codes, found by showing the pixel that much brighter and that much darker, through its look; where some of its samples are
// glints, for these and the others apart, and beside that how many of them are glints is chance. A place's number is the
// root of the mean square over its pixels, so that a pixel's few samples are judged with its neighbours'. Samples that lie evenly
// (even_numbers.slang) are off by less than as many at random: kEven of it.
//
// Which places: those that are furthest off, each as many as bring it down to one level, the same for all. The level is as low as a
// node's samples reach. So a sum's places come to be equally good, and what is still in the dark or behind glass gets what a lit
// wall no longer needs. No place at once more than it had, since what tells how much it needs is a guess as well; and one gets at
// least a quarter of what each of those round it does (kRound), which may have met what it has not yet.
//
//   csBegin    the sum before, as this node's; and the list of places that get samples
//   csGroups   how large the dispatches of the paths are
//   csMeasure  the pieces of a place that has some, added to it; and by how much each is off now
//   csRound    what it goes by, with those round it; how many places are how far off
//   csLevel    the sum's numbers, and the level for the node after this one
//
// The list's order is the card's and changes no byte: a place's samples hang on nothing but its own number, and are added in their order.
import palladion.gpu.push;
#include "palladion/looks.slang"
#include "common/palladion/even_numbers.slang"
#include "view3d/traced_state.slang"

struct Sums {
    Lights* light;
    [MayBeNull] Quarters* shown;       // null: beside light there is only the background
    float2* squares;
    Patch* places;
    State* state;
    [MayBeNull] Lights* beforeLight; // null, and all of these: there is no sum before
    [MayBeNull] Quarters* beforeShown;
    [MayBeNull] float2* beforeSquares;
    [MayBeNull] Patch* beforePlaces;
    [MayBeNull] State* beforeState;
    Pieces* inPieces;      // of each place; after them the list
    float2* pieces;        // what is summed in pieces
    Work* work;
    uint budget;           // how many samples a node makes of all pixels, about
    uint size;             // width | height << 16
    uint look;             // palladion.schema.Look | samples a pixel, where there is no sum before << 8 | samples of a piece << 16 | kInRounds
    float red, green, blue;  // the background, display-linear
};
[[vk::push_constant]] ConstantBuffer<Sums> g;
static const uint kInRounds = 1u << 31;  // paths are followed in waves, so many places at once (traced.slang, ASKS)
uint piece() { return g.look >> 16 & 255u; }

uint2 size() { return uint2(g.size & 0xffffu, g.size >> 16); }
uint2 across() { return (size() + 7u) / 8u; }

// By how much one place's samples are more, to come down to `level`: a multiple of four, one for each quarter of a pixel. Every place
// comes to kFewest, however little it seems to be off: light that its samples haven't met is in no spread of theirs.
static const uint kFewest = 8u;
uint wanted(Patch p, float level) {
    if (p.samples != 0u) return min(p.samples, piece());
    const uint least = p.samples < kFewest ? kFewest - p.samples : 0u;
    if (!(p.round > level)) return least;
    const float by = p.round / level;
    return max(least, clamp((uint(float(p.samples) * min(by * by - 1.0, 1.0)) + 3u) / 4u * 4u, 4u, max(p.samples, 4u)));
}
[shader("compute")]
[numthreads(8, 8, 1)]
void csBegin(uint3 id : SV_DispatchThreadID, uint3 group : SV_GroupID, uint index : SV_GroupIndex) {
    const uint at = group.y * across().x + group.x;
    if (index == 0u) {
        Patch place = { 0.0, 0.0, 0u };
        if (g.beforePlaces != nullptr) place = g.beforePlaces[at];
        More more = { at, place.samples, g.beforePlaces != nullptr ? wanted(place, g.beforeState->level) : g.look >> 8 & 255u, 0u };
        Pieces in = { 0u, 0u };
        if (more.count > piece()) {
            in.count = (more.count + piece() - 1u) / piece();
            InterlockedAdd(g.work->pieces, in.count, in.first);
            if (in.first + in.count > kPieces) in.count = 0u, more.count = 0u;  // never: the level asks for no more than there is room for
        }
        g.inPieces[at] = in;
        place.samples += more.count;
        g.places[at] = place;
        More* list = (More*)(g.inPieces + across().x * across().y);
        if (more.count != 0u) {
            uint to;
            InterlockedAdd(g.work->count, max(in.count, 1u), to);
            const uint last = more.first + more.count;
            if (in.count == 0u) list[to] = more;
            else
                for (uint k = 0u; k < in.count; ++k) {
                    more.count = min(piece(), last - more.first), more.piece = in.first + k + 1u;
                    list[to + k] = more;
                    more.first += piece();
                }
        }
    }
    if (any(id.xy >= size())) return;
    const uint here = id.y * size().x + id.x;
    if (g.beforeLight != nullptr) g.light[here] = g.beforeLight[here], g.squares[here] = g.beforeSquares[here];
    else g.light[here] = {}, g.squares[here] = 0.0;
    if (g.shown != nullptr) {
        if (g.beforeShown != nullptr) g.shown[here] = g.beforeShown[here];
        else g.shown[here] = {};
    }
}

[shader("compute")]
[numthreads(1, 1, 1)]
void csGroups() {
    Work* w = g.work;
    const bool rounds = (g.look & kInRounds) != 0u;
    for (uint k = 0u; k < (rounds ? kRounds : kDispatches); ++k) {
        const uint groups = rounds ? min(max(w->count, kRoundOf * k) - kRoundOf * k, kRoundOf) : w->count / kDispatches + (k < w->count % kDispatches ? 1u : 0u);
        w->groups[k] = uint4(groups < kGroupsAcross ? groups : kGroupsAcross, (groups + kGroupsAcross - 1u) / kGroupsAcross, groups != 0u ? 1u : 0u, 0u);
    }
}

static const float kEven = 0.9;  // it was 0.78 to 0.84 in two scenes and 0.97 to 0.99 in a third, held against 20 to 200 thousand samples a pixel
static const float kRound = 0.5;

float encoded(float light) {
    const float l = saturate(light);
    return l <= 0.0031308 ? 12.92 * l : 1.055 * pow(l, 1.0 / 2.4) - 0.055;
}
// How bright the display shows it.
float seen(float3 light, float3 shown) {
    const float3 of = (g.look & 255u) == 1u ? vividLook(light, 1.0) : (g.look & 255u) == 2u ? softLook(light, 1.0) : filmLook(light, 1.0, false);  // palladion.schema.Look
    return encoded(dot(of + shown, float3(0.2126, 0.7152, 0.0722)));
}
// How bright the mean of so many samples is shown, of whose brightness `square` is the sum of the squares, and by how much that may be off, in codes of 255.
float2 stepOf(float3 light, float3 shown, float n, float square) {
    const float all = brightness(light, shown), o = 255.0 * seen(light / n, shown / n);
    if (!(all > 0.0)) return float2(o, 0.0);
    const float by = n > 1.0 ? sqrt(max(square - all * all / n, 0.0) / (n - 1.0) * n) / all : 1.0;  // of the sum
    if (!(by > 1e-5)) return float2(o, 0.0);
    return float2(o, 127.5 * (seen(light * ((1.0 + by) / n), shown * ((1.0 + by) / n)) - seen(light * (max(1.0 - by, 0.0) / n), shown * (max(1.0 - by, 0.0) / n))));
}
groupshared float gOff[64];
[shader("compute")]
[numthreads(8, 8, 1)]
void csMeasure(uint3 id : SV_DispatchThreadID, uint3 group : SV_GroupID, uint index : SV_GroupIndex) {
    const uint at = group.y * across().x + group.x, samples = g.places[at].samples;
    const Pieces in = g.inPieces[at];
    gOff[index] = 0.0;
    if (all(id.xy < size()) && samples > 1u) {
        const uint here = id.y * size().x + id.x;
        for (uint k = 0u; k < in.count; ++k) {
            const uint from = (in.first + k) * 64u + index;
            [ForceUnroll] for (uint q = 0u; q < 4u; ++q) {
                g.light[here].of[q] += pieceLight(g.pieces)[from].of[q], g.light[here].glints[q] += pieceLight(g.pieces)[from].glints[q];
                if (g.shown != nullptr) g.shown[here].of[q] += pieceShown(g.pieces)[from].of[q];
            }
            g.squares[here] += g.pieces[from];
        }
        float4 light = 0.0;
        float3 shown = 0.0;
        [ForceUnroll] for (uint q = 0u; q < 4u; ++q) {
            light += g.light[here].of[q];
            if (g.shown != nullptr) shown += g.shown[here].of[q].rgb;
        }
        const float n = float(samples);
        if (g.shown == nullptr) shown = float3(g.red, g.green, g.blue) * max(n - light.a, 0.0);
        float2 glints = 0.0;
        [ForceUnroll] for (uint q = 0u; q < 4u; ++q) glints += g.light[here].glints[q];
        const float others = n - glints.y, all = lightLuminance(light.rgb), square = g.squares[here].y;
        if (!(glints.y > 0.0) || !(others > 0.0) || !(all > 0.0)) {
            const float2 off = stepOf(light.rgb, shown, n, g.squares[here].x);
            gOff[index] = kEven * kEven * off.y * off.y;
        } else {
            const float share = glints.y / n;
            const float2 high = stepOf(light.rgb * (glints.x / all), 0.0, glints.y, square), low = stepOf(light.rgb * (max(all - glints.x, 0.0) / all), shown, others, max(g.squares[here].x - square, 0.0));
            const float between = high.x - low.x, off = share * high.y, beside = (1.0 - share) * low.y;
            gOff[index] = kEven * kEven * (off * off + beside * beside + between * between * share * (1.0 - share) / n);
        }
    }
    GroupMemoryBarrierWithGroupSync();
    if (index != 0u) return;
    float all = 0.0;
    for (uint k = 0u; k < 64u; ++k) all += gOff[k];
    const uint2 end = min(group.xy * 8u + 8u, size()) - group.xy * 8u;
    g.places[at].off = sqrt(all / float(end.x * end.y));
}

[shader("compute")]
[numthreads(64, 1, 1)]
void csRound(uint3 id : SV_DispatchThreadID) {
    const uint2 places = across();
    const uint at = id.x;
    if (at >= places.x * places.y) return;
    const int2 here = int2(at % places.x, at / places.x);
    float most = 0.0;
    for (int y = max(here.y - 1, 0); y <= min(here.y + 1, int(places.y) - 1); ++y)
        for (int x = max(here.x - 1, 0); x <= min(here.x + 1, int(places.x) - 1); ++x) most = max(most, g.places[y * places.x + x].off);
    const float off = g.places[at].off;
    // A thousandth apart at most, or places that are all equally far off could only get samples all at once, or none.
    g.places[at].round = max(off, kRound * most) * (1.0 + unitOf(scatterBits(at)) / 1024.0);
    if (off > 1.0 / 32.0) InterlockedAdd(g.work->off[binOf(off)], 1u);
    const uint2 end = min(uint2(here) * 8u + 8u, size()) - uint2(here) * 8u;
    const uint all = g.places[at].samples * end.x * end.y;
    InterlockedAdd(g.work->samples[0], all & 4095u), InterlockedAdd(g.work->samples[1], all >> 12);
}

// The lowest level that a node's samples reach, to the last bit of it: places that are nearly equally far off need many samples for
// a small step down, and a level that asks for more than was meant would keep a card busy for seconds. Each thread counts a row of places.
static const uint kCounting = 256u;
groupshared uint gNeeds[kCounting];
[shader("compute")]
[numthreads(kCounting, 1, 1)]
void csLevel(uint index : SV_GroupIndex) {
    const uint parts = g.beforeState != nullptr ? g.beforeState->parts : 0u, places = across().x * across().y;
    for (uint k = index; k < parts; k += kCounting) ((After*)(g.state + 1))[k] = ((After*)(g.beforeState + 1))[k];
    uint low = asuint(1.0 / 32.0), high = asuint(4096.0);  // as whole numbers they are in the same order
    while (high - low > 1u) {
        const uint middle = (low + high) / 2u;
        uint needs = 0u;
        for (uint k = index; k < places; k += kCounting) needs = min(needs + wanted(g.places[k], asfloat(middle)), 1u << 22);
        gNeeds[index] = needs;
        GroupMemoryBarrierWithGroupSync();
        for (uint step = 1u; step < kCounting; step *= 2u) {
            if (index % (2u * step) == 0u) gNeeds[index] = min(gNeeds[index] + gNeeds[index + step], 1u << 22);
            GroupMemoryBarrierWithGroupSync();
        }
        const uint all = gNeeds[0];
        GroupMemoryBarrierWithGroupSync();
        if (all > g.budget / 64u) low = middle;
        else high = middle;
    }
    if (index != 0u) return;
    State o = {};
    float squares = 0.0;
    for (uint k = 0u; k < kBins; ++k) o.places += g.work->off[k], squares += float(g.work->off[k]) * binTop(k) * binTop(k) * exp2(-1.0 / float(kBinsEach));
    if (o.places != 0u) {
        o.whole = sqrt(squares / float(o.places));
        uint bin = kBins - 1u;
        for (uint past = g.work->off[bin]; past <= o.places / 1000u; past += g.work->off[bin]) --bin;
        o.worst = binTop(bin);
    }
    o.level = asfloat(high);
    o.samples = (float(g.work->samples[0]) + 4096.0 * float(g.work->samples[1])) / (float(size().x) * float(size().y));
    o.parts = parts + 1u, o.pad[0] = size().x, o.pad[1] = size().y;
    *g.state = o;
    ((After*)(g.state + 1))[parts] = { o.worst, o.samples };
}
