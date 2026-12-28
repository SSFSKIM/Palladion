// The lines of a frame whose shutter is looked up in few views, laid by the picture's tiles (engine.lines.drawn, cpp's lines_tiles.cpp): a thread for
// each pixel goes through its tile's pieces (lines_tiles.slang), the nearest first, and lays them over one another in each quarter of the shutter.
//
// How much of a pixel and of a quarter a piece covers is three boxes laid over one another, the pixel's square, the line's width and its way across
// itself: their integral is a cubic by pieces, taken at the quarters' bounds. Where the line ends, or a joint passes the pixel, that cuts the time.
//
// Of what stands before it a piece asks only where the tile couldn't tell: the pixel's own distances of eight moments (engine.solids), each against how
// far away the line is then. VEILS: and what is transparent before it, in the tiles that have some. CARDS: and the cards that are read as pictures
// (moment_cards.slang), which no view has.
import palladion.gpu.push;
#include "lines_piece.slang"
#include "lines_tiles.h.slang"
#include "palladion/light_colour.slang"
#ifdef CARDS
#include "moment_cards.slang"
#endif
struct Push {
    LinesHead* head;
    LineQuick* quick;
    SolidAsked* asked; // regions/solids.h.slang's, of all who ask
    LineLists* lists;  // and behind them where each 256 tiles' entries begin, and where each tile's end
    uint64_t cards;    // Cards; 0: none are read as pictures
    uint* sorted;
    uint width, height, shown, margin;  // of the views
    SolidPixel* solid;
    VeilPixel* veil;
    DescriptorHandle<RWTexture2D<uint4>> quarters;
    DescriptorHandle<RWTexture2D<float4>> part0, part1, part2, part3, more;
};
[[vk::push_constant]] ConstantBuffer<Push> g;
[SpecializationConstant] const bool kToAir = false;

float3 decoded(float3 c) { return select(c <= 0.04045, c / 12.92, pow((max(c, 0.04045) + 0.055) / 1.055, 2.4)); }
// Its colour between its ends as its columns have it, for the few whose ends don't tell: light times opacity, and that.
float4 colorBetween(uint k, uint part, float along) {
    LinesHead* h = g.head;
    const uint i = lineAt(h, 0u, k);
    const LinePoint b = linePoints(h)[i], c = linePoints(h)[b.last == b.first ? i : i < b.last ? i + 1u : b.first];
    const LineDraw d = lineDraw(h, lineSlid(h)[i]);
    const float2 of = unpackHalf2(part);
    const float share = lerp(of.x, of.y, along);
    const float4 A = float4(unpackHalf2(b.color[0]), unpackHalf2(b.color[1])), B = float4(unpackHalf2(c.color[0]), unpackHalf2(c.color[1]));
    float4 to = lerp(A, B, share);
    if ((d.flags & LINE_ENCODED) != 0u) to.rgb = decoded(saturate(to.rgb));
    else if ((d.flags & LINE_ALPHA) != 0u) to.rgb = to.a > 0.0 ? lerp(A.rgb * A.a, B.rgb * B.a, share) / to.a : A.rgb;
    to.rgb *= lerp(b.light, c.light, share);
    to *= float4(d.color[0], d.color[1], d.color[2], d.color[3]);
    if (g.shown == 0u) to.rgb = toLight(to.rgb);
    return float4(to.rgb * to.a, to.a);
}
// How much of a disc lies before x, of its half width: within a two-hundredth.
float ofDisc(float x) {
    x = clamp(x, -1.0, 1.0);
    const float y = x * x;
    return 0.5 + x * (0.63662 + y * (-0.10610 + y * (-0.0061 - 0.0244 * y)));
}
// Of what the pixel has along the line, which is `reach` to either side of a place that lies `at` within an end of it, how much is within that: `out_` is
// how far past the end it is cut, `round` 1 where that is round. Of either end, for they go each their own way.
float2 within(float2 at, float2 reach, float r, float2 out_, float2 round) {
    const float2 from = at - reach, to = at + reach;
    float2 has = max(to + out_, 0.0) - max(from + out_, 0.0);
    [ForceUnroll] for (uint k = 0; k < 2u; ++k) has[k] += round[k] * kHalfTurn * r * (ofDisc(min(to[k], 0.0) / r) - ofDisc(min(from[k], 0.0) / r));
    return has / (2.0 * reach);
}
// The first integral of how much of the pixel's square a strip covers, at the far bound and the near one, summed over the strip's way. The square as it lies; or where
// the strip goes by a few pixels, one that lies along it, which gives the same.
struct Strips<let FAST : bool> {
    static float sum(Box b, float x) {
        if (!FAST) return area2(b, x);
        const float s = saturate(x + 0.5);
        return 0.5 * s * s + max(x - 0.5, 0.0);
    }
    static float passed(Box b, float x, float r) { return sum(b, x + r) - sum(b, x - r); }
};
// Of each quarter, how much of it and of the pixel a strip covers that goes by from t0 to t1; `bend`: LineQuick's, at the pixel.
float4 quarters(uint flags, Box b, float d0, float v, float bend, float t0, float t1, float w) {
    const float4 to = clamp(float4(0.25, 0.5, 0.75, 1.0), t0, t1);
    float4 parts;
    if ((flags & QUICK_FAST) != 0u) {
        float before = Strips<true>::passed(b, d0 + v * t0, w);
        [ForceUnroll] for (uint q = 0; q < 4u; ++q) {
            const float now = Strips<true>::passed(b, d0 + v * to[q], w);
            parts[q] = now - before, before = now;
        }
        return parts * (4.0 / v);
    }
    if (max(abs(v), abs(bend)) < 0.1) return strip(b, d0 + 0.5 * v * (t0 + t1), w) * 4.0 * (to - float4(t0, to.xyz));
    // Straight on within each.
    float x0 = d0 + t0 * (v + bend * (1.0 - t0)), before = Strips<false>::passed(b, x0, w), from = t0;
    [ForceUnroll] for (uint q = 0; q < 4u; ++q) {
        const float x1 = d0 + to[q] * (v + bend * (1.0 - to[q])), now = Strips<false>::passed(b, x1, w), step = x1 - x0;
        parts[q] = (abs(step) < 0.01 ? strip(b, 0.5 * (x0 + x1), w) : (now - before) / step) * (to[q] - from);
        x0 = x1, before = now, from = to[q];
    }
    return parts * 4.0;
}

