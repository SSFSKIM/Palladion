// A surface's points as an author's material is handed them (C12 N6, M7). engine.materials' first pass lists where each material
// shows, and the kernel round the author's code finds the point there (found_points.slang). A painted surface's points other
// kernels read too, so that pass writes each in a pool of words, followed by what arrives there. A package's code reads this
// layout, and is drawn by engines built after it: what changes it is another version, in the kernel's name
// (cpp/shaderc/src/wrapper.cpp).
module material_points;
import palladion.shader;
#include "palladion/light_colour.slang"

// Of a view: where its lines of sight run (shaders/view3d/surfaces.slang, SurfaceCamera), and where the space that its
// positions are in begins in the scene.
public struct MaterialView {
    public float3 origin;
    public float perspective;  // 1, or 0
    public float3 ahead;
    public float exposure;
    public float3 across;
    public float high;  // the picture, in pixels
    public float3 down;
    public uint again;        // where the lists of what is asked again begin (below), in words of the pool, one after another
    public float3 scene;
    public uint againRoom;    // of each, in points
    // For found_points.slang.
    public uint heads;    // where the ImageHeads of the draws' looks lie, in words from the draws' words
    public uint copies;   // the first of the looks that places of copies have
    public uint through;  // kSeenThrough: of its see-through fragments; kAsked: of no view's surfaces, but of places that somebody asks about
    public uint none;     // 0
    public uint lists;    // where the lists of the materials' points begin, in words of the pool, one after another
    public uint room;     // of each, in points
    public uint listed;   // how many words from here on each one's number of points
    public uint againListed;  // how many words from here on each one's number of points that are asked again
    public uint pairs;        // the first of the view's other records that pixels with two have, two for each entry of those lists
    public uint deeps;        // how many words from the first look on a skin_depth.slang SkinOf for each of the draws'; 0: no look asks how deep it lies
    public float steps;       // how many of a point's ...X and ...Y go to a pixel: 1, or as of a picture so many times finer
    public uint asked;        // kAsked: where the slots' points begin, in words of the pool
    public uint stride;       // and from one's to the next's
    public uint pad[3];       // two of them lie in a row in asked.slang's, and a vector begins at a multiple of 16 bytes in each
    // Of the points that are listed for a material, how many run `n` of them has.
    public uint packed(uint* counts, uint n) { return packed(counts, n, room); }
    public uint packed(uint* counts, uint n, uint room) { return min(max(min(counts[0], room), kRunPoints * n) - kRunPoints * n, kRunPoints); }
    // And of a run of those that are asked again.
    public uint inAgain(uint* counts, uint n) { return min(max(min(counts[0], againRoom), kAgainRun * n) - kAgainRun * n, kAgainRun); }
};
public static const uint kSeenThrough = 1u, kAsked = 2u;
// Of a surface.
public struct MaterialLook {
    public float4 own[3];  // rows: from a way in the scene to one in the surface's own space; and in w its own colour, linear
    public uint values;    // where its values lie, in words from the first look
    public uint code;      // whose material it is, among the frame's
    public uint lamps;     // that a painted surface names: their places among the frame's, eight bits each
    public uint cut;       // of a cut face kCut, kInsideGiven and kInsideLit; and of a painted surface from bit 8 on the lamps' shares it doesn't look at
    // Whether a light is stated for the body's inside, which a cut face's point brings (found_points.slang).
    public bool lit() { return (cut & kInsideLit) != 0u; }
};
static const uint kCut = 1u, kInsideGiven = 2u, kInsideLit = 4u;
// Points of one material, one after another. Of a painted surface's, which writeMaterialPoint has written, and of see-through
// fragments, which writeThrough has: the first one's word in the pool, and how many, to kRunPoints. Of all others, kWholeTile: the
// first surfaces of all of eight by eight pixels, which nobody lists, by the corner's materialPlace; or kPacked: the so many-th
// run of the material's list, a materialPlace each, which all tiles fill together, and whose material that is; or, of those that
// its list has no room for, the first one's word in the pool and how many, a materialPlace each. kFills besides: all that eight
// by eight pixels show, in their order.
public struct MaterialRun {
    public uint first;
    public uint count;
};
public static const uint kRunPoints = 64u, kWholeTile = 1u << 31, kPacked = 1u << 30, kAgain = 1u << 28, kFills = 1u << 27;
// Of a run of a painted surface's.
public uint writtenIn(MaterialRun run) { return run.count & ~kFills; }
// The surface `k` of a pixel.
public uint materialPlace(int2 pixel, uint k) { return uint(pixel.x) | uint(pixel.y) << 15 | k << 30; }
// A see-through fragment: its pixel, the triangle and the samples that see it, the plane it lies on, and its place among them all.
public static const uint kThroughWords = 5u;
public void writeThrough(uint* to, int2 pixel, float depth, float3 flat, uint samples, uint triangle, uint index) {
    to[0] = uint(pixel.x) | uint(pixel.y) << 16, to[1] = asuint(depth), to[2] = octahedral(flat) | samples << 28, to[3] = triangle, to[4] = index;
}
public float3 throughFlat(uint* from) { return fromOctahedral(from[2] & 0xfffffffu); }

