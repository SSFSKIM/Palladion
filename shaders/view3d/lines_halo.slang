// The light round lines that glow, on grids of ever wider cells (engine.lines.halo, cpp's lines_halo.cpp).
//
// What a glow looks like is 2D's: two blurred pictures of the line, added to it (python's mobject/effects.py, GLOWS), here as light that shows the same on black.
// The light of a straight line falls as two Gaussians do, four times as wide the one as the other, whose shares go by how bright it is, and of what is brighter than
// white as three; each goes to the grid on which it is between 1.25 and 2.5 cells wide, narrower by what is made of it after that: csSplats sets a piece up for it,
// vsSplat and fsSplat add to the grid all that it sends while it goes by, csBlur blurs all grids alike, and csGather puts the wider ones into the finest. A piece is
// there whether anything stands before it or not: of that the grid only says how near it is and where, and who reads it asks at each pixel what stands there.
//
// Sums of floats go by their order, and one frame is to be the same however often it is drawn: so the splats lie in the order of their points. csSplats runs twice,
// first to count each point's, of which csCounted and csBegins make where they begin.
import palladion.gpu.push;
#include "lines_piece.slang"
#include "lines_halo.h.slang"
#include "palladion/light_colour.slang"
static const uint kLevels = 7u;
struct HaloLevel {  // cpp's lines_halo.cpp
    float2 from;     // where its first cell begins, px of the picture
    float cell;      // px
    float blur;      // the deviation of its blur, cells
    uint2 at, size;  // its cells in the picture that has them all
};
struct HaloGrid {
    HaloLevel of[kLevels];
    uint levels, shown, room, pad;  // how many splats have room
    float focal, pad1;
    float2 perCell;  // one over how many that picture has
};
struct HaloArgs { uint vertices, splats, first, firstSplat; };
// One Gaussian of a piece, for as long as it goes straight on.
struct HaloSplat {
    float4 ends;   // px, half-way
    float4 goes;   // and how far either of them goes
    float4 a, b;   // at either end: its light, so that all of it over its area is that; and up to which nearness a thing leaves half of it to be seen
    float2 soft;   // and over how much more or less that goes
    float spread;  // its deviation, cells
    float level;
};
struct Push {
    LinesHead* head;
    HaloGrid* grid;
    [MayBeNullIn("csSplats")] HaloSplat* splats;  // it counts without them
    HaloArgs* args;
    uint* begins;     // of each block of points where its splats begin, and behind those of each point, in its block; first how many each has
    uint along, pad;  // csBlur: 0 across the picture, 1 down; csSplats: 1 to write what it counted before
    DescriptorHandle<RWTexture2D<float4>> light, where;            // written
    DescriptorHandle<Texture2D<float4>> fromLight, fromWhere;
    DescriptorHandle<SamplerState> between;
};
[[vk::push_constant]] ConstantBuffer<Push> g;

float3 decoded(float3 c) { return select(c <= 0.04045, c / 12.92, pow((max(c, 0.04045) + 0.055) / 1.055, 2.4)); }  // and above white by the same law on
float3 encoded(float3 c) { return select(c <= 0.0031308, 12.92 * c, 1.055 * pow(max(c, 0.0031308), 1.0 / 2.4) - 0.055); }
// The two pictures of 2D's glow: how wide, of its size, and how bright.
static const float kNarrow = 0.25, kNarrowBright = 1.575, kWideBright = 2.415;
static const float kRoot8 = 2.8284271, kRootPi2 = 2.5066283;
static const float kRead = 1.0 / 3.0;   // the variance that a cubic read adds, cells
static const float kSharp = 0.36;       // that of a splat which is as narrow as its grid has them, cells
static const float kWhole = 1.5625;     // and of what comes out of it
static const float kReach = 3.3;        // deviations of a splat that are drawn
static const float kStill = 0.7;      // cells: what goes no farther is drawn as if it stood

