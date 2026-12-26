//! targets spirv
// What a view's polished surfaces mirror, by rays along their lobes: how much of the light from all round arrives, where the
// eight numbers that the sky's node says of a place (sky/parts.slang's Opens) can't tell, since the lobe is narrower than
// those hold; and what the things that stand in its way send (cpp/render/sky/mirror.h says what goes in and comes out). The
// rays are GGX's visible normals'. What they find open is a share of what the same rays would find were nothing in the way:
// with nothing there the light is the closed form's, exactly.
//
// Two nodes. The first is of a view alone, so that the frames beside it read it too, and makes a record of its pixels' first surfaces:
//
//   csFirst  each that asks sends a ray or a few, each pixel of 4 x 4 others of one even set
//   csShare  and takes its neighbours' too, what each has met as its own lobe sees that
//   csList   Those that this leaves uncertain by as much as is seen are listed: a thin tube, whose neighbours look elsewhere; an
//            edge in what is mirrored
//   csOwn    and send some more, further on in the same even set
//   csJoin   and add what those have heard
//   csTell   What a pixel has heard, and where it is
//
// The second is of a view that shows the same things, that one or another of the shutter:
//
//   csFind   a surface asks each record it is given, this frame's and those of the frames beside it, for the pixels there that mirror
//            the same place. One that none of them has is listed,
//   csOwn    sends rays of its own,
//   csJoin   and has what those have heard
//   csOver   five times: a pixel's mean with those of its surface about it, 1 to 16 pixels apart
//
// What a ray meets is lit as the view has it where the node is given that and the view shows the place, and by rays of its own
// elsewhere. A pixel's rays are the same wherever the camera stands still. Each has a moment of the shutter to itself.
#define VIEW_AROUND
#include "scene_types.slang"
#include "half16.slang"
#define SHADED g.shaded
#include "shade.slang"
#define MATERIAL_OF table()
#include "lit.slang"
#define MET_WORDS words()
#define MET_THINGS g.frame->things
#define MET_TAKES g.frame->takes
#define MET_ROWS table()->rows
#include "view3d/met.slang"

typedef DescriptorHandle<RaytracingAccelerationStructure> CastScene;

// In stream memory; mirror.cpp's MirrorFrame. After it, at places told in words from its beginning: the SurfaceCamera with
// the lamps, the AroundLight and the lobes' table as lit_step::put leaves them; view3d::Takes, where something is
// translucent; and what a hit is of.
struct MirrorFrame {
    uint first, own;   // rays of a surface, and of one that is listed
    uint steps;        // how many things after another are followed at most; 0: what stands in the way is black
    float least;       // and only as long as this much of what the next one sends would be seen, coming in over as much again
    uint mask;         // the shutter's moments that the view shows
    uint room;         // records of the pixels' other surfaces
    uint list;         // surfaces that may be listed
    float reach;       // metres: what stands further off takes nothing of a fill
    uint lit;          // SurfaceCamera and what follows it,
    uint lamps;        // how many of them,
    uint glints;       // and the light from all round as it is mirrored, where that is another: else the AroundLight again
    uint lights;       // which lamps light what (light/reach.slang); 0: every one all
    uint2 casts;       // LampShares::where
    uint stands;       // a word a draw, whose bits are the lamps that stand in it: it isn't in their way; 0: none does
    uint takes;        // Takes; 0: nothing is translucent
    uint things;       // three words a draw: the number of its first triangle (shade.slang), or 0 and where, from here, the Chunk
                       // of a copied one is; and where the draws of a structure that begins with it are, the second first
    float seen;        // codes of 255: a surface that is less certain than this sends more rays
    uint times;        // how often such a one stands in the list at most, by how many times that it is off
    uint set;          // which place in the row of rays' numbers the frame's begin at
    uint overs;        // passes of csOver
    uint turn;         // which of kTurns even sets of numbers beside one another
    uint records;      // MirrorTable's
    float turns;       // csOver takes a neighbour whose normal differs by less than this much of the lobe's width
    float found;       // csFind a pixel of a record, whose way differs by less than so much of it
    float bent, dulls; // how much a lamp's highlight on a thing met is widened: by the thing's own bend, and by the lobes before
    float chance;      // csOver takes a neighbour that looks elsewhere too where what it has heard differs by no more than so many
                       // times what both may be off by,
    float far;         // unless it looks elsewhere so much further
    float slack;       // two records may say how far off a thing stands by so much of it apart
    uint patches;      // the first passes of csOver, in which what neighbours are off by is one and the same: they share rays
    float alike;       // csFind takes of a frame beside this one what differs by no more than so many times that; 0: all
    uint alone;        // the one moment that a surface which moves in the shutter asks at: it stands where the view has it
    uint moves;        // a bit a draw: it moves so; 0: none does
    uint none0, none1;
};
// What a pass reads by address and handle, one row a pass; mirror.cpp's MirrorTable.
struct MirrorTable {
    uint4* others;       // Surfaces::rest
    uint2* rest;         // the product's two
    uint4* roundRest;    // what the sky's node says: LitRound's
    DescriptorHandle<Texture2D<uint2>> k;
    DescriptorHandle<Texture2D<uint2>> s;
    DescriptorHandle<Texture2D<uint>> more;
    DescriptorHandle<Texture2D<float4>> part, a, b;
    DescriptorHandle<WTexture2D<float4>> light;
    CastScene scene;     // all that is in the light's way
    CastScene casters[8];  // what throws a lamp's shadow, opaque, by the lamp's place in LampShares::part,
    CastScene veils[8];    // and what does and is not
    uint roundRoom;      // records of roundRest
    uint has;            // 4: what arrives in the view, the round's and the lamps'; from the 8th bit on which of `casters` there are,
                         // and from the 16th which of `veils`
    LampShares shares;   // how much of each lamp arrives in the view; where `where` is 0 there are none
    Record* record;      // what csTell writes
    DescriptorHandle<WTexture2D<float>> near;
    Record* of[6];       // what csFind reads: this view's own, where it has one, and the frame's and its neighbours'
    // What a package's shaders make of the surfaces that wear one, as Lit has it; with VIEW_MATERIALS.
    uint4* materialRest;
    DescriptorHandle<Texture2D<uint4>> materialFirst;
    uint materialRoom;
    uint roundSize;      // LitRound's size and knots
    uint4* knots;
    uint64_t* rows;      // where the values are that copies have of their own look (met.slang)
};
struct Mirror {
    MirrorFrame* frame;
    Shaded* shaded;
    uint* own;           // the list's dispatch, and the counts below; then the surfaces, two words each: the pixel, and which of
                         // its surfaces with, from the 8th bit on, the how manieth time it is, and from the 16th on of how many
    Ray* rays;           // by pixel, `first` each
    Ray* more;           // of the list, `own` each
    uint64_t table;      // MirrorTable
    Kept* kept;          // by pixel, and again: csOver reads one of the two and writes the other
    Side* sides;         // by pixel
    uint* tiles;         // a dispatch of those that ask, and from kTilesHead on which they are
    uint pass;           // csOver's
};
// What a pixel's first surface has heard, a mean over its lobe and how sure it is.
struct Kept {
    uint2 other;    // halves: what things send, less what they keep out; and all of the light, grey
    uint off, near; // halves: what the grey may be off by, and how many rays it is worth; one over how far off things stand, and
                    // the same by how much light they send
};
// What a view's pixels have heard, for it and for others. The camera, then the pixels.
struct Told {
    Kept heard;
    float depth;
    uint normal;    // octahedral, 16 bits an axis
    float width;    // the lobe's; 0: it asks nothing
};
struct Record {
    SurfaceCamera camera;
    Told at[1];
};
Told* toldBy(Record* r) { return (Told*)(&r->camera + 1); }
// And where that is.
struct Side {
    float depth;
    uint normal;    // octahedral, 16 bits an axis
    uint draw;      // 1 more than its number; 0: it asks nothing
    uint weight;    // halves: Asking's, and the lobe's width
    uint lit;       // halves: what of a light of one from all sides the lobe gives, grey, and Asking::matte
};
#ifdef VIEW_LAYERS
// Of a lobe that is drawn out, `weight` has its two widths, the smaller as a half and the larger as 8 bits, below Asking's as 8;
// and `lit` the way, by its turn from openFrame's first axis, 8 bits, and the grey as 8.
float2 weightOf(Side s) { return float2(float(s.weight & 255u) * (1.0 / 255.0), unpackHalf2(s.weight).y); }
float2 litOf(Side s) { return float2(float(s.lit & 255u) * (1.0 / 255.0), unpackHalf2(s.lit).y); }
#else
float2 weightOf(Side s) { return unpackHalf2(s.weight); }
float2 litOf(Side s) { return unpackHalf2(s.lit); }
#endif
// What one ray of a surface that asks has brought, for that surface and those about it.
struct Ray {
    uint way;       // where it went, 16 bits an axis
    uint far;       // halves: how far to what it met, and how much of the sky came through
    uint sent;      // what that thing sent, a shared exponent's
    float density;  // of the ways that its surface takes, there; 0: it has none, less than 0: the surface asks nothing
};
[[vk::push_constant]] ConstantBuffer<Mirror> g;
MirrorTable* table() { return (MirrorTable*)g.table; }