// A place that somebody asks about, who has written it (shaders/view3d/asked.slang): light that goes from thing to thing meets surfaces where no
// view shows them. Each lies in a slot of its asker's, whose number a material's list has, and the answer goes to the record of that number.
// With it goes how it is met: a view's middle, and a look's one place, know that of none but what the view shows of a thing that stands still.
public struct SeenBy {
    public float3 way;         // unit, to the place
    public float wide;         // how wide a pixel is there; 0: as the view sees it
    public float3 x, y;        // its two sides, for each of `wide`: what is beside a line that goes along `way`
    public float3 ownX, ownY;  // and MaterialPoint's, by the place that the thing has there
};
public static const uint kSeenWords = 9u;
public MaterialRun runOf(MaterialView* view, MaterialRun* runs, uint n) {
    if (view->through != kAsked) return runs[n];
    const MaterialRun r = { runs[0].first + n, runs[0].count };  // a list without holes
    return r;
}
// As they are read again, but for the changes in the thing's own space, which nobody works with before: along a way that a plane is seen
// from its edge by, what a normal loses when it is written turns what lies beside the way by much.
public float3 heldNormal(float3 n) { return fromOctahedral(octahedral(n)); }
public SeenBy heldSeen(SeenBy by) {
    const float2 a = fromHalves(halves(by.x.x, by.x.y)), b = fromHalves(halves(by.x.z, by.y.x)), c = fromHalves(halves(by.y.y, by.y.z));
    by.way = fromOctahedral(octahedral(by.way)), by.x = float3(a, b.x), by.y = float3(b.y, c);
    return by;
}
public void writeSeen(uint* to, SeenBy by) {
    to[0] = octahedral(by.way), to[1] = asuint(by.wide);
    to[2] = halves(by.x.x, by.x.y), to[3] = halves(by.x.z, by.y.x), to[4] = halves(by.y.y, by.y.z);
    const float own = max(max(length(by.ownX), length(by.ownY)), 1e-30);  // a thing's own scale is any, and a half's reach is not
    by.ownX /= own, by.ownY /= own;
    to[5] = asuint(own), to[6] = halves(by.ownX.x, by.ownX.y), to[7] = halves(by.ownX.z, by.ownY.x), to[8] = halves(by.ownY.y, by.ownY.z);
}
public SeenBy readSeen(uint* from) {
    const float2 a = fromHalves(from[2]), b = fromHalves(from[3]), c = fromHalves(from[4]), d = fromHalves(from[6]), e = fromHalves(from[7]), f = fromHalves(from[8]);
    const float own = asfloat(from[5]);
    const SeenBy by = { fromOctahedral(from[0]), asfloat(from[1]), float3(a, b.x), float3(b.y, c), float3(d, e.x) * own, float3(e.y, f) * own };
    return by;
}
// Two ways across one, as `right` and `down` are to a line of sight.
public void waysAcross(float3 way, out float3 x, out float3 y) {
    const float side = way.z >= 0.0 ? 1.0 : -1.0, a = -1.0 / (side + way.z), b = way.x * way.y * a;
    x = float3(1.0 + side * way.x * way.x * a, side * b, -side * way.x);
    y = float3(b, side + way.y * way.y * a, -way.y);
}

// How many words a point has: what the material reads of the mesh comes after the rest, in the order of the bits.
public uint materialPointWords(uint reads) {
    return 13u + ((reads & kReadsUv) != 0u ? 5u : 0u) + ((reads & kReadsUv2) != 0u ? 4u : 0u) + ((reads & kReadsColor) != 0u ? 6u : 0u) + ((reads & kReadsValue) != 0u ? 3u : 0u);
}
// Where a point's record goes: the first surface of a pixel, or another by its place among the others.
public static const uint kOfRest = 1u << 31;
public uint materialTarget(int2 pixel) { return uint(pixel.x) | uint(pixel.y) << 15; }

uint octahedral(float3 n) {
    n /= max(abs(n.x) + abs(n.y) + abs(n.z), 1e-30);
    const float2 e = n.z >= 0.0 ? n.xy : (1.0 - abs(n.yx)) * select(n.xy >= 0.0, 1.0, -1.0);
    const uint2 u = uint2(saturate(e * 0.5 + 0.5) * 16383.0 + 0.5);
    return u.x | u.y << 14;
}
float3 fromOctahedral(uint p) {
    const float2 e = float2(p & 16383u, p >> 14 & 16383u) / 16383.0 * 2.0 - 1.0;
    float3 n = float3(e, 1.0 - abs(e.x) - abs(e.y));
    if (n.z < 0.0) n.xy = (1.0 - abs(n.yx)) * select(n.xy >= 0.0, 1.0, -1.0);
    return normalize(n);
}
// (Slang's f32tof16 and f16tof32 make SPIR-V that wants a device with 16-bit types; GLSL's own make none.)
uint halves(float a, float b) {
    const float2 v = clamp(float2(a, b), -65504.0, 65504.0);
    __target_switch {
    case spirv: return spirv_asm { result:$$uint = OpExtInst glsl450 PackHalf2x16 $v };
    default: return f32tof16(v.x) | f32tof16(v.y) << 16;
    }
}
float2 fromHalves(uint v) {
    __target_switch {
    case spirv: return spirv_asm { result:$$float2 = OpExtInst glsl450 UnpackHalf2x16 $v };
    default: return float2(f16tof32(v & 0xffffu), f16tof32(v >> 16));
    }
}

