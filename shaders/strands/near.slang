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
    [MayBeNull] uint* entries;    // pieces, bin after bin
    [MayBeNull] PointNear* near;
    [MayBeNull] uint* counts;     // Counts
    uint first, pad;
    DescriptorHandle<Texture2D<float4>> cells;
    DescriptorHandle<SamplerState> smooth;
};
[[vk::push_constant]] ConstantBuffer<Push> g;
static const uint kBins = 2u * kGrid;
uint binOf(uint3 b) { return b.x + kBins * (b.y + kBins * b.z); }

// A piece's ends in bins, w its half width.
struct Piece { float4 a, b; bool there; };
Piece pieceOf(BodyHead h, uint a) {
    Piece p;
    float3 from, to;
    p.there = placed(g.rows, a, from) && placed(g.rows, a + 1u, to);
    const float by = 2.0 / h.cell;
    p.a = float4((from - h.from) * by, 0.5 * by * widthOf(g.rows, g.ask, a)), p.b = float4((to - h.from) * by, 0.5 * by * widthOf(g.rows, g.ask, a + 1u));
    return p;
}
// Every bin that the piece comes into: layer after layer along its longest way, in each a box about the part of it that is there.
interface IBin { [mutating] void take(uint bin); };
struct Counting : IBin { [mutating] void take(uint bin) { InterlockedAdd(g.bins[bin], 1u); } };
struct Filing : IBin {
    uint piece;
    [mutating] void take(uint bin) {
        uint at;
        InterlockedAdd(g.bins[bin], 1u, at);
        if (at < g.ask->entries) g.entries[at] = piece;
    }
};
void across<T : IBin>(Piece p, inout T to) {
    const float3 u = p.b.xyz - p.a.xyz, size = abs(u);
    const uint k = size.x >= size.y && size.x >= size.z ? 0u : size.y >= size.z ? 1u : 2u, m = (k + 1u) % 3u, n = (k + 2u) % 3u;
    const float r = max(p.a.w, p.b.w), most = float(kBins) - 0.5;
    const float low = min(p.a[k], p.b[k]), high = max(p.a[k], p.b[k]), each = 1.0 / max(size[k], 1e-9);
    const uint first = uint(clamp(low - r, 0.0, most)), last = uint(clamp(high + r, 0.0, most));
    [loop] for (uint i = first; i <= last && i < kBins; ++i) {
        // The part of it whose thread comes into this layer.
        const float s = saturate((float(i) - r - low) * each), t = saturate((float(i) + 1.0 + r - low) * each);
        const float a = u[k] >= 0.0 ? s : 1.0 - t, b = u[k] >= 0.0 ? t : 1.0 - s;
        const float2 pa = float2(p.a[m], p.a[n]) + float2(u[m], u[n]) * a, pb = float2(p.a[m], p.a[n]) + float2(u[m], u[n]) * b;
        const uint2 from = uint2(clamp(min(pa, pb) - r, 0.0, most)), end = uint2(clamp(max(pa, pb) + r, 0.0, most));
        [loop] for (uint y = from.y; y <= end.y && y < kBins; ++y)
            [loop] for (uint x = from.x; x <= end.x && x < kBins; ++x) {
                uint3 bin;
                bin[k] = i, bin[m] = x, bin[n] = y;
                to.take(binOf(bin));
            }
    }
}
uint pieceAt(uint i) { const uint pieces = g.ask->each - 1u; return i / pieces * g.ask->each + i % pieces; }  // the row it begins with
[shader("compute")]
[numthreads(64, 1, 1)]
void csCount(uint3 t : SV_DispatchThreadID) {
    const uint i = t.x + g.first;
    if (i >= g.ask->strands * (g.ask->each - 1u)) return;
    const Piece p = pieceOf(*g.head, pieceAt(i));
    Counting to;
    if (p.there) across(p, to);
}
[shader("compute")]
[numthreads(64, 1, 1)]
void csFile(uint3 t : SV_DispatchThreadID) {
    const uint i = t.x + g.first;
    if (i >= g.ask->strands * (g.ask->each - 1u) || ((Counts*)g.counts)->entries > g.ask->entries) return;
    const uint row = pieceAt(i);
    const Piece p = pieceOf(*g.head, row);
    Filing to = { row };
    if (p.there) across(p, to);
}