uint* words() { return (uint*)g.frame; }
SurfaceCamera* camera() { return (SurfaceCamera*)(words() + g.frame->lit); }
Lamp* lamps() { return (Lamp*)(camera() + 1); }
AroundLight* sky() { return (AroundLight*)(lamps() + g.frame->lamps); }
AroundLight* glints() { return (AroundLight*)(words() + g.frame->glints); }
LobeTableAt lobes() {
    LobeTableAt o = { (uint4*)(sky() + 1) };
    return o;
}

static const uint kOwnHead = 16u;  // words
static const uint kCount = 4u, kRest = 5u, kGiven = 6u, kAsked = 8u;

uint2 size() { return uint2(camera()->width, camera()->height); }
uint rayAt(uint2 p) { return (p.y * size().x + p.x) * g.frame->first; }

// ---- who asks -----------------------------------------------------------------------------------------------------

// From the first width of a lobe (GGX's alpha) on what the eight numbers say comes in, and at the second it is all there is;
// a metal's; what is none, whose matte light is most of it, ends before, so that a solid as it comes (roughness .5) asks nothing.
// And the share of an even light that is mirrored: under the first it is not seen, from the second on it counts in full.
static const float kNarrow = .15, kWide = .3, kWidePlain = .25, kLittle = .08, kMuch = .2;
float widest(float3 f0) { return lerp(kWidePlain, kWide, saturate(5.0 * max(f0.r, max(f0.g, f0.b)) - .2)); }
float polished(Scattering s, Lobe lobe) {
    const float mirrors = dot(lobe.reflected * lobe.bounces, float3(1)), share = mirrors / max(mirrors + dot(lobe.matte, float3(1)), 1e-6);
    return (1.0 - smoothstep(kNarrow, widest(s.f0), s.width)) * smoothstep(kLittle, kMuch, share);
}

struct Asking {
    float weight;     // of what the rays say; 0: it asks for nothing
    Scattering s;
    float matte;      // its other light, about: what the noise of the mirrored part is seen beside
    float3 flat;
    float3 at, across, down;  // where the rays begin: on the surface, off itself; and over which part of the pixel
    bool moves;       // in the shutter
};
Asking askingOf(uint2 p, Surface f) {
    Asking o = (Asking)0;
    if (!f.lit) return o;
    const Chunk chunk = chunkOf(SHADED, f.triangle);
    if (!hasImages(chunk.looks)) {
        const Look as = lookOf(chunk);
#ifdef VIEW_MATERIALS
        if (!wearsShader(as))
#endif
        if (as.emission.w * as.emission.w >= (as.params.x > 0.0 ? kWide : kWidePlain)) return o;
    }
    Look d;
    bool leans, alone;
    float open;
    const LitRound at = { table()->roundRest, table()->part, table()->a, table()->b, table()->roundRoom, table()->roundSize, table()->knots };
    Round round = roundIn(at, int2(p), f, false, 0.0);  // which can't say that nothing stands in a narrow lobe's way
    Scattering s = scatteringOf(camera(), nullptr, f, int2(p), d, leans, open, alone);
#ifdef VIEW_MATERIALS
    if (alone) return o;
#else
    if (wearsShader(d)) return o;  // what a package's shader makes of it is not known here
#endif
    if (!leans && s.width < .1) {  // the record's normal is told to a thousandth, which steps in what a polished bent thing mirrors
        const Placed place = placeOf(chunk);
        const Corners c = cornersOf(f.triangle, chunk, place);
        const float3 w = max(c.shares(float2(p) + f.place, pictureSize()), 0.0), n = normalize(place.normal(c.normal(w)));
        if (dot(n, n) > .5) s.normal = dot(n, s.normal) < 0.0 ? -n : n, s.nv = viewCosine(s.normal, s.toEye);
    }
#ifdef VIEW_LAYERS
    // A coat's rays, where there is one: it is the smooth one, and what lies under it takes what they find as far as it mirrors
    // alike (lamps_of.slang's allRound). A gloss drawn out one way asks where the narrower of its widths would.
    const float3 matte = s.diffuse;
    if (sHeld.coat > 0.0) s = layersOver(s, sHeld).coat, s.f0 *= sHeld.coat, s.f90 *= sHeld.coat;
    else s = drawnOut(s, sHeld);
    Lobe lobe = lobeOf(s);
    if (sHeld.coat > 0.0) lobe.matte = matte;
#else
    const Lobe lobe = lobeOf(s);
#endif
    // Of what is bent within the pixel its own gloss counts: a thin wire mirrors its neighbours, however wide its lobe is taken.
    Scattering bare = s;
    bare.width = sqrt(max(s.width * s.width - sApart, 4e-6));
    o.weight = polished(bare, lobe);
    if (o.weight <= 0.0) return o;
    if (leans) round.part = leantSky(round.part, f.normal.z, s.normal.z);
    const AroundLight c = *sky();
    o.matte = dot(lobe.matte * (c.overhead.rgb * round.part.x + c.horizon.rgb * round.part.y + c.ground.rgb * round.part.z + c.fill.rgb * round.part.w), float3(1.0 / 3.0));
    o.s = s, o.flat = f.flat;
    const uint thing = drawOf(SHADED, f.triangle);
    o.moves = g.frame->moves != 0u && (words()[g.frame->moves + (thing >> 5)] >> (thing & 31u) & 1u) != 0u;
    // A ray begins off its surface by eight of the last bits that the place is told in, and a tenth of a pixel, as the
    // sky's do (sky/around.slang).
    const SurfaceCamera v = *camera();
    sides(v, sight(v, float2(p) + f.place), f.depth, f.flat, o.across, o.down);
    const float3 large = max(abs(s.position), abs(v.origin));
    o.at = s.position + f.flat * max(8.0 / 8388608.0 * max(max(large.x, large.y), max(large.z, f.depth)), .1 * sqrt(min(dot(o.across, o.across), dot(o.down, o.down))));
    if (f.samples != 15u) o.across = o.down = 0.0;
    return o;
}

// ---- the rays -----------------------------------------------------------------------------------------------------

Hit hitOf(float3 from, float3 way, uint moment, float width) { return hitOf(table()->scene, g.frame->reach, from, way, moment, width); }

// The `n`th of the shutter's moments that the view shows, as the structure's bit.
uint momentOf(uint n) {
    uint all = g.frame->mask;
    for (n %= max(countbits(all), 1u); n != 0u; --n) all &= all - 1u;
    return all & (0u - all);
}
// A ray's numbers, by its place in one long row in which those that follow one another lie evenly, any so many of them. The
// pixels stand in that row as they do in Morton's order: 4 x 4 of them, 8 x 8 and so on are an even set each, and another.
struct Numbers {
    uint i, pair;
    [mutating] float2 next() {
        static const uint2 kBy[8] = { uint2(3242174889u, 2447445415u), uint2(3518319155u, 2882110345u), uint2(2654435769u, 1779033705u), uint2(3144134279u, 1013904243u),
                                      uint2(2773480763u, 1359893121u), uint2(2600822925u, 528734637u), uint2(1541459225u, 3418070367u), uint2(1654270251u, 2438529371u) };
        const uint k = pair & 7u, turn = pair >> 3;
        const uint2 v = i * (turn == 0u ? kBy[k] : kBy[k].yx * (2u * turn + 1u)) + uint2(0x9e3779b9u, 0x7f4a7c15u) * (pair + 1u);
        ++pair;
        return float2(v >> 8) * (1.0 / 16777216.0);
    }
};
uint spreadBits(uint v) {
    v = (v | v << 4) & 0x0f0f0f0fu, v = (v | v << 2) & 0x33333333u;
    return (v | v << 1) & 0x55555555u;
}

// ---- a lobe's rays --------------------------------------------------------------------------------------------------