// `at.position` in the view's space, not the scene's; the changes of the two positions, `toEye`, and what `reads` leaves out are
// not written.
public void writeMaterialPoint(uint* to, uint reads, uint target, uint look, MaterialPoint at) {
    to[0] = target;
    to[1] = look | (at.front ? 1u << 31 : 0u);
    to[2] = asuint(at.position.x), to[3] = asuint(at.position.y), to[4] = asuint(at.position.z);
    to[5] = asuint(at.own.x), to[6] = asuint(at.own.y), to[7] = asuint(at.own.z);
    to[8] = octahedral(at.flatNormal), to[9] = octahedral(at.normal);
    to[10] = halves(at.normalX.x, at.normalX.y), to[11] = halves(at.normalX.z, at.normalY.x), to[12] = halves(at.normalY.y, at.normalY.z);
    uint n = 13u;
    if ((reads & kReadsUv) != 0u) {
        to[n] = asuint(at.uv.x), to[n + 1u] = asuint(at.uv.y), to[n + 2u] = halves(at.uvX.x, at.uvX.y), to[n + 3u] = halves(at.uvY.x, at.uvY.y);
        to[n + 4u] = octahedral(at.tangent.xyz) | (at.tangent.w > 0.0 ? 1u : at.tangent.w < 0.0 ? 2u : 0u) << 28;
        n += 5u;
    }
    if ((reads & kReadsUv2) != 0u) {
        to[n] = asuint(at.uv2.x), to[n + 1u] = asuint(at.uv2.y), to[n + 2u] = halves(at.uv2X.x, at.uv2X.y), to[n + 3u] = halves(at.uv2Y.x, at.uv2Y.y);
        n += 4u;
    }
    if ((reads & kReadsColor) != 0u) {
        to[n] = halves(at.color.x, at.color.y), to[n + 1u] = halves(at.color.z, at.color.w);
        to[n + 2u] = halves(at.colorX.x, at.colorX.y), to[n + 3u] = halves(at.colorX.z, at.colorX.w);
        to[n + 4u] = halves(at.colorY.x, at.colorY.y), to[n + 5u] = halves(at.colorY.z, at.colorY.w);
        n += 6u;
    }
    if ((reads & kReadsValue) != 0u) to[n] = asuint(at.value), to[n + 1u] = asuint(at.valueX), to[n + 2u] = asuint(at.valueY);
}

// On a flat tile the normal is constant. In its place keep the changes in
// position along the two axes of a texel. The normal occupies only 28 bits.
static const uint kTileFootprint = 1u << 31;
public void tileFootprint(uint* to, float3 x, float3 y) {
    to[8] |= kTileFootprint;
    to[10] = halves(x.x, x.y), to[11] = halves(x.z, y.x), to[12] = halves(y.y, y.z);
}

// A point that was never written, held to as many bits as one that was. `none` is 0, and no compiler knows it: where the two
// halves of a pair of words are seen to undo each other a driver leaves both out, and the numbers keep bits that they lose elsewhere.
float2 heldHalves(float a, float b, uint none) { return fromHalves(halves(a, b) ^ none); }
public MaterialPoint heldPoint(MaterialPoint at, uint reads, uint none) {
    at.flatNormal = fromOctahedral(octahedral(at.flatNormal)), at.normal = fromOctahedral(octahedral(at.normal));
    const float2 a = heldHalves(at.normalX.x, at.normalX.y, none), b = heldHalves(at.normalX.z, at.normalY.x, none), c = heldHalves(at.normalY.y, at.normalY.z, none);
    at.normalX = float3(a, b.x), at.normalY = float3(b.y, c);
    if ((reads & kReadsUv) != 0u) {
        at.uvX = heldHalves(at.uvX.x, at.uvX.y, none), at.uvY = heldHalves(at.uvY.x, at.uvY.y, none);
        at.tangent = float4(fromOctahedral(octahedral(at.tangent.xyz)), at.tangent.w > 0.0 ? 1.0 : at.tangent.w < 0.0 ? -1.0 : 0.0);
    }
    if ((reads & kReadsUv2) != 0u) at.uv2X = heldHalves(at.uv2X.x, at.uv2X.y, none), at.uv2Y = heldHalves(at.uv2Y.x, at.uv2Y.y, none);
    if ((reads & kReadsColor) != 0u) {
        at.color = float4(heldHalves(at.color.x, at.color.y, none), heldHalves(at.color.z, at.color.w, none));
        at.colorX = float4(heldHalves(at.colorX.x, at.colorX.y, none), heldHalves(at.colorX.z, at.colorX.w, none));
        at.colorY = float4(heldHalves(at.colorY.x, at.colorY.y, none), heldHalves(at.colorY.z, at.colorY.w, none));
    }
    return at;
}

// ---- Where a pixel is asked again -----------------------------------------------------------------------------------------
// A surface's answer at one place of a pixel is not the pixel's where an edge that the author drew goes through it. bends.slang
// finds those pixels, and their points are worked out again at up to 16 places within what the surface covers of the pixel; the
// mean is their answer. The run of such points is marked kAgain, with whose material it is, and says which of its list: kAgainWords
// each, where the point is, which is its materialPlace where nobody wrote it, what againWord has, and the pixel's own answer (seenWord).
//
// First come the four places that lie farthest out. Where they answer as the pixel's middle did, no edge goes through it, and that is all:
// so it is beside every edge. The other twelve of those pixels where they don't come after. Each thread of a group asks at one place at a time
// and leaves the answer for all, so that the author's code has a kernel's registers for itself.
//
// Then the answers fall in two groups, those nearer to the middle's and those nearer to the one farthest from that, and each has a record of
// its own (RecordsMean), which are lit apart: the picture's curve makes something else of the mean of two lights than their mean
// (packedPair, lit.slang).
public static const uint kAgainWords = 3u, kAgainRun = 16u, kOuterPlaces = 4u, kInnerPlaces = 12u, kFewInner = 4u;

