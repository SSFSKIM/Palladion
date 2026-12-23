// A trial: a frame read from kept pictures of its layers (layers_file.h, written by pld-n5-layers), front to back, and
// written where a stored tile's pixels are. A pixel takes the mean over itself of the picture, in whose every cell there
// is a slope that keeps its mean: 5 cells an axis at 2 cells a pixel, up to 6 at 2.83. Where a tile is smooth that is
// its value at the pixel's middle.
struct LayerRow {
    float2 at;
    float r;
    uint across, down, tiles, unused0, unused1;
};
struct Layers {
    LayerRow* rows;
    uint* words;
    uint2* cells;
    uint2* pixels;
    uint* words8;  // the same tiles, whose full ones have 8 bits a channel between the least and the most in the tile:
    uint* data8;   // four words of those, then a word a cell. What a tile's word says is its first word here
    uint width, height, count, columns;  // columns: 16 x 16 pixels each
};
static const uint kWide = 0u, kNarrow = 1u, kOneTap = 2u, kNoRead = 3u;  // the last two to see what the time goes to
[[vk::push_constant]] ConstantBuffer<Layers> g;

static const uint kTile = 16u, kBorder = 3u, kPitch = kTile + 2u * kBorder;
enum : uint { kEmpty, kOne, kEighth, kFourth, kSecond, kFull };

float4 unpack16(uint2 c) {
    return float4(float(c.x & 0xFFFFu), float(c.x >> 16), float(c.y & 0xFFFFu), float(c.y >> 16));
}

float4 cellAt<let HOW : uint>(uint first, uint i) {
    if (HOW == kNarrow) return unpack16(uint2(g.data8[first + 2u * i], g.data8[first + 2u * i + 1u]));
    return unpack16(g.cells[first + i]);
}
float4 unpack8(uint c) { return float4(float(c & 255u), float((c >> 8) & 255u), float((c >> 16) & 255u), float(c >> 24)); }

// The cells' weights from cell `first` on, for the mean over [a, a + r), 2 <= r < 3: `count` of them, 5 or 6.
struct Taps {
    float w[6];
    int first;
    uint count;
};
Taps tapsOf(float a, float r) {
    const float b = a + r, c0 = floor(a), c1 = floor(b), s = a - c0, e = b - c1, scale = 1.0f / r;
    const float ja = 0.25f * s * (1.0f - s), jb = 0.25f * e * (1.0f - e);  // what a slope adds to a cell that is covered in part
    Taps t;
    t.first = int(c0) - 1;
    t.w[0] = -ja * scale;
    t.w[1] = (1.0f - s) * scale;
    const bool long_ = c1 - c0 > 2.5f;
    t.w[2] = (1.0f + ja + (long_ ? 0.0f : jb)) * scale;
    t.w[3] = (long_ ? 1.0f + jb : e) * scale;
    t.w[4] = (long_ ? e : -jb) * scale;
    t.w[5] = long_ ? -jb * scale : 0.0f;
    t.count = long_ ? 6u : 5u;
    return t;
}

float4 fullAt<let HOW : uint>(uint first, float2 p, float r) {  // p: from the tile's corner
    const Taps x = tapsOf(p.x - 0.5f * r, r), y = tapsOf(p.y - 0.5f * r, r);
    if (HOW == kOneTap) return cellAt<HOW>(first, uint(p.y + float(kBorder)) * kPitch + uint(p.x + float(kBorder)));
    uint row = (HOW == kNarrow ? first + 4u : first) + uint(y.first + int(kBorder)) * kPitch + uint(x.first + int(kBorder));
    float4 sum = float4(0.0f);
    for (uint j = 0u; j < y.count; ++j, row += kPitch) {
        float4 line = float4(0.0f);
        for (uint i = 0u; i < x.count; ++i) line += x.w[i] * (HOW == kNarrow ? unpack8(g.data8[row + i]) : unpack16(g.cells[row + i]));
        sum += y.w[j] * line;
    }
    if (HOW == kNarrow) {
        const uint4 h = ((uint4*)(g.data8 + first))[0];
        return unpack16(h.xy) + sum * unpack16(h.zw) * (1.0f / 255.0f);
    }
    return sum;
}
float4 smoothAt<let HOW : uint>(uint first, float2 p, uint kind) {
    const uint n = 2u << (kind - kEighth);  // steps an axis
    const float2 at = (p - 0.5f) * (float(n) / float(kTile));
    const float2 lo = clamp(floor(at), 0.0f, float(n - 1u)), f = at - lo;
    const uint i = uint(lo.y) * (n + 1u) + uint(lo.x);
    return lerp(lerp(cellAt<HOW>(first, i), cellAt<HOW>(first, i + 1u), f.x),
                lerp(cellAt<HOW>(first, i + n + 1u), cellAt<HOW>(first, i + n + 2u), f.x), f.y);
}

uint2 frontToBack<let HOW : uint>(float2 middle) {
    float3 color = float3(0.0f);
    float left = 1.0f;
    for (uint k = g.count; k-- > 0u && left > 0.0f;) {
        const LayerRow l = g.rows[k];
        const float2 p = middle * l.r + l.at;
        if (any(p < 0.0f) || any(p >= float2(float(kTile * l.across), float(kTile * l.down)))) continue;
        const uint2 c = uint2(p) / kTile;
        const uint word = (HOW == kNarrow ? g.words8 : g.words)[l.tiles + c.y * l.across + c.x];
        const uint kind = word & 7u, first = word >> 4;
        if (kind == kEmpty) continue;
        const float2 q = p - float2(c * kTile);
        float4 v;
        if (HOW == kNoRead) v = float4(float(first & 255u), 0.0f, 0.0f, 1000.0f);
        else if (kind == kOne) v = cellAt<HOW>(first, 0u);
        else if (kind == kFull) v = fullAt<HOW>(first, q, l.r);
        else v = smoothAt<HOW>(first, q, kind);
        v *= 1.0f / 65535.0f;
        const bool opaque = (word & 8u) != 0u;
        v.w = opaque ? 1.0f : saturate(v.w);
        color += left * clamp(v.xyz, 0.0f, v.w);
        left = opaque ? 0.0f : left * (1.0f - v.w);
    }
    const uint4 u = uint4(float4(saturate(color), 1.0f - left) * 65535.0f + 0.5f);
    return uint2(u.x | (u.y << 16), u.z | (u.w << 16));
}

void pixel<let HOW : uint>(uint2 p) {
    if (p.x >= g.width || p.y >= g.height) return;
    const uint2 t = p / 16u, q = p % 16u;
    g.pixels[256u * (t.y * g.columns + t.x) + 16u * q.y + q.x] = frontToBack<HOW>(float2(p) + 0.5f);
}
[shader("compute")] [numthreads(8, 8, 1)] void layers(uint2 p : SV_DispatchThreadID) { pixel<kWide>(p); }
[shader("compute")] [numthreads(8, 8, 1)] void layersNarrow(uint2 p : SV_DispatchThreadID) { pixel<kNarrow>(p); }
[shader("compute")] [numthreads(8, 8, 1)] void layersOneTap(uint2 p : SV_DispatchThreadID) { pixel<kOneTap>(p); }
[shader("compute")] [numthreads(8, 8, 1)] void layersNoRead(uint2 p : SV_DispatchThreadID) { pixel<kNoRead>(p); }