// Nine bits for each colour and five for their exponent, as the shared-exponent texture format has them.
float powerOfTwo(int e) { return asfloat(uint(e + 127) << 23); }
uint sharedExponent(float3 c) {
    c = clamp(c, 0.0, 65408.0);
    const float top = max(max(c.r, c.g), c.b);
    int e = top > 0.0 ? max(int(asuint(top) >> 23) - 127, -16) + 1 : -15;
    if (uint(top * powerOfTwo(9 - e) + 0.5) == 512u) ++e;
    const uint3 m = uint3(c * powerOfTwo(9 - e) + 0.5);
    return m.x | m.y << 9 | m.z << 18 | uint(e + 15) << 27;
}
float3 fromSharedExponent(uint w) { return float3(uint3(w, w >> 9, w >> 18) & 511u) * powerOfTwo(int(w >> 27) - 24); }

float smith(float a2, float z) { return .5 * sqrt(1.0 + a2 * max(1.0 / (z * z) - 1.0, 0.0)) - .5; }
#ifdef VIEW_LAYERS
// A lobe that may be drawn out along the first of its axes.
float smith(float2 wide, float3 way) {
    const float2 side = way.xy * wide;
    return .5 * sqrt(1.0 + dot(side, side) / (way.z * way.z)) - .5;
}
#define SMITH(m, way) smith(m.wide, way)
#define WIDE(m, s) m.wide
#else
#define SMITH(m, way) smith(m.a2, way.z)
#define WIDE(m, s) s.width
#endif
struct Mirrors {  // a surface's lobe, to take ways from
    float3x3 axes;
    float3 eye, stretched, flat;
    float a2, mine;
#ifdef VIEW_LAYERS
    float2 wide;
#endif
};
Mirrors mirrorsOf(Scattering s, float3 flat) {
    Mirrors o;
    o.axes = openFrame(s.normal), o.flat = flat;
#ifdef VIEW_LAYERS
    const bool drawn = s.widthAlong > 0.0;
    if (drawn) o.axes = float3x3(s.along, cross(s.normal, s.along), s.normal);
    o.wide = drawn ? float2(s.widthAlong, s.width) : float2(s.width);
#endif
    const float3 eye = mul(o.axes, s.toEye);
    o.eye = normalize(float3(eye.xy, max(eye.z, 1e-3)));
    o.a2 = s.width * s.width, o.mine = SMITH(o, o.eye);
    o.stretched = normalize(float3(o.eye.xy * WIDE(o, s), o.eye.z));
    return o;
}
// How thickly the ways that wayOf takes lie about one, `slope` half way to it; and what the surface mirrors of the light along it,
// as far as that is more than wayOf's `share` for one way.
float densityOf(Mirrors m, float3 slope) {
#ifdef VIEW_LAYERS
    const float3 e = float3(slope.xy / m.wide, slope.z);
    const float square = dot(e, e);
    return 1.0 / (3.14159265 * m.wide.x * m.wide.y * square * square) / ((1.0 + m.mine) * 4.0 * m.eye.z);
#endif
    const float d = slope.z * slope.z * m.a2 + dot(slope.xy, slope.xy);  // the usual form's 1 is lost beside a mirror's a2
    return m.a2 / (3.14159265 * d * d) / ((1.0 + m.mine) * 4.0 * m.eye.z);
}
// One by the visible normals; `share` is what the surface mirrors of the light along it, without what bounces more than once.
bool wayOf(Mirrors m, Scattering s, float2 u, out float3 way, out float3 share, out float density) {
    const float z = (1.0 - u.y) * (1.0 + m.stretched.z) - m.stretched.z, turn = 6.28318531 * u.x, side = sqrt(saturate(1.0 - z * z));
    const float3 c = float3(side * cos(turn), side * sin(turn), z) + m.stretched;
    const float3 slope = normalize(float3(c.xy * WIDE(m, s), max(c.z, 1e-6)));
    const float with = max(dot(m.eye, slope), 0.0);
    const float3 local = 2.0 * with * slope - m.eye;
    way = 0.0, share = 0.0, density = densityOf(m, slope);
    if (local.z <= 0.0) return false;
    const float edge = 1.0 - with, edge2 = edge * edge;
    share = (s.f0 + (s.f90 - s.f0) * (edge2 * edge2 * edge)) * ((1.0 + m.mine) / (1.0 + m.mine + SMITH(m, local)));
    way = normalize(mul(local, m.axes));
    // Under the triangle's own plane there is only the surface itself, which a smooth normal does not have there.
    const float under = dot(way, m.flat);
    if (under < 1e-3) way = normalize(way + m.flat * (1e-3 - under));
    return true;
}

// What the surface mirrors along a way that another's ray went, and how thickly its own lie there: 0 for one that it has not.
float3 shareOf(Mirrors m, Scattering s, float3 way, out float density) {
    density = 0.0;
    const float3 local = mul(m.axes, way);
    if (local.z <= 0.0 || dot(way, m.flat) <= 0.0) return 0.0;
    const float3 slope = normalize(local + m.eye);
    const float edge = 1.0 - max(dot(m.eye, slope), 0.0), edge2 = edge * edge;
    density = densityOf(m, slope);
    return (s.f0 + (s.f90 - s.f0) * (edge2 * edge2 * edge)) * ((1.0 + m.mine) / (1.0 + m.mine + SMITH(m, local)));
}

// ---- what a thing sends ---------------------------------------------------------------------------------------------