// The four samples that see the surface, where the place of its point is, as packS has it (surfaces.slang), and whether all
// places are asked whatever the first four say.
public uint againWord(uint samples, uint at, bool all_) { return samples | at << 4 | (all_ ? 1u << 7 : 0u); }
public bool asksAll(uint word) { return (word >> 7 & 1u) != 0u; }
// In a film (kBounded) what is asked again of a material costs no more than about what its first answers do. Where few pixels bend, along edges
// and lines, that is as many places as their strength needs, up to 16. Where most do, what bends is finer than a pixel everywhere, and no
// number of places that a film has time for makes it exact: those that bend the most have the most places, the others 8, 4, 2 or their first answer
// alone. That one is counted with them: a pixel's middle and two places on both sides of it are as near to its mean as the four outer places are.
// How strongly an answer bends is told in half octaves from 4 codes on, in sixteenths; bends.slang counts them, and picks.
public static const uint kStrengths = 13u;
public uint strengthOf(float codes, float aside) { return uint(clamp(2.0 * log2(max(codes, 4.0) / 4.0) + aside, 0.0, float(kStrengths) - 0.05) * 16.0); }
// Its own two answers part.
public static const uint kSurelyParts = 1u << 10;
public uint withoutAll(uint word) { return word & ~(1u << 7); }
public uint withStrength(uint word, uint strength) { return word | strength << 16; }
public uint strengthIn(uint word) { return word >> 16 & 255u; }
// The most places that a point may have: 16, or 8, 4 or 2.
public uint withPlaces(uint word, uint most) { return word | (4u - firstbitlow(most)) << 8; }
public bool mayAskMore(uint word) { return (word >> 8 & 3u) < 2u; }
public bool mayAskAll(uint word) { return (word >> 8 & 3u) == 0u; }
// Two of the outer places that lie opposite to each other, and in the pixel beside it, `odd`, the other two.
static const uint kOdd = 1u << 11;
public uint withOdd(uint word, bool odd) { return word | (odd ? kOdd : 0u); }
public bool hasTwo(uint word) { return (word >> 8 & 3u) == 3u; }
public uint ofTwo(uint word, uint k) { return (word & kOdd) != 0u ? 1u + k : 3u * k; }
public uint twoPlaces(uint word) { return (word & kOdd) != 0u ? 0x0420u : 0x8001u; }
// Of a point that bends by so many half octaves, where those from `from` on have 16.
public uint placesFrom(float strength, float from) { return strength >= from ? 16u : strength >= from - 2.0 ? 8u : strength >= from - 4.0 ? 4u : strength >= from - 6.0 ? 2u : 0u; }
static const float2 kFourSamples[4] = { float2(.375, .125), float2(.875, .375), float2(.125, .625), float2(.625, .875) };
float2 pointOfWord(uint word) {
    const uint at = word >> 4 & 7u;
    float2 sum = 0.0;
    [ForceUnroll] for (uint k = 0u; k < 4u; ++k)
        if (at != 0u ? k == at - 1u : (word >> k & 1u) != 0u) sum += kFourSamples[k];
    return sum / float(at != 0u ? 1u : max(countbits(word & 15u), 1u));
}
// The outer place `k`, and the inner ones, by the quarter of the pixel that each lies in and which it is there.
public uint outerPlace(uint k) { return 5u * k; }
// The first kFewInner are those farthest from the outer.
public uint innerPlace(uint k) { return k < kFewInner ? 4u * k + (k ^ 3u) : 4u * ((k - kFewInner) >> 1) + (((k - kFewInner) >> 1) ^ (1u + (k & 1u))); }
// Whether the surface has it: a sample stands for its quarter of the pixel.
public bool againHas(uint word, uint place) { return (word >> (place >> 2) & 1u) != 0u; }
// The way there from the surface's point, in pixels. No two are in one sixteenth of the pixel's width or height.
public float2 againWay(uint word, uint place) {
    const float2 cell = float2(uint2(place >> 2 & 1u, place >> 3) * 2u + uint2(place & 1u, place >> 1 & 1u));
    return (cell + float2(cell.y + 0.5, 3.5 - cell.x) / 4.0) / 4.0 - pointOfWord(word);
}
// The bit `n` of those that are set, from the lowest.
public uint bitAt(uint bits, uint n) {
    [ForceUnroll] for (uint k = 0u; k < kAgainRun - 1u; ++k)
        if (k < n) bits &= bits - 1u;
    return firstbitlow(bits);
}
// What a view's points are asked for, by its preset (materials.h, Often) and by the shader: pushed as `asking`.
public static const uint kLooksTwice = 1u, kLooksAll = 2u, kFewPlaces = 4u, kBounded = 8u;
// What no pixel's own answer tells: a line much thinner than a pixel lies between their middles, and one that comes and goes as the
// camera moves is the worst there is. So a point is asked at a second place of its pixel too, only to see whether the answers part. The
// place is another for each of four by four pixels, so that a line of a quarter of a pixel's width, whichever way it runs, is met by one
// of any four along it. Without kLooksAll only every other pixel is asked twice, as on a chessboard; then it is one of any eight.
public bool isProbed(uint target, uint asking) { return (target & kOfRest) == 0u && ((asking & kLooksAll) != 0u || ((target ^ target >> 15) & 1u) == 0u); }
// The same of a tile that a run fills, by the first half of its threads, which hardware runs as one.
public uint probed(uint i, uint asking) { return (asking & kLooksAll) != 0u ? i : 2u * i + (i >> 2 & 1u); }
public float2 probeWay(uint target, uint asking) {
    const float4 off = float4(-0.375, 0.125, -0.125, 0.375);
    const uint x = target & 32767u, y = target >> 15;
    if ((asking & kLooksAll) != 0u) return float2(off[(y + 2u * x) & 3u], off[(x + 2u * y) & 3u]);
    const uint u = x >> 1, v = y >> 1, odd = y & 1u;
    return float2(off[(v + 2u * u + odd) & 3u], off[(u + 2u * v + odd) & 3u]);
}
// What the points that are asked leave for bends.slang, words, one plane after another. For each pixel of the view, `size`, whose first
// surface is an author's: its answer (seenWord); its second answer, where that parts from it; one more than where the point lies in the
// pool, or, of one that nobody wrote, than its look, with kByLook, and with kParts where the two answers part. For each eight by eight pixels
// kTileWords: an EvenTile, where one shader's answers fill them and lie on a plane, and then nothing for each of its pixels; and whether two answers
// of one of them part. And for each further surface of the pixels what the third has. The first two hold nothing where the third is 0.
public static const uint kParts = 1u << 31, kByLook = 1u << 30;
public static const uint kAskedSeen = 0u, kAskedSecond = 1u, kAskedAt = 2u;
static const uint kTileWords = 7u;
uint tilesOf(uint size) { return ((size & 0xffffu) + 7u >> 3) * ((size >> 16) + 7u >> 3); }
public uint askedPlace(uint plane, uint size, uint target) {
    const uint width = size & 0xffffu, pixels = width * (size >> 16);
    return (target & kOfRest) != 0u ? 3u * pixels + kTileWords * tilesOf(size) + (target & ~kOfRest) : plane * pixels + (target >> 15) * width + (target & 32767u);
}
public uint evenPlace(uint size, uint target) {
    const uint width = size & 0xffffu;
    return 3u * width * (size >> 16) + kTileWords * ((target >> 18) * (width + 7u >> 3) + ((target & 32767u) >> 3));
}
public uint partedPlace(uint size, uint target) { return evenPlace(size, target) + kTileWords - 1u; }
// An answer as an eye takes it (seenAnswer), eight bits a part.
public uint seenWord(float4 seen) {
    const uint4 u = uint4(saturate(seen) * 255.0 + 0.5);
    return u.x | u.y << 8 | u.z << 16 | u.w << 24;
}
public float4 ofSeenWord(uint w) { return float4(uint4(w, w >> 8, w >> 16, w >> 24) & 255u) / 255.0; }
// Eight by eight pixels' answers that all lie within kEvenOff codes of a plane, so that none bends: by the plane, in codes, at the tile's middle and
// how it slopes to a pixel's right and down.
public static const float kEvenOff = 1.5;
static const float kMostSlope = 15.0;
public struct EvenTile {
    public uint at, stride;  // kAskedAt's of its first pixel, or 0; and how much more the next one's is
    public uint2 middle;
    public uint across, down;
    public float4 seen(float2 pixel) {
        const float4 at_ = float4(middle.x & 0xffffu, middle.x >> 16, middle.y & 0xffffu, middle.y >> 16) / 256.0;
        return (at_ + float4(int4(across << 24, across << 16, across << 8, across) >> 24) * (pixel.x - 3.5) / 8.0 + float4(int4(down << 24, down << 16, down << 8, down) >> 24) * (pixel.y - 3.5) / 8.0) / 255.0;
    }
    public uint of(uint2 pixel) { return at + stride * (8u * pixel.y + pixel.x); }
};
// By the seenWord of its corners: first the upper ones. `at` is 0 where they slope by more than is written.
public EvenTile evenTile(uint at, uint stride, uint4 corners) {
    const float4 a = 255.0 * ofSeenWord(corners.x), b = 255.0 * ofSeenWord(corners.y), c = 255.0 * ofSeenWord(corners.z), d = 255.0 * ofSeenWord(corners.w);
    const float4 across = (b + d - a - c) / 14.0, down = (c + d - a - b) / 14.0;
    const uint4 middle = uint4(64.0 * (a + b + c + d) + 0.5);
    const uint4 x = uint4(int4(round(8.0 * across))) & 255u, y = uint4(int4(round(8.0 * down))) & 255u;
    EvenTile t;
    t.at = any(max(abs(across), abs(down)) > kMostSlope) ? 0u : at, t.stride = stride;
    t.middle = middle.xz | middle.yw << 16;
    t.across = x.x | x.y << 8 | x.z << 16 | x.w << 24, t.down = y.x | y.y << 8 | y.z << 16 | y.w << 24;
    return t;
}
public bool isEven(EvenTile t, float2 pixel, float4 seen) {
    const float4 off = abs(seen - t.seen(pixel));
    return t.at != 0u && 255.0 * max(max(off.x, off.y), max(off.z, off.w)) <= kEvenOff;
}
public void writeEvenTile(uint* asked, uint size, uint target, EvenTile t) {
    uint* to = asked + evenPlace(size, target);
    to[0] = t.at, to[1] = t.stride, to[2] = t.middle.x, to[3] = t.middle.y, to[4] = t.across, to[5] = t.down;
}
public EvenTile readEvenTile(uint* asked, uint size, uint target) {
    uint* from = asked + evenPlace(size, target);
    EvenTile t;
    t.at = from[0], t.stride = from[1], t.middle = uint2(from[2], from[3]), t.across = from[4], t.down = from[5];
    return t;
}
// The point a part of a pixel aside, on the surface's plane. What an author reads of the pixel's size stays the pixel's.
public MaterialPoint pointAside(MaterialPoint at, MaterialView* view, float2 way, float finer) {
    at.position += at.positionX * way.x + at.positionY * way.y;
    if (view->perspective != 0.0) at.toEye = normalize(view->origin + view->scene - at.position);
    at.own += at.ownX * way.x + at.ownY * way.y;
    at.normal = normalize(at.normal + at.normalX * way.x + at.normalY * way.y);
    at.uv += at.uvX * way.x + at.uvY * way.y, at.uv2 += at.uv2X * way.x + at.uv2Y * way.y;
    at.color += at.colorX * way.x + at.colorY * way.y, at.value += at.valueX * way.x + at.valueY * way.y;
    at.colorX *= finer, at.colorY *= finer, at.valueX *= finer, at.valueY *= finer;
    at.positionX *= finer, at.positionY *= finer, at.ownX *= finer, at.ownY *= finer;
    at.normalX *= finer, at.normalY *= finer;
    at.uvX *= finer, at.uvY *= finer, at.uv2X *= finer, at.uv2Y *= finer;
    at.steps /= finer;
    return at;
}
Amount amountAside(Amount a, float2 way, float least, float finer) { return Amount(max(a.value + dot(a.slope, way), least), a.slope * finer); }
public Arriving arrivingAside(Arriving at, float2 way, float finer) {
    at.together = amountAside(at.together, way, 0.0, finer), at.open = amountAside(at.open, way, 0.0, finer), at.shine = amountAside(at.shine, way, 0.0, finer);
    [ForceUnroll] for (uint k = 0u; k < kMostLamps; ++k) {
        at.lamps[k].arrives = amountAside(at.lamps[k].arrives, way, 0.0, finer);
        at.lamps[k].facing = amountAside(at.lamps[k].facing, way, -1.0, finer);
    }
    return at;
}