// Its colour between its two rows as they are written, and its opacity.
float4 shownAt(Piece i, float share) {
    float4 c = lerp(i.ca, i.cb, share);
    if ((i.flags & LINE_ENCODED) != 0u) c.rgb = decoded(saturate(c.rgb));
    else if ((i.flags & LINE_ALPHA) != 0u) c.rgb = c.a > 0.0 ? lerp(i.ca.rgb * i.ca.a, i.cb.rgb * i.cb.a, share) / c.a : i.ca.rgb;
    c.rgb *= lerp(i.light.x, i.light.y, share);
    return c * i.tint;
}
// The light of a glow in the middle of its line, and how much of that the Gaussians have that are four times and twice as wide as the narrowest: decoded, what is dim
// falls off sooner than what is bright.
struct Round {
    float3 light, wide, half_;  // by the channels that a picture has, for which the shares hold
    float3 whites;  // how many times white it is
    float most;     // how bright its brightest channel is, encoded
};
// Where a glow is brighter than white it shows as white, at every moment: what goes by leaves no more than that behind it. So much is left then of what the two
// narrower Gaussians send, of a line's that goes by at its side, or of a dot's.
float3 whiteOf(Round o, float straight) {
    const float3 low = 1.0 - o.wide - o.half_, sent = straight * (low + 2.0 * o.half_) + (1.0 - straight) * (low + 4.0 * o.half_);
    float3 lost = float3(0.0);
    static const uint many = 20u;
    [loop] for (uint k = 0; k < many; ++k) {
        const float x = (float(k) + 0.5) * (8.0 / float(many)), y = -0.5 * x * x;
        lost += max(o.whites * (low * exp(y) + o.half_ * exp(y / 4.0) + o.wide * exp(y / 16.0)) - 1.0, 0.0) * lerp(x, 2.0 / kRootPi2, straight) * (8.0 / float(many));
    }
    return max(1.0 - lost / max(sent * o.whites, 1e-6), 0.02);
}
// `size` px far, of a line so wide and so long. `straight`: 1 for a long line, 0 for a dot.
Round glowOf(LineDraw d, float4 c, float size, float width, float long, float straight) {
    if (d.glows == 2u) c.rgb = float3(d.glow[0], d.glow[1], d.glow[2]);
    const float across = width * lerp(0.8862, 1.0, saturate(long / max(width, 1e-6))), along = long + 0.8862 * width;  // a round end as a square of its area
    const float2 s = kRoot8 * size * float2(kNarrow, 1.0);
    const float much = d.glow[3] * c.a * (kNarrowBright * erfOf(across / s.x) * erfOf(along / s.x) + kWideBright * erfOf(across / s.y) * erfOf(along / s.y));
    const float most = max(max(max(c.r, c.g), c.b), 1.0);
    const float3 e = min(much * encoded(max(c.rgb, 0.0) / most), 12.0), light = most * decoded(e), over = straight * saturate((e - 0.8) / 1.554);
    // Within .04 of an encoded value of 2D's, as far as four times white; up to white within .02.
    Round o;
    o.whites = light / most;
    o.light = light;
    o.wide = lerp(0.0034 + 0.3612 / (1.0 + pow(e / 0.0819, 1.4415)), 0.0302 + 0.5958 / (1.0 + pow(e / 0.0740, 1.1586)), straight) * (1.0 - 0.0847 * over);
    o.half_ = 0.0704 * over, o.most = max(max(e.r, e.g), e.b);
    return o;
}
// Where the piece's ends are at a time.
float4 endsAt(Stand s, float t) {
    return t < 0.5 ? lerp(float4(s.B0, s.C0), float4(s.Bm, s.Cm), 2.0 * t) : lerp(float4(s.Bm, s.Cm), float4(s.B1, s.C1), 2.0 * t - 1.0);
}