float3 above(float3 way, float3 flat) {
    const float over = dot(way, flat);
    return over < 0.0 ? normalize(way - flat * over) : way;
}
// How much of what a lamp gives comes along a way, but for a factor: of a thing's lobe, about whose way there `density` lie, and its
// matte part.
float bringsAlong(Scattering s, Mirrors lobe, float matte, float3 way, out float density) {
    const float3 share = shareOf(lobe, s, way, density);
    return matte * max(dot(way, s.normal), 0.0) + dot(share, float3(1)) * density;
}
// The rectangle that a way from `from` meets: how far off, or less than 0.
float meetsAt(Lamp l, float3 from, float3 way) {
    const float3 n = cross(l.x, l.y), to = l.at - from;
    const float along = dot(way, n), at = dot(to, n) / (abs(along) > 1e-12 ? along : 1e-12);
    const float3 on = way * at - to;
    return at > 0.0 && abs(dot(on, l.x)) <= dot(l.x, l.x) && abs(dot(on, l.y)) <= dot(l.y, l.y) ? at : -1.0;
}
// Whether a draw isn't in a lamp's way, as a bulb isn't in that of the light it holds.
bool standsIn(uint lamp, uint draw) { return g.frame->stands != 0u && (words()[g.frame->stands + draw] >> lamp & 1u) != 0u; }
// Of a lamp's light what arrives, by one of its points. Of a rectangle's the point is one of four, two spread evenly and two where
// the thing's lobe finds it, drawn by how much each brings: its near end more than its far one, a mirror what it shows.
// `s`: the thing, its lobe as wide as its light was worked out by; `matte`: its matte part over pi. `lamp`: the lamp's number, and
// `part`: its place's in LampShares.
float lampOpen(Lamp l, uint lamp, uint part, Met m, Scattering s, float matte, inout Numbers u, uint moment) {
    float3 way = 0.0;
    float end = 1e6;
    if (l.kind == kLampRectangle) {
        const Mirrors lobe = mirrorsOf(s, m.flat);
        const float area = 4.0 * length(cross(l.x, l.y));
        float sum = 0.0, pick = u.next().x;
        for (uint i = 0; i < 4u; ++i) {
            const float2 of = u.next();
            float3 to, unused;
            float far, density;
            if (i < 2u) {
                to = l.at + l.x * (2.0 * of.x - 1.0) + l.y * (2.0 * of.y - 1.0) - m.from;
                far = length(to), to /= max(far, 1e-6);
            } else {
                if (!wayOf(lobe, s, of, to, unused, density)) continue;
                far = meetsAt(l, m.from, to);
                if (far < 0.0) continue;
            }
            const float brings = bringsAlong(s, lobe, matte, to, density);
            const float evenly = far * far / max(abs(dot(to, normalize(cross(l.x, l.y)))) * area, 1e-9), weight = brings / (evenly + density);
            if (weight <= 0.0) continue;
            sum += weight;
            const float share = weight / sum;
            if (pick < share) way = to, end = far, pick /= share;
            else pick = (pick - share) / (1.0 - share);
        }
        if (sum <= 0.0) return 0.0;
    } else if (l.kind == kLampSphere) {
        // The ways to the part of it that is seen, evenly by their angle, as far as to it.
        const float2 of = u.next();
        const float3 to = l.at - m.from;
        const float square = max(dot(to, to), l.size * l.size * 1.0001), s2 = l.size * l.size / square, chord2 = 2.0 * s2 / (1.0 + sqrt(1.0 - s2));
        const float less = .5 * of.x * chord2, aside2 = of.x * chord2 * (1.0 - .25 * of.x * chord2), a = 6.28318531 * of.y;
        const float3 mid = normalize(to);
        const float3x3 axes = openFrame(mid);
        way = mid * (1.0 - less) + (axes[0] * cos(a) + axes[1] * sin(a)) * sqrt(max(aside2, 0.0));
        end = max(sqrt(square) * (1.0 - less) - sqrt(max(l.size * l.size - square * aside2, 0.0)), 0.0);
    } else {
        const float2 of = u.next();
        const float3x3 axes = openFrame(l.at);
        const float r = l.size * sqrt(of.x), a = 6.28318531 * of.y;
        way = normalize(l.at + (axes[0] * cos(a) + axes[1] * sin(a)) * r);
    }
    if (dot(way, m.s.normal) <= 0.0) return 0.0;
    way = above(way, m.flat);
    if ((table()->has >> 8 + part & 1u) != 0u) {
        RayDesc r = rayOf(m.from, way, end);
        for (uint through = 0u; through < 64u; ++through) {  // of what the lamp stands in
            RayQuery<RAY_FLAG_FORCE_OPAQUE> q;
            q.TraceRayInline(nonuniform(table()->casters[part]), g.frame->stands != 0u ? RAY_FLAG_NONE : RAY_FLAG_ACCEPT_FIRST_HIT_AND_END_SEARCH, moment, r);
            q.Proceed();
            if (q.CommittedStatus() != COMMITTED_TRIANGLE_HIT) break;
            if (q.CommittedGeometryIndex() != 0u || !standsIn(lamp, q.CommittedInstanceID())) return 0.0;
            r.TMin = asfloat(asuint(q.CommittedRayT()) + 2u);
            if (!(r.TMin < r.TMax)) break;
        }
    }
    uint took = 0u;
#ifdef GLASS
    if ((table()->has >> 16 + part & 1u) != 0u) {
        RayQuery<RAY_FLAG_NONE> q;
        q.TraceRayInline(nonuniform(table()->veils[part]), RAY_FLAG_NONE, moment, rayOf(m.from, way, end));
        while (q.Proceed())
            if (q.CandidateType() == CANDIDATE_NON_OPAQUE_TRIANGLE && !standsIn(lamp, q.CandidateInstanceID() + q.CandidateGeometryIndex()))
                took = min(took + takes(q.CandidateInstanceID() + q.CandidateGeometryIndex(), q.CandidatePrimitiveIndex(), q.CandidateTriangleBarycentrics(), q.CandidateObjectToWorld3x4(), .01), kTakesAll);
        if (took >= kTakesAll) return 0.0;
    }
#endif
    return lets(took);
}
// What the view says of the light at a place, where it shows it: which of its surfaces that is.
bool shownAt(Met m, out Surface found, out int2 p) {
    const SurfaceCamera v = *camera();
    found = {};
    const float3 to = m.s.position - v.origin;
    // The pixel's two numbers by the axes' own lengths: they stand square to one another and to the way ahead of the middle.
    const float3 n = cross(v.across, v.down);
    const float depth = v.perspective != 0.0 ? dot(to, n) / dot(v.ahead, n) : 0.0;
    p = 0;
    if (v.perspective != 0.0 && depth <= 0.0) return false;
    const float3 aside = v.perspective != 0.0 ? to / depth - v.ahead : to - v.ahead * (dot(to, n) / dot(v.ahead, n));
    const float2 at = float2(dot(aside, v.across) / dot(v.across, v.across), dot(aside, v.down) / dot(v.down, v.down));
    if (any(at < 0.0) || any(at >= float2(v.width, v.height))) return false;
    p = int2(at);
    const Surfaces surfaces = { table()->others, table()->k, table()->s, table()->more };
    const uint count = min(surfaceCount(surfaces, p), 2u);
    for (uint k = 0; k < count; ++k) {
        found = surfaceAt(surfaces, p, k);
        if (!found.lit || dot(found.flat, m.flat) < .9) continue;
        const float off = dot(surfacePoint(camera(), p, found) - m.s.position, found.flat);
        if (abs(off) < 1.5 * (v.perspective != 0.0 ? v.pixel * found.depth : v.pixel) + 1e-5 * length(to)) return true;
    }
    return false;
}
float3 skyAlong(AroundLight c, float3 way) { return skyRadiance(way.z, c.overhead.rgb, c.horizon.rgb, c.ground.rgb); }
float3 fillOf(AroundLight c, float3 normal) { return c.fill.rgb * max(1.0 + dot(c.lean.xyz, normal), 0.0); }

// What a ray that `h` ends brings, of which the asking surface mirrors `share`, with what that thing mirrors followed for as long
// as the things it meets are polished and what comes by them would be seen, no more than `steps` of them. After the last a lobe
// finds the sky where that is open, and of a fill what the nearness of things leaves.
// `width`: the lobe's that the way was taken from.
float3 sentBy(Hit h, float3 from, float3 way, float width, float3 share, uint moment, inout Numbers u) {
    const AroundLight c = *sky(), seen = *glints();
    float3 light = 0.0, part = h.before;
    const float first = max(share.r, max(share.g, share.b));
    for (uint step = 1u;; ++step) {
#ifdef VIEW_LAYERS
        Met m = metAt(h, from, way, h.far * width);
        const Scattering bare = m.s;  // even, of the mean width: what stands for it under the light from all round
        m.s = drawnOut(m.s, m.over);
        Scattering even = bare;
        if (m.s.widthAlong > 0.0) even.width = sqrt(m.s.widthAlong * m.s.width);
        Over over = layersOver(bare, m.over);
        m.s.emitted *= over.under;
        Lobe lobe = lobeOf(even);
        shapeLobe(lobe, even, lobes());
        lobe.matte = lobe.matte * over.under + over.fibres.reflected;  // as if the fibres sent it on evenly
        lobe.reflected *= over.under;
#else
        const Met m = metAt(h, from, way, h.far * width);
        const Scattering even = m.s;
        Lobe lobe = lobeOf(m.s);
        shapeLobe(lobe, m.s, lobes());
#endif
        light += part * m.s.emitted;
        Surface shown;
        int2 p;
        const bool inView = (table()->has & 4u) != 0u && shownAt(m, shown, p);
        // What a lamp gives is met on one way of all that the lobe before takes: it is as wide as the two lobes are together, and as
        // the thing's normal turns over what that lobe covers of it, so that a small bright one is not left to a few rays.
        Scattering dull = m.s;
        const float turns = 2.0 * h.far * width * m.bent * g.frame->bent;
        dull.width = min(sqrt(dull.width * dull.width + g.frame->dulls * width * width + turns * turns), 1.0);
        Lobe wider = lobeOf(dull);
        shapeLobe(wider, dull, lobes());
#ifdef VIEW_LAYERS
        const float more = g.frame->dulls * width * width + turns * turns;
        if (dull.widthAlong > 0.0) dull.widthAlong = min(sqrt(dull.widthAlong * dull.widthAlong + more), 1.0);
        over.coat.width = min(sqrt(over.coat.width * over.coat.width + more), 1.0);
        shapeLobe(over.coatLobe, over.coat, lobes());
#endif
        // Its lamps: as they arrive in the view; else one of them, drawn by how much it gives, is asked by a ray.
        const float2 of = u.next();
        float3 kept = 0.0;
        float sum = 0.0;
        uint which = ~0u;
        const uint2 mine = g.frame->lights != 0u ? lampsThatLight(words() + g.frame->lights, h.draw) : uint2(~0u);
        for (uint k = 0; k < g.frame->lamps; ++k) {
            if (!hasLamp(mine, k)) continue;
#ifdef VIEW_LAYERS
            const LampLight one = lampLight<kLitLamps>(dull, wider, lamps()[k]);
            const float3 all = (one.cosine > 0.0 ? one.total() * over.under : 0.0) + layersLight<kLitLamps>(over, dull, lamps()[k], pointOn());
#else
            const LampLight one = lampLight<kLitLamps>(dull, wider, lamps()[k]);
            if (one.cosine <= 0.0) continue;
            const float3 all = one.total();
#endif
            const float weighs = dot(all, float3(1));
            if (weighs <= 0.0) continue;
            const uint place = lampPlace(g.frame->casts[k >> 2], k);
            if (place == 0u) light += part * all;
            else if (inView) light += part * all * (shown.lit ? lampArrives(table()->shares.part[(place - 1u) / 3u], table()->shares.room, place, p, shown) : 1.0);
            else {
                sum += weighs;
                if (frac(of.x + float(k) * .618034) * sum < weighs) which = k, kept = all / weighs;
            }
        }
        if (which != ~0u) light += part * kept * sum * lampOpen(lamps()[which], which, (lampPlace(g.frame->casts[which >> 2], which) - 1u) / 3u, m, dull, dot(wider.matte, float3(1.0 / 3.14159265)), u, moment);
        const float3 fill = fillOf(c, m.s.normal), glossy = fillOf(seen, m.s.normal), round = part * (1.0 - m.shut);
        const float2 a = u.next();
#ifdef VIEW_LAYERS
        // One of the two glosses is followed, by how much each sends; the coat's the rest of the time.
        const float ownGloss = dot(lobe.reflected * lobe.bounces, float3(1)), coats = over.coated * over.between * dot(over.coatLobe.reflected * over.coatLobe.bounces, float3(1));
        const float byCoat = coats > 0.0 ? coats / (coats + ownGloss) : 0.0;
        const bool coat = u.next().x < byCoat;
        Scattering glosses = m.s;
        float counts = 1.0 / (1.0 - byCoat);
        if (coat) glosses = layersOver(bare, m.over).coat, counts = over.coated * over.between / byCoat;
        else counts *= over.under;
        Lobe asks = lobeOf(glosses);
        asks.matte = lobe.matte;
        const float shines = polished(glosses, asks);
        lobe.reflected += over.coatLobe.reflected * over.coated * over.between;  // the two as one, for what is told of all of them
#define GLOSS glosses
#else
#define GLOSS m.s
        const float shines = polished(m.s, lobe);
#endif
        // What is not in the view gets its light from all round by one ray: a matte way or a mirrored one, as the two count.
        float mirrors = 1.0;
        if (inView) {
            const LitRound at = { table()->roundRest, table()->part, table()->a, table()->b, table()->roundRoom, table()->roundSize, table()->knots };
            const float4 arrives = leantSky(roundIn(at, p, shown, false, 0.0).part, shown.normal.z, m.s.normal.z);
            light += round * lobe.matte * (c.overhead.rgb * arrives.x + c.horizon.rgb * arrives.y + c.ground.rgb * arrives.z + fill * arrives.w);
            if (shines <= 0.0) {
                const Round about = roundIn(at, p, shown, false, 0.0);
                light += round * (skyLight(even, lobe, seen.overhead.rgb, seen.horizon.rgb, seen.ground.rgb).mirrored * lobeOpen(even, about) + evenLight(even, lobe, glossy).mirroredPart() * arrives.w);
                return light;
            }
        } else {
            const float r = sqrt(a.x), turn = 6.28318531 * a.y;
            const float3 to = above(normalize(mul(float3(r * cos(turn), r * sin(turn), sqrt(max(1.0 - a.x, 1e-6))), openFrame(m.s.normal))), m.flat);
            const float matte = dot(lobe.matte, float3(1)), glint = dot(lobe.reflected * lobe.bounces, float3(1));
            mirrors = matte <= 1e-4 * glint ? 1.0 : clamp(glint / max(matte + glint, 1e-9), .1, shines > 0.0 ? 1.0 : .9);
            if (u.next().x >= mirrors) {
                const Hit met = hitOf(m.from, to, moment, .3);
                return light + round * lobe.matte * (skyAlong(c, to) * met.through + fill * met.fill) / (1.0 - mirrors);
            }
        }
        float3 to;
        float density;
        if (!wayOf(mirrorsOf(GLOSS, m.flat), GLOSS, u.next(), to, share, density)) return light;
#ifdef VIEW_LAYERS
        share *= asks.bounces * (counts / mirrors);
#else
        share *= lobe.bounces / mirrors;
#endif
        const Hit next = hitOf(m.from, to, moment, GLOSS.width);
        const float3 left = round * share * next.before;
        const float on = step < g.frame->steps && next.far < 1e6 ? shines * saturate(first * max(left.r, max(left.g, left.b)) / g.frame->least - 1.0) : 0.0;
        light += round * share * (skyAlong(seen, to) * next.through + glossy * lerp(next.fill, next.through, on));
        if (on <= 0.0) return light;
        part = left * on;
        width = dull.width, from = m.from, way = to, h = next;
    }
}