float3 own(MaterialLook look, float3 way) { return float3(dot(look.own[0].xyz, way), dot(look.own[1].xyz, way), dot(look.own[2].xyz, way)); }

// Where a line beside one that goes along `way` meets the plane that it meets, `x` across from it. One that a plane is seen from its edge in
// lies far away, and not at infinity.
public float3 besideOn(float3 way, float3 flat, float3 x) {
    const float along = dot(way, flat), least = 1e-4 * length(way);
    const float edge = abs(along) < least ? (along < 0.0 ? -least : least) : along;
    return x - way * (dot(x, flat) / edge);
}
// The rest of a point follows from the view and the look.
public MaterialPoint completed(MaterialPoint at, MaterialView view, MaterialLook look, SeenBy by) {
    const bool asked = view.through == kAsked;
    const float3 way = asked ? by.way : view.perspective != 0.0 ? at.position - view.origin : view.ahead;
    // A line's way for each unit of depth adds `across` a pixel, and depth is what `ahead`'s has 1 of.
    const float depth = view.perspective != 0.0 ? dot(way, normalizedAhead(view)) : 1.0;
    float3 x = view.across * depth, y = view.down * depth;
    if (asked) x = by.x * (by.wide / view.steps), y = by.y * (by.wide / view.steps);
    at.positionX = besideOn(way, at.flatNormal, x), at.positionY = besideOn(way, at.flatNormal, y);
    at.ownX = asked ? by.ownX : own(look, at.positionX), at.ownY = asked ? by.ownY : own(look, at.positionY);
    at.toEye = -normalize(way);
    at.frame = length(x) * view.steps * view.high;
    at.steps = view.steps;
    at.position += view.scene;
    at.base = float3(look.own[0].w, look.own[1].w, look.own[2].w);
    at.cut = (look.cut & kCut) != 0u, at.insideGiven = (look.cut & kInsideGiven) != 0u;
    return at;
}
public MaterialPoint completed(MaterialPoint at, MaterialView view, MaterialLook look) {
    const SeenBy eye = {};
    return completed(at, view, look, eye);
}
// The view's axis: square to a pixel's two ways, of unit length.
float3 normalizedAhead(MaterialView view) {
    const float3 axis = normalize(cross(view.down, view.across));
    return dot(axis, view.ahead) < 0.0 ? -axis : axis;
}

