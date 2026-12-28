// The surfaces of a view's pixels, as engine.surfaces leaves them (view3d/surfaces.h): what a pass that asks for light at
// a surface, and the shading after it, read instead of triangles. A pixel's four samples lie on up to four surfaces:
// samples of one draw whose normals and planes agree are on one. No sample is on two, and one that sees nothing opaque is
// on none.
//
// The first surface of a pixel is a texel of `k` and of `s`. The others lie in `rest`, one after another from where `more`
// says, which is written, and may be read, only where `k` counts more than one. So a pass that looks for a surface among
// neighbours pays one load a neighbour, and more only where there is more to see. A pass that keeps something for each
// surface does the same: a texel for the first, and a list under Surface::index for the others.
#pragma once
// A push block holds these four one by one, the handles after everything else in it, and the kernel puts them together:
// Metal's reflection has no true offset for a struct of both.
struct Surfaces {
    uint4* rest;  // k and s together
    DescriptorHandle<Texture2D<uint2>> k;
    DescriptorHandle<Texture2D<uint2>> s;
    DescriptorHandle<Texture2D<uint>> more;
};
struct Surface {
    float depth;    // along the view's axis, of the surface's point
    float3 flat;    // the triangle's own normal and
    float3 normal;  // the shading normal, both towards the camera, of unit length
    float2 place;   // of the point, in the pixel
    uint samples;   // which of the four are on it
    uint seen;      // those whose places are on its plane: all of them, or the one where the point is
    bool lit;       // not one that has its light already (display-referred), which asks for none
    float lift;     // how far off its plane its rays begin, in pixels' sides
    bool back;      // the triangle is seen from behind
    uint triangle;  // its number (shade.slang), at the point or at the first sample: with that, the draw
    uint index;     // in `rest`; kFirstSurface for a pixel's first
};
static const uint kFirstSurface = 0xffffffffu;
// Where the raster's four samples lie: the standard places.
static const float2 kSurfaceSamples[4] = { float2(.375, .125), float2(.875, .375), float2(.125, .625), float2(.625, .875) };

// Of a view, for a surface's point: view3d::surface_camera fills it.
struct SurfaceCamera {
    float3 origin;       // where a line of sight is at depth 0: the camera, or an orthographic one's upper left corner
    float perspective;   // 1, or 0
    float3 ahead;        // a line's way for each unit of depth, at the upper left corner of the picture
    uint width;
    float3 across;       // and what a pixel to the right adds: to that way, or for an orthographic camera to the origin
    uint height;
    float3 down;         // a pixel down
    float pixel;         // a pixel's side in the world, at depth 1 or anywhere
};

uint octahedral(float3 n, uint bits) {
    n /= abs(n.x) + abs(n.y) + abs(n.z);
    const float2 e = n.z >= 0.0 ? n.xy : (1.0 - abs(n.yx)) * select(n.xy >= 0.0, 1.0, -1.0);
    const uint2 u = uint2(saturate(e * 0.5 + 0.5) * float((1u << bits) - 1u) + 0.5);
    return u.x | u.y << bits;
}
float3 fromOctahedral(uint p, uint bits) {
    const uint m = (1u << bits) - 1u;
    const float2 e = float2(p & m, p >> bits & m) / float(m) * 2.0 - 1.0;
    float3 n = float3(e, 1.0 - abs(e.x) - abs(e.y));
    if (n.z < 0.0) n.xy = (1.0 - abs(n.yx)) * select(n.xy >= 0.0, 1.0, -1.0);
    return normalize(n);
}
// Of two lists of what glows that a tile may have (engine.glow_light), whether a surface has the second: from a depth on or, where `facing` isn't 0, by how far
// it faces a way.
bool ofSecond(uint from, uint facing, float depth, float3 normal) { return facing != 0u ? dot(fromOctahedral(facing, 15u), normal) >= asfloat(from) : depth >= asfloat(from); }

// A ray begins a tenth of a pixel off its surface, which is less than shows, or it would meet the triangle it leaves. A
// surface that is shaded as a formula has it (formula_hits.slang) stands off its triangles: there a further eighth of that
// distance, in two steps.
float liftOf(uint step) { return step == 0u ? .1 : .7; }
uint liftFor(float off) { return off <= 2.0 ? 0u : 1u; }