// Of each quarter, how much of it and of the pixel a wide line's round end covers, at two times of each: `in0` is how far within its two ends the pixel lies at first, and
// `go` how that changes; `n` the line's normal.
float4 roundEnd(float2 n, float d0, float v, float bend, float2 in0, float2 go, float t0, float t1, float r) {
    float4 parts = float4(0.0);
    [ForceUnroll] for (uint k = 0; k < 8u; ++k) {
        const float from = 0.125 * float(k), lasts = min(t1, from + 0.125) - max(t0, from);
        if (lasts <= 0.0) continue;
        const float t = clamp(from + 0.0625, t0, t1);
        const float2 in = in0 + go * t, to = float2(d0 + t * (v + bend * (1.0 - t)), max(-in.x, 0.0) - max(-in.y, 0.0));
        const float far = length(to);
        parts[k / 2u] += area1(square((n * to.x + float2(n.y, -n.x) * to.y) / max(far, kTiny)), r - far) * lasts;
    }
    return parts * 4.0;
}

// Of the solid thing at a pixel in the shutter's eighths, at four of them: how near it is where the line is, `aside` of the pixel's middle.
float4 solidAt(SolidMoments of, float4 time, float4x2 aside) {
    const uint4 m = uint4(clamp(8.0 * time, 0.0, 7.0));
    float4 to;
    [ForceUnroll] for (uint q = 0; q < 4u; ++q) {
        const uint k = m[q] / 4u, i = m[q] % 4u;
        const float4 near = k == 0u ? of.near[0] : of.near[1], right = k == 0u ? of.right[0] : of.right[1], down = k == 0u ? of.down[0] : of.down[1];
        to[q] = solidBeside(near[i], float2(right[i], down[i]), aside[q]);
    }
    return to;
}