// How a piece stands along its line, at the opening and at the close: how far along that its first row is, how long all of the line is, and how long the piece. (Its
// `ends` say the first of the line's own place on the row's cross-section, along which that slides.) A line that turns gets shorter and longer again on the way, all
// of it as this piece does: `own`, how long that is then.
struct Along {
    float2 begins, whole, own;
    float2 at(float time, float own_) {
        const float evenly = lerp(own.x, own.y, time);
        return float2(lerp(begins.x, begins.y, time), lerp(whole.x, whole.y, time)) * (evenly > 1e-3 && own_ < 65536.0 ? clamp(own_ / evenly, 0.25, 4.0) : 1.0);
    }
};
// Of a part of the piece, what lies so many px within its line's ends; of a short line less.
float pulledIn(float whole, float within) { return min(within, 0.45 * whole); }
float2 keptAt(Along l, float2 part, float own, float within, float time) {
    if (!(within > 0.0) || !(own > 0.0)) return part;
    // A piece counts for no more of its line than that (pieceLength).
    const float2 at = l.at(time, own);
    const float pulled = pulledIn(at.y, within), after = at.y - at.x - min(own, 65536.0);
    return float2(max(part.x, (pulled - at.x) / own), min(part.y, 1.0 + (after - pulled) / own));
}
// Point k's, from the n-th on where they are written; returns how far they go.
uint splatsOf(uint k, uint n) {
    LinesHead* h = g.head;
    HaloGrid* grid = g.grid;
    Piece i;
    Stand s;
    if (!pieceOf(h, 0u, grid->shown, k, i, s)) return n;
    const LinePoint first = linePoints(h)[s.b];
    const LineDraw d = lineDraw(h, lineSlid(h)[s.b]);
    if (d.glows == 0u) return n;
    const bool deep = h->perspective != 0u, space = (d.flags & LINE_SPACE) != 0u;
    const float unitB = first.unit, unitC = linePoints(h)[s.c].unit;
    const float pieces = float(max(first.last - first.first + (lineRound(lineSlid(h)[s.b]) ? 1u : 0u), 1u));  // of its line
    // One that goes into the depth is cut where it grows: its light is as wide as it is near. And one that is wider or brighter at one end: how bright it glows
    // goes by both together, and not evenly.
    const float grows = max(i.z.x, i.z.y) / max(min(i.z.x, i.z.y), 1e-20);
    const float4 oneEnd = float4(shownAt(i, i.light.z)), other = shownAt(i, i.light.w), change = abs(oneEnd - other) / max(max(abs(oneEnd), abs(other)), 1e-6);
    const float uneven = max(max(max(change.r, change.g), max(change.b, change.a)), abs(i.z.z - i.z.w) / max(max(i.z.z, i.z.w), 1e-6));
    const uint parts = max(grows > 1.2 ? uint(clamp(ceil(4.0 * log2(grows)), 1.0, 16.0)) : 1u, uneven > 0.05 ? uint(ceil(1.0 + 7.0 * uneven)) : 1u);
    // How long the piece and its line are, half-way between the ends of the time; and in the mean of all of it, by how the piece is.
    const float long = 0.5 * (i.ends.x + i.ends.y), own = 0.5 * (distance(s.B0, s.C0) + distance(s.B1, s.C1)), middling = long < kEndless ? long * (own > 1e-3 ? 0.5 + 0.5 * min(i.ja.w / own, 4.0) : 1.0) : long;
    const Along stands = { i.ends.zw + float2(dot(s.B0 - s.sB0, s.u0), dot(s.B1 - s.sB1, s.u1)), i.ends.xy, float2(distance(s.B0, s.C0), distance(s.B1, s.C1)) };
    float2 times[4];
    const uint seen = timesThere(h, s, times);
    [loop] for (uint part = 0; part < parts; ++part) {
        const float2 from_to = float2(part, part + 1u) / float(parts);
        // Where in space the part's ends are along the piece, and how near.
        const float2 near = deep ? lerp(1.0 / i.z.x, 1.0 / i.z.y, from_to) : 1.0 / lerp(i.z.x, i.z.y, from_to);
        const float2 along = float2(inSpace(h, from_to.x, i.z.x, i.z.y), inSpace(h, from_to.y, i.z.x, i.z.y)), rows = lerp(i.light.z, i.light.w, along);
        float2 size = float2(d.glowSize);
        if (space) size *= deep ? unitB * i.z.x * near : lerp(unitB, unitC, from_to);
        const float most = 2.0 * max(h->size.x, h->size.y), middle = min(0.5 * (size.x + size.y), most);
        if (!(middle > 0.0)) continue;
        const float width = i.z.z + i.z.w;  // in the middle, whole
        const float straight = smoothstep(0.0, 2.0 * middle, middling);
        const Round roundA = glowOf(d, shownAt(i, rows.x), middle, 2.0 * lerp(i.z.z, i.z.w, from_to.x), middling, straight);
        const Round roundB = glowOf(d, shownAt(i, rows.y), middle, 2.0 * lerp(i.z.z, i.z.w, from_to.y), middling, straight);
        const float bright = max(roundA.most, roundB.most);
        if (bright < 1e-4) continue;
        const float narrow = lerp(0.1792, 0.1977 - 0.0028 * clamp(bright - 1.0, 0.0, 4.0), straight) * middle;
        // What of the two narrower ones is left where it goes by, and how far it goes till no more is.
        float3 leftA = float3(1.0), leftB = float3(1.0);
        float far = 0.0;
        if (bright > 1.0 && any(abs(float4(s.B1 - s.B0, s.C1 - s.C0)) > 0.5)) {
            leftA = whiteOf(roundA, straight), leftB = whiteOf(roundB, straight);
            far = 2.0 * narrow * sqrt(2.0 * log(max(1.0, max(max(max(roundA.whites.r, roundA.whites.g), roundA.whites.b), max(max(roundB.whites.r, roundB.whites.g), roundB.whites.b)))));
        }
        // Of its size, seen from the camera: of so much the line is taken to be before where it is.
        const float2 deeper = deep ? middle / grid->focal * float2(1.0) : middle / grid->focal * near;
        [loop] for (uint which = 0; which < 3u; ++which) {
            const float3 shareA = which == 0u ? 1.0 - roundA.wide - roundA.half_ : which == 1u ? roundA.wide : roundA.half_;
            const float3 shareB = which == 0u ? 1.0 - roundB.wide - roundB.half_ : which == 1u ? roundB.wide : roundB.half_;
            if (all(shareA <= 0.0) && all(shareB <= 0.0)) continue;
            const float asked = narrow * (which == 0u ? 1.0 : which == 1u ? 4.0 : 2.0), whole = sqrt(asked * asked + 0.85 / 12.0 * width * width);
            const float finest = 1.25 * grid->of[0].cell;
            const uint level = uint(clamp(floor(log2(max(asked, finest) / finest) + 1e-3), 0.0, float(grid->levels - 1u)));
            const HaloLevel of = grid->of[level];
            const float perPixel = 1.0 / of.cell, spread = max(whole * perPixel, 1.25);
            // Light that shows half as bright is less than half: so that it seems to end where 2D's does, it begins a little within its line's ends.
            const float within = long < kEndless ? straight * saturate(2.0 * bright) * whole * (which == 0u ? max(0.8 - 2.0 * width / middle, 0.2) : 0.4) : 0.0;
            const float2 seen_to = near * (1.0 + deeper);
            const float2 soft = 0.3 * deeper * near;
            const bool bends = max(distance(s.Bm, 0.5 * (s.B0 + s.B1)), distance(s.Cm, 0.5 * (s.C0 + s.C1))) * perPixel > 0.3;
            [loop] for (uint j = 0; j < seen; ++j)
                [loop] for (uint half_ = 0; half_ < 2u; ++half_) {
                    float2 when = float2(max(times[j].x, i.during.x), min(times[j].y, i.during.y));
                    if (bends) when = half_ == 0u ? float2(when.x, min(when.y, 0.5)) : float2(max(when.x, 0.5), when.y);
                    else if (half_ == 1u) break;
                    if (when.y <= when.x) continue;
                    const float4 opens = endsAt(s, when.x), shuts = endsAt(s, when.y);
                    // One that turns goes by in parts, over none of which it turns by much.
                    const float2 w0 = opens.zw - opens.xy, w1 = shuts.zw - shuts.xy;
                    const float turns = abs(atan2(w0.x * w1.y - w0.y * w1.x, dot(w0, w1)));
                    uint moments = min(length(w0), length(w1)) * turns * perPixel > 2.0 ? uint(clamp(ceil(turns / 0.4), 1.0, 8.0)) : 1u;
                    // And one that is drawn on meanwhile, by how much of it is there.
                    if (within > 0.0) {
                        const float2 goes = abs(keptAt(stands, from_to, length(w0), within, when.x) - keptAt(stands, from_to, length(w1), within, when.y)) * max(length(w0), length(w1)) * perPixel;
                        moments = max(moments, uint(clamp(ceil(max(goes.x, goes.y) / 1.5), 1.0, 8.0)));
                    }
                    // And one whose ends part or meet while it goes farther than it is long: there its way and its length change places (vsSplat), which are straight.
                    const float2 goesB_ = shuts.xy - opens.xy, goesC = shuts.zw - opens.zw;
                    const float parting = distance(goesB_, goesC) * perPixel / float(parts);
                    if (parting > 1.0 && float(parts) * length(goesB_ + goesC) > length(w0) + length(w1)) moments = max(moments, uint(clamp(ceil(parting / 1.5), 1.0, 8.0)));
                    [loop] for (uint m = 0; m < moments; ++m) {
                        const float4 p = lerp(opens, shuts, float(m) / float(moments)), q = lerp(opens, shuts, float(m + 1u) / float(moments)), at = 0.5 * (p + q), by = q - p;
                        const float then = lerp(when.x, when.y, (float(m) + 0.5) / float(moments)), its = distance(at.xy, at.zw), line = stands.at(then, its).y;
                        const float2 kept = keptAt(stands, from_to, its, within, then);
                        if (kept.y <= kept.x) continue;
                        const float2 of_part = saturate((kept - from_to.x) * float(parts));
                        const float2 a = lerp(at.xy, at.zw, kept.x), b = lerp(at.xy, at.zw, kept.y);
                        float2 goesA = lerp(by.xy, by.zw, kept.x), goesB = lerp(by.xy, by.zw, kept.y);
                        if (max(length(goesA), length(goesB)) * perPixel < kStill) goesA = goesB = float2(0.0);
                        // Beside its grid nothing of it is kept.
                        const float2 reach = kReach * spread * of.cell + 0.5 * max(abs(goesA), abs(goesB)), low = of.from, high = of.from + float2(of.size) * of.cell;
                        if (any(max(a, b) + reach < low) || any(min(a, b) - reach > high)) continue;
                        // All that the part sends: a piece of a line without ends as much as its length, and all of one that is a dot as much as that is round. Of
                        // a line that is no longer than nothing each piece has the same share.
                        const float least = 1e-4 * whole;
                        const float mass = kRootPi2 * whole * (its + least) * (kept.y - kept.x) / erfOf(max(line - 2.0 * pulledIn(line, within) + pieces * least, least) / (kRoot8 * whole));
                        const float much = mass * perPixel * perPixel * (when.y - when.x) / float(moments);
                        if (much <= 0.0) continue;
                        if (g.along == 0u || n >= grid->room) {
                            ++n;
                            continue;
                        }
                        HaloSplat o;
                        o.ends = float4(a, b), o.goes = float4(goesA, goesB);
                        const float2 ab = b - a, goes = 0.5 * (goesA + goesB);
                        const float aside = lerp(length(goes), abs(dot(goes, across(ab))) / max(length(ab), 1e-6), straight), passes = which != 1u ? saturate(aside / max(far, 1e-6)) : 0.0;
                        const float3 lightA = roundA.light * shareA, lightB = roundB.light * shareB;
                        const float3 sentA = lerp(lightA, lightB, of_part.x) * lerp(float3(1.0), leftA, passes), sentB = lerp(lightA, lightB, of_part.y) * lerp(float3(1.0), leftB, passes);
                        const bool light = grid->shown == 0u;
                        o.a = float4(much * (light ? toLight(sentA) : sentA), lerp(seen_to.x, seen_to.y, of_part.x));
                        o.b = float4(much * (light ? toLight(sentB) : sentB), lerp(seen_to.x, seen_to.y, of_part.y));
                        o.soft = lerp(soft.xx, soft.yy, of_part), o.spread = sqrt(spread * spread - kWhole + kSharp), o.level = float(level);
                        g.splats[n++] = o;
                    }
                }
        }
    }
    return n;
}
// lines_halo_splats.slang has the two entries that draw, for Metal lets no vertex or fragment function stand beside `groupshared`.
#ifndef HALO_SPLATS
// Points go by blocks of 1024, sixteen for each lane, and blocks likewise: as many as a frame's lines may have points (2^20).
static const uint kBlock = 1024u, kEach = 16u;
[shader("compute")]
[numthreads(64, 1, 1)]
void csSplats(uint3 id : SV_DispatchThreadID) {
    const uint k = id.y * 32768u * 64u + id.x;
    if (k >= g.head->points) return;
    uint* own = g.begins + kBlock + k;
    if (g.along == 0u) *own = splatsOf(k, 0u);
    else splatsOf(k, g.begins[k / kBlock] + *own);
}
groupshared uint gLane[64];
// Of `count` numbers from `at` on, a group's at most: each becomes the sum of those before it; returns the sum of all.
uint summed(uint* at, uint count, uint lane) {
    uint own[kEach], all = 0u;
    [ForceUnroll] for (uint j = 0; j < kEach; ++j) own[j] = kEach * lane + j < count ? at[kEach * lane + j] : 0u, all += own[j];
    gLane[lane] = all;
    GroupMemoryBarrierWithGroupSync();
    uint before = 0u, whole = 0u;
    [loop] for (uint l = 0; l < 64u; ++l) before += l < lane ? gLane[l] : 0u, whole += gLane[l];
    [ForceUnroll] for (uint j = 0; j < kEach; ++j) {
        if (kEach * lane + j < count) at[kEach * lane + j] = before;
        before += own[j];
    }
    return whole;
}
[shader("compute")]
[numthreads(64, 1, 1)]
void csCounted(uint3 gid : SV_GroupID, uint lane : SV_GroupIndex) {
    const uint from = gid.x * kBlock, points = g.head->points;
    if (from >= points) return;
    const uint all = summed(g.begins + kBlock + from, min(points - from, kBlock), lane);
    if (lane == 0u) g.begins[gid.x] = all;
}
[shader("compute")]
[numthreads(64, 1, 1)]
void csBegins(uint lane : SV_GroupIndex) {
    const uint all = summed(g.begins, (g.head->points + kBlock - 1u) / kBlock, lane);
    if (lane == 0u) g.args->splats = all;
}
#endif