// x of k: the depth; y: the flat normal in 28 bits, and the pixel's number of surfaces, 0 to 4, in the upper 4.
// x of s: the shading normal in 22 bits, the samples in 4, and in 3 whose place the point is: 0 the mean of the samples',
// else 1 + a sample's; and in the next three whether it is lit, seen from behind, and liftOf's step. y: the triangle.
uint2 packK(float depth, float3 flat, uint count) { return uint2(asuint(depth), octahedral(flat, 14) | count << 28); }
uint2 packS(float3 normal, uint samples, uint at, bool lit, bool back, uint triangle) {
    return uint2(octahedral(normal, 11) | samples << 22 | at << 26 | (lit ? 1u << 29 : 0u) | (back ? 1u << 30 : 0u), triangle);
}
bool isLit(uint2 s) { return (s.x >> 29 & 1u) != 0u; }
// Of a surface's x of s: the same with another normal and lift.
uint withNormal(uint x, float3 normal, uint lift) { return x & 0x7fc00000u | octahedral(normal, 11) | lift << 31; }
Surface unpackSurface(uint2 k, uint2 s, uint index) {
    Surface o;
    o.depth = asfloat(k.x);
    o.flat = fromOctahedral(k.y, 14);
    o.normal = fromOctahedral(s.x, 11);
    o.samples = s.x >> 22 & 15u;
    o.lit = isLit(s), o.back = (s.x >> 30 & 1u) != 0u;
    o.lift = liftOf(s.x >> 31);
    const uint at = s.x >> 26 & 7u;
    float2 sum = 0.0;
    [ForceUnroll] for (uint i = 0; i < 4; ++i)
        if (at != 0u ? i == at - 1u : (o.samples >> i & 1u) != 0u) sum += kSurfaceSamples[i];
    o.place = sum / float(at != 0u ? 1u : max(countbits(o.samples), 1u));
    o.seen = at != 0u ? 1u << (at - 1u) : o.samples;
    o.triangle = s.y;
    o.index = index;
    return o;
}

uint surfaceCount(Surfaces v, int2 p) { return v.k.Load(int3(p, 0)).y >> 28; }
// Surface `k` of a pixel that has more than `k`.
Surface surfaceAt(Surfaces v, int2 p, uint k) {
    if (k == 0u) return unpackSurface(v.k.Load(int3(p, 0)), v.s.Load(int3(p, 0)), kFirstSurface);
    const uint index = v.more.Load(int3(p, 0)) + k - 1u;
    const uint4 r = v.rest[index];
    return unpackSurface(r.xy, r.zw, index);
}
// Whose draw a triangle is, from what view3d::chunk_draws gives of the frame. Of a copy's: the word after all the draws'.
uint drawIn(uint* chunks, uint triangle) { return chunks[1u + min((triangle - 1u) >> (chunks[0] & 31u), chunks[0] >> 5)]; }
uint surfaceDraw(uint* chunks, Surface s) { return drawIn(chunks, s.triangle); }
// The surface's point, in the scene's space; and any other point of its plane, for a line of sight a little aside.
float3 surfacePoint(SurfaceCamera* c, int2 p, Surface s) {
    const float2 at = float2(p) + s.place;
    const float3 aside = c->across * at.x + c->down * at.y;
    return c->origin + c->ahead * s.depth + aside * (c->perspective != 0.0 ? s.depth : 1.0);
}