// ---- a surface's own ------------------------------------------------------------------------------------------------

struct Heard {
    float3 other, whole; // what things send less what they keep out; and what a light of one from all sides would give
    float weight, squares, light, lights;  // of the rays, for how sure it is: sums of weights, their squares, light and its square
    float close;        // one over how far off things stand, about
    float sends, sendsClose;  // what they send, and the same by how close each is
};
// A ray that went `way` and met something `far` off, on which so much of the sky and the fill came through and a thing sent `sent`; `share` is what the surface
// mirrors of it, `weight` how much the ray counts beside the others.
void hear(inout Heard o, AroundLight c, float3 fill, float3 way, float far, float3 share, float through, float3 sent, float weight) {
    const float3 all = skyAlong(c, way) + fill, other = sent - all * (1.0 - through), counts = share * weight;
    o.whole += counts, o.other += counts * other;
    const float gets = dot(share * (all + other), float3(1.0 / 3.0));
    o.weight += weight, o.squares += weight * weight, o.light += weight * gets, o.lights += weight * gets * gets;
    const float sends = weight * dot(share * sent, float3(1.0 / 3.0)), close = 1.0 / max(far, 1e-3);
    o.sends += sends, o.sendsClose += sends * close, o.close += weight * close;
}
// The `i`th ray of a surface of pixel `p`. A pixel's numbers of the kTurns sets lie beside one another, so that those that are read
// together are an even set too.
static const uint kTurns = 5u;
Ray rayFor(Asking v, Mirrors m, uint2 p, uint i) {
    Ray o = (Ray)0;
    // The first rays are one row, by pixels; the further ones another, 64 of a pixel's after another.
    const uint turn = spreadBits(p.x & 255u) | spreadBits(p.y & 255u) << 1, first = g.frame->first;
    Numbers u = { (i < first ? turn * first + i : (1u << 24) + turn * 64u + i - first) * kTurns + g.frame->turn + g.frame->set * 0x1f35a7u, 0u };
    const uint moment = v.moves ? g.frame->alone : momentOf(u.i * 5u);
    float3 way, share, sent = 0.0;
    const float2 lobe = u.next(), place = u.next() - .5;
    if (!wayOf(m, v.s, lobe, way, share, o.density)) {
        o.density = 0.0;
        return o;
    }
    const float3 from = v.at + v.across * place.x + v.down * place.y;
    const Hit hit = hitOf(from, way, moment, v.s.width);
    if (g.frame->steps != 0u && hit.far < 1e6) sent = sentBy(hit, from, way, v.s.width, share, moment, u);
    o.way = octahedral(way, 16), o.far = packHalf2(min(hit.far, 6e4), hit.through);
    o.sent = sharedExponent(sent);
    return o;
}
void keep(uint2 p, uint index, float4 v) {
    if (index == kFirstSurface) table()->light.Store(int2(p), v);
    else table()->rest[index] = packAround(v);
}
float greyOf(Heard h) { return max(dot(h.whole, float3(1.0 / 3.0)), 1e-9); }
float3 otherOf(Heard h) { return h.other / max(h.whole, 1e-9); }
uint2 halves(float4 v) { return uint2(packHalf2(v.x, v.y), packHalf2(v.z, v.w)); }
float4 fromHalves(uint2 v) { return float4(unpackHalf2(v.x), unpackHalf2(v.y)); }
Kept keptOf(Heard h, float times) {
    const float mean = h.light / max(h.weight, 1e-9), differs = max(h.lights / max(h.weight, 1e-9) - mean * mean, 0.0);
    const float count = times * h.weight * h.weight / max(h.squares, 1e-9), by = h.weight / greyOf(h);
    Kept o;
    o.other = halves(float4(otherOf(h), mean * by));
    o.off = packHalf2(sqrt(differs / max(count, 1.0)) * by, count), o.near = packHalf2(h.close / max(h.weight, 1e-9), h.sendsClose / max(h.sends, 1e-9));
    return o;
}
groupshared uint groupRest, groupAsked;
// The passes after the first go over the tiles of 8 x 8 where something asks.
static const uint kTilesHead = 4u;
uint2 tileAt(uint3 group, uint3 thread) {
    const uint word = g.tiles[kTilesHead + group.x];
    return uint2(word & 0xffffu, word >> 16) * 8u + thread.xy;
}
void begin(uint2 p) {
    if (all(p == 0u)) g.own[1] = g.own[2] = 1u, g.own[kGiven] = g.frame->list, g.own[kGiven + 1u] = g.frame->room, g.tiles[1] = g.tiles[2] = 1u;
}
void askedIn(uint2 group) {
    InterlockedAdd(g.own[kAsked], groupAsked);
    uint place;
    InterlockedAdd(g.tiles[0], 1u, place);
    g.tiles[kTilesHead + place] = group.x | group.y << 16;
}
Side sideOf(Surface f, Asking v) {
    Side s;
    s.depth = f.depth, s.normal = octahedral(v.s.normal, 16), s.draw = drawOf(SHADED, f.triangle) + 1u, s.weight = packHalf2(v.weight, v.s.width);
    s.lit = packHalf2(dot(lobeOf(v.s).reflected, float3(1.0 / 3.0)), v.matte);
#ifdef VIEW_LAYERS
    const float3x3 axes = openFrame(fromOctahedral(s.normal, 16));
    const float turn = atan2(dot(axes[1], v.s.along), dot(axes[0], v.s.along)) * .31830989;
    s.weight = s.weight & 0xffff0000u | uint(ceil(saturate(v.weight) * 255.0)) | uint(max(v.s.widthAlong, v.s.width) * 255.0 + .5) << 8;
    s.lit = s.lit & 0xffff0000u | uint(saturate(dot(lobeOf(v.s).reflected, float3(1.0 / 3.0))) * 255.0 + .5) | uint(frac(turn) * 255.99) << 8;
#endif
    return s;
}

