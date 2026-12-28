// What stands near each point of a strand, within kNear cells: found once by rays, and kept with the strand, for it moves with it. Two fits of one form
// (strands.h.slang's PointNear): what the strands themselves let through, and what their cells do. Where they differ (a strand at the outside of a coat or beside a
// gap, over which the cells spread the coat) the cells' light is put right by it.
//
// The rays walk through bins of half a cell, which have the pieces of strands that pass through them.
import palladion.gpu.push;
#include "make.h.slang"
struct Push {
    Ask* ask;
    Rows rows;
    BodyHead* head;
    uint* bins;                   // [bin] how many; then where they begin; once filed, where they end
    [MayBeNull] Filed* entries;   // pieces, bin after bin
    [MayBeNull] PointNear* near;
    [MayBeNull] uint* counts;     // Counts
    [MayBeNull] uint* order;      // the points, cell after cell; `bins` are the cells then
    uint first, pad;
    DescriptorHandle<Texture2D<float4>> cells;
    DescriptorHandle<SamplerState> smooth;
};
[[vk::push_constant]] ConstantBuffer<Push> g;
static const uint kBins = 2u * kGrid;
uint binOf(uint3 b) { return b.x + kBins * (b.y + kBins * b.z); }

// A piece's ends in bins, w its half width, in halves of BodyHead::cell.
struct Piece { float4 a, b; bool there; };
Piece pieceOf(BodyHead h, uint a) {
    Piece p;
    float3 from, to;
    p.there = placed(g.rows, a, from) && placed(g.rows, a + 1u, to);
    const float by = 2.0 / h.cell;
    p.a = float4((from - h.from) * by * h.per, 0.5 * by * widthOf(g.rows, g.ask, a)), p.b = float4((to - h.from) * by * h.per, 0.5 * by * widthOf(g.rows, g.ask, a + 1u));
    return p;
}
// Every bin that the piece comes into: layer after layer along its longest way, in each a box about the part of it that is there.
interface IBin { [mutating] void take(uint bin); };
struct Counting : IBin { [mutating] void take(uint bin) { InterlockedAdd(g.bins[bin], 1u); } };
struct Filing : IBin {
    Filed piece;
    [mutating] void take(uint bin) {
        uint at;
        InterlockedAdd(g.bins[bin], 1u, at);
        if (at < g.ask->entries) g.entries[at] = piece;
    }
};
bool filled() {  // whether all found room
    Counts* c = (Counts*)g.counts;
    return c->entries <= g.ask->entries && c->wide <= kMostWide;
}
static const float kPlaces = 2097151.0 / float(kBins);  // of one of a piece's ends to a bin
Filed filed(Piece p, uint row) {
    const uint3 a = uint3(round(clamp(p.a.xyz, 0.0, float(kBins)) * kPlaces)), b = uint3(round(clamp(p.b.xyz, 0.0, float(kBins)) * kPlaces));
    // As thick as rounding its ends may take it away, too.
    const uint thick = uint(clamp(ceil((log2(max(p.a.w, p.b.w) + 2.0 / kPlaces) + 12.0) * 64.0), 0.0, 1023.0));
    const Filed o = { a.x | a.y << 21, a.y >> 11 | a.z << 10 | b.x << 31, b.x >> 1 | b.y << 20, b.y >> 12 | b.z << 9, row | thick << 22 };
    return o;
}
float3 firstEnd(Filed f) { return float3(uint3(f.a & 0x1fffffu, f.a >> 21 | (f.b & 0x3ffu) << 11, f.b >> 10 & 0x1fffffu)) * (1.0 / kPlaces); }
float3 lastEnd(Filed f) { return float3(uint3(f.b >> 31 | (f.c & 0xfffffu) << 1, f.c >> 20 | (f.d & 0x1ffu) << 12, f.d >> 9 & 0x1fffffu)) * (1.0 / kPlaces); }
void across<T : IBin>(Piece p, float3 per, inout T to) {
    const float3 u = p.b.xyz - p.a.xyz, size = abs(u);
    const uint k = size.x >= size.y && size.x >= size.z ? 0u : size.y >= size.z ? 1u : 2u, m = (k + 1u) % 3u, n = (k + 2u) % 3u;
    const float most = float(kBins) - 0.5;
    const float3 wide = max(p.a.w, p.b.w) * per;
    const float r = wide[k];
    const float2 beside = float2(wide[m], wide[n]);
    const float low = min(p.a[k], p.b[k]), high = max(p.a[k], p.b[k]), each = 1.0 / max(size[k], 1e-9);
    const uint first = uint(clamp(low - r, 0.0, most)), last = uint(clamp(high + r, 0.0, most));
    [loop] for (uint i = first; i <= last && i < kBins; ++i) {
        // The part of it whose thread comes into this layer.
        const float s = saturate((float(i) - r - low) * each), t = saturate((float(i) + 1.0 + r - low) * each);
        const float a = u[k] >= 0.0 ? s : 1.0 - t, b = u[k] >= 0.0 ? t : 1.0 - s;
        const float2 pa = float2(p.a[m], p.a[n]) + float2(u[m], u[n]) * a, pb = float2(p.a[m], p.a[n]) + float2(u[m], u[n]) * b;
        const uint2 from = uint2(clamp(min(pa, pb) - beside, 0.0, most)), end = uint2(clamp(max(pa, pb) + beside, 0.0, most));
        [loop] for (uint y = from.y; y <= end.y && y < kBins; ++y)
            [loop] for (uint x = from.x; x <= end.x && x < kBins; ++x) {
                uint3 bin;
                bin[k] = i, bin[m] = x, bin[n] = y;
                to.take(binOf(bin));
            }
    }
}
// Whether a piece may be gone through (kMostWide). Those that come into few bins come to no such number, however many there are.
bool gone(Piece p, float3 per) {
    const float3 u = abs(p.b.xyz - p.a.xyz), wide = max(p.a.w, p.b.w) * per;
    const float most = max(u.x, max(u.y, u.z)), r = max(wide.x, max(wide.y, wide.z));
    const float3 in_ = min(select(u >= most, u, min(u, u / max(most, 1e-9) * (1.0 + 2.0 * r))) + 2.0 * wide + 2.0, float(kBins));  // in about
    const float n = in_.x * in_.y * in_.z;
    if (n <= 256.0) return true;
    uint before;
    Counts* c = (Counts*)g.counts;
    if (n > 524288.0) {  // a tenth of all there are: no thin thing among so many, and each such one would hold a lane up
        InterlockedOr(c->wide, 1u << 31, before);
        return false;
    }
    InterlockedOr(c->wide, 0u, before);
    if (before <= kMostWide) InterlockedAdd(c->wide, uint(n / 16.0), before);
    return before <= kMostWide;
}
uint pieceAt(uint i) { const uint pieces = g.ask->each - 1u; return i / pieces * g.ask->each + i % pieces; }  // the row it begins with
[shader("compute")]
[numthreads(64, 1, 1)]
void csCount(uint3 t : SV_DispatchThreadID) {
    const uint i = t.x + g.first;
    if (i >= g.ask->strands * (g.ask->each - 1u)) return;
    const BodyHead h = *g.head;
    const Piece p = pieceOf(h, pieceAt(i));
    Counting to;
    if (p.there && gone(p, h.per)) across(p, h.per, to);
}
[shader("compute")]
[numthreads(64, 1, 1)]
void csFile(uint3 t : SV_DispatchThreadID) {
    const uint i = t.x + g.first;
    if (i >= g.ask->strands * (g.ask->each - 1u) || !filled()) return;
    const uint row = pieceAt(i);
    const BodyHead h = *g.head;
    const Piece p = pieceOf(h, row);
    Filing to = { filed(p, row) };
    if (p.there) across(p, h.per, to);
}