// Where a surface's rays may start, from its point, in pixels: between the places of the pixel's samples that see it, and
// no further. What lies past them may be behind another wall, or in it: where wall and ceiling meet a ray from there starts
// outside of the room.
struct Within {
    float2 corner[4];  // the samples in their turn round the middle, 0 1 3 2; one that sees something else is its neighbour
    float2 at(float2 pixel) {  // of a place in the pixel, from its middle
        const float2 t = saturate(pixel + .5);
        return lerp(lerp(corner[0], corner[1], t.x), lerp(corner[2], corner[3], t.x), t.y);
    }
};
Within within(Surface s) {
    Within o;
    [ForceUnroll] for (uint k = 0; k < 4; ++k) {
        const uint j = (s.seen >> k & 1u) != 0u ? k : (s.seen >> (k ^ 1u) & 1u) != 0u ? k ^ 1u : (s.seen >> (k ^ 2u) & 1u) != 0u ? k ^ 2u : k ^ 3u;
        o.corner[k] = kSurfaceSamples[j] - s.place;
    }
    return o;
}
float3 sight(SurfaceCamera c, float2 px) {  // the way of a line of sight for each unit of depth
    return c.perspective != 0.0 ? c.ahead + c.across * px.x + c.down * px.y : c.ahead;
}
// A pixel's two sides on a surface's plane, `depth` off. The more it is seen from the side the longer they are, without an
// end: 1 / .06 of the pixel is about the longest. A side cut shorter lies in the plane like any other: rays start along it,
// and from under the plane they would meet the surface itself.
void sides(SurfaceCamera c, float3 way, float depth, float3 flat, out float3 across, out float3 down) {
    const float scale = c.perspective != 0.0 ? depth : 1.0;
    const float into = 1.0 / min(dot(way, flat), -1e-5 * length(way)), most = scale * (1.0 + 1.0 / .06);
    across = c.across * scale, down = c.down * scale;
    across -= way * (dot(across, flat) * into);
    down -= way * (dot(down, flat) * into);
    across *= min(most * length(c.across) / length(across), 1.0);
    down *= min(most * length(c.down) / length(down), 1.0);
}
// From a point of a surface to `off` above its plane, towards the camera: `way` is the line of sight to it. Between the two
// is nothing, since the point is seen; along the normal there may be another wall. A line that lies in the plane, nearly, is
// left as `sides` leaves it.
float3 lifted(float3 way, float3 flat, float off) {
    const float3 back = -way / length(way);
    const float up = dot(back, flat), by = off / max(up, .06);
    return back * by + flat * max(off - by * up, 0.0);
}
// How far off its surface a ray begins, or it would meet the triangle that it leaves: past what the floats of its place are
// worth, past Surface::lift of the pixel, and past `least`, what view3d::chunk_starts says of its thing.
static const float kPlaceBits = 8.0 / 8388608.0;  // no less than two touching surfaces may be apart (tier1_depth.slang): of the depth, 2^-20
float rayBegins(SurfaceCamera c, float3 at, float depth, float3 across, float3 down, float lift, float least) {
    const float3 large = max(abs(at), abs(c.origin));
    return max(max(kPlaceBits * max(max(large.x, large.y), max(large.z, depth)), lift * sqrt(min(dot(across, across), dot(down, down)))), least);
}
// One rule for all rays that a pixel's surface sends, to lamps, to the sky and into what it mirrors: they begin between the
// places where the pixel's samples see it, and on the side that is seen `lifted` towards the eye, by rayBegins.
//   On the other side, where a thin sheet or a leaf is lit through, nothing is known to be free: a tenth of a pixel towards
// the light may be past a second sheet that touches this one, and draw a bright seam there. So these begin a fiftieth of a
// pixel past the plane along its normal, and more by what a bent mesh's next triangle may stand up at that place: twice as far
// as the smooth normal, `turns` off the flat one, has turned from the surface's point on.
static const float kPastPixel = .02;  // past what touches: more than tier1_depth.slang's 1/256 of a pixel, and so is the least of Surface::lift, a tenth
float bentUp(float3 aside, float3 turns) { return clamp(2.0 * dot(turns, aside), 0.0, .2 * length(aside)); }
float3 leaving(float3 from, float side, float3 at, float3 flat, float3 normal, float3 lift, float past) {
    return side > 0.0 ? from + lift : from - flat * (past + bentUp(from - at, normal - flat));
}
// How view3d::chunk_starts has a surface's thing: how far off it a ray has to begin whatever a pixel is, `least`. Or, where the
// thing's corners stand so far off that this would be seen, the thing itself, which a ray that begins as any does passes over
// while it is no higher than `high` over the surface (rays/past.slang): things that are lower than that still throw their shadow.
struct LeftDraw {
    uint draw;   // it is in a structure by itself (rays::Casters)
    float high;  // or 0: `least` says all
    bool is() { return high > 0.0; }
    float within(float3 way, float3 flat) { return high / max(abs(dot(way, flat)), 1e-6); }
};
struct Least {
    float least;
    LeftDraw own;
};
Least leastOf(float word, uint draw) {
    if (word < 0.0) return { 0.0, { draw, -word } };
    return { word, { 0u, 0.0 } };
}
// `starts`: chunk_starts' words.
Least leastOf(uint* starts, Surface s) {
    const float word = asfloat(surfaceDraw(starts, s));
    return leastOf(word, word < 0.0 ? surfaceDraw(starts + 2u + (starts[0] >> 5), s) : 0u);
}
struct Start {
    float3 at, flat, normal;  // the surface's point; its triangle's side and the smooth one, both to where the eye is
    float3 across, down;      // the pixel's two sides on its plane,
    Within within;            // and how much of them is its own
    float off, past;          // how far from the surface its rays begin, and those on its other side
    float3 lift;              // the way there of the former
    LeftDraw own;
    float3 place(float2 pixel) {  // of a place in the pixel, from its middle
        const float2 o = within.at(pixel);
        return at + across * o.x + down * o.y;
    }
    float3 start(float2 pixel) { return leaving(place(pixel), 1.0, at, flat, normal, lift, past); }
    float3 startPast(float2 pixel) { return leaving(place(pixel), -1.0, at, flat, normal, lift, past); }
};
// `px`: where the surface's point is in the picture.
Start startOf(SurfaceCamera c, float2 px, Surface s, float3 normal, Least least) {
    const float3 way = sight(c, px);
    Start o;
    o.at = c.origin + way * s.depth;
    if (c.perspective == 0.0) o.at += c.across * px.x + c.down * px.y;
    o.flat = s.flat, o.normal = normal, o.within = within(s);
    sides(c, way, s.depth, s.flat, o.across, o.down);
    o.off = rayBegins(c, o.at, s.depth, o.across, o.down, s.lift, least.least), o.lift = lifted(way, s.flat, o.off);
    o.past = rayBegins(c, o.at, s.depth, o.across, o.down, kPastPixel, least.least);
    o.own = least.own;
    return o;
}
// A pixel's side at the surface's distance.
float surfacePixel(SurfaceCamera* c, Surface s) { return c->perspective != 0.0 ? c->pixel * s.depth : c->pixel; }