[shader("compute")]
[numthreads(8, 8, 1)]
void csFirst(uint3 id : SV_DispatchThreadID, uint3 group : SV_GroupID, uint at : SV_GroupIndex) {
    if (at == 0u) groupAsked = 0u;
    GroupMemoryBarrierWithGroupSync();
    if (all(id.xy == 0u)) begin(id.xy), table()->record->camera = *camera();
    if (all(id.xy < size())) {
        const uint2 p = id.xy;
        const uint here = p.y * size().x + p.x, to = rayAt(p);
        const Surfaces surfaces = { table()->others, table()->k, table()->s, table()->more };
        g.rays[to].density = -1.0, g.sides[here].draw = 0u, toldBy(table()->record)[here].width = 0.0;
        if (surfaceCount(surfaces, int2(p)) != 0u) {
            const Surface f = surfaceAt(surfaces, int2(p), 0u);
            const Asking v = askingOf(p, f);
            if (v.weight > 0.0) {
                InterlockedAdd(groupAsked, 1u);
                g.sides[here] = sideOf(f, v);
                const Mirrors m = mirrorsOf(v.s, v.flat);
                for (uint i = 0; i < g.frame->first; ++i) g.rays[to + i] = rayFor(v, m, p, i);
            }
        }
    }
    GroupMemoryBarrierWithGroupSync();
    if (at == 0u && groupAsked != 0u) askedIn(group.xy);
}

// Of a ray of a surface at `at`, for the one that `v` is.
void take(inout Heard h, Asking v, Mirrors m, AroundLight c, float3 fill, Ray r, float3 at, float beside) {
    if (r.density <= 0.0) return;
    float3 way = fromOctahedral(r.way, 16);
    const float far = unpackHalf2(r.far).x, through = unpackHalf2(r.far).y;
    // From here to what the other surface's ray has met.
    if (far < 5.9e4) way = normalize(at + way * far - v.s.position);
    float density;
    const float3 share = shareOf(m, v.s, way, density);
    if (!(density > 0.0)) return;
    const float weight = beside * min(density / r.density, 2.0);
    if (weight < 1e-3) return;
    hear(h, c, fill, way, far, share, through, fromSharedExponent(r.sent), weight);
}

static const float kAside = 4.0;
// What a pixel's first rays and those of the 5 x 5 about it have heard. The outermost count half: these hold every one of the 4 x 4
// by the same weight, so that a flat surface finds the same light from each of its pixels.
Heard gather(uint2 p, Surface f, Asking v, Mirrors m) {
    const Surfaces surfaces = { table()->others, table()->k, table()->s, table()->more };
    const AroundLight c = *glints();
    const float3 fill = fillOf(c, v.s.normal);
    const float near = 4.0 * surfacePixel(camera(), f);
    Heard h = (Heard)0;
    // Where things stand close by, a neighbour a little aside sees past what is in the way here: how close is the harmonic mean of
    // how far the rays about went, and by that a neighbour counts less the further aside it is.
    float close = 0.0, some = 0.0;
    for (int y = -2; y <= 2; ++y)
        for (int x = -2; x <= 2; ++x) {
            const int2 q = int2(p) + int2(x, y);
            if (any(q < 0) || any(q >= int2(size()))) continue;
            const Ray r = g.rays[rayAt(uint2(q))];
            if (r.density > 0.0) close += 1.0 / max(unpackHalf2(r.far).x, 1e-4), some += 1.0;
        }
    close *= kAside / max(some, 1.0);
    for (int y = -2; y <= 2; ++y)
        for (int x = -2; x <= 2; ++x) {
            const int2 q = int2(p) + int2(x, y);
            if (any(q < 0) || any(q >= int2(size()))) continue;
            const uint from = rayAt(uint2(q));
            if (g.rays[from].density < 0.0) continue;
            float3 at = v.s.position;
            if (x != 0 || y != 0) {
                at = surfacePoint(camera(), q, surfaceAt(surfaces, q, 0u));
                if (abs(dot(at - v.s.position, v.flat)) > near) continue;
            }
            const float3 aside = (at - v.s.position) * close;
            const float beside = (abs(x) == 2 ? .5 : 1.0) * (abs(y) == 2 ? .5 : 1.0) / (1.0 + dot(aside, aside));
            for (uint i = 0; i < g.frame->first; ++i) take(h, v, m, c, fill, g.rays[from + i], at, beside);
        }
    return h;
}
[shader("compute")]
[numthreads(8, 8, 1)]
void csShare(uint3 group : SV_GroupID, uint3 thread : SV_GroupThreadID) {
    const uint2 p = tileAt(group, thread);
    if (any(p >= size()) || g.rays[rayAt(p)].density < 0.0) return;
    const Surfaces surfaces = { table()->others, table()->k, table()->s, table()->more };
    const Surface f = surfaceAt(surfaces, int2(p), 0u);
    const Asking v = askingOf(p, f);
    // The even set is surer than as many rays thrown would be.
    g.kept[p.y * size().x + p.x] = keptOf(gather(p, f, v, mirrorsOf(v.s, v.flat)), 4.0);
}

// The surface stands in the list `times` times over.
void list(uint2 p, uint k, uint times) {
    uint o;
    InterlockedAdd(g.own[kCount], times, o);
    const uint end = min(o + times, g.frame->list);  // where there is more the frame is drawn again
    if (o >= end) return;
    InterlockedMax(g.own[0], (end + 63u) / 64u);
    for (uint n = 0; o + n < end; ++n) g.own[kOwnHead + 2u * (o + n)] = p.x | p.y << 16, g.own[kOwnHead + 2u * (o + n) + 1u] = k | n << 8 | (end - o) << 16;
}
// What the means of a surface about a pixel are off by, taken together, and are: where all of a pixel's rays have missed what
// is bright it does not know so, but those about it do. `apart` pixels lie between the ones that are asked.
float2 offAbout(Kept* from, int2 p, uint draw, int apart, out float grey, out float near) {
    const int2 all = int2(size());
    float errors = 0.0, light = 0.0, seen = 0.0, count = 0.0;
    near = 0.0;
    for (int y = -1; y <= 1; ++y)
        for (int x = -1; x <= 1; ++x) {
            const int2 q = clamp(p + int2(x, y) * apart, 0, all - 1);
            const uint j = uint(q.y * all.x + q.x);
            if (g.sides[j].draw != draw) continue;
            const Kept k = from[j];
            const float e = unpackHalf2(k.off).x;
            errors += e * e, count += unpackHalf2(k.off).y, light += unpackHalf2(k.other.y).y, near += unpackHalf2(k.near).x, seen += 1.0;
        }
    grey = light / seen, near /= seen;
    // As if one more ray had brought what all bring.
    const float one = grey / max(count / seen, 1.0);
    return float2(errors / seen, one * one);
}
// How often a surface stands in the list rises by so much of how many times too much it may be off.
static const float kRises = .7;
[shader("compute")]
[numthreads(8, 8, 1)]
void csList(uint3 group : SV_GroupID, uint3 thread : SV_GroupThreadID) {
    const uint2 p = tileAt(group, thread);
    if (any(p >= size())) return;
    const Side side = g.sides[p.y * size().x + p.x];
    if (side.draw == 0u) return;
    float grey, near;
    const float2 off = offAbout(g.kept, int2(p), side.draw, 3, grey, near);
    const float2 lit = litOf(side);
    // How many of 255 codes, about: one is 1 / 107 of the light there at white, less of it in the dark.
    const float codes = 107.0 * sqrt(off.x + off.y) * lit.x * weightOf(side).x * pow(max(grey * lit.x + lit.y, .002), -.5833);
    if (codes >= g.frame->seen) list(p, 0u, uint(clamp(codes / max(g.frame->seen, 1e-3) * kRises, 1.0, float(g.frame->times))));
}