// The same by the piece as the rows have it; `o` and lengths in halves of BodyHead::cell.
bool met(BodyHead h, uint row, float3 o, float3 d, float most) {
    const float by = 2.0 / h.cell;
    const float3 a = (threeOf(g.rows.places, row) - h.from) * by - o, u = (threeOf(g.rows.places, row + 1u) - h.from) * by - o - a;
    const float uu = dot(u, u), ud = dot(u, d), au = dot(a, u), ad = dot(a, d), det = uu - ud * ud;
    if (det <= 1e-7 * uu) return false;
    const float share = (ud * ad - au) / det, s = share * ud + ad;
    if (share < 0.0 || share >= 1.0 || s <= 0.0 || s >= most) return false;
    const float3 off = a + u * share - d * s;
    const float r = 0.5 * by * lerp(widthOf(g.rows, g.ask, row), widthOf(g.rows, g.ask, row + 1u), share);
    return dot(off, off) < r * r;
}
static const uint kFull = 4096u;  // of a bin with more pieces than these none is asked: nothing comes through
// Whether a ray of `bins` meets a piece that is none of its own strand's about it; `at`: the bin that it comes from.
bool meets(BodyHead h, uint own, float3 at, float3 way, float bins) {
    const Going going = goingOf(h.per, way);
    const float3 d = going.on, back = 1.0 / h.per, start = at * back;
    const float most = bins / going.many;  // in halves of a cell's length, in which pieces are met
    int3 bin = clamp(int3(floor(at)), 0, int(kBins) - 1);
    const float3 over = 1.0 / select(abs(d) < 1e-9, 1e-9, d);
    const int3 go = int3(select(d < 0.0, -1.0, 1.0));
    float3 next = (float3(bin) + select(d < 0.0, 0.0, 1.0) - at) * over;
    [loop] for (uint k = 0; k < 24u; ++k) {
        const uint b = binOf(uint3(bin)), end = min(g.bins[b], g.ask->entries);
        uint i = b != 0u ? g.bins[b - 1u] : 0u;
        if (end - i > kFull) return true;
        [loop] for (; i < end; ++i) {
            const Filed f = g.entries[i];
            const uint row = f.e & 0x3fffffu;
            if (row + 1u >= own && row <= own + 1u) continue;
            const float3 a = firstEnd(f) * back - start, u = lastEnd(f) * back - start - a;
            const float uu = dot(u, u), ud = dot(u, way), au = dot(a, u), ad = dot(a, way), det = uu - ud * ud;
            if (det <= 1e-7 * uu) continue;
            const float share = (ud * ad - au) / det, s = share * ud + ad;
            if (share < -0.001 || share > 1.001 || s <= -0.01 || s >= most + 0.01) continue;
            const float3 off = a + u * share - way * s;
            const float r = exp2(float(f.e >> 22) * (1.0 / 64.0) - 12.0);
            if (dot(off, off) < r * r && met(h, row, start, way, most)) return true;
        }
        const float far = min(next.x, min(next.y, next.z));
        if (far >= bins) return false;
        if (next.x <= far) bin.x += go.x, next.x += abs(over.x);
        else if (next.y <= far) bin.y += go.y, next.y += abs(over.y);
        else bin.z += go.z, next.z += abs(over.z);
        if (any(bin < 0) || any(bin >= int(kBins))) return false;
    }
    return false;
}