struct SplatSeen {
    float4 at : SV_Position;
    nointerpolation float4 from : A0;    // in cells of the picture of all grids: where what it sweeps begins, and the way that this lies
    nointerpolation float4 sweeps : A1;  // how that goes at either end, along and across it, cells
    nointerpolation float4 a : A2;
    nointerpolation float4 b : A3;
    nointerpolation float4 of : A4;      // its softness at either end, its deviation, and its length, cells
    nointerpolation float4 inside : A5;  // its grid's cells
    nointerpolation float other : A6;    // whether what it sweeps is its way and not its length
};
#ifdef HALO_SPLATS
[shader("vertex")]
SplatSeen vsSplat(uint vid : SV_VertexID, uint iid : SV_InstanceID) {
    SplatSeen o = (SplatSeen)0;
    o.at = float4(0.0, 0.0, -1.0, 1.0);
    HaloGrid* grid = g.grid;
    if (iid >= grid->room) return o;
    const HaloSplat s = g.splats[iid];
    const HaloLevel of = grid->of[uint(s.level)];
    // A piece that goes by sweeps an area with two sides: its length and its way, and it is all the same which of them is said to go along the other. The longer lies.
    float4 ends = s.ends, goes = s.goes;
    const float2 way = 0.5 * (goes.xy + goes.zw), middle = 0.5 * (ends.xy + ends.zw);
    const bool other = dot(way, way) > dot(ends.zw - ends.xy, ends.zw - ends.xy);
    if (other) goes = (ends.zw - ends.xy).xyxy, ends = float4(middle - 0.5 * way, middle + 0.5 * way);
    const float2 a = float2(of.at) + (ends.xy - of.from) / of.cell, ab = (ends.zw - ends.xy) / of.cell;
    const float len = length(ab);
    const float2 u = len > 1e-3 ? ab / len : float2(1.0, 0.0), n = across(u);
    goes /= of.cell;
    o.sweeps = float4(dot(goes.xy, u), dot(goes.xy, n), dot(goes.zw, u), dot(goes.zw, n));
    const uint corner = vid < 3u ? vid : vid == 3u ? 2u : vid == 4u ? 1u : 3u;
    // Half a cell more, for a cell is asked in its middle.
    const float reach = kReach * s.spread + 0.5, side = 0.5 * max(abs(o.sweeps.y), abs(o.sweeps.w)) + reach;
    const float2 by = 0.5 * abs(o.sweeps.xz), x0x1 = float2(min(-by.x, len - by.y) - reach, max(by.x, len + by.y) + reach);
    const float2 x = a + u * ((corner & 1u) != 0u ? x0x1.y : x0x1.x) + n * ((corner & 2u) != 0u ? side : -side);
    o.at = float4(x.x * grid->perCell.x * 2.0 - 1.0, 1.0 - x.y * grid->perCell.y * 2.0, 0.5, 1.0);
    o.from = float4(a, u), o.a = s.a, o.b = s.b, o.of = float4(s.soft, s.spread, len), o.other = other ? 1.0 : 0.0;
    o.inside = float4(float2(of.at), float2(of.at + of.size));
    return o;
}
#endif
float bell(float x, float s) { return exp(-0.5 * x * x / (s * s)) / (kRootPi2 * s); }
float under(float x, float s) { return 0.5 + 0.5 * erfOf(x / (1.4142136 * s)); }
// A ramp from 0 on, blurred: exact far from its foot.
float ramp(float x, float s) {
    const float a = abs(x) / s;
    return max(x, 0.0) + s * max(exp(-0.5 * a * a) / kRootPi2 - a * (0.5 - 0.5 * erfOf(a / 1.4142136)), 0.0);
}
// The mean of a Gaussian over two lengths laid on each other's ends, about their middle.
float overTwo(float x, float p, float q, float s) {
    const float most = max(p, q), least = min(p, q);
    if (least >= 0.5 * s) return (ramp(x + 0.5 * (most + least), s) - ramp(x + 0.5 * (most - least), s) - ramp(x - 0.5 * (most - least), s) + ramp(x - 0.5 * (most + least), s)) / (most * least);
    s = sqrt(s * s + least * least / 12.0);
    if (most < 0.25 * s) return bell(x, sqrt(s * s + most * most / 12.0));
    return (under(x + 0.5 * most, s) - under(x - 0.5 * most, s)) / most;
}
struct SplatOut {
    float4 light : SV_Target0;  // and down to where it comes from, as `where` has it, over kDown: the half floats have room for that as for the light
    float4 where : SV_Target1;  // how bright it is, all channels, and times that: up to which nearness it is seen; the square of that; and how far to the right of the
                                // cell it comes from, cells
};
static const float kDown = 48.0;
#ifdef HALO_SPLATS
[shader("fragment")]
SplatOut fsSplat(SplatSeen i) {
    SplatOut o;
    o.light = o.where = float4(0.0);
    if (any(i.at.xy < i.inside.xy) || any(i.at.xy > i.inside.zw)) return o;
    const float2 away = i.at.xy - i.from.xy, u = i.from.zw;
    const float t = dot(away, u), d = dot(away, across(u)), s = i.of.z, len = i.of.w;
    const float share = len > 1e-3 ? saturate(t / len) : 0.5;
    const float2 goes = lerp(i.sweeps.xy, i.sweeps.zw, share);  // where the place is
    float much, when = 0.0;  // when what is there comes, about half-way, of all its time
    if (all(goes == 0.0)) much = bell(d, s) * overTwo(t - 0.5 * len, len, 0.0, s);
    else {
        const float fast = abs(goes.y);
        float for_ = 1.0;  // and for how long, all in all
        if (fast < 0.5 * s) much = bell(d, sqrt(s * s + fast * fast / 12.0)), when = d * goes.y / (fast * fast + 12.0 * s * s);
        else {
            const float at = d / goes.y, wide = s / fast, from = (-0.5 - at) / wide, to = (0.5 - at) / wide, all_ = 0.5 * (erfOf(to / 1.4142136) - erfOf(from / 1.4142136));
            much = max(all_, 0.0) / fast, when = clamp(at, -0.5, 0.5), for_ = 0.0;
            if (all_ > 1e-3) {
                const float p = exp(-0.5 * from * from) / kRootPi2, q = exp(-0.5 * to * to) / kRootPi2, off = (p - q) / all_;
                when = clamp(at + wide * off, -0.5, 0.5), for_ = min(sqrt(12.0 * max(1.0 + (from * p - to * q) / all_ - off * off, 0.0)) * wide, 1.0);
            }
        }
        much *= overTwo(t - 0.5 * len - goes.x * when, len, abs(goes.x) * for_, s);
    }
    const float along = i.other > 0.5 ? when + 0.5 : share;
    const float4 at = lerp(i.a, i.b, along);
    const float soft = lerp(i.of.x, i.of.y, along);
    const float3 light = at.rgb * max(much, 0.0);
    const float weighs = light.r + light.g + light.b;
    const float2 from = u * (share * len + goes.x * when) + across(u) * goes.y * when - away;
    o.light = float4(light, weighs * from.y / kDown);
    o.where = weighs * float4(1.0, at.w, at.w * at.w + soft * soft, from.x);
    return o;
}
#else