public MaterialPoint readMaterialPoint(uint* from, uint reads, MaterialView* view, MaterialLook look) {
    MaterialPoint at = completed(storedPoint(from, reads), *view, look);
    if ((from[8] & kTileFootprint) != 0u) {
        at.positionX = at.normalX, at.positionY = at.normalY;
        at.normalX = at.normalY = 0.0;
        at.ownX = own(look, at.positionX), at.ownY = own(look, at.positionY);
    }
    return at;
}
// As it was written, before the rest is worked out.
public MaterialPoint storedPoint(uint* from, uint reads) {
    MaterialPoint at = {};
    at.front = from[1] >> 31 != 0u;
    at.position = asfloat(uint3(from[2], from[3], from[4]));
    at.own = asfloat(uint3(from[5], from[6], from[7]));
    at.flatNormal = fromOctahedral(from[8]), at.normal = fromOctahedral(from[9]);
    const float2 a = fromHalves(from[10]), b = fromHalves(from[11]), c = fromHalves(from[12]);
    at.normalX = float3(a, b.x), at.normalY = float3(b.y, c);
    uint n = 13u;
    if ((reads & kReadsUv) != 0u) {
        at.uv = asfloat(uint2(from[n], from[n + 1u])), at.uvX = fromHalves(from[n + 2u]), at.uvY = fromHalves(from[n + 3u]);
        const uint t = from[n + 4u];
        at.tangent = float4(fromOctahedral(t & 0xfffffffu), (t >> 28 & 1u) != 0u ? 1.0 : (t >> 29 & 1u) != 0u ? -1.0 : 0.0);
        n += 5u;
    }
    if ((reads & kReadsUv2) != 0u)
        at.uv2 = asfloat(uint2(from[n], from[n + 1u])), at.uv2X = fromHalves(from[n + 2u]), at.uv2Y = fromHalves(from[n + 3u]), n += 4u;
    if ((reads & kReadsColor) != 0u) {
        at.color = float4(fromHalves(from[n]), fromHalves(from[n + 1u]));
        at.colorX = float4(fromHalves(from[n + 2u]), fromHalves(from[n + 3u])), at.colorY = float4(fromHalves(from[n + 4u]), fromHalves(from[n + 5u]));
        n += 6u;
    }
    if ((reads & kReadsValue) != 0u) at.value = asfloat(from[n]), at.valueX = asfloat(from[n + 1u]), at.valueY = asfloat(from[n + 2u]);
    return at;
}