// Whether a ray of `most` bins meets a piece that is none of its own strand's about it.
bool meets(BodyHead h, uint own, float3 o, float3 d, float most) {
    int3 bin = clamp(int3(floor(o)), 0, int(kBins) - 1);
    const float3 over = 1.0 / select(abs(d) < 1e-9, 1e-9, d);
    const int3 go = int3(select(d < 0.0, -1.0, 1.0));
    float3 next = (float3(bin) + select(d < 0.0, 0.0, 1.0) - o) * over;
    [loop] for (uint k = 0; k < 24u; ++k) {
        const uint b = binOf(uint3(bin)), end = min(g.bins[b], g.ask->entries);
        uint i = b != 0u ? g.bins[b - 1u] : 0u;
        [loop] for (uint n = 0; n < 4096u && i < end; ++n, ++i) {
            const uint row = g.entries[i];
            if (row + 1u >= own && row <= own + 1u) continue;
            const float by = 2.0 / h.cell;
            const float3 a = (threeOf(g.rows.places, row) - h.from) * by - o, u = (threeOf(g.rows.places, row + 1u) - h.from) * by - o - a;
            const float uu = dot(u, u), ud = dot(u, d), au = dot(a, u), ad = dot(a, d), det = uu - ud * ud;
            if (det <= 1e-7 * uu) continue;
            const float share = (ud * ad - au) / det, s = share * ud + ad;
            if (share < 0.0 || share >= 1.0 || s <= 0.0 || s >= most) continue;
            const float3 off = a + u * share - d * s;
            const float r = 0.5 * by * lerp(widthOf(g.rows, g.ask, row), widthOf(g.rows, g.ask, row + 1u), share);
            if (dot(off, off) < r * r) return true;
        }
        const float far = min(next.x, min(next.y, next.z));
        if (far >= most) return false;
        if (next.x <= far) bin.x += go.x, next.x += abs(over.x);
        else if (next.y <= far) bin.y += go.y, next.y += abs(over.y);
        else bin.z += go.z, next.z += abs(over.z);
        if (any(bin < 0) || any(bin >= int(kBins))) return false;
    }
    return false;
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
    const uint i = t.x + g.first, each = g.ask->each;
    if (i >= g.ask->strands * each || ((Counts*)g.counts)->entries > g.ask->entries) return;
    const uint k = i % each, root = i - k, own = root + min(k, each - 2u);
    float3 here, beside;
    PointNear o = { packNear(float4(0, 0, 0, -8)), packNear(float4(0, 0, 0, -8)), 0xffffffffu };
    if (!placed(g.rows, i, here) || !placed(g.rows, k + 1u < each ? i + 1u : i - 1u, beside)) { g.near[i] = o; return; }
    const BodyHead h = *g.head;
    const BodyOf b = { h.from, h.cell, h.least, h.most, nullptr, nullptr, nullptr, g.cells, g.smooth };
    const float3 at = (lerp(here, beside, 0.02) - h.from) / h.cell;
    // What it grows from is a plane under its root, as far as a few cells about that.
    float3 out_ = 0.0, foot = 0.0;
    float above = 1e6;
    if (g.rows.ground != nullptr) {
        out_ = threeOf(g.rows.ground, root), foot = (threeOf(g.rows.places, root) - h.from) / h.cell;
        const float size = dot(out_, out_);
        if (numbers(out_) && size > 0.0) out_ *= rsqrt(size), above = max(dot(at - foot, out_), 0.0);
    }
    float3 ways[kRays];
    float lets[kRays], cells[kRays];
    uint2 open = 0u;
    [loop] for (uint j = 0; j < kRays; ++j) {
        const float3 d = wayOf(j, kRays);
        const float down = -dot(d, out_), s = above / max(down, 1e-9);
        const float3 off = at + d * s - foot;
        const bool ground = down > 0.0 && s < kNear && dot(off, off) < 16.0;
        ways[j] = d;
        lets[j] = ground || meets(h, own, 2.0 * at, d, 2.0 * kNear) ? 0.0 : 1.0;
        if (lets[j] != 0.0) open[j >> 5] |= 1u << (j & 31u);
        cells[j] = through(b, at, d, 0.0, kNear);
    }
    o.lets = packNear(fitted(ways, lets)), o.cells = packNear(fitted(ways, cells)), o.open = open;
    g.near[i] = o;
}