bool listedAt(uint n, out uint2 p, out Surface f, out uint time, out uint times) {
    p = 0u, f = {}, time = 0u, times = 0u;
    if (n >= min(g.own[kCount], g.frame->list)) return false;
    const uint at = g.own[kOwnHead + 2u * n], which = g.own[kOwnHead + 2u * n + 1u];
    p = uint2(at & 0xffffu, at >> 16);
    const Surfaces surfaces = { table()->others, table()->k, table()->s, table()->more };
    f = surfaceAt(surfaces, int2(p), which & 255u), time = which >> 8 & 255u, times = which >> 16;
    return true;
}
[shader("compute")]
[numthreads(64, 1, 1)]
void csOwn(uint3 id : SV_DispatchThreadID) {
    uint2 p;
    Surface f;
    uint time, times;
    if (!listedAt(id.x, p, f, time, times)) return;
    const Asking v = askingOf(p, f);
    const Mirrors m = mirrorsOf(v.s, v.flat);
    for (uint i = 0; i < g.frame->own; ++i) g.more[id.x * g.frame->own + i] = rayFor(v, m, p, g.frame->first + time * g.frame->own + i);
}
[shader("compute")]
[numthreads(64, 1, 1)]
void csJoin(uint3 id : SV_DispatchThreadID) {
    uint2 p;
    Surface f;
    uint time, times;
    if (!listedAt(id.x, p, f, time, times) || time != 0u) return;
    const Asking v = askingOf(p, f);
    const Mirrors m = mirrorsOf(v.s, v.flat);
    const AroundLight c = *glints();
    const float3 fill = fillOf(c, v.s.normal);
    Heard h = (Heard)0;
    for (uint i = id.x * g.frame->own; i < (id.x + times) * g.frame->own; ++i) take(h, v, m, c, fill, g.more[i], v.s.position, 1.0);
    if (h.weight <= 0.0) return;
    if (f.index != kFirstSurface) {
        keep(p, f.index, float4(otherOf(h), v.weight));
        return;
    }
    // What the surface's further rays have heard, with what it shared before as so many of them as that was worth (an even set
    // counts four times): csOver shares both on.
    const uint here = p.y * size().x + p.x;
    const Kept had = g.kept[here], own = keptOf(h, 4.0);
    const float n = .25 * unpackHalf2(had.off).y, all = 1.0 / (n + h.weight), e = unpackHalf2(had.off).x, its = unpackHalf2(own.off).x;
    Kept o;
    o.other = halves((fromHalves(had.other) * n + fromHalves(own.other) * h.weight) * all);
    o.off = packHalf2(sqrt(n * n * e * e + its * its * h.weight * h.weight) * all, 4.0 * (n + h.weight));
    o.near = n > 0.0 ? had.near : own.near;
    g.kept[here] = o;
}
[shader("compute")]
[numthreads(8, 8, 1)]
void csTell(uint3 group : SV_GroupID, uint3 thread : SV_GroupThreadID) {
    const uint2 p = tileAt(group, thread);
    if (any(p >= size())) return;
    const uint here = p.y * size().x + p.x;
    const Side side = g.sides[here];
    if (side.draw == 0u) return;
    Told o;
    o.heard = g.kept[here], o.depth = side.depth, o.normal = side.normal, o.width = max(weightOf(side).y, 1e-6);
    toldBy(table()->record)[here] = o;
}

// ---- a view of the same things ----------------------------------------------------------------------------------------

float3 placeOf(SurfaceCamera v, int2 p, float depth) {
    const float2 at = float2(p) + .5;
    return v.origin + v.ahead * depth + (v.across * at.x + v.down * at.y) * (v.perspective != 0.0 ? depth : 1.0);
}
struct Sought {
    float3 position, way;  // the place, and where from there what it mirrors lies
    float near;            // one over how far off that stands; less than 0 where the record is to say it
    float within;          // the square of how far aside may lie what is taken for the same; as `near`
    float grey, unsure;    // how much light the place has heard of, and the square of what that may be off by; less than 0: it isn't known
};
// How far what a record's pixel mirrors lies aside of what a place does, about, over how far off it stands. It tells whether the
// pixel has heard anything. `apart`: the same for how unlike the two are told that that stands off, which nothing aligns.
bool asideAt(SurfaceCamera v, Told* of, int2 q, Sought s, out float3 aside, out float apart) {
    aside = 0.0, apart = 0.0;
    if (any(q < 0) || any(q >= int2(v.width, v.height))) return false;
    const Told o = of[uint(q.y) * v.width + uint(q.x)];
    if (o.width <= 0.0) return false;
    const float3 at = placeOf(v, q, o.depth), eye = normalize(v.perspective != 0.0 ? v.origin - at : -v.ahead), normal = fromOctahedral(o.normal, 16);
    const float its = unpackHalf2(o.heard.near).x, near = s.near < 0.0 ? its : s.near;
    aside = (at - s.position) * near + (2.0 * dot(eye, normal) * normal - eye) - s.way;
    apart = length(at - s.position) * max(abs(its - near) - g.frame->slack * max(its, near), 0.0);
    return true;
}
// What it changes by to the next pixel that way, as the side has it where it changes less: on the other an edge may lie.
float3 turnsBy(SurfaceCamera v, Told* of, int2 q, int2 by, Sought s, float3 here) {
    float3 after, before;
    float apart;
    const bool a = asideAt(v, of, q + by, s, after, apart), b = asideAt(v, of, q - by, s, before, apart);
    after -= here, before = here - before;
    return a && (!b || dot(after, after) < dot(before, before)) ? after : b ? before : 0.0;
}
struct Found {
    float4 other;
    float2 near;
    float weight, errors, counts;
};
static const float kAbout = 32.0;  // pixels
// What a record has for a surface. The pixel there that mirrors the same is looked for from where the surface itself stands, by how
// what is mirrored moves from one pixel to the next: that is also how much of it a pixel shows at once, which none tells apart.
void findIn(inout Found o, Record* r, inout Sought s, float width, bool beside) {
    const SurfaceCamera v = r->camera;
    Told* told = toldBy(r);
    const float3 n = cross(v.across, v.down), to = s.position - v.origin;
    const float depth = v.perspective != 0.0 ? dot(to, n) / dot(v.ahead, n) : 0.0;
    if (v.perspective != 0.0 && depth <= 0.0) return;
    const float3 off = v.perspective != 0.0 ? to / depth - v.ahead : to - v.ahead * (dot(to, n) / dot(v.ahead, n));
    float2 at = float2(dot(off, v.across) / dot(v.across, v.across), dot(off, v.down) / dot(v.down, v.down)) - .5;
    if (any(at < -kAbout) || any(at > float2(v.width, v.height) + kAbout)) return;
    const float lobe = g.frame->found * width;
    float apart;
    float within = s.within < 0.0 ? lobe * lobe : s.within;
    for (uint again = 0u; again < 2u; ++again) {
        const int2 q = int2(floor(at + .5));
        float3 here;
        if (!asideAt(v, told, q, s, here, apart)) break;
        const float3 x = turnsBy(v, told, q, int2(1, 0), s, here), y = turnsBy(v, told, q, int2(0, 1), s, here);
        if (s.within < 0.0) within = lobe * lobe + .5 * min(dot(x, x) + dot(y, y), 1.0);
        const float least = .25 * lobe * lobe / (kAbout * kAbout) + 1e-14, xx = dot(x, x) + least, yy = dot(y, y) + least, xy = dot(x, y);
        const float2 by = float2(dot(x, here), dot(y, here));
        const float2 step = float2(by.x * yy - by.y * xy, by.y * xx - by.x * xy) / -max(xx * yy - xy * xy, 1e-30);
        at = float2(q) + clamp(step, -kAbout, kAbout);
        if (dot(here, here) < .1 * within) break;
    }
    if (!beside) {
        // Of the pixels about it: one whose rays have all missed what is bright does not know so.
        const int2 all = int2(v.width, v.height), mid = clamp(int2(floor(at + .5)), 0, all - 1);
        const Told own = told[uint(mid.y) * v.width + uint(mid.x)];
        float errors = 0.0, light = 0.0, seen = 0.0, count = 0.0;
        for (int y = -1; y <= 1; ++y)
            for (int x = -1; x <= 1; ++x) {
                const int2 near = clamp(mid + int2(x, y), 0, all - 1);
                const Told t = told[uint(near.y) * v.width + uint(near.x)];
                const float3 lean = fromOctahedral(t.normal, 16) - fromOctahedral(own.normal, 16);
                if (own.width <= 0.0 || t.width <= 0.0 || dot(lean, lean) > .04) continue;  // one that asks nothing says no more than that
                const float2 e = unpackHalf2(t.heard.off);
                errors += e.x * e.x, count += e.y, light += unpackHalf2(t.heard.other.y).y, seen += 1.0;
            }
        if (seen > 0.0) {
            const float one = light / max(count, 1.0);
            s.grey = unpackHalf2(own.heard.other.y).y, s.unsure = errors / seen + one * one;
        }
    }
    s.within = within;
    const int2 q = int2(floor(at));
    const float2 part = at - float2(q);
    for (int k = 0; k < 4; ++k) {
        const int2 by = int2(k & 1, k >> 1);
        const float2 share = select(by == 0, 1.0 - part, part);
        float3 aside;
        if (share.x * share.y < 1e-3 || !asideAt(v, told, q + by, s, aside, apart)) continue;
        const Kept its = told[uint(q.y + by.y) * v.width + uint(q.x + by.x)].heard;
        const float2 e = unpackHalf2(its.off);
        float unlike = (dot(aside, aside) + apart * apart) / within;
        if (beside && g.frame->alike > 0.0 && s.unsure >= 0.0) {
            // Something else may stand there by then, where nothing of the place itself has moved.
            const float d = unpackHalf2(its.other.y).y - s.grey;
            unlike += d * d / (g.frame->alike * g.frame->alike * (s.unsure + e.x * e.x) + 1e-12);
        }
        const float w = share.x * share.y * exp(-unlike) * e.y;
        if (!(w > 1e-4)) continue;
        o.other += w * fromHalves(its.other), o.near += w * unpackHalf2(its.near), o.weight += w, o.errors += w * w * e.x * e.x, o.counts += w * w / e.y;
    }
}
[shader("compute")]
[numthreads(8, 8, 1)]
void csFind(uint3 id : SV_DispatchThreadID, uint3 group : SV_GroupID, uint at : SV_GroupIndex) {
    if (at == 0u) groupRest = 0u, groupAsked = 0u;
    GroupMemoryBarrierWithGroupSync();
    begin(id.xy);
    if (all(id.xy < size())) {
        const uint2 p = id.xy;
        const uint here = p.y * size().x + p.x;
        const Surfaces surfaces = { table()->others, table()->k, table()->s, table()->more };
        const uint count = surfaceCount(surfaces, int2(p));
        g.sides[here].draw = 0u;
        if (count == 0u) keep(p, kFirstSurface, 0.0), table()->near.Store(int2(p), 0.0);
        for (uint k = 0; k < count; ++k) {
            const Surface f = surfaceAt(surfaces, int2(p), k);
            if (k != 0u) InterlockedMax(groupRest, f.index + 1u);
            if (k != 0u && f.index >= g.frame->room) break;
            const Asking v = askingOf(p, f);
            if (v.weight <= 0.0) {
                keep(p, f.index, 0.0);
                if (k == 0u) table()->near.Store(int2(p), 0.0);
                continue;
            }
            InterlockedAdd(groupAsked, 1u);
            Sought s = { v.s.position, 2.0 * dot(v.s.toEye, v.s.normal) * v.s.normal - v.s.toEye, -1.0, -1.0, 0.0, -1.0 };
            Found o = (Found)0;
            findIn(o, table()->of[0], s, v.s.width, false);  // this frame's own, or one of the same things and camera
            if (o.weight > 0.0) s.near = o.near.x / o.weight;
            for (uint i = 1; i < g.frame->records; ++i) findIn(o, table()->of[i], s, v.s.width, true);
            const float all = 1.0 / max(o.weight, 1e-9);
            const bool few = o.weight < 2.0;  // half a ray
            if (few) list(p, k, 1u);
            if (k != 0u) {
                keep(p, f.index, float4(o.other.xyz * all, v.weight));
                continue;
            }
            Kept its;
            its.other = halves(o.other * all), its.near = packHalf2(o.near.x * all, o.near.y * all);
            its.off = packHalf2(sqrt(o.errors) * all, o.weight * o.weight / max(o.counts, 1e-9));
            g.kept[here] = its, g.sides[here] = sideOf(f, v);
        }
    }
    GroupMemoryBarrierWithGroupSync();
    if (at != 0u) return;
    if (groupRest != 0u) InterlockedMax(g.own[kRest], groupRest);
    if (groupAsked != 0u) askedIn(group.xy);
}