// ---- What a body is made of at a point of its face ------------------------------------------------------------------------
// The look's colour is the one that the face has where the type says none, and its `lamps`, which such a point has none of, the metal and the
// roughness of the face, 16 bits each: they are the skin's to say.
//
// `at`: the surface's point there, completed; `rest`: where the surface lies in the body at rest, in metres (palladion/eval/shaders.h,
// RestPlace), which turns the point's `own` and the pixel's ways into what an author is told; `depth`: how deep it lies in the body at rest, in metres, which is 0 on its skin.
public InsidePoint insideOf(MaterialPoint at, float3x4 rest, float seconds, float depth) {
    InsidePoint o;
    o.place = mul(rest, float4(at.own, 1.0));
    const float3 x = mul(rest, float4(at.ownX, 0.0)), y = mul(rest, float4(at.ownY, 0.0));
    o.width = at.steps * sqrt(max(dot(x, x), dot(y, y)));
    o.seconds = seconds, o.depth = depth;
    return o;
}
// What is opaque, lit as a surface.
public Material faceOf(Matter m, MaterialLook look, float3 way, float3 light) {
    const Matter of = m.over(float3(look.own[0].w, look.own[1].w, look.own[2].w), way, light);
    return metalRough(of.color, float(look.lamps & 0xffffu) / 65535.0, float(look.lamps >> 16) / 65535.0).emitting(of.light);
}

// ---- What arrives at a point of a painted surface: what of it its shader looks at, and 4 words for each lamp that it names -------
//
// `told`: Code::reads (find_materials.slang), which the compiler found out: a bit for each part of Arriving that is looked at, and in
// bits 8 to 11 how many lamps. A point has no room for the rest, so what one shader looks at costs no other's points anything.
//
// The first word says where a further one of these is, 0 for none: how many words past the first point of all. There, before it, is a float.
// A shadow goes past in the shutter, and what is seen is the mean of what the author's code makes of the light at each moment; of the mean
// light it would make a tone that was there at none. So there is one for the while in which the lamp gives least, one for that in which it
// gives most, and one for between, whose steps are as wide as the light goes meanwhile. The float says how much of the mean of all so far,
// itself with them, each is.

public static const uint kUsesTogether = 1u << 16, kUsesOpen = 1u << 17, kUsesAround = 1u << 18, kUsesRest = 1u << 19, kUsesHighlight = 1u << 20,
                         kUsesUnshaded = 1u << 21, kUsesShine = 1u << 22, kStatesPlace = 1u << 23;