// Whose draw a triangle is, however a kernel knows it.
interface IDrawOf { uint draw(uint triangle); }
struct ChunkDraws : IDrawOf {  // by view3d::chunk_draws' words
    uint* chunks;
    uint draw(uint triangle) { return drawIn(chunks, triangle); }
}
// Which of a pixel's surfaces in engine.surfaces.front a transparent fragment is on: one of `draw` that covers `samples`
// there and is at `at` in the scene's space. False for a fragment behind another transparent surface at all its samples,
// or as far behind one of its own draw that the light there may be another.
bool frontSurface<D : IDrawOf>(Surfaces front, SurfaceCamera* camera, D draws, int2 p, uint draw, uint samples, float3 at, out Surface found) {
    static const float kSame = 4.0;  // pixels off its plane: triangles within 1.5 of each other are one surface
    found = {};
    float best = kSame;
    const uint count = surfaceCount(front, p);
    for (uint k = 0; k < count; ++k) {
        const Surface s = surfaceAt(front, p, k);
        if ((s.samples & samples) == 0u || draws.draw(s.triangle) != draw) continue;
        const float off = abs(dot(at - surfacePoint(camera, p, s), s.flat)) / surfacePixel(camera, s);
        if (off < best) best = off, found = s;
    }
    return best < kSame;
}
// The one of `draw` that is seen from before, of a fragment that is seen from behind: the near side of its pane or its bowl.
bool nearSideOf<D : IDrawOf>(Surfaces front, D draws, int2 p, uint draw, out Surface found) {
    found = {};
    const uint count = surfaceCount(front, p);
    for (uint k = 0; k < count; ++k) {
        found = surfaceAt(front, p, k);
        if (!found.back && draws.draw(found.triangle) == draw) return true;
    }
    return false;
}