// Across all grids, and then down.
[shader("compute")]
[numthreads(8, 8, 1)]
void csBlur(uint3 id : SV_DispatchThreadID) {
    HaloGrid* grid = g.grid;
    for (uint l = 0; l < grid->levels; ++l) {
        const HaloLevel of = grid->of[l];
        if (any(id.xy < of.at) || any(id.xy >= of.at + of.size)) continue;
        const int2 way = g.along == 0u ? int2(1, 0) : int2(0, 1), low = int2(of.at), high = low + int2(of.size) - 1;
        const float per = -0.5 / (of.blur * of.blur);
        float4 light = float4(0.0), where = float4(0.0);
        float all = 0.0;
        [ForceUnroll] for (int k = -4; k <= 4; ++k) {
            const float w = exp(per * float(k * k));
            all += w;
            const int2 p = int2(id.xy) + k * way;
            if (any(p < low) || any(p > high)) continue;
            const float4 its = g.fromWhere.Load(int3(p, 0));
            light += w * g.fromLight.Load(int3(p, 0)), where += w * its;
            if (g.along == 0u) where.w += w * float(k) * its.x;
            else light.w += w * float(k) * its.x / kDown;
        }
        g.light[id.xy] = light / all, g.where[id.xy] = where / all;
        return;
    }
}