// Over the picture: a pixel's mean with those of its surface about it, as far as a lobe looks the same way from there. After
// the study of light by paths for film (its csShineOver).
[shader("compute")]
[numthreads(8, 8, 1)]
void csOver(uint3 group : SV_GroupID, uint3 thread : SV_GroupThreadID) {
    const uint2 all = size(), p = tileAt(group, thread);
    if (any(p >= all)) return;
    const uint here = p.y * all.x + p.x;
    const Side side = g.sides[here];
    if (side.draw == 0u) return;
    Kept* from = g.kept + (g.pass & 1u) * all.x * all.y;
    Kept o = from[here];
    const float2 own = weightOf(side);
    const int apart = 1 << g.pass;
    if (g.pass < g.frame->overs) {
        const SurfaceCamera v = *camera();
        const float pixel = v.perspective != 0.0 ? v.pixel * side.depth : v.pixel, lobe = g.frame->turns * own.y;
        const float3 at = placeOf(v, int2(p), side.depth), normal = fromOctahedral(side.normal, 16);
        float about, nearest;
        const float2 off2 = offAbout(from, int2(p), side.draw, apart, about, nearest);
        const float grey = g.pass < g.frame->patches ? about : unpackHalf2(o.other.y).y, unsure = g.frame->chance * g.frame->chance * (off2.x + off2.y) + 1e-12;
#ifdef VIEW_LAYERS
        // Along the way in which the lobe is drawn out what it mirrors is the same much further off.
        const float narrower = own.y / max(float(side.weight >> 8 & 255u) * (1.0 / 255.0), 1e-3), drawn = min(narrower * narrower, 1.0), turn = float((side.lit >> 8 & 255u) + .5) * (3.14159265 / 256.0);
        const float3x3 axes = openFrame(normal);
        const float3 along = axes[0] * cos(turn) + axes[1] * sin(turn);
#endif
        float4 other = 0.0;
        float2 near = 0.0;
        float sum = 0.0, squares = 0.0, errors = 0.0, together = 0.0;
        static const float spread[3] = { .375, .25, .0625 };
        for (int y = -2; y <= 2; ++y)
            for (int x = -2; x <= 2; ++x) {
                const int2 q = int2(p) + int2(x, y) * apart;
                if (any(q < 0) || any(q >= int2(all))) continue;
                const uint j = uint(q.y) * all.x + uint(q.x);
                const Side s = g.sides[j];
                if (s.draw != side.draw) continue;
                const float3 way = placeOf(v, q, s.depth) - at, lean = fromOctahedral(s.normal, 16) - normal;
                const float turned = dot(lean, lean), off = length(way) * nearest;
                const Kept k = from[j];
#ifdef VIEW_LAYERS
                const float leansAlong = dot(lean, along), offAlong = dot(way, along) * nearest;
                const float elsewhere = (4.0 * max(turned - leansAlong * leansAlong, 0.0) + max(off * off - offAlong * offAlong, 0.0) + (4.0 * leansAlong * leansAlong + offAlong * offAlong) * drawn) / (lobe * lobe);
#else
                const float elsewhere = (4.0 * turned + off * off) / (lobe * lobe);
#endif
                const float d = unpackHalf2(k.other.y).y - grey, unlike = min(elsewhere, max(d * d / unsure, elsewhere * g.frame->far));
                const float base = spread[abs(x)] * spread[abs(y)] * exp(-abs(dot(way, normal)) / (pixel * (.5 + .5 * float(apart)) + 1e-6) - unlike);
                if (base < 1e-4) continue;
                const float count = unpackHalf2(k.off).y, e = unpackHalf2(k.off).x, w = base * count;
                other += fromHalves(k.other) * w, near += unpackHalf2(k.near) * w;
                errors += e * e * w * w, together += e * e * w, sum += w, squares += w * w / max(count, 1e-3);
            }
        if (sum > 0.0) o.other = halves(other / sum), o.near = packHalf2(near.x / sum, near.y / sum), o.off = packHalf2(sqrt(g.pass < g.frame->patches ? together / sum : errors / (sum * sum)), sum * sum / squares);
    }
    if (g.pass != 4u) (g.kept + (g.pass + 1u & 1u) * all.x * all.y)[here] = o;
    else keep(p, kFirstSurface, float4(fromHalves(o.other).xyz, own.x)), table()->near.Store(int2(p), unpackHalf2(o.near).y);
}