static const uint kArrivingParts = 0x7fu << 16, kOfTwoWords = kUsesTogether | kUsesOpen | kUsesShine;
uint wordsOf(uint parts) { return countbits(parts & kArrivingParts) + countbits(parts & kOfTwoWords); }
public static const uint kNextWord = 0u;
// Not under what is written there before the light is: a painted surface's ask (painted_asks.slang), and a place behind it.
public uint arrivingWords(uint told) { return max(1u + wordsOf(told) + 4u * (told >> 8 & 15u), (told & kStatesPlace) != 0u ? 9u : 2u); }
uint* partOf(uint* arriving, uint told, uint part) { return arriving + (1u + wordsOf(told & (part - 1u))); }
public uint* arrivingLamp(uint* arriving, uint told, uint k) { return arriving + (1u + wordsOf(told) + 4u * k); }
void writeAmount(uint* to, Amount a) { to[0] = halves(a.value, a.slope.x), to[1] = halves(a.slope.y, 0.0); }
Amount readAmount(uint* from) { const float2 a = fromHalves(from[0]); return Amount(a.x, float2(a.y, fromHalves(from[1]).x)); }
// `at`'s lights as the frame has them, exposed; the lamps' `facing` is not written.
// All but the lamps that a shader names, each of which is written as it is found: a kernel would keep a list in its slowest memory.
public void writeArriving(uint* to, uint told, Arriving at, uint next) {
    to[kNextWord] = next;
    if ((told & kUsesTogether) != 0u) writeAmount(partOf(to, told, kUsesTogether), at.together);
    if ((told & kUsesOpen) != 0u) writeAmount(partOf(to, told, kUsesOpen), at.open);
    if ((told & kUsesAround) != 0u) partOf(to, told, kUsesAround)[0] = sharedExponent(at.around);
    if ((told & kUsesRest) != 0u) partOf(to, told, kUsesRest)[0] = sharedExponent(at.rest);
    if ((told & kUsesHighlight) != 0u) partOf(to, told, kUsesHighlight)[0] = sharedExponent(at.highlight);
    if ((told & kUsesUnshaded) != 0u) partOf(to, told, kUsesUnshaded)[0] = sharedExponent(at.unshaded);
    if ((told & kUsesShine) != 0u) writeAmount(partOf(to, told, kUsesShine), at.shine);
}
// `l`: arrivingLamp's. `facing`: of where the light is asked, which counts where that is a place of the shader's own.
public void writeArrivingLamp(uint* l, Amount arrives, float3 light, float3 toLamp, float facing) {
    l[0] = halves(arrives.value, arrives.slope.x), l[1] = halves(arrives.slope.y, facing);
    l[2] = sharedExponent(light), l[3] = octahedral(toLamp);
}
// A lamp's again, where the rest of it is there: `arrives` alone.
public void writeArrivingShare(uint* l, Amount arrives) {
    l[0] = halves(arrives.value, arrives.slope.x), l[1] = halves(arrives.slope.y, fromHalves(l[1]).y);
}
public struct MaterialNormals { public float3 normal, x, y; };
public MaterialNormals fromMaterialNormals(uint* point) {
    const float2 a = fromHalves(point[10]), b = fromHalves(point[11]), c = fromHalves(point[12]);
    const bool flat = (point[8] & kTileFootprint) != 0u;
    const MaterialNormals n = { fromOctahedral(point[9]), flat ? float3(0) : float3(a, b.x), flat ? float3(0) : float3(b.y, c) };
    return n;
}
public Arriving nothingArrives() {
    Arriving o;
    const ArrivingLamp none = { Amount(0.0), Amount(0.0), 0.0, 0.0 };
    [ForceUnroll] for (uint k = 0u; k < kMostLamps; ++k) o.lamps[k] = none;
    o.together = o.open = o.shine = Amount(0.0);
    o.around = o.rest = o.highlight = o.unshaded = 0.0;
    return o;
}
// The frame's light has primaries of its own; a shader is told all of it in sRGB's.
float3 told(uint light, float back) { return fromLight(fromSharedExponent(light) * back); }
// Of one that states a place (kStatesPlace) the lamps are faced from there.
public Arriving readArriving(uint* from, uint reads, MaterialNormals n, float exposure) {
    Arriving at = nothingArrives();
    const float back = exposure > 0.0 ? 1.0 / exposure : 0.0;
    if ((reads & kUsesTogether) != 0u) at.together = readAmount(partOf(from, reads, kUsesTogether));
    if ((reads & kUsesOpen) != 0u) at.open = readAmount(partOf(from, reads, kUsesOpen));
    if ((reads & kUsesAround) != 0u) at.around = told(partOf(from, reads, kUsesAround)[0], back);
    if ((reads & kUsesRest) != 0u) at.rest = told(partOf(from, reads, kUsesRest)[0], back);
    if ((reads & kUsesHighlight) != 0u) at.highlight = told(partOf(from, reads, kUsesHighlight)[0], back);
    if ((reads & kUsesUnshaded) != 0u) at.unshaded = told(partOf(from, reads, kUsesUnshaded)[0], back);
    if ((reads & kUsesShine) != 0u) at.shine = readAmount(partOf(from, reads, kUsesShine));
    for (uint k = 0u; k < (reads >> 8 & 15u); ++k) {
        uint* l = arrivingLamp(from, reads, k);
        const float2 share = fromHalves(l[0]), more = fromHalves(l[1]);
        const float3 to = fromOctahedral(l[3]);
        at.lamps[k].arrives = Amount(share.x, float2(share.y, more.x));
        at.lamps[k].light = told(l[2], back);
        at.lamps[k].toLamp = to;
        at.lamps[k].facing = (reads & kStatesPlace) != 0u ? Amount(more.y) : Amount(dot(n.normal, to), float2(dot(n.x, to), dot(n.y, to)));
    }
    return at;
}

// ---- Where a painted surface's light is asked, of a shader that says it ----------------------------------------------------
// It lies where what arrives there will: two words for who works that out (shaders/view3d/painted_asks.slang), and then the
// author's answer as it was given.

// Save the mesh normal where the author's answer will go. Turning a packed
// world normal back to the mesh would give one mark several normals as it spins.
public void writePlaceNormal(uint* arriving, float3 n) {
    arriving[2] = asuint(n.x), arriving[3] = asuint(n.y), arriving[4] = asuint(n.z);
}
public PlacePoint placePointOf(MaterialPoint at, uint* arriving) {
    PlacePoint o;
    const float3 n = asfloat(uint3(arriving[2], arriving[3], arriving[4]));
    o.own = at.own, o.normal = n / max(length(n), 1e-30);
    o.uv = at.uv, o.uv2 = at.uv2, o.color = at.color, o.value = at.value;
    return o;
}
public void writeLightPlace(uint* arriving, LightPlace said) {
    arriving[2] = asuint(said.own.x), arriving[3] = asuint(said.own.y), arriving[4] = asuint(said.own.z);
    arriving[5] = asuint(said.normal.x), arriving[6] = asuint(said.normal.y), arriving[7] = asuint(said.normal.z);
    arriving[8] = asuint(said.clear);
}
public LightPlace readLightPlace(uint* arriving) {
    LightPlace o;
    o.own = asfloat(uint3(arriving[2], arriving[3], arriving[4])), o.normal = asfloat(uint3(arriving[5], arriving[6], arriving[7]));
    o.clear = asfloat(arriving[8]);
    return o;
}