// How far away a piece is at four shares of it at four times: evenly in the picture one over that goes, of parallel lines of sight that itself.
float4 awayAt(float first, float last, float2 goes, float4 share, float4 time, bool parallel_) {
    const float4 a = max(1.0 + goes.x * (time - 0.5), 0.01), b = max(1.0 + goes.y * (time - 0.5), 0.01);
    return parallel_ ? lerp(first * a, last * b, share) : 1.0 / lerp(first / a, last / b, share);
}

#ifdef CARDS
static const float kUnseen = 1.0 / 1024.0;
// What the cards before something so far away let through of it, at a pixel and a time of the shutter.
float cardsLeave(Cards* cards, uint2 pixel, float time, float away, bool parallel_) {
    const uint view = time < 0.5 ? 0u : 1u;  // where each of the shutter's halves has its cards
    const float2 depth = lineCameras(g.head)[givenAt(g.head, view == 0u ? 0.25 : 0.75)].depth;
    const float z = depth.x + (parallel_ ? depth.y * away : depth.y / away);
    const uint until = cardRank(cards, view, z), behind = cardsBehind(cards, view, float2(pixel + g.margin), z);
    CardBits bits = CardBits(cards, pixel);
    float left = 1.0;
    [loop] while (left > kUnseen && bits.more()) {
        const uint k = bits.next(), leans = cards->of[k].leans;
        if (leans != 0u ? (behind >> (leans - 1u) & 1u) != 0u : k >= until) continue;
        CardReader card = CardReader(cards, k);
        left *= 1.0 - card.time(cards, pixel, time, false).hides();
    }
    return left;
}
#endif