// The points by the cell that they lie in, so that what threads side by side read lies side by side.
uint cellOfPoint(uint row) {
    float3 p;
    if (!placed(g.rows, row, p)) return 0u;
    const uint3 c = uint3(clamp((p - g.head->from) / g.head->cell * g.head->per, 0.0, float(kGrid) - 0.5));
    return c.x + kGrid * (c.y + kGrid * c.z);
}
[shader("compute")]
[numthreads(64, 1, 1)]
void csSeats(uint3 t : SV_DispatchThreadID) {
    const uint i = t.x + g.first;
    if (i < g.ask->strands * g.ask->each) InterlockedAdd(g.bins[cellOfPoint(i)], 1u);
}
[shader("compute")]
[numthreads(64, 1, 1)]
void csSeat(uint3 t : SV_DispatchThreadID) {
    const uint i = t.x + g.first;
    if (i >= g.ask->strands * g.ask->each) return;
    uint at;
    InterlockedAdd(g.bins[cellOfPoint(i)], 1u, at);
    g.order[at] = i;
}

static const uint kRays = 64u;
// The likeliest (way, x) of e^-e^(x - way . d) for these answers from 0 to 1, held near an open place by a little: Newton's steps on a sum that bends one way.
float4 fitted(float3 ways[kRays], float lets[kRays]) {
    float4 b = float4(0, 0, 0, -0.5);
    [loop] for (uint n = 0; n < 8u; ++n) {
        float4 up = -0.35 * (b - float4(0, 0, 0, -0.5));
        float4x4 h = float4x4(0.35, 0, 0, 0, 0, 0.35, 0, 0, 0, 0, 0.35, 0, 0, 0, 0, 0.35);
        [loop] for (uint j = 0; j < kRays; ++j) {
            const float4 x = float4(-ways[j], 1.0);
            const float m = exp(clamp(dot(b, x), -8.0, 5.0)), q = 1.0 - exp(-m);  // q: how likely something is in the way
            const float first = lets[j] * -m + (1.0 - lets[j]) * m * exp(-m) / max(q, 1e-6);
            const float w = m * m * exp(-m) / max(q, 1e-6);  // Fisher's
            up += x * first;
            h[0] += x * (x.x * w), h[1] += x * (x.y * w), h[2] += x * (x.z * w), h[3] += x * (x.w * w);
        }
        float4 y = up;  // Gauss, four by four
        [unroll] for (uint c = 0; c < 4u; ++c)
            [unroll] for (uint d = c + 1u; d < 4u; ++d) {
                const float f = h[d][c] / h[c][c];
                h[d] -= h[c] * f, y[d] -= y[c] * f;
            }
        float4 step;
        step.w = y.w / h[3][3];
        step.z = (y.z - h[2][3] * step.w) / h[2][2];
        step.y = (y.y - h[1][2] * step.z - h[1][3] * step.w) / h[1][1];
        step.x = (y.x - h[0][1] * step.y - h[0][2] * step.z - h[0][3] * step.w) / h[0][0];
        const float big = length(step);
        b += step * min(1.0, 2.0 / max(big, 1e-6));
        if (big < 0.01) break;
    }
    return clamp(b, -8.0, 8.0);
}
[shader("compute")]
[numthreads(64, 1, 1)]
void csNear(uint3 t : SV_DispatchThreadID) {
    const uint n = t.x + g.first, each = g.ask->each;
    if (n >= g.ask->strands * each || !filled()) return;
    const uint i = g.order[n];
    const uint k = i % each, root = i - k, own = root + min(k, each - 2u);
    float3 here, beside;
    PointNear o = { packNear(float4(0, 0, 0, -8)), packNear(float4(0, 0, 0, -8)), 0xffffffffu };
    if (!placed(g.rows, i, here) || !placed(g.rows, k + 1u < each ? i + 1u : i - 1u, beside)) { g.near[i] = o; return; }
    const BodyHead h = *g.head;
    const BodyOf b = { h.from, h.cell, h.least, h.most, h.per, nullptr, nullptr, nullptr, g.cells, g.smooth };
    const float3 at = inCells(b, lerp(here, beside, 0.02));
    // What it grows from is a plane under its root, as far as a few cells about that. By lengths of BodyHead::cell.
    float3 out_ = 0.0, foot = 0.0;
    float above = 1e6;
    if (g.rows.ground != nullptr) {
        out_ = threeOf(g.rows.ground, root), foot = (threeOf(g.rows.places, root) - h.from) / h.cell;
        const float3 here_ = at / h.per;
        const float size = dot(out_, out_);
        if (numbers(out_) && size > 0.0) out_ *= rsqrt(size), above = max(dot(here_ - foot, out_), 0.0);
    }
    float3 ways[kRays];
    float lets[kRays], cells[kRays];
    uint2 open = 0u;
    [loop] for (uint j = 0; j < kRays; ++j) {
        const float3 d = wayOf(j, kRays);
        const float down = -dot(d, out_), s = above / max(down, 1e-9);
        const float3 off = (at / h.per + d * s - foot) * h.per;
        const bool ground = down > 0.0 && s * goingOf(h.per, d).many < kNear && dot(off, off) < 16.0;
        ways[j] = d;
        lets[j] = ground || meets(h, own, 2.0 * at, d, 2.0 * kNear) ? 0.0 : 1.0;
        if (lets[j] != 0.0) open[j >> 5] |= 1u << (j & 31u);
        cells[j] = through(b, at, d, 0.0, kNear);
    }
    o.lets = packNear(fitted(ways, lets)), o.cells = packNear(fitted(ways, cells)), o.open = open;
    g.near[i] = o;
}