[shader("compute")]
[numthreads(8, 8, 1)]
void csGather(uint3 id : SV_DispatchThreadID) {
    HaloGrid* grid = g.grid;
    const HaloLevel to = grid->of[0];
    if (any(id.xy >= to.size)) return;
    const float2 x = to.from + (float2(id.xy) + 0.5) * to.cell;
    const float4 finest = g.fromLight.Load(int3(id.xy, 0));
    float3 light = finest.rgb, where = g.fromWhere.Load(int3(id.xy, 0)).xyz;
    float2 from = to.cell * float2(g.fromWhere.Load(int3(id.xy, 0)).w, finest.w * kDown);
    [loop] for (uint l = 1; l < grid->levels; ++l) {
        const HaloLevel of = grid->of[l];
        const float2 at = float2(of.at) + (x - of.from) / of.cell;
        light += cubicOf(g.fromLight, g.between, at, float2(of.at) + 0.5, float2(of.at + of.size) - 0.5, grid->perCell);
        const float2 u = at - 0.5, f = frac(u);
        const int2 p = clamp(int2(floor(u)), int2(of.at), int2(of.at + of.size) - 2);
        [ForceUnroll] for (uint c = 0; c < 4u; ++c) {
            const int2 by = int2(c & 1u, c >> 1u);
            const float w = (by.x != 0 ? f.x : 1.0 - f.x) * (by.y != 0 ? f.y : 1.0 - f.y);
            const float4 its = g.fromWhere.Load(int3(p + by, 0));
            where += w * its.xyz;
            from += w * of.cell * (float2(its.w, g.fromLight.Load(int3(p + by, 0)).w * kDown) + (float2(p + by) + 0.5 - at) * its.x);
        }
    }
    float4 o = float4(0.0, 1.0, 0.0, 0.0);
    if (where.x > 0.0) {
        const float2 mean = where.yz / where.x;
        o = float4(mean.x, sqrt(max(mean.y - mean.x * mean.x, 1e-8 * mean.x * mean.x)), from / where.x);
    }
    g.light[id.xy] = float4(min(light, 65024.0), 0.0), g.where[id.xy] = o;
}
#endif