// A group is one of a tile's eight blocks, of whose entries each says whether it touches that.
[shader("compute")]
[numthreads(8, 4, 1)]
void csLay(uint3 gid : SV_GroupID, uint3 id : SV_DispatchThreadID) {
    const uint2 size = uint2(g.width, g.height), pixel = id.xy;
    if (any(pixel >= size)) return;
    const uint tile = gid.y / 4u * tilesOf(size).x + gid.x / 2u, own = 1u << (ENTRY_BLOCKS + 4u * (gid.x % 2u) + gid.y % 4u);
    const float2 x = float2(pixel) + 0.5;
    const uint2 list = listOf((uint*)(g.lists + 1) + 256u, (uint*)(g.lists + 1), g.lists->entriesRoom, tile);
    float3 light[4] = { float3(0.0), float3(0.0), float3(0.0), float3(0.0) };
    float4 open = float4(1.0), more = float4(0.0);
    float4 depth = float4(0), weight = float4(0), covered = float4(0);
    const SolidAsked standing = g.asked[tile];
    const uint asked = hasSolids(standing.word) ? standing.word : 0u, own_ = asked != 0u ? solidPlace(asked, pixel) : 0u;
#ifdef CARDS
    CardBits some = CardBits((Cards*)g.cards, pixel);
    const bool carded = some.more();
#endif
    [loop] for (uint e = list.x; e < list.y; ++e) {
        const uint word = g.sorted[e];
        if ((word & own) == 0u) continue;
        const uint piece = word & ENTRY_PIECE, time = word >> ENTRY_TIME & 3u;
        LineQuick* at = g.quick + piece;
        if (time != 0u) at = g.quick + (at->first + time - 1u);
        // Sixteen bytes at a time, in the order that LineQuick has them.
        const float4 opens = loadAligned<16>((float4*)at + 0), shuts = loadAligned<16>((float4*)at + 1);
        const float d0 = dot(opens.xy, x) - opens.z, d1 = dot(shuts.xy, x) - shuts.z, v = d1 - d0;
        if (min(d0, d1) > opens.w || max(d0, d1) < -opens.w) continue;
        const float4 on = loadAligned<16>((float4*)at + 4);
        uint flags = asuint(on.w);
        if (abs(v) < 4.0) flags &= ~QUICK_FAST;  // beside its ends it may go otherwise than at them
        // When its line is there, and in that when the pixel is this piece's.
        float2 is = float2(0.0, 1.0);
        if ((flags & QUICK_COMES) != 0u) is = at->during;
        const float2 lasts = is;
        const float4 a = loadAligned<16>((float4*)at + 2), b = loadAligned<16>((float4*)at + 3);
        const float ta = dot(a.xy, x) - a.z, tb = dot(b.xy, x) - b.z;
        const bool ua = (flags & QUICK_UNTIL_A) != 0u, fb = (flags & QUICK_FROM_B) != 0u;
        float t0 = max(max(ua ? 0.0 : ta, fb ? tb : 0.0), is.x), t1 = min(min(ua ? ta : 1.0, fb ? 1.0 : tb), is.y);
        if (t1 <= t0) continue;
        const float4 its = loadAligned<16>((float4*)at + 6);
        const float share = saturate(dot(on.xy, x) - on.z), half = shuts.w + its.z * share, r = max(half, 0.5), thin = half / r;
        // slip: how far the line's nearest place lies beside the pixel along itself, past its end; w: its half width, where it ends less; scale: what it covers there counts so much; whole: and of its area; most: how much of the shutter it takes along itself;
        // slides: how fast its end goes along it there
        float w = r, scale = thin, whole = 1.0, most = 1.0, slides = 0.0, wide = 0.0, slip = 0.0;
        float2 inFirst = float2(0.0), goesIn = float2(0.0);
        if ((flags & QUICK_ENDS) != 0u) {
            const float4 ends = loadAligned<16>((float4*)at + 8);
            // How far within its first end and its last one the pixel lies, at the opening and at the close: each goes its own way.
            const float a0 = opens.y * x.x - opens.x * x.y - ends.x, a1 = shuts.y * x.x - shuts.x * x.y - ends.y;
            const float2 in0 = float2(a0, ends.z - a0), go = float2(a1, ends.w - a1) - in0, rate = abs(go);
            const uint2 kind = uint2(flags >> QUICK_CAP, flags >> QUICK_CAP2) & 3u;
            const float2 round = select(kind == 1u, 1.0, 0.0), out_ = select(kind == 2u, r, 0.0);
            if ((flags & (QUICK_FAST | QUICK_POINT)) == QUICK_FAST) {
                // It is past the pixel in no time: what the pixel has along the line, it has at that moment.
                const float when = clamp(-d0 / v, t0, t1);
                const float2 reach = 0.5 * max(1.0, 2.0 * r * rate / abs(v)), past = out_ + round * (0.7854 * r);
                const float2 at_ = in0 + go * when, has = saturate((at_ + reach + past) / (2.0 * reach));
                const float part = has.x + has.y - 1.0;
                if (part <= 0.0) continue;
                scale *= part, slip = max(-at_.x, 0.0) - max(-at_.y, 0.0);
            } else {
                const float R = r + 0.5;
                const float2 in1 = in0 + go;
                if (min(min(in0.x, in0.y), min(in1.x, in1.y)) < R + 0.5) {
                    // While the line's own ends are past the pixel it is not there.
                    const float2 at0 = in0 + R, at1 = in1 + R, when = at0 / (at0 - at1);
                    is.x = max(is.x, max(at0.x < 0.0 ? (at1.x > 0.0 ? when.x : 2.0) : 0.0, at0.y < 0.0 ? (at1.y > 0.0 ? when.y : 2.0) : 0.0));
                    is.y = min(is.y, min(at1.x < 0.0 ? when.x : 1.0, at1.y < 0.0 ? when.y : 1.0));
                    t0 = max(t0, is.x), t1 = min(t1, is.y);
                    if (t1 <= t0) continue;
                    const float inv = 1.0 / (abs(v) > 1e-3 ? v : 1e-3), q0 = (-R - d0) * inv, q1 = (R - d0) * inv;
                    const float2 p = clamp(float2(min(q0, q1), max(q0, q1)), t0, t1);
                    const float tm = 0.5 * (p.x + p.y);
                    const float2 at_ = in0 + go * tm, has = within(at_, 0.5 * max(1.0, rate * (p.y - p.x)), r, out_, round);
                    const float part = saturate(has.x + has.y - 1.0);
                    if (part <= 0.0) continue;
                    slip = max(-at_.x, 0.0) - max(-at_.y, 0.0);
                    const uint end = at_.x < at_.y ? 0u : 1u;  // the nearer one
                    const float along = rate[end];
                    whole = lerp(part, 1.0, smoothstep(0.25, 1.0, max(abs(v), along))), slides = along;
                    if (round[end] == 0.0) scale *= part;
                    else {
                        // Of a thin round end the line is thinner there and the pixel has less along it, both together as much; of a wide one that goes slowly the
                        // eye sees that it is round.
                        if ((flags & QUICK_ROUND) != 0u) wide = smoothstep(0.7, 1.4, r) * (1.0 - smoothstep(5.0, 8.0, max(along, abs(v)))), inFirst = in0, goesIn = go;
                        const float third = pow(part, 1.0 / 3.0);
                        w *= third, scale *= third * third;
                    }
                    if ((flags & QUICK_POINT) != 0u) scale *= lerp(thin, 1.0, saturate(at_.x + at_.y));  // it is small both ways
                }
            }
            // As long as from one end to the other where both go by one way.
            if (go.x * go.y < 0.0) most = min(1.0, (0.5 * (ends.z + ends.w) + 2.0 * r) / max(min(rate.x, rate.y), 1e-3));
        }
        const bool fast = (flags & QUICK_FAST) != 0u;
        const float4 box = loadAligned<16>((float4*)at + 7);
        const Box square_ = { box.x, box.y, box.z };
        // The middle of its way across, and how long that is.
        float bend = 0.0, dm = d0 + v * 0.5 * (lasts.x + lasts.y), goes = abs(v) * (lasts.y - lasts.x);
        if ((flags & QUICK_BENDS) != 0u) {
            const float2 both = unpackHalf2(asuint(box.w));
            bend = lerp(both.x, both.y, share);
            const float top = clamp(0.5 + 0.5 * v / (abs(bend) > 1e-3 ? bend : 1e-3), lasts.x, lasts.y);
            const float3 xs = d0 + float3(lasts, top) * (v + bend * (1.0 - float3(lasts, top)));
            const float least = min(min(xs.x, xs.y), xs.z), far = max(max(xs.x, xs.y), xs.z);
            if (least > r + 0.75 || far < -r - 0.75) continue;
            dm = 0.5 * (least + far), goes = far - least;
        }
        const bool shared = t0 > is.x || t1 < is.y;
        float4 parts = quarters(flags, square_, d0, v, bend, t0, t1, w) * scale, all_ = parts;
        if (shared) all_ = quarters(flags, square_, d0, v, bend, is.x, is.y, w) * scale;
        if (wide > 0.0) {
            const float2 n = normalize(opens.xy + shuts.xy);
            parts = lerp(parts, roundEnd(n, d0, v, bend, inFirst, goesIn, t0, t1, r) * thin, wide);
            all_ = shared ? lerp(all_, roundEnd(n, d0, v, bend, inFirst, goesIn, is.x, is.y, r) * thin, wide) : parts;
        }
        // Its line's other pieces pass there before it and after it. Over one another they leave what the line as a whole leaves, of which this piece has its
        // share.
        float line = 0.0;  // how much its line covers there with all of them
        if (shared) {
            all_ = min(all_, 0.98);
            if ((flags & QUICK_HIDES) != 0u) parts = select(all_ > parts, 1.0 - pow(1.0 - all_, parts / max(all_, 1e-6)), parts);
            line = dot(all_, float4(0.25));
        }
        const float c = dot(parts, float4(0.25));
        if (c <= 0.0) continue;
        // How much of the pixel it touches in the shutter, and how much longer than the mean of the places that it touches those see it that see it longest.
        float area = clamp((fast ? saturate(dm + r + 0.5 * goes + 0.5) - saturate(dm - r - 0.5 * goes + 0.5) : strip(square_, dm, r + 0.5 * goes)) * whole, 1e-4, 1.0);
        const float both = clamp(c / max(thin, 1e-3), 1e-4, area);
        const float lasts_ = lasts.y - lasts.x;
        area = max(lerp(area, min(both / max(t1 - t0, 0.05), 1.0), 1.0 - smoothstep(0.0, 0.5, max(goes, slides * lasts_))), both);  // at rest its end covers a part of the pixel, for all the time
        const float high = clamp(min(most, lasts_ * min(2.0 * r / max(goes, 1e-3), 1.0)) * area / max(both, line / max(thin, 1e-3)), 1.0, 2.0);
        // How far away it is there: its front, which lies before its middle by half of its width.
        const float between = lerp(a.w, b.w, share);
        const bool parallel_ = (flags & QUICK_PARALLEL) != 0u;
        const float z = parallel_ ? between : 1.0 / between, along = parallel_ ? share : share * b.w * z;
        const float2 nearer = parallel_ ? float2(1.0, r * its.y) : float2(1.0 - r * its.y, 0.0);
        const float2 goesAway = unpackHalf2(asuint(its.x));
        float seen = 1.0, behind = 0.0;
        float4 dims = float4(1.0);  // what comes through what is before it: that takes of its light, and it hides as much of what lies behind it
        bool asks = (word & ENTRY_HIDDEN) != 0u && (asked & ASKS_SOLID) != 0u;
#ifdef VEILS
        asks = asks || (asked & ASKS_VEIL) != 0u;
#endif
#ifdef CARDS
        asks = asks || carded;
#endif
        const float slide = its.w;  // how it goes along itself
        const float shareAt = dot(on.xy, x) - on.z + slide * 0.5 * (lasts.x + lasts.y);
        const float4 from = float4(0.0, 0.25, 0.5, 0.75);
        if (asks) {
            const float inv = 1.0 / (abs(v) > 1e-3 ? v : 1e-3), q0 = (-r - 0.5 - d0) * inv, q1 = (r + 0.5 - d0) * inv;
            const float2 p = clamp(float2(min(q0, q1), max(q0, q1)), t0, t1);
            // Over the shutter's halves of a quarter, as long as it is beside the pixel in each: how far away the line is then.
            const float4 ta4 = clamp(from + 0.0625, p.x, p.y), tb4 = clamp(from + 0.1875, p.x, p.y);
            const float4 fa = awayAt(a.w, b.w, goesAway, saturate(shareAt - slide * ta4), ta4, parallel_) * nearer.x - nearer.y;
            const float4 fb_ = awayAt(a.w, b.w, goesAway, saturate(shareAt - slide * tb4), tb4, parallel_) * nearer.x - nearer.y;
            const float4 la = max(min(p.y, from + 0.125) - max(p.x, from), 1e-6), lb = max(min(p.y, from + 0.25) - max(p.x, from + 0.125), 1e-6);
            if ((word & ENTRY_HIDDEN) != 0u && (asked & ASKS_SOLID) != 0u) {
                const SolidPixel at_ = { loadAligned<16>((uint4*)(g.solid + own_)), loadAligned<16>((uint4*)(g.solid + own_) + 1) };
                const SolidMoments of = momentsOf(at_, standing);
                // From the pixel to the line. One whose own way is held short goes that way in the whole shutter, and what stands before it keeps its own.
                const float2 n = normalize(lerp(opens.xy, shuts.xy, 0.5 * (p.x + p.y))), along_ = float2(n.y, -n.x) * clamp(slip, -r - 0.5, r + 0.5);
                const float4 da = clamp(d0 + ta4 * (v + bend * (1.0 - ta4)), -r - 0.5, r + 0.5), db = clamp(d0 + tb4 * (v + bend * (1.0 - tb4)), -r - 0.5, r + 0.5);
                float4x2 aside, asideB;
                [ForceUnroll] for (uint q = 0; q < 4u; ++q) aside[q] = along_ - n * da[q], asideB[q] = along_ - n * db[q];
                const float4 za = solidAt(of, from + 0.0625, aside), zb = solidAt(of, from + 0.1875, asideB);
                const float4 sees = (la * select(fa * za <= 1.00001, 1.0, 0.0) + lb * select(fb_ * zb <= 1.00001, 1.0, 0.0)) / (la + lb);
                seen = max(max(sees.x, sees.y), max(sees.z, sees.w));
                parts *= sees;
            }
#ifdef VEILS
            if ((asked & ASKS_VEIL) != 0u) {
                const uint4 of = loadAligned<16>((uint4*)(g.veil + own_));
                float4 veil, through;
                [ForceUnroll] for (uint q = 0; q < 4u; ++q) {
                    const float2 it = unpackHalf2(of[q]);
                    veil[q] = it.x, through[q] = it.y;
                }
                const float4 over = select((fa * la + fb_ * lb) / (la + lb) * veil > 1.0, 1.0, 0.0);
                dims = lerp(1.0, through, over);
                behind = dot(parts, over) / max(dot(parts, float4(1.0)), 1e-20);
            }
#endif
#ifdef CARDS
            if (carded) {
                const float4 away = (fa * la + fb_ * lb) / (la + lb), when = clamp(from + 0.125, p.x, p.y);
                [ForceUnroll] for (uint q = 0; q < 4u; ++q)
                    if (parts[q] > 0.0) {
                        const float left = cardsLeave((Cards*)g.cards, pixel, when[q], away[q], parallel_);
                        if (left > kUnseen) dims[q] *= left;
                        else parts[q] = 0.0;
                    }
            }
#endif
            if (all(parts <= 0.0)) continue;
        }
        float4 color;
        if ((flags & QUICK_COLOR) != 0u) color = colorBetween(piece, at->part, along);
        else {
            const uint4 words = loadAligned<16>((uint4*)at + 5);
            color = lerp(float4(unpackHalf2(words.x), unpackHalf2(words.y)), float4(unpackHalf2(words.z), unpackHalf2(words.w)), along);
        }
        if (color.a <= 0.0) continue;
        parts = min(parts, 1.0);
        const float4 sent = parts * open;
        [ForceUnroll] for (uint q = 0; q < 4u; ++q) light[q] += color.rgb * (sent[q] * dims[q]);
        if (kToAir) {
            // When the piece passes the pixel, along the same four chords as quarters(). In perspective its way can
            // bend by many pixels just because it goes in depth: the time on the chord of the whole shutter is wrong.
            const float4 start = clamp(from, t0, t1), end = clamp(from + 0.25, t0, t1);
            const float4 d = d0 + start * (v + bend * (1.0 - start)), by = (end - start) * (v + bend * (1.0 - end - start));
            const float4 inv = 1.0 / select(abs(by) > 1e-3, by, 1e-3);
            const float4 t = lerp(start, end, 0.5 * (saturate((-w - 0.5 - d) * inv) + saturate((w + 0.5 - d) * inv)));
            const float4 awayIn = awayAt(a.w, b.w, goesAway, saturate(shareAt - slide * t), t, parallel_) * nearer.x - nearer.y;
            // A pane dims both the piece and the air we see instead of the background, not what the piece hides of it.
            // Keep a distance for light that hides nothing too, and only average pieces present in the same quarter.
            const float4 via = sent * color.a * dims;
            depth += via * clamp(awayIn * 0.999, 0.0, 65024.0), weight += via;
            if ((flags & QUICK_HIDES) != 0u) covered += via;
        }
        area *= seen;
        if ((flags & QUICK_HIDES) != 0u) open *= 1.0 - parts * color.a, area *= color.a;
        if (g.shown != 0u) area *= thin;  // what a line is thinner than a pixel, light has less of at each place, and what is shown has fewer places
        const float front = (z * (1.0 + lerp(goesAway.x, goesAway.y, share) * (0.5 * (t0 + t1) - 0.5)) * nearer.x - nearer.y) * 0.999;
        more += float4(high, behind, clamp(front, 0.0, 65024.0), 1.0) * (area * (1.0 - more.w));
        if (all(open < (g.shown != 0u ? 1.0 / 512.0 : 1e-6))) break;  // nobody sees what lies behind that; of light there may be any much
    }
    g.part0[pixel] = float4(min(light[0], 65024.0), 1.0 - open.x);
    g.part1[pixel] = float4(min(light[1], 65024.0), 1.0 - open.y);
    g.part2[pixel] = float4(min(light[2], 65024.0), 1.0 - open.z);
    g.part3[pixel] = float4(min(light[3], 65024.0), 1.0 - open.w);
    g.more[pixel] = more;
    if (kToAir && more.w > 0.0) {
        uint4 out;
        [ForceUnroll] for (uint q = 0; q < 4u; ++q) out[q] = packHalf2(depth[q] / max(weight[q], 1e-20), covered[q]);
        g.quarters[pixel] = out;
    }
}
