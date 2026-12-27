//! targets spirv
// What a view's polished surfaces mirror, by rays along their lobes: how much of the light from all round arrives, where the
// eight numbers that the sky's node says of a place (sky/parts.slang's Opens) can't tell, since the lobe is narrower than
// those hold; and what the things that stand in its way send (cpp/render/sky/mirror.h says what goes in and comes out). The
// rays are GGX's visible normals'. What they find open is a share of what the same rays would find were nothing in the way:
// with nothing there the light is the closed form's, exactly.
//
// Two nodes. The first is of a view alone, so that the frames beside it read it too, and makes a record of its places' first surfaces:
//
//   csFirst  each that asks sends a ray or a few, each of 4 x 4 others of one even set. In a further view of an open shutter it asks the first
//            view's record before, and one that finds its light there is done; not where that turns by more than a few lobes from
//            place to place, as on a tube two places wide: between two of those lies another light than either's
//   csShare  and takes its neighbours' too, what each has met as its own lobe sees that
//   csList   Those that this leaves uncertain by as much as is seen are listed: a thin tube, whose neighbours look elsewhere; an
//            edge in what is mirrored
//   csOwn    and send some more, further on in the same even set
//   csJoin   and add what those have heard
//   csTell   What a place has heard, and where it is
//
// The second is of a view that shows the same things, that one or another of the shutter:
//
//   csFind   a place asks each record it is given, this frame's and those of the frames beside it, for what mirrors the same there
//   csOver   five times: a place's mean with those of its surface about it, 1 to 16 places apart
//   csSpread each pixel's surfaces have theirs of the places about them. One that finds none there is listed, and a mirror's
//   csSee    Of those each pixel sends rays of its own, from the same places in it as every other: what it mirrors, a few things of one side
//            each (Piece) by how much of it they are, is as clean as what is seen straight
//   csLight  and each such thing is lit for it
//   csEven   What lights them is evened out among the pixels that mirror the same thing, from pass to pass from further off
//   csBlend  A pixel has its things together,
//   csMix    and as far as its lobe is wide what those about it have
//   csShow   Which is what it shows
//
// The first go by places, one in so many pixels (`grid`): what a lobe wider than a mirror's shows changes little from pixel to pixel.
//
// What a ray meets is lit as the view has it where the node is given that and the view shows the place, and by rays of its own
// elsewhere. A pixel's rays are the same wherever the camera stands still. Each has a moment of the shutter to itself.
#define VIEW_AROUND
#include "scene_types.slang"
#include "common/palladion/even_numbers.slang"
#include "half16.slang"
#define SHADED g.shaded
#include "shade.slang"
#define MATERIAL_OF table()
#define MOVED_OF table()->moved
#include "lit.slang"
#define MET_WORDS words()
#define MET_THINGS g.frame->things
#define MET_TAKES g.frame->takes
#define MET_ROWS table()->rows
#include "view3d/met.slang"
#include "view3d/cells.slang"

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
    uint glints;       // and the light from all round as it is mirrored, as a GlintLight, where that is another: else the AroundLight, which begins as one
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
    uint turn;         // which set of numbers: one after another those that are read together have others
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
    uint sets;         // of a frame of many lamps: a byte a lamp, 1 + whose of `casters` is in its way, or 0; and `stands` has two words a draw
    uint throws;       // a float a draw: so many times what is seen of its own light it lights others; 0: each does as it is seen
    uint grid;         // one place in so many pixels, along and down, has rays, a record and a part in the filter: `pixelOf`
    uint mine;         // rays of its own that a view's surface has which the places say nothing of: a mirror's, an edge's; 8 at most
    uint probes;       // of each of a mirror's, for what it meets: probesOf
    uint evens;        // passes of csEven
    float same;        // csEven takes for the same what differs by no more than so much of itself,
    float leans;       // and for near what mirrors another way by no more than this
    uint begins;       // a float a draw: view3d::draw_starts; 0: a pixel says it everywhere
    uint tires;        // from this step on what things mirror of one another is followed by chance, as much of it as they mirror; 0: always
    uint pools;        // the first passes of csEven, in which how much one may be off by is that of all about it: few rays that all have missed what
                       // is bright don't say that there is such a thing
    uint often;        // how often each thing that those meet is lit
    uint pieces;       // room for the things
    uint mixes;        // passes of csMix
    float narrow, wide, widePlain;  // from the first width of a lobe on what the places say comes in, at the second it is all there is; a metal's, and what is none's
    float little;      // what mirrors less than this share of an even light asks nothing, and from two and a half times that on in full
    float widely;      // as `leans`, for what a thing sends that is no mirror itself
    float blends;      // csMix takes a neighbour that mirrors another way by so much of the lobe
    uint deep;         // how often what comes to a thing met is followed among what stands about it
    uint open;         // what all of the sky and the fill reaches asks nothing: nothing stands in the way of any of its lobe
    float slides;      // where what is mirrored slides from one pixel to the next by more than so many times the lobe's width, as
                       // about the foot of a ball, no place stands for the pixels about it: they have rays of their own
    uint cells;        // room of the light that is kept for what places' rays meet (cells.slang)
    float cellStep;    // a cell is as large as the ray's lobe is wide there, times that
    uint keeps;        // ways and points of lamps by which a cell is lit
    float asks;        // csFirst takes the light of table()->of[0], another view's record of this moment's frame, where what that mirrors turns by no
                       // more than so many times the lobe from one of its places to the next; 0: there is none
    float cellLeast;   // and no smaller than so many times what places lie apart where they are seen
    uint pad0, pad1;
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
    ManyShares many;     // the same of a frame of many lamps
    Record* record;      // what csTell writes
    DescriptorHandle<WTexture2D<float>> near;
    Record* of[6];       // what csFind reads: this view's own, where it has one, and the frame's and its neighbours'
    // What a package's shaders make of the surfaces that wear one, as Lit has it; with VIEW_MATERIALS.
    uint4* materialRest;
    DescriptorHandle<Texture2D<uint4>> materialFirst;
    uint materialRoom;
    uint roundSize;      // LitRound's size and knots
    uint4* knots;
    uint* moved;         // where the view's hits were moved to (moved_place.slang), or null
    uint* marks;         // Cells
    CellLight* cells;
    CellStop* stops;
    CellLight* lit[4];   // the cells of the records of this moment's frame, which this node reads; where nothing moves, of those of other
                         // moments that are the same
    uint64_t* rows;      // where the values are that copies have of their own look (met.slang)
};
struct Mirror {
    MirrorFrame* frame;
    Shaded* shaded;
    uint* own;           // the list's dispatch, and the counts below; then the surfaces, two words each: the pixel, and which of
                         // its surfaces with, from the 8th bit on, the how manieth time it is, and from the 16th on of how many
    Ray* rays;           // by pixel, `first` each
    Ray* more;           // of the list, `own` each; in a view instead `pieces` Pieces, twice as many Says, and for each
                         // surface in the list an Apart and twice what it shows, two words of halves
    uint64_t table;      // MirrorTable
    Kept* kept;          // by pixel, and again: csOver reads one of the two and writes the other
    Side* sides;         // by pixel
    uint* tiles;         // a dispatch of those that ask, and from kTilesHead on which they are
    uint pass;           // csOver's, csEven's and csMix's
};
// What a pixel's first surface has heard, a mean over its lobe and how sure it is.
struct Kept {
    uint2 other;    // halves: what things send, and how much more or less than its share of the sky comes past them; and all of the light, grey
    uint off, near; // halves: what the grey may be off by, and how many rays it is worth; one over how far off things stand, and
                    // the same by how much light they send
    uint open;      // a half: how much of the sky comes past them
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
    uint lit;       // halves: what of a light of one from all sides the lobe gives, grey, and its other light, about: what the noise of the mirrored part is seen beside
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
// And a surface of a view that has rays of its own.
struct Apart {
    float depth;
    uint normal;  // octahedral, 16 bits an axis
    uint draw;    // 1 more than its number
    float width;  // the lobe's
    uint first;   // of its Pieces; and from the 28th bit on how many
    uint open;    // halves: how much of the sky comes past those; and one over how far off they stand
};
// A thing that it mirrors, one side of it.
struct Piece {
    uint of;      // which of the list mirrors it
    uint what;    // whose it is (met.slang's nameOf)
    uint normal;  // 8 bits an axis, and from the 16th on a half: one over how long the way is by which it is lit, from here to what it mirrors in turn
    uint ray;     // the pixel's ray, and which of what that has crossed, that stands for it, 4 bits each; 8 bits: how far a neighbour may look elsewhere
                  // and still hear of the same light, over `widely`; from the 16th on a half: its part of all that the pixel mirrors
    uint tint;    // its own colour, a shared exponent's: what lights it changes less from pixel to pixel than a picture on it
};
struct Says {
    uint light;   // what a Piece sends, over its tint
    uint off;     // halves: what the grey of that may be off by, and how many times it was lit
};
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
GlintLight* glints() { return (GlintLight*)(words() + g.frame->glints); }
LobeTableAt lobes() {
    LobeTableAt o = { (uint4*)(sky() + 1) };
    return o;
}

static const uint kOwnHead = 32u;  // words
static const uint kCount = 4u, kRest = 5u, kGiven = 6u, kAsked = 8u, kPieces = 19u, kPiecesGiven = 20u;
static const uint kTilesHead = 8u, kLit = 4u, kThings = 7u;  // words: csLight's dispatch, which csSee counts, and how many things

uint2 size() { return uint2(camera()->width, camera()->height); }
// What is mirrored in a lobe that is not a mirror's changes little from one pixel to the next: a place in the middle of so many pixels
// stands for them, and csSpread has each pixel's own from the places about it.
uint2 places() { return (size() + g.frame->grid - 1u) / g.frame->grid; }
int2 pixelOf(int2 place) { return place * int(g.frame->grid) + int(g.frame->grid / 2u); }
// The camera whose pixels the places are.
SurfaceCamera camerasPlaces() {
    SurfaceCamera v = *camera();
    const float wide = float(g.frame->grid), off = float(g.frame->grid / 2u) + .5 - .5 * wide;
    const float3 by = (v.across + v.down) * off;
    if (v.perspective != 0.0) v.ahead += by;
    else v.origin += by;
    v.across *= wide, v.down *= wide, v.pixel *= wide, v.width = places().x, v.height = places().y;
    return v;
}
// A mirror's own, which shows what it meets as sharp as that is: every pixel of one sends rays for itself.
static const float kAloneWidth = .012;
bool alone(float width) { return g.frame->own != 0u && width < kAloneWidth; }
uint rayAt(uint2 p) { return (p.y * places().x + p.x) * g.frame->first; }

// What a matte surface of `s`'s colour gets from all round, where `round` says what arrives.
float3 evenAt(Round round, Scattering s) {
    const GlintLight c = *(GlintLight*)sky();
    return max(c.overhead.rgb * round.part.x + c.horizon.rgb * round.part.y + c.ground.rgb * round.part.z, 0.0) + filled(sky(), round, s.position, s.normal, s.diffuse);
}

// ---- who asks -----------------------------------------------------------------------------------------------------

// From the first width of a lobe (GGX's alpha) on what the eight numbers say comes in, and at the second it is all there is;
// a metal's; what is none, whose matte light is most of it, ends before, so that a solid as it comes (roughness .5) asks nothing.
// And the share of an even light that is mirrored: under the first it is not seen, from the second on it counts in full.
float widest(float3 f0) { return lerp(g.frame->widePlain, g.frame->wide, saturate(5.0 * max(f0.r, max(f0.g, f0.b)) - .2)); }
float polished(Scattering s, Lobe lobe) {
    const float mirrors = dot(lobe.reflected * lobe.bounces, float3(1)), share = mirrors / max(mirrors + dot(lobe.matte, float3(1)), 1e-6);
    return (1.0 - smoothstep(g.frame->narrow, widest(s.f0), s.width)) * smoothstep(g.frame->little, 2.5 * g.frame->little, share);
}

struct Asking {
    float weight;     // of what the rays say; 0: it asks for nothing
    Scattering s;
    float3 normal;    // as the record has it, by which the view is shaded; `s` has it exactly,
    float nv;         // and what that is to the eye
    Lobe lobe;
    float3 flat;
    Round round;      // what the sky's node says there
    Start begins;     // where the rays do
    bool moves;       // in the shutter
    bool lone;        // a mirror's own: `alone`
    float bare;       // the width of its lobe, which `s` has as wide as what is bent within the pixel is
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
        if (as.emission.w * as.emission.w >= (as.params.x > 0.0 ? g.frame->wide : g.frame->widePlain)) return o;
    }
    Look d;
    bool leans, only;
    float open;
    const LitRound at = { table()->roundRest, table()->part, table()->a, table()->b, table()->roundRoom, table()->roundSize, table()->knots };
    Round round = roundIn(at, int2(p), f, false, 0.0);  // which can't say that nothing stands in a narrow lobe's way
    Scattering s = scatteringOf(camera(), nullptr, f, int2(p), d, leans, open, only);
#ifdef VIEW_MATERIALS
    if (only) return o;
#else
    if (wearsShader(d)) return o;  // what a package's shader makes of it is not known here
#endif
    o.normal = s.normal, o.nv = s.nv;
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
    if (sHeld.coat > 0.0) s = layersOver(s, sHeld).coat, s.f0 *= sHeld.coat, s.f90 *= sHeld.coat, o.normal = s.normal, o.nv = s.nv;
    else s = drawnOut(s, sHeld);
    Lobe lobe = lobeOf(s);
    if (sHeld.coat > 0.0) lobe.matte = matte;
#else
    const Lobe lobe = lobeOf(s);
#endif
    // Of what is bent within the pixel its own gloss counts: a thin wire mirrors its neighbours, however wide its lobe is taken.
    Scattering bare = s;
    bare.width = sBent.width;
#ifdef VIEW_LAYERS
    if (sHeld.coat > 0.0) {
        Layers held = sHeld;
        held.apart = 0.0, bare.width = layersOver(bare, held).coat.width;
    }
#endif
    o.weight = polished(bare, lobe), o.lone = alone(bare.width), o.bare = bare.width;
    if (o.weight <= 0.0) return o;
    if (leans) round.part = leantSky(round.part, f.normal.z, s.normal.z);
    o.s = s, o.lobe = lobe, o.flat = f.flat, o.round = round;
    const uint thing = drawOf(SHADED, f.triangle);
    o.moves = g.frame->moves != 0u && (words()[g.frame->moves + (thing >> 5)] >> (thing & 31u) & 1u) != 0u;
    o.begins = startOf(*camera(), float2(p) + f.place, f, f.normal, g.frame->begins == 0u ? 0.0 : asfloat(words()[g.frame->begins + thing]));
    if (g.frame->open != 0u && round.opens.a.x >= .997 * kAllOpen && round.part.w >= .997) o.weight = 0.0;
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
// A ray's numbers, by its place in one long row in which those that follow one another lie evenly, 2^k of them from a multiple of that
// on. The pixels stand in that row as they do in Morton's order: 2 x 2 of them, 4 x 4 and so on are an even set each, for each choice.
struct Numbers {
    uint i, seed, pair;
    [mutating] float2 next() {
        EvenNumbers of = { i, seed };
        return of.pair(pair++);
    }
};
uint spreadBits(uint v) {
    v = (v | v << 8) & 0x00ff00ffu, v = (v | v << 4) & 0x0f0f0f0fu, v = (v | v << 2) & 0x33333333u;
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
bool standsIn(uint lamp, uint draw) {
    if (g.frame->stands == 0u) return false;
    if (g.frame->sets == 0u) return (words()[g.frame->stands + draw] >> lamp & 1u) != 0u;
    return (words()[g.frame->stands + 2u * draw + (lamp >> 5)] >> (lamp & 31u) & 1u) != 0u;
}
// Of a lamp, by which of the frame's rays its light is asked: 1 + its place in LampShares::part, or of many lamps 1 + its set; 0: it casts none.
uint castsBy(uint lamp) {
    if (g.frame->sets != 0u) return words()[g.frame->sets + (lamp >> 2)] >> (8u * (lamp & 3u)) & 255u;
    const uint place = lampPlace(g.frame->casts[lamp >> 2], lamp);
    return place == 0u ? 0u : 1u + (place - 1u) / 3u;
}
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
                took = min(took + takes(q.CandidateInstanceID() + q.CandidateGeometryIndex(), q.CandidatePrimitiveIndex(), q.CandidateTriangleBarycentrics(), q.CandidateObjectRayOrigin() + q.CandidateTriangleRayT() * q.CandidateObjectRayDirection(), q.CandidateObjectToWorld3x4(), .01), kTakesAll);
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
float3 skyAlong(GlintLight c, float3 way) { return skyRadiance(way.z, c.overhead.rgb, c.horizon.rgb, c.ground.rgb); }
// The light from all round as it is mirrored, which another record than the matte parts' holds where it is another light.
bool mirrorsAnother() { return g.frame->glints != g.frame->lit + sizeof(SurfaceCamera) / 4u + g.frame->lamps * (sizeof(Lamp) / 4u); }
GlintLight glinting() {
    GlintLight c = *glints();
    if (!mirrorsAnother()) c.picture.color = 0.0;
    return c;
}
// What of its sky one of `rays` ways brings that share a lobe of this width.
float3 skyAlong(GlintLight c, float3 way, float width, float rays) {
    return c.picture.color.w > 0.0 ? pictureAlong(c.picture, alongRay(way, width, rays)) : skyAlong(c, way);
}
static const float kHeard = 16.0;  // rays, its own and its neighbours', by which a surface has heard
// What surfaces send on, as the build has measured it, at a place about which nothing is known: `facing` on a surface of that
// normal, `from` what comes along a way.
void sentOn(float3 at, float3 normal, float3 way, out float3 facing, out float3 from) {
    facing = 0.0, from = 0.0;
    if (sky()->overhead.w > 0.0) sentBack(sky(), at, normal, normal, way, 0.0, 1.0, 1.0, facing, from);
}

// How much of a thing's own light a surface shows in its lobe of this width: a polished one as the camera sees it, and one as
// rough as .4 as it lights matte things.
float thrown(uint draw, float width) {
    if (g.frame->throws == 0u) return 1.0;
    const float t = saturate((sqrt(width) - .1) / .3);
    return lerp(1.0, asfloat(words()[g.frame->throws + draw]), t * t * (3.0 - 2.0 * t));
}

// A mirror shows what it meets as sharp as that is, with no neighbour to share its rays with: so what lights that thing is asked for by
// as many rays as it takes to be clean, up to this many, and by one where a place shares with those about it or little of it is seen:
// `first`, what the surface mirrors of it.
static const uint kProbes = 4u;
uint probesOf(bool lone, float first) { return lone ? uint(1.5 + float(g.frame->probes - 1u) * saturate(4.0 * first)) : 1u; }
// The `k`th of the numbers that lie evenly for one ray.
Numbers probe(Numbers u, uint k) {
    Numbers o = { u.i * kProbes + k, u.seed, u.pair };
    return o;
}
// lampOpen by `probes` rays.
float lampOpens(uint probes, Lamp l, uint lamp, uint part, Met m, Scattering s, float matte, inout Numbers u, uint moment) {
    float open = 0.0;
    uint n = 0u;
    do {
        Numbers one = u;
        if (probes > 1u) one = probe(u, n);
        open += lampOpen(l, lamp, part, m, s, matte, one, moment);
        if (probes == 1u) u = one;
    } while (++n < probes);
    if (probes != 1u) u.pair += 5u;
    return open / float(n);
}

// What the lamps send on by a matte thing, of one of them, drawn by how much it would give.
float3 lampsBy(Met m, uint draw, uint moment, inout Numbers u) {
    const uint2 mine = g.frame->lights != 0u ? lampsThatLight(words() + g.frame->lights, draw) : uint2(~0u);
    const Lobe lobe = lobeOf(m.s);
    const float of = u.next().x;
    float sum = 0.0;
    uint which = ~0u;
    float3 kept = 0.0;
    for (uint k = 0u; k < g.frame->lamps; ++k) {
        if (!hasLamp(mine, k)) continue;
        const LampLight one = lampLight<kLitLamps>(m.s, lobe, lamps()[k]);
        if (one.cosine <= 0.0) continue;
        const float3 all = one.diffusePart();
        const float weighs = dot(all, float3(1));
        if (weighs <= 0.0) continue;
        sum += weighs;
        if (frac(of + float(k) * .618034) * sum < weighs) which = k, kept = all / weighs;
    }
    if (which == ~0u) return 0.0;
    const uint cast = castsBy(which);
    return kept * sum * (cast == 0u ? 1.0 : lampOpen(lamps()[which], which, cast - 1u, m, m.s, 1.0, u, moment));
}
// What comes to a matte place along one of its ways, by its numbers `a`, which `step` others came before.
float3 lightsAbout(Met m, float2 a, uint step, uint moment, inout Numbers u, out float open) {
    const GlintLight c = *(GlintLight*)sky();
    const float r = sqrt(a.x), turn = 6.28318531 * a.y;
    const float3 to = above(normalize(mul(float3(r * cos(turn), r * sin(turn), sqrt(max(1.0 - a.x, 1e-6))), openFrame(m.s.normal))), m.flat);
    Hit met = hitOf(m.from, to, moment, .3);
    float3 facing, unused;
    sentOn(m.s.position, m.s.normal, to, facing, unused);
    facing += c.fill.rgb, open = met.through;
    // What stands near is lit by what comes in past it, on another of its ways: out of a gap by one or two, out of a drawer
    // by many, each time less and more of the things' own colour.
    float past = met.fill * min(met.far / g.frame->reach, 1.0);
    float3 comes = skyAlong(c, to) * met.through + facing * past, sends = met.before, at = m.from, along = to;
    for (uint k = step; k < 4u && met.far < g.frame->reach; ++k) {
        const Met next = metAt(met, at, along, met.far * .3);
        const float3 of = min(next.s.diffuse + next.s.f0, 1.0);
        const float left = 1.0 - past;
        if (k >= g.frame->deep) {  // no further: it sends what things there do
            comes += sends * left * (next.s.emitted * thrown(met.draw, 1.0) + of * facing);
            break;
        }
        const float stays = left * max(of.r, max(of.g, of.b));
        // Of itself, and by its lamps: what is measured says that of what stands further off alone.
        if (left > 0.0) comes += sends * left * (next.s.emitted * thrown(met.draw, 1.0) + lampsBy(next, met.draw, moment, u));
        if (u.next().x >= stays) break;
        sends *= of * (left / stays);
        const float2 b = u.next();
        const float s = sqrt(b.x), angle = 6.28318531 * b.y;
        at = next.from, along = above(normalize(mul(float3(s * cos(angle), s * sin(angle), sqrt(max(1.0 - b.x, 1e-6))), openFrame(next.s.normal))), next.flat);
        met = hitOf(at, along, moment, .3);
        past = met.fill * min(met.far / g.frame->reach, 1.0);
        comes += sends * (skyAlong(c, along) * met.through + facing * past);
    }
    return comes;
}

// What a ray that `h` ends brings, of which the asking surface mirrors `share`, with what that thing mirrors followed for as long
// as the things it meets are polished and what comes by them would be seen, no more than `steps` of them. After the last a lobe
// finds the sky where that is open, and of a fill what the nearness of things leaves.
// `width`: the lobe's that the way was taken from.
// A thing met with what lies over it, whose glosses are its own, which may be drawn out one way, and a coat's.
struct Worn {
    Scattering even;  // its own, of the mean of the two widths: what stands for a gloss drawn out under the light from all round
    Lobe lobe;        // of all of it: the fibres as if they sent it on evenly, and the two glosses as one
    float shines;     // how much of what it mirrors is followed by rays
#ifdef VIEW_LAYERS
    Over over;
    float byCoat;     // how often the coat's gloss is followed in its own one's stead,
    float3 own, its;  // and what each counts then
#endif
    // As a lamp is seen in it by one way of all that a lobe takes: by `more` wider, its square. The thing's own part is `dull`.
    [mutating] void widen(inout Scattering dull, float more) {
        dull.width = min(sqrt(dull.width * dull.width + more), 1.0);
#ifdef VIEW_LAYERS
        if (dull.widthAlong > 0.0) dull.widthAlong = min(sqrt(dull.widthAlong * dull.widthAlong + more), 1.0);
        over.coat.width = min(sqrt(over.coat.width * over.coat.width + more), 1.0);
        shapeLobe(over.coatLobe, over.coat, lobes());
#endif
    }
    // Of a lamp's light on `dull`, `one`: how much comes from under what lies over it, and what that sends itself. `fibres`: theirs too.
    float under(LampLight one, Scattering dull, Lamp lamp, bool fibres, out float3 above) {
        above = 0.0;
#ifdef VIEW_LAYERS
        Over o = over;
        if (!fibres) o.fibres.reflected = 0.0;
        above = layersLight<kLitLamps>(o, dull, lamp, pointOn());
        return one.cosine > 0.0 ? over.under : 0.0;
#else
        return one.cosine > 0.0 ? 1.0 : 0.0;
#endif
    }
    // What its glosses mirror of a whole sky, where no ray follows them. `wider`: the lobe of `dull`.
    float3 sky(GlintLight seen, Scattering dull, Lobe wider) {
        float3 light = skyMirrored(seen, dull, wider);
#ifdef VIEW_LAYERS
        light *= over.under;
        if (over.coated > 0.0) light += skyMirrored(seen, over.coat, over.coatLobe) * (over.coated * over.between);
#endif
        return light;
    }
    // Which gloss the next ray follows, and what it counts.
    Scattering gloss(Scattering s, inout Numbers u, out float3 counts) {
        counts = lobe.bounces;
#ifdef VIEW_LAYERS
        const bool coat = byCoat > 0.0 && u.next().x < byCoat;
        counts = coat ? its : own;
        if (coat) return over.coat;
#endif
        return s;
    }
};
Worn wornOf(inout Met m) {
    Worn o = (Worn)0;
    o.even = m.s;
#ifdef VIEW_LAYERS
    o.over = layersOver(m.s, m.over);
    m.s = drawnOut(m.s, m.over), m.s.emitted *= o.over.under;
    if (m.s.widthAlong > 0.0) o.even.width = sqrt(m.s.widthAlong * m.s.width);
#endif
    o.lobe = lobeOf(o.even);
    shapeLobe(o.lobe, o.even, lobes());
#ifdef VIEW_LAYERS
    o.lobe.matte = o.lobe.matte * o.over.under + o.over.fibres.reflected, o.lobe.reflected *= o.over.under;
#endif
    o.shines = polished(m.s, o.lobe);
#ifdef VIEW_LAYERS
    const float3 bounces = o.lobe.bounces, coating = o.over.coatLobe.reflected * o.over.coatLobe.bounces * (o.over.coated * o.over.between);
    const float mine = dot(o.lobe.reflected * bounces, float3(1)), coats = dot(coating, float3(1));
    o.byCoat = coats > 0.0 ? coats / (coats + mine) : 0.0;
    o.own = bounces * o.over.under / max(1.0 - o.byCoat, 1e-6), o.its = o.byCoat > 0.0 ? o.over.coatLobe.bounces * (o.over.coated * o.over.between / o.byCoat) : 0.0;
    if (o.byCoat > 0.0) {
        Lobe its = o.over.coatLobe;
        its.matte = o.lobe.matte;
        o.shines = max(o.shines, polished(o.over.coat, its));
    }
    o.lobe.reflected = (o.lobe.reflected * bounces + coating) / max(bounces, 1e-6);
#endif
    return o;
}
struct Stop {  // a thing met, for what it mirrors
    Met m;
    Worn worn;
    float3 round;     // so much of what it sends counts
    float mirrors;    // how often what it mirrors was asked for, and not the matte part
    float wide;       // the square of what its glosses are wider by, as what comes next is seen in them
};
// What a neighbour needs to know of the light that a thing sends, to take it for its own.
struct Lights {
    float3 tint;  // the thing's own colour
    float leans;  // MirrorFrame's, or up to `widely` for what is no mirror
    float past;   // how far off what the thing mirrors in turn stands; 0 for what is matte, whose light lies on it
    bool sure;    // all of it is known where the view shows it, and none by chance
};
float3 sentBy(Hit h, float3 from, float3 way, float width, bool lone, float3 share, uint moment, inout Numbers u, out Lights says) {
    says.tint = 1.0, says.leans = g.frame->widely, says.past = 0.0, says.sure = true;
    float clear = 0.0;  // how much of a mirror the thing is
    const GlintLight c = *(GlintLight*)sky(), seen = glinting();
    float3 light = 0.0, part = h.before;
    const float first = max(share.r, max(share.g, share.b));
    // What a mirror shows of a duller thing is asked for by several ways, each from that thing on.
    uint forks = 1u;
    Stop fork = (Stop)0;
    Numbers after = u;
    float3 lit = 0.0, before = 0.0, most = 0.0;  // before the first of them, before the present one, and by the one that brought the most
    for (uint n = 0u; n < forks; ++n) {
        for (uint step = 1u;; ++step) {
            Stop o = fork;
            if (n == 0u || step != 1u) {
                Met m = metAt(h, from, way, h.far * width);
                if (n == 0u && step == 1u) says.tint = max(m.shown ? m.colour : m.s.diffuse + m.s.f0, .02);
                Worn worn = wornOf(m);
                const Lobe lobe = worn.lobe;
                if (n == 0u && step == 1u) {
                    const float glint = dot(lobe.reflected * lobe.bounces, float3(1));
                    clear = glint / max(glint + dot(lobe.matte, float3(1)), 1e-9) * (1.0 - smoothstep(.02, .15, m.s.width));
                    says.leans = lerp(g.frame->widely, g.frame->leans, clear);
                }
                light += part * m.s.emitted * thrown(h.draw, width);
                Surface shown;
                int2 p;
                const bool inView = (table()->has & 4u) != 0u && shownAt(m, shown, p);
                // What a lamp gives is met on one way of all that the lobe before takes: it is as wide as the two lobes are together, and as
                // the thing's normal turns over what that lobe covers of it, so that a small bright one is not left to a few rays.
                Scattering dull = m.s;
                const float by = forks > 1u ? 2.0 : 1.0;  // the few that are asked for from a thing on lie wide apart
                const float turns = 2.0 * h.far * width * m.bent * g.frame->bent * by;
                const float more = g.frame->dulls * by * width * width + turns * turns;
                const Worn bare = worn;
                worn.widen(dull, more);
                Lobe wider = lobeOf(dull);
                shapeLobe(wider, dull, lobes());
                // Its lamps: as they arrive in the view; else one of them, drawn by how much it gives, is asked by a ray, or each by several.
                const float2 of = u.next();
                float3 kept = 0.0;
                float sum = 0.0;
                uint which = ~0u;
                ManyKnown known = {};
                const bool many = g.frame->sets != 0u;
                if (many && inView && shown.lit) known = manyAt(table()->many, *camera(), p, shown, m.s.position);
                const uint2 mine = g.frame->lights != 0u ? lampsThatLight(words() + g.frame->lights, h.draw) : uint2(~0u);
                const uint count = g.frame->lamps, probes = forks > 1u || step > 2u ? 1u : probesOf(lone, first);
                const bool sharp = probes > 1u;
                for (uint k = 0; k <= count; ++k) {
                    uint asked = k;
                    float3 gives;
                    if (k == count) {
                        if (which == ~0u) break;
                        asked = which, gives = kept * sum;
                    } else {
                        if (!hasLamp(mine, k)) continue;
                        const LampLight one = lampLight<kLitLamps>(dull, wider, lamps()[k]);
                        float3 above;
                        const float under = worn.under(one, dull, lamps()[k], true, above);
                        const float3 all = one.total() * under + above;
                        const float weighs = dot(all, float3(1));
                        if (weighs <= 0.0) continue;
                        const uint cast = castsBy(k);
                        if (cast != 0u && inView && many) {
                            const float2 share = !shown.lit ? float2(1.0) : hasLamp(known.lamps, k) ? known.share(k) : float2(0.0);
                            light += part * ((one.diffusePart() * share.x + one.mirroredPart() * share.y) * under + above * share.y);
                            continue;
                        }
                        if (cast == 0u || inView) {
                            light += part * all * (cast != 0u && shown.lit ? lampArrives(table()->shares.part[cast - 1u], table()->shares.room, lampPlace(g.frame->casts[k >> 2], k), p, shown) : 1.0);
                            continue;
                        }
                        if (!sharp) {
                            sum += weighs;
                            if (frac(of.x + float(k) * .618034) * sum < weighs) which = k, kept = all / weighs;
                            continue;
                        }
                        gives = all;
                    }
                    says.sure = false;
                    light += part * gives * lampOpens(sharp ? max(probes * 8u / max(count, 8u), 1u) : 1u, lamps()[asked], asked, castsBy(asked) - 1u, m, dull, dot(wider.matte, float3(1.0 / 3.14159265)), u, moment);
                }
                const float3 round = part * (1.0 - m.shut);
                const float2 a = u.next();
                const float shines = worn.shines;
                // What is not in the view gets its light from all round by one ray: a matte way or a mirrored one, as the two count.
                float mirrors = 1.0;
                if (inView) {
                    const LitRound at = { table()->roundRest, table()->part, table()->a, table()->b, table()->roundRoom, table()->roundSize, table()->knots };
                    Round about = roundIn(at, p, shown, false, 0.0);
                    about.part = leantSky(about.part, shown.normal.z, m.s.normal.z);
                    if (shines <= 0.0) {
                        light += round * allRound(sky(), mirrorsAnother(), glints(), worn.even, lobe, about, 0.0);
                        break;
                    }
                    light += round * lobe.matte * evenAt(about, m.s);
                } else {
                    says.sure = false;
                    const float matte = dot(lobe.matte, float3(1)), glint = dot(lobe.reflected * lobe.bounces, float3(1));
                    mirrors = sharp || matte <= 1e-4 * glint ? 1.0 : clamp(glint / max(matte + glint, 1e-9), .1, shines > 0.0 ? 1.0 : .9);
                    const uint ways = sharp ? matte <= 1e-4 * glint ? 0u : (probes + 1u) / 2u : u.next().x >= mirrors ? 1u : 0u;
                    float3 comes = 0.0;
                    for (uint i = 0u; i < ways; ++i) {
                        Numbers one = u;
                        float2 b = a;
                        if (sharp) one = probe(u, i), b = one.next();
                        float open;
                        comes += lightsAbout(m, b, step, moment, one, open);
                        if (!sharp) u = one;
                    }
                    if (ways != 0u) light += round * lobe.matte * comes / (float(ways) * (sharp ? 1.0 : 1.0 - mirrors));
                    if (ways != 0u && !sharp) break;
                    if (sharp) {
                        u.pair += 8u;
                        // As many as the thing's own lobe is wide, and as that is of what it sends.
                        if (step == 1u) forks = 1u + uint(float(probes / 2u) * smoothstep(.005, .03, m.s.width) * saturate(4.0 * glint / max(matte + glint, 1e-9)) + .5);
                    }
                }
                o.m = m, o.worn = bare, o.round = round, o.mirrors = mirrors, o.wide = more;
                if (step == 1u && forks > 1u) o.round /= float(forks), fork = o, after = u, lit = before = light;
            }
            if (step == 1u && forks > 1u) u = probe(after, n);
            float3 to;
            float density;
            float3 counts;
            const Scattering gloss = o.worn.gloss(o.m.s, u, counts);
            says.sure = says.sure && alone(gloss.width);
            const float seenBy = min(sqrt(gloss.width * gloss.width + o.wide), 1.0);
            if (!wayOf(mirrorsOf(gloss, o.m.flat), gloss, u.next(), to, share, density)) break;
            share *= counts / o.mirrors;
            const Hit next = hitOf(o.m.from, to, moment, gloss.width);
            if (n == 0u && step == 1u) says.past = clear * min(next.far, 1e6);
            const float3 left = o.round * share * next.before;
            const float on = step < g.frame->steps && next.far < 1e6 ? o.worn.shines * saturate(first * float(forks) * max(left.r, max(left.g, left.b)) / g.frame->least - 1.0) : 0.0;
            light += o.round * share * (skyAlong(seen, to, seenBy, float(forks)) * next.through + seen.fill.rgb * lerp(next.fill, next.through, on));
            if (on < 1.0 && next.far < 1e6) {  // what it meets is lit as things there are, and less the nearer it is
                float3 unused, comes;
                sentOn(o.m.s.position, o.m.s.normal, to, unused, comes);
                light += left * comes * ((1.0 - on) * (1.0 - .75 * (1.0 - next.fill)));
            }
            if (on <= 0.0) break;
            part = left * on;
            if (g.frame->tires != 0u && step >= g.frame->tires) {
                const float3 kept = share * next.before;
                const float stays = clamp(max(kept.r, max(kept.g, kept.b)), .25, 1.0);
                if (u.next().x >= stays) break;
                part /= stays;
            }
            width = seenBy, lone = alone(width), from = o.m.from, way = to, h = next;
        }
        if (dot(light - before, float3(1)) > dot(most, float3(1))) most = light - before;
        before = light;
    }
    // One of several that alone has met something bright would be a dot in the picture: it counts no more than thrice what the others bring.
    if (forks > 2u) light -= max(most - 3.0 / float(forks - 1u) * (light - lit - most), 0.0);
    return light;
}

// ---- by light that is kept --------------------------------------------------------------------------------------------

Cells cells() {
    Cells o;
    o.marks = table()->marks, o.kept = table()->cells, o.stops = table()->stops, o.size = g.frame->cells;
    for (uint k = 0u; k < 4u; ++k) o.before[k] = table()->lit[k];
    return o;
}
static const uint kFirstStops = 2u, kOwnStops = 2u;  // of a ray, that mark cells; what it would meet after them sends what things there do
// As sentBy, of a lobe that shares its rays with others: what a ray meets is lit by what is kept for the cell it lies in. `kReads`: else
// it marks the cells alone, by tickets from `ticket` on, `stops` of them, and goes the same ways. `says.sure`: the first thing's cell is there.
float3 sentFar<let kReads : bool>(Hit h, float3 from, float3 way, float width, float3 share, uint moment, inout Numbers u, uint ticket, uint stops, out Lights says) {
    says.tint = 1.0, says.leans = g.frame->widely, says.past = 0.0, says.sure = true;
    float clear = 0.0;
    const GlintLight seen = glinting();
    float3 light = 0.0, part = h.before;
    const float first = max(share.r, max(share.g, share.b));
    float gone = camera()->perspective != 0.0 ? distance(from, camera()->origin) : 1.0;
    for (uint step = 1u;; ++step) {
        const float wide = h.far * width;
        gone += camera()->perspective != 0.0 ? h.far : 0.0;
        Met m = metAt(h, from, way, wide);
        const Worn bare = wornOf(m);
        const Lobe lobe = bare.lobe;
        light += part * m.s.emitted * thrown(h.draw, width);
        if (kReads && step == 1u) {
            const float glint = dot(lobe.reflected * lobe.bounces, float3(1));
            clear = glint / max(glint + dot(lobe.matte, float3(1)), 1e-9) * (1.0 - smoothstep(.02, .15, m.s.width));
            says.tint = max(m.shown ? m.colour : m.s.diffuse + m.s.f0, .02), says.leans = lerp(g.frame->widely, g.frame->leans, clear);
        }
        Scattering dull = m.s;
        const float turns = 2.0 * h.far * width * m.bent * g.frame->bent;
        const float more = g.frame->dulls * width * width + turns * turns;
        Worn worn = bare;
        worn.widen(dull, more);
        const float2 by = u.next();
        const float shines = bare.shines;
        const float3 round = part * (1.0 - m.shut), mirrors = lobe.reflected * lobe.bounces;
        Surface shown;
        int2 p;
        const bool inView = (table()->has & 4u) != 0u && shownAt(m, shown, p);
        if (!inView) {
            const CellAt at = cellAt(g.frame->cells, nameOf(h.draw, h.instance), m.flat, m.s.position, max(wide * g.frame->cellStep, g.frame->cellLeast * camera()->pixel * gone * float(g.frame->grid)), by);
            if (!kReads) {
                if (step <= stops && any(lobe.matte + mirrors > 0.0)) {
                    CellStop s;
                    s.at = m.s.position, s.normal = octahedral(m.s.normal, 16), s.flat = octahedral(m.flat, 16), s.draw = h.draw;
                    cells().mark(at, ticket + step - 1u, s);
                }
            } else {
                CellLight l;
                if (!cells().read(at, l)) {  // others hold its places: it sends what things there do
                    float3 unused, comes;
                    sentOn(from, way, way, unused, comes);
                    light += part * comes, says.sure = says.sure && step != 1u;
                    break;
                }
                const float3 gets = fromSharedExponent(l.light);
                const float open = unpackHalf2(l.around).x, about = unpackHalf2(l.around).y;
                const uint arrives = l.lamps;
                light += round * lobe.matte * gets;
                // What it mirrors of the lamps.
                Lobe wider = lobeOf(dull);
                shapeLobe(wider, dull, lobes());
                const uint2 mine = g.frame->lights != 0u ? lampsThatLight(words() + g.frame->lights, h.draw) : uint2(~0u);
                for (uint k = 0u; k < g.frame->lamps; ++k) {
                    if (!hasLamp(mine, k)) continue;
                    const LampLight one = lampLight<kLitLamps>(dull, wider, lamps()[k]);
                    float3 above;  // but for the fibres, which send it as what is matte does
                    const float under = worn.under(one, dull, lamps()[k], false, above);
                    light += part * (one.mirroredPart() * under + above) * (k < 8u ? float(arrives >> 4u * k & 15u) / 15.0 : 1.0 - about);
                }
                // And of all round, where no ray follows that.
                if (shines < 1.0) light += round * (1.0 - shines) * lerp(mirrors * gets * about, worn.sky(seen, dull, wider), open);
            }
        } else if (kReads) {
            Lobe wider = lobeOf(dull);
            shapeLobe(wider, dull, lobes());
            ManyKnown known = {};
            const bool many = g.frame->sets != 0u;
            if (many && shown.lit) known = manyAt(table()->many, *camera(), p, shown, m.s.position);
            const uint2 mine = g.frame->lights != 0u ? lampsThatLight(words() + g.frame->lights, h.draw) : uint2(~0u);
            for (uint k = 0u; k < g.frame->lamps; ++k) {
                if (!hasLamp(mine, k)) continue;
                const LampLight one = lampLight<kLitLamps>(dull, wider, lamps()[k]);
                float3 above;
                const float under = worn.under(one, dull, lamps()[k], true, above);
                const uint cast = castsBy(k);
                if (cast != 0u && many) {
                    const float2 its = !shown.lit ? float2(1.0) : hasLamp(known.lamps, k) ? known.share(k) : float2(0.0);
                    light += part * ((one.diffusePart() * its.x + one.mirroredPart() * its.y) * under + above * its.y);
                } else
                    light += part * (one.total() * under + above) * (cast != 0u && shown.lit ? lampArrives(table()->shares.part[cast - 1u], table()->shares.room, lampPlace(g.frame->casts[k >> 2], k), p, shown) : 1.0);
            }
            const LitRound at = { table()->roundRest, table()->part, table()->a, table()->b, table()->roundRoom, table()->roundSize, table()->knots };
            Round about = roundIn(at, p, shown, false, 0.0);
            about.part = leantSky(about.part, shown.normal.z, m.s.normal.z);
            light += round * (shines <= 0.0 ? allRound(sky(), mirrorsAnother(), glints(), bare.even, lobe, about, 0.0) : lobe.matte * evenAt(about, m.s));
        }
        if (shines <= 0.0) break;
        float3 to;
        float density;
        float3 counts;
        const Scattering gloss = bare.gloss(m.s, u, counts);
        const float seenBy = min(sqrt(gloss.width * gloss.width + more), 1.0);
        if (!wayOf(mirrorsOf(gloss, m.flat), gloss, u.next(), to, share, density)) break;
        share *= counts * (inView ? 1.0 : shines);
        const Hit next = hitOf(m.from, to, moment, gloss.width);
        if (step == 1u) says.past = clear * min(next.far, 1e6);
        const float3 left = round * share * next.before;
        const float on = step < min(g.frame->steps, stops) && next.far < 1e6 ? saturate(first * max(left.r, max(left.g, left.b)) / g.frame->least - 1.0) * (inView ? shines : 1.0) : 0.0;
        if (kReads) {
            light += round * share * (skyAlong(seen, to, seenBy, 1.0) * next.through + seen.fill.rgb * lerp(next.fill, next.through, on));
            if (on < 1.0 && next.far < 1e6) {
                float3 unused, comes;
                sentOn(m.s.position, m.s.normal, to, unused, comes);
                light += left * comes * ((1.0 - on) * (1.0 - .75 * (1.0 - next.fill)));
            }
        }
        if (on <= 0.0) break;
        part = left * on;
        if (g.frame->tires != 0u && step >= g.frame->tires) {
            const float3 kept = share * next.before;
            const float stays = clamp(max(kept.r, max(kept.g, kept.b)), .25, 1.0);
            if (u.next().x >= stays) break;
            part /= stays;
        }
        width = seenBy, from = m.from, way = to, h = next;
    }
    return light;
}

[shader("compute")]
[numthreads(64, 1, 1)]
void csCells(uint3 id : SV_DispatchThreadID) { cells().list(id.x); }
[shader("compute")]
[numthreads(64, 1, 1)]
void csKeep(uint3 id : SV_DispatchThreadID) {
    const Cells all = cells();
    if (id.x >= all.marks[kCellsCount]) return;
    const uint place = all.marks[kCellsHead + all.size + id.x];
    const CellStop s = all.marked(place);
    Met m = (Met)0;
    const float3 normal = fromOctahedral(s.normal, 16);
    m.flat = fromOctahedral(s.flat, 16);
    m.s = metalRough(float3(1.0), 0.0, 1.0, 0.0, s.at, normal, normal);
    m.s.f0 = 0.0, m.s.f90 = 0.0;
    const float3 large = abs(s.at);
    m.from = s.at + m.flat * (8.0 / 8388608.0 * max(large.x, max(large.y, large.z)) + 1e-5);
    Lobe lobe = lobeOf(m.s);
    const uint2 mine = g.frame->lights != 0u ? lampsThatLight(words() + g.frame->lights, s.draw) : uint2(~0u);
    const uint keeps = g.frame->keeps;
    const bool each = g.frame->lamps <= 4u;
    float3 byLamps = 0.0, comes = 0.0;
    float open = 0.0, came[8], tried[8];
    for (uint k = 0u; k < 8u; ++k) came[k] = tried[k] = 0.0;
    for (uint j = 0u; j < keeps; ++j) {
        Numbers u = { (s.check >> 8) * keeps + j, seedOf(g.frame->set, 64u), 0u };
        const uint moment = momentOf(s.check + j);
        const float of = u.next().x;
        float sum = 0.0;
        uint which = ~0u;
        float3 kept = 0.0;
        for (uint k = 0u; k <= g.frame->lamps; ++k) {
            uint asked = k;
            float3 gives;
            if (k == g.frame->lamps) {
                if (which == ~0u) break;
                asked = which, gives = kept * sum;
            } else {
                if (!hasLamp(mine, k)) continue;
                const LampLight one = lampLight<kLitLamps>(m.s, lobe, lamps()[k]);
                if (one.cosine <= 0.0) continue;
                gives = one.diffusePart();
                const float weighs = dot(gives, float3(1));
                if (weighs <= 0.0) continue;
                if (!each && castsBy(k) != 0u) {
                    sum += weighs;
                    if (frac(of + float(k) * .618034) * sum < weighs) which = k, kept = gives / weighs;
                    continue;
                }
            }
            const uint cast = castsBy(asked);
            const float arrives = cast == 0u ? 1.0 : lampOpen(lamps()[asked], asked, cast - 1u, m, m.s, 1.0 / 3.14159265, u, moment);
            byLamps += gives * arrives;
            if (asked < 8u) came[asked] += arrives, tried[asked] += 1.0;
        }
        float way;
        comes += lightsAbout(m, u.next(), 1u, moment, u, way), open += way;
    }
    const float3 light = (byLamps + comes) / float(keeps);
    CellLight o;
    o.check = s.check, o.light = sharedExponent(light), o.around = packHalf2(open / float(keeps), greyOf(comes) / max(greyOf(byLamps + comes), 1e-9)), o.lamps = 0u;
    for (uint k = 0u; k < 8u; ++k) o.lamps |= uint((tried[k] > 0.0 ? came[k] / tried[k] : 1.0 - unpackHalf2(o.around).y) * 15.0 + .5) << 4u * k;
    all.kept[place] = o;
}

// ---- a surface's own ------------------------------------------------------------------------------------------------

struct Heard {
    float3 other, whole; // what things send less what they keep out; and what a light of one from all sides would give
    float3 sky, open;    // the sky along the same ways, whole, and how much of it came through
    float weight, squares, light, lights;  // of the rays, for how sure it is: sums of weights, their squares, light and its square
    float close;        // one over how far off things stand, about
    float sends, sendsClose;  // what they send, and the same by how close each is
};
// A ray that went `way` and met something `far` off, on which so much of the sky and the fill came through and a thing sent `sent`; `share` is what the surface
// mirrors of it, `weight` how much the ray counts beside the others, which share the lobe's `width` as `rays` in all.
void hear(inout Heard o, GlintLight c, float3 way, float width, float rays, float far, float3 share, float through, float3 sent, float weight) {
    const float3 sees = skyAlong(c, way, width, rays), all = sees + c.fill.rgb, other = sent - all * (1.0 - through), counts = share * weight;
    o.whole += counts, o.other += counts * other, o.sky += counts * sees, o.open += counts * through;
    const float gets = dot(share * (all + other), float3(1.0 / 3.0));
    o.weight += weight, o.squares += weight * weight, o.light += weight * gets, o.lights += weight * gets * gets;
    const float sends = weight * dot(share * sent, float3(1.0 / 3.0)), close = 1.0 / max(far, 1e-3);
    o.sends += sends, o.sendsClose += sends * close, o.close += weight * close;
}
// A way from a place in the pixel, of the surface as it lies there; how thickly such ways lie is said of the pixel's as a whole, for
// those that share them.
bool wayAt(Asking v, Mirrors m, float2 place, float2 u, out float3 way, out float3 share, out float density) {
    if (v.bare >= v.s.width) return wayOf(m, v.s, u, way, share, density);
    Scattering there;
    if (!bentTo(v.s, place, there) && !bentTo(v.s, -place, there)) there = v.s;
    there.width = v.bare;
    if (!wayOf(mirrorsOf(there, v.flat), there, u, way, share, density)) return false;
    float all;
    shareOf(m, v.s, way, all);
    if (all > 0.0) density = all;
    return true;
}
// The `i`th ray of a surface of pixel `p`. It marks the cells of what it meets, by its tickets, `stops` of them; or `kReads` them.
Ray rayFor<let kReads : bool>(Asking v, Mirrors m, uint2 p, uint i, uint ticket, uint stops) {
    Ray o = (Ray)0;
    // The first rays are one row, by pixels; the further ones another, 64 of a pixel's after another.
    const uint turn = spreadBits(p.x) | spreadBits(p.y) << 1, first = g.frame->first;
    const uint at = i < first ? turn * first + i : turn * 64u + i - first;
    Numbers u = { at, seedOf(g.frame->set, 2u * g.frame->turn + (i < first ? 0u : 1u)), 0u };
    const uint moment = v.moves ? g.frame->alone : momentOf(at * 5u + g.frame->turn);
    float3 way, share, sent = 0.0;
    const float2 lobe = u.next(), place = u.next() - .5;
    if (!wayAt(v, m, place, lobe, way, share, o.density)) {
        o.density = 0.0;
        return o;
    }
    const float3 from = v.begins.start(place);
    Hit hit = hitOf(from, way, moment, v.s.width);
#ifdef GLASS
    if (hit.before < 1.0) {  // a see-through thing on the way sends light of its own: one of them all is lit, by how much of it is seen
        Crossed all[kCrossed];
        const Hit last = hit;
        const uint count = crossedOn(table()->scene, g.frame->reach, from, way, moment, v.s.width, ~0u, hit, all);
        float sum = 0.0;
        for (uint k = 0u; k < count; ++k) sum += all[k].gives;
        float pick = u.next().x * sum;
        uint which = 0u;
        while (which + 1u < count && pick >= all[which].gives) pick -= all[which++].gives;
        hit = last;
        crossedOn(table()->scene, g.frame->reach, from, way, moment, v.s.width, which, hit, all);
        hit.before = sum;
    }
#endif
    if (g.frame->steps != 0u && hit.far < 1e6) {
        Lights says;
        sent = sentFar<kReads>(hit, from, way, v.s.width, share, moment, u, ticket, stops, says);
    }
    o.way = octahedral(way, 16), o.far = packHalf2(min(hit.far, 6e4), hit.through);
    o.sent = sharedExponent(sent);
    return o;
}
void keep(uint2 p, uint index, float4 v) {
    if (index == kFirstSurface) table()->light.Store(int2(p), v);
    else table()->rest[index] = packAround(v);
}
float greyOf(Heard h) { return max(dot(h.whole, float3(1.0 / 3.0)), 1e-9); }
float openOf(Heard h) { return saturate(dot(h.open, float3(1)) / max(dot(h.whole, float3(1)), 1e-9)); }
float4 brightOf(Heard h) { return float4((h.other + (1.0 - openOf(h)) * h.sky) / max(h.whole, 1e-9), openOf(h)); }
float4 brightOf(Kept k) { return float4(fromHalves(k.other).xyz, unpackHalf2(k.open).x); }
// The view adds this to the sky in closed form, `closed`. What of that is shut is taken off as that form has it for this very
// surface, and not as a few ways have it, its own or those of others that lean another way: under a roof no more than a little of
// a bright sky left over would show.
float3 otherOf(float4 bright, float3 closed) { return bright.xyz - (1.0 - bright.w) * closed; }
// What the view is shaded by, to the last bit: a sky's picture has another colour a hair beside, and what is told here is only how much more or less comes.
float3 closedSky(Asking v) {
    Lobe lobe = v.lobe;
    Scattering s = v.s;
    s.normal = v.normal, s.nv = v.nv;
    shapeLobe(lobe, s, lobes());
#ifdef VIEW_LAYERS
    if (s.widthAlong > 0.0) {  // the table for that comes last of the light's
        GlintLight* after = (GlintLight*)(uint64_t(sky() + 1) + uint64_t(kLobeTableBytes));
        lobe = drawnLobe(s, (DrawnCell*)(after + (uint64_t(glints()) != uint64_t(sky()) ? 1 : 0)));
    }
#endif
    return skyMirrored(glinting(), s, lobe) / max(withBounces(lobe.reflected, lobe.bounces), 1e-6);
}
uint2 halves(float4 v) { return uint2(packHalf2(v.x, v.y), packHalf2(v.z, v.w)); }
float4 fromHalves(uint2 v) { return float4(unpackHalf2(v.x), unpackHalf2(v.y)); }
Kept keptOf(Heard h, float times) {
    const float mean = h.light / max(h.weight, 1e-9), differs = max(h.lights / max(h.weight, 1e-9) - mean * mean, 0.0);
    const float count = times * h.weight * h.weight / max(h.squares, 1e-9), by = h.weight / greyOf(h);
    Kept o;
    const float4 bright = brightOf(h);
    o.other = halves(float4(bright.xyz, mean * by)), o.open = packHalf2(bright.w, 0.0);
    o.off = packHalf2(sqrt(differs / max(count, 1.0)) * by, count), o.near = packHalf2(h.close / max(h.weight, 1e-9), h.sendsClose / max(h.sends, 1e-9));
    return o;
}
groupshared uint groupRest, groupAsked;
// The passes after the first go over the tiles of 8 x 8 where something asks.
uint2 tileAt(uint3 group, uint3 thread) {
    const uint word = g.tiles[kTilesHead + group.x];
    return uint2(word & 0xffffu, word >> 16) * 8u + thread.xy;
}
void begin(uint2 p) {
    if (all(p == 0u)) g.own[1] = g.own[2] = g.tiles[kLit + 1u] = g.tiles[kLit + 2u] = 1u, g.own[kPiecesGiven] = g.frame->pieces, g.own[kGiven] = g.frame->list, g.own[kGiven + 1u] = g.frame->room, g.tiles[1] = g.tiles[2] = 1u;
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
    s.lit = packHalf2(dot(v.lobe.reflected, float3(1.0 / 3.0)), dot(v.lobe.matte * evenAt(v.round, v.s), float3(1.0 / 3.0)));
#ifdef VIEW_LAYERS
    const float3x3 axes = openFrame(fromOctahedral(s.normal, 16));
    const float turn = atan2(dot(axes[1], v.s.along), dot(axes[0], v.s.along)) * .31830989;
    s.weight = s.weight & 0xffff0000u | uint(ceil(saturate(v.weight) * 255.0)) | uint(max(v.s.widthAlong, v.s.width) * 255.0 + .5) << 8;
    s.lit = s.lit & 0xffff0000u | uint(saturate(dot(v.lobe.reflected, float3(1.0 / 3.0))) * 255.0 + .5) | uint(frac(turn) * 255.99) << 8;
#endif
    return s;
}

[shader("compute")]
[numthreads(8, 8, 1)]
void csFirst(uint3 id : SV_DispatchThreadID, uint3 group : SV_GroupID, uint at : SV_GroupIndex) {
    if (at == 0u) groupAsked = 0u;
    GroupMemoryBarrierWithGroupSync();
    if (all(id.xy == 0u)) begin(id.xy), table()->record->camera = camerasPlaces();
    if (all(id.xy < places())) {
        const uint2 p = id.xy;
        const int2 pixel = pixelOf(int2(p));
        const uint here = p.y * places().x + p.x, to = rayAt(p);
        const Surfaces surfaces = { table()->others, table()->k, table()->s, table()->more };
        g.rays[to].density = -1.0, g.sides[here].draw = 0u, toldBy(table()->record)[here].width = 0.0;
        if (all(pixel < int2(size())) && surfaceCount(surfaces, pixel) != 0u) {
            const Surface f = surfaceAt(surfaces, pixel, 0u);
            const Asking v = askingOf(uint2(pixel), f);
            if (v.weight > 0.0 && !v.lone && !saidBefore(here, f, v)) {
                InterlockedAdd(groupAsked, 1u);
                g.sides[here] = sideOf(f, v);
                const Mirrors m = mirrorsOf(v.s, v.flat);
                for (uint i = 0; i < g.frame->first; ++i)
                    g.rays[to + i] = rayFor<false>(v, m, p, i, (to + i) * kFirstStops, kFirstStops);
            }
        }
    }
    GroupMemoryBarrierWithGroupSync();
    if (at == 0u && groupAsked != 0u) askedIn(group.xy);
}

// Those rays again, with the light of what they meet.
[shader("compute")]
[numthreads(8, 8, 1)]
void csFirstLit(uint3 group : SV_GroupID, uint3 thread : SV_GroupThreadID) {
    const uint2 p = tileAt(group, thread);
    if (any(p >= places()) || g.rays[rayAt(p)].density < 0.0) return;
    const int2 pixel = pixelOf(int2(p));
    const Surfaces surfaces = { table()->others, table()->k, table()->s, table()->more };
    const Asking v = askingOf(uint2(pixel), surfaceAt(surfaces, pixel, 0u));
    const Mirrors m = mirrorsOf(v.s, v.flat);
    for (uint i = 0; i < g.frame->first; ++i) g.rays[rayAt(p) + i] = rayFor<true>(v, m, p, i, (rayAt(p) + i) * kFirstStops, kFirstStops);
}

// Of a ray of a surface at `at`, for the one that `v` is.
void take(inout Heard h, Asking v, Mirrors m, GlintLight c, Ray r, float3 at, float beside) {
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
    hear(h, c, way, v.s.width, kHeard, far, share, through, fromSharedExponent(r.sent), weight);
}

static const float kAside = 4.0;
// What a pixel's first rays and those of the 5 x 5 about it have heard. The outermost count half: these hold every one of the 4 x 4
// by the same weight, so that a flat surface finds the same light from each of its pixels.
Heard gather(uint2 p, Surface f, Asking v, Mirrors m) {
    const Surfaces surfaces = { table()->others, table()->k, table()->s, table()->more };
    const GlintLight c = glinting();
    const float near = 4.0 * float(g.frame->grid) * surfacePixel(camera(), f);
    Heard h = (Heard)0;
    // Where things stand close by, a neighbour a little aside sees past what is in the way here: how close is the harmonic mean of
    // how far the rays about went, and by that a neighbour counts less the further aside it is.
    float close = 0.0, some = 0.0;
    for (int y = -2; y <= 2; ++y)
        for (int x = -2; x <= 2; ++x) {
            const int2 q = int2(p) + int2(x, y);
            if (any(q < 0) || any(q >= int2(places()))) continue;
            const Ray r = g.rays[rayAt(uint2(q))];
            if (r.density > 0.0) close += 1.0 / max(unpackHalf2(r.far).x, 1e-4), some += 1.0;
        }
    close *= kAside / max(some, 1.0);
    for (int y = -2; y <= 2; ++y)
        for (int x = -2; x <= 2; ++x) {
            const int2 q = int2(p) + int2(x, y);
            if (any(q < 0) || any(q >= int2(places()))) continue;
            const uint from = rayAt(uint2(q));
            if (g.rays[from].density < 0.0) continue;
            float3 at = v.s.position;
            if (x != 0 || y != 0) {
                at = surfacePoint(camera(), pixelOf(q), surfaceAt(surfaces, pixelOf(q), 0u));
                if (abs(dot(at - v.s.position, v.flat)) > near) continue;
            }
            const float3 aside = (at - v.s.position) * close;
            const float beside = (abs(x) == 2 ? .5 : 1.0) * (abs(y) == 2 ? .5 : 1.0) / (1.0 + dot(aside, aside));
            for (uint i = 0; i < g.frame->first; ++i) take(h, v, m, c, g.rays[from + i], at, beside);
        }
    return h;
}
[shader("compute")]
[numthreads(8, 8, 1)]
void csShare(uint3 group : SV_GroupID, uint3 thread : SV_GroupThreadID) {
    const uint2 p = tileAt(group, thread);
    if (any(p >= places()) || g.rays[rayAt(p)].density < 0.0) return;
    const Surfaces surfaces = { table()->others, table()->k, table()->s, table()->more };
    const Surface f = surfaceAt(surfaces, pixelOf(int2(p)), 0u);
    const Asking v = askingOf(uint2(pixelOf(int2(p))), f);
    // The even set is surer than as many rays thrown would be.
    g.kept[p.y * places().x + p.x] = keptOf(gather(p, f, v, mirrorsOf(v.s, v.flat)), 4.0);
}

// The surface of a pixel stands in the list `times` times over.
uint list(uint2 p, uint k, uint times) {  // where in it from 1 on, or 0
    uint o;
    InterlockedAdd(g.own[kCount], times, o);
    const uint end = min(o + times, g.frame->list);  // where there is more the frame is drawn again
    if (o >= end) return 0u;
    InterlockedMax(g.own[0], (end * g.frame->own + 63u) / 64u);  // csOwn's: a ray a lane, or the few that ask would wait for the longest of four in turn
    for (uint n = 0; o + n < end; ++n) g.own[kOwnHead + 2u * (o + n)] = p.x | p.y << 16, g.own[kOwnHead + 2u * (o + n) + 1u] = k | n << 8 | (end - o) << 16;
    return o + 1u;
}
// Where a view's pixel stands in its list with its first surface; 0: it doesn't.
uint* listed() { return (uint*)(g.sides + places().x * places().y); }
// What the means of a surface about a pixel are off by, taken together, and are: where all of a pixel's rays have missed what
// is bright it does not know so, but those about it do: of the same side, or a thin one would be taken for the wide one next to it.
// `apart` pixels lie between the ones that are asked.
float2 offAbout(Kept* from, int2 p, Side own, int apart, out float grey, out float near) {
    const int2 all = int2(places());
    const float3 normal = fromOctahedral(own.normal, 16);
    float errors = 0.0, light = 0.0, seen = 0.0, count = 0.0;
    near = 0.0;
    for (int y = -1; y <= 1; ++y)
        for (int x = -1; x <= 1; ++x) {
            const int2 q = clamp(p + int2(x, y) * apart, 0, all - 1);
            const uint j = uint(q.y * all.x + q.x);
            const Side s = g.sides[j];
            const float3 lean = fromOctahedral(s.normal, 16) - normal;
            if (s.draw != own.draw || dot(lean, lean) > .25) continue;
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
    if (any(p >= places())) return;
    const Side side = g.sides[p.y * places().x + p.x];
    if (side.draw == 0u) return;
    float grey, near;
    const float2 off = offAbout(g.kept, int2(p), side, 3, grey, near);
    const float2 lit = litOf(side);
    // How many of 255 codes, about: one is 1 / 107 of the light there at white, less of it in the dark.
    const float codes = 107.0 * sqrt(off.x + off.y) * lit.x * weightOf(side).x * pow(max(grey * lit.x + lit.y, .002), -.5833);
    if (codes >= g.frame->seen) list(uint2(pixelOf(int2(p))), 0u, uint(clamp(codes / max(g.frame->seen, 1e-3) * kRises, 1.0, float(g.frame->times))));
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
    if (!listedAt(id.x / g.frame->own, p, f, time, times)) return;
    const Asking v = askingOf(p, f);
    const uint2 place = g.frame->records != 0u ? p : p / g.frame->grid;
    const uint i = g.frame->first + time * g.frame->own + id.x % g.frame->own;
    rayFor<false>(v, mirrorsOf(v.s, v.flat), place, i, id.x * kOwnStops, kOwnStops);
}
[shader("compute")]
[numthreads(64, 1, 1)]
void csOwnLit(uint3 id : SV_DispatchThreadID) {
    uint2 p;
    Surface f;
    uint time, times;
    if (!listedAt(id.x / g.frame->own, p, f, time, times)) return;
    const Asking v = askingOf(p, f);
    g.more[id.x] = rayFor<true>(v, mirrorsOf(v.s, v.flat), p / g.frame->grid, g.frame->first + time * g.frame->own + id.x % g.frame->own, id.x * kOwnStops, kOwnStops);
}
float3 placeOf(SurfaceCamera v, int2 p, float depth) {
    const float2 at = float2(p) + .5;
    return v.origin + v.ahead * depth + (v.across * at.x + v.down * at.y) * (v.perspective != 0.0 ? depth : 1.0);
}
// What few rays of a pixel have heard, held between what the same side's places about it have, which have shared theirs: a dot is chance.
float4 amidst(uint2 p, Surface f, float4 heard) {
    Kept* from = g.kept + places().x * places().y;
    const SurfaceCamera v = *camera();
    const uint draw = drawOf(SHADED, f.triangle) + 1u;
    const float3 at = surfacePoint(camera(), int2(p), f);
    const float near = 4.0 * float(g.frame->grid) * surfacePixel(camera(), f);
    float4 least = 1e9, most = -1e9;
    for (int y = -2; y <= 2; ++y)
        for (int x = -2; x <= 2; ++x) {
            const int2 q = int2(p / g.frame->grid) + int2(x, y);
            if (any(q < 0) || any(q >= int2(places()))) continue;
            const uint j = uint(q.y) * places().x + uint(q.x);
            const Side s = g.sides[j];
            if (s.draw != draw) continue;
            const float3 lean = fromOctahedral(s.normal, 16) - f.normal;
            if (dot(lean, lean) > .25 || abs(dot(placeOf(v, pixelOf(q), s.depth) - at, f.normal)) > near) continue;
            const float4 has = brightOf(from[j]);
            least = min(least, has), most = max(most, has);
        }
    return all(least <= most) ? clamp(heard, least, most) : heard;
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
    const GlintLight c = glinting();
    Heard h = (Heard)0;
    for (uint i = id.x * g.frame->own; i < (id.x + times) * g.frame->own; ++i) take(h, v, m, c, g.more[i], v.s.position, 1.0);
    if (h.weight <= 0.0) return;
    // What the surface's further rays have heard, with what it shared before as so many of them as that was worth (an even set
    // counts four times): csOver shares both on.
    const uint here = p.y / g.frame->grid * places().x + p.x / g.frame->grid;
    const Kept had = g.kept[here], own = keptOf(h, 4.0);
    const float n = .25 * unpackHalf2(had.off).y, all = 1.0 / (n + h.weight), e = unpackHalf2(had.off).x, its = unpackHalf2(own.off).x;
    Kept o;
    o.other = halves((fromHalves(had.other) * n + fromHalves(own.other) * h.weight) * all);
    o.off = packHalf2(sqrt(n * n * e * e + its * its * h.weight * h.weight) * all, 4.0 * (n + h.weight));
    o.near = n > 0.0 ? had.near : own.near;
    o.open = packHalf2((unpackHalf2(had.open).x * n + unpackHalf2(own.open).x * h.weight) * all, 0.0);
    g.kept[here] = o;
}
// A view's surfaces with rays of their own, a mirror's pixels and those for which no place stands.
static const uint kMost = 4u;  // Pieces of one; what more it meets counts with the last
uint piecesOf(Apart a) { return min(a.first >> 28, kMost); }
uint firstOf(Apart a) { return min(a.first & 0xfffffffu, max(g.frame->pieces, kMost) - kMost); }
Piece* pieces() { return (Piece*)g.more; }
Says* says(uint pass) { return (Says*)(pieces() + g.frame->pieces) + (pass & 1u) * g.frame->pieces; }
Apart* aparts() { return (Apart*)(says(0u) + 2u * g.frame->pieces); }
uint2* shows(uint pass) { return (uint2*)(aparts() + g.frame->list) + (pass & 1u) * g.frame->list; }
bool sameSide(uint what, float3 normal, uint its, float3 theirs) { return what == its && dot(normal, theirs) > .9; }
float3 sideOf(Piece s) { return fromOctahedral(s.normal & 0xffffu, 8); }
float nearOf(Piece s) { return unpackHalf2(s.normal).y; }
float leansOf(Piece s) { return g.frame->widely * float((s.ray >> 8 & 255u) + 1u) / 256.0; }
uint sayLeans(float leans) { return uint(clamp(leans / g.frame->widely * 256.0 - .5, 0.0, 255.0)) << 8; }
float greyOf(float3 v) { return dot(v, float3(1.0 / 3.0)); }

// Where in a pixel its rays begin, in 16ths of it: the same places in each, so that an edge that a mirror shows is as even as they are.
static const int2 kPlaces[8] = { int2(1, -3), int2(-1, 3), int2(5, 1), int2(-3, -5), int2(-5, 5), int2(-7, -1), int2(3, 7), int2(7, -7) };
struct Sent {
    float3 from, way, share;
    uint moment;
    Hit hit;
};
uint turnOf(uint2 p) { return spreadBits(p.x) | spreadBits(p.y) << 1; }
// A surface's `k`th ray, and what it crosses, of which `hit` is the `which`th.
bool sendOwn(Asking v, Mirrors m, uint2 p, uint k, uint which, out Sent o, out Crossed all[kCrossed], out uint count, inout Numbers u) {
    o = (Sent)0, count = 0u;
    for (uint i = 0u; i < kCrossed; ++i) all[i] = (Crossed)0;
    const uint at = turnOf(p) * g.frame->mine + k;
    u.i = at, u.seed = seedOf(g.frame->set, 1u), u.pair = 0u;
    o.moment = v.moves ? g.frame->alone : momentOf(at * 5u);
    float density;
    const float2 place = float2(kPlaces[k & 7u]) / 16.0;
    if (!wayAt(v, m, place, u.next(), o.way, o.share, density)) return false;
    o.from = v.begins.start(place);
    o.hit = hitOf(o.from, o.way, o.moment, v.s.width);
    count = crossedOn(table()->scene, g.frame->reach, o.from, o.way, o.moment, v.s.width, which, o.hit, all);
    return true;
}
[shader("compute")]
[numthreads(64, 1, 1)]
void csSee(uint3 id : SV_DispatchThreadID) {
    uint2 p;
    Surface f;
    uint time, times;
    if (!listedAt(id.x, p, f, time, times)) return;
    const Asking v = askingOf(p, f);
    const Mirrors m = mirrorsOf(v.s, v.flat);
    uint count = 0u, what[kMost], ray[kMost];
    float3 normal[kMost];
    float share[kMost], sent = 0.0, open = 0.0, close = 0.0, whole = 0.0;
    for (uint k = 0u; k < kMost; ++k) what[k] = ray[k] = 0u, normal[k] = 0.0, share[k] = 0.0;
    for (uint k = 0u; k < g.frame->mine; ++k) {
        Sent o;
        Crossed all[kCrossed];
        uint crossed;
        Numbers u = (Numbers)0;
        if (!sendOwn(v, m, p, k, ~0u, o, all, crossed, u)) continue;
        sent += 1.0, open += o.hit.through;
        for (uint i = 0u; i < crossed; ++i) {
            const float gives = all[i].gives;
            if (gives < 1e-3) continue;
            close += gives / max(all[i].far, 1e-3), whole += gives;
            uint to = 0u;
            while (to < count && !sameSide(what[to], normal[to], all[i].what, all[i].normal)) ++to;
            if (to == count && count < kMost) what[count] = all[i].what, normal[count] = all[i].normal, ++count;
            to = min(to, kMost - 1u);
            share[to] += gives;
            // One of its rays stands for each, by chance.
            if (u.next().x * share[to] < gives) ray[to] = k | i << 4;
        }
    }
    Apart a;
    a.depth = f.depth, a.normal = octahedral(v.s.normal, 16), a.draw = drawOf(SHADED, f.triangle) + 1u, a.width = v.s.width;
    a.open = packHalf2(sent > 0.0 ? open / sent : 1.0, close / max(whole, 1e-6));
    uint first = 0u;
    if (count != 0u) {
        InterlockedAdd(g.tiles[kThings], count, first);
        InterlockedMax(g.tiles[kLit], (min(first + count, g.frame->pieces) + 63u) / 64u);
        if (first + count > g.frame->pieces) first = 0u, count = 0u;  // the frame is drawn again
    }
    a.first = first | count << 28;
    aparts()[id.x] = a;
    for (uint k = 0u; k < count; ++k) {
        Piece s;
        s.of = id.x, s.what = what[k], s.normal = octahedral(normal[k], 8), s.ray = ray[k] | packHalf2(0.0, share[k] / sent), s.tint = 0u;
        pieces()[first + k] = s;
    }
}
static const uint kSure = 0x4d000000u;  // Says::off of what nothing is left to chance in: halves, off by 0 and worth 20 rays
// Which of the list's a pixel is by its first surface, or ~0.
uint apartAt(int2 q) {
    if (any(q < 0) || any(q >= int2(size()))) return ~0u;
    return listed()[uint(q.y) * size().x + uint(q.x)] - 1u;
}
// How far what two of a surface's pixels mirror lies apart, squared, from how each leans and where it stands: `near`, one over how far off the nearer
// of what they mirror is, and one and the same seen from either, or the one would take from the other what it doesn't give.
float turnedBy(float3 lean, float3 way, float near, float its) {
    const float close = max(near, its);
    return 4.0 * dot(lean, lean) + dot(way, way) * close * close;
}
// How many pixels about one, of the eight two away, have the same thing in much the same place: they share what light it is found to send.
float likeIt(uint2 p, Apart own, Piece s) {
    const SurfaceCamera v = *camera();
    const float3 normal = fromOctahedral(own.normal, 16), place = placeOf(v, int2(p), own.depth), side = sideOf(s);
    const float near = nearOf(s), leans = leansOf(s);
    float all = 0.0;
    for (int i = 0; i < 9; ++i) {
        const int2 q = int2(p) + (int2(i % 3, i / 3) - 1) * 2;
        const uint j = i == 4 ? ~0u : apartAt(q);
        if (j == ~0u) continue;
        const Apart a = aparts()[j];
        if (a.draw != own.draw) continue;
        bool has = false;
        for (uint n = firstOf(a), end = n + piecesOf(a); n < end && !has; ++n) has = sameSide(s.what, side, pieces()[n].what, sideOf(pieces()[n]));
        if (has) all += exp(-turnedBy(fromOctahedral(a.normal, 16) - normal, placeOf(v, q, a.depth) - place, near, near) / (leans * leans));
    }
    return all;
}
[shader("compute")]
[numthreads(64, 1, 1)]
void csLight(uint3 id : SV_DispatchThreadID) {
    if (id.x == 0u) g.own[kPieces] = g.tiles[kThings];
    if (id.x >= min(g.tiles[kThings], g.frame->pieces)) return;
    Piece s = pieces()[id.x];
    uint2 p;
    Surface f;
    uint time, times;
    if (!listedAt(s.of, p, f, time, times)) return;
    const Asking v = askingOf(p, f);
    const Mirrors m = mirrorsOf(v.s, v.flat);
    const Apart own = aparts()[s.of];
    const float share = unpackHalf2(s.ray).y;
    const float3 side = sideOf(s);
    uint often = g.frame->often;
    float3 tint = 1.0, light = 0.0;
    float squares = 0.0, n = 0.0;
    bool sure = v.lone;
    if (g.frame->steps != 0u)
        for (uint i = 0u; i < min(often, g.frame->mine); ++i) {
            const uint k = ((s.ray & 15u) + i) % g.frame->mine;
            Sent o;
            Crossed all[kCrossed];
            uint crossed, which = s.ray >> 4 & 15u;
            Numbers u = (Numbers)0;
            if (i != 0u) {
                if (!sendOwn(v, m, p, k, ~0u, o, all, crossed, u)) continue;
                for (which = 0u; which < crossed && !sameSide(s.what, side, all[which].what, all[which].normal);) ++which;
                if (which == crossed) continue;
            }
            if (i == 0u || which + 1u < crossed) {
                if (!sendOwn(v, m, p, k, which, o, all, crossed, u)) continue;
            }
            if (o.hit.far >= 1e6) continue;
            u.i = turnOf(p), u.seed = seedOf(g.frame->set, 2u + (id.x - firstOf(own)) + kMost * i), u.pair = 0u;
            Lights its;
            float3 sends = 0.0;
            // What is seen in a lobe as wide as one that places share is lit by what is kept for their rays, where it is.
            its.sure = false;
            if (!v.lone) {
                Numbers again = u;
                sends = sentFar<true>(o.hit, o.from, o.way, v.s.width, o.share * share, o.moment, again, 0u, kFirstStops, its);
            }
            if (!its.sure) sends = sentBy(o.hit, o.from, o.way, v.s.width, v.lone, o.share * share, o.moment, u, its);
            if (n == 0.0) {
                // Once, where those about it will say the rest; else by several of the rays that met it.
                tint = its.tint, s.normal |= packHalf2(0.0, 1.0 / max(o.hit.far + its.past, 1e-4)), s.ray |= sayLeans(its.leans);
                often = clamp(uint(ceil(float(often) / (1.0 + likeIt(p, own, s)))), 1u, often);
            }
            const float grey = greyOf(sends / its.tint);
            light += sends / its.tint, squares += grey * grey, n += 1.0, sure = sure && its.sure;
            if (sure) break;  // another would say the same
        }
    n = max(n, 1.0);
    const float mean = greyOf(light) / n;
    s.tint = sharedExponent(tint);
    pieces()[id.x] = s;
    Says told;
    told.light = sharedExponent(light / n), told.off = sure ? kSure : packHalf2(n > 1.0 ? sqrt(max(squares / n - mean * mean, 0.0) / (n - 1.0)) : 0.0, n);
    says(0u)[id.x] = told;
}
bool besideOf(uint i, out uint2 p) {
    p = 0u;
    if (i >= min(g.own[kCount], g.frame->list)) return false;
    const uint word = g.own[kOwnHead + 2u * i];
    p = uint2(word & 0xffffu, word >> 16);
    return true;
}
static const float kSpread[3] = { .375, .25, .0625 };
[shader("compute")]
[numthreads(64, 1, 1)]
void csEven(uint3 id : SV_DispatchThreadID) {
    uint2 pixel;
    if (g.pass >= g.frame->evens || !besideOf(id.x, pixel)) return;
    const int2 p = int2(pixel);
    const Apart own = aparts()[id.x];
    const uint count = piecesOf(own), first = firstOf(own);
    if (count == 0u) return;
    Says* from = says(g.pass);
    bool sure = true;
    for (uint c = 0u; c < count; ++c) sure = sure && from[first + c].off == kSure;
    if (sure) {
        for (uint c = 0u; c < count; ++c) says(g.pass + 1u)[first + c] = from[first + c];
        return;
    }
    const int step = 1 << g.pass;
    const SurfaceCamera v = *camera();
    const float3 normal = fromOctahedral(own.normal, 16), place = placeOf(v, p, own.depth);
    uint what[kMost];
    float3 side[kMost], light[kMost];
    float grey[kMost], off[kMost], sum[kMost], squares[kMost], some[kMost], apart[kMost], together[kMost], errors[kMost], those[kMost], nears[kMost], leans[kMost];
    for (uint c = 0u; c < kMost; ++c) {
        what[c] = 0u, side[c] = light[c] = 0.0, grey[c] = off[c] = sum[c] = squares[c] = some[c] = apart[c] = together[c] = errors[c] = those[c] = nears[c] = 0.0, leans[c] = 1.0;
        if (c >= count) continue;
        const Piece s = pieces()[first + c];
        what[c] = s.what, side[c] = sideOf(s), nears[c] = nearOf(s), leans[c] = leansOf(s);
    }
    // What each may be off by, of those about it: by what they say themselves, and where each is lit once, by how much they differ.
    for (int i = 0; i < 9; ++i) {
        const uint j = i == 4 ? id.x : apartAt(p + (int2(i % 3, i / 3) - 1) * step);
        if (j == ~0u) continue;
        const Apart a = aparts()[j];
        const float3 lean = fromOctahedral(a.normal, 16) - normal;
        if (a.draw != own.draw || dot(lean, lean) > .25) continue;
        for (uint n = firstOf(a), end = n + piecesOf(a); n < end; ++n) {
            const Piece s = pieces()[n];
            const float3 its = sideOf(s);
            const Says told = from[n];
            const float grey_ = greyOf(fromSharedExponent(told.light));
            const float2 e = unpackHalf2(told.off);
            const bool tells = g.pass != 0u || e.y > 1.0;
            for (uint c = 0u; c < count; ++c)
                if (sameSide(what[c], side[c], s.what, its)) sum[c] += grey_, squares[c] += grey_ * grey_, some[c] += 1.0, errors[c] += tells ? e.x * e.x : 0.0, those[c] += float(tells);
        }
    }
    for (uint c = 0u; c < count; ++c) {
        const float mean = sum[c] / max(some[c], 1.0);
        off[c] = those[c] > 0.0 ? errors[c] / those[c] : max(squares[c] - mean * sum[c], 0.0) / max(some[c] - 1.0, 1.0);
        grey[c] = g.pass == 0u ? mean : greyOf(fromSharedExponent(from[first + c].light));
        sum[c] = squares[c] = 0.0;
    }
    const float lobe = g.frame->turns * own.width, wide = v.perspective != 0.0 ? v.pixel * own.depth : v.pixel, chance = g.frame->chance * g.frame->chance;
    for (int i = 0; i < 25; ++i) {
        const int2 by = int2(i % 5, i / 5) - 2;
        const uint j = i == 12 ? id.x : apartAt(p + by * step);
        if (j == ~0u) continue;
        const Apart a = aparts()[j];
        if (a.draw != own.draw) continue;
        const float3 way = placeOf(v, p + by * step, a.depth) - place, lean = fromOctahedral(a.normal, 16) - normal;
        const float base = kSpread[abs(by.x)] * kSpread[abs(by.y)] * exp(-abs(dot(way, normal)) / (wide * (1.0 + float(step))));
        if (base < 1e-4) continue;
        for (uint n = firstOf(a), end = n + piecesOf(a); n < end; ++n) {
            const Piece s = pieces()[n];
            const float3 its = sideOf(s);
            const Says told = from[n];
            const float3 sends = fromSharedExponent(told.light);
            const float2 e = unpackHalf2(told.off);
            const float grey_ = greyOf(sends);
            const bool tells = g.pass != 0u || e.y > 1.0;
            for (uint c = 0u; c < count; ++c) {
                if (!sameSide(what[c], side[c], s.what, its)) continue;
                const float close = .5 * (nears[c] + nearOf(s)), looks = min(leans[c], leansOf(s)), turned = turnedBy(lean, way, close, close);
                const float d = grey_ - grey[c], least = g.frame->same * grey[c], unsure = chance * (off[c] + (tells ? e.x * e.x : 0.0)) + least * least + 1e-12;
                const float unlike = n == first + c ? 0.0 : min(turned / (lobe * lobe + 1e-12), max(d * d / unsure, turned / (looks * looks)));
                const float w = base * e.y * exp(-unlike), error = tells ? e.x * e.x : off[c];
                light[c] += w * sends, sum[c] += w, squares[c] += w * w / e.y, apart[c] += w * w * error, together[c] += w * error;
            }
        }
    }
    for (uint c = 0u; c < count; ++c) {
        Says o = from[first + c];
        if (sum[c] > 0.0 && o.off != kSure) o.light = sharedExponent(light[c] / sum[c]), o.off = packHalf2(g.pass < g.frame->pools ? sqrt(together[c] / sum[c]) : sqrt(apart[c]) / sum[c], sum[c] * sum[c] / squares[c]);
        says(g.pass + 1u)[first + c] = o;
    }
}
[shader("compute")]
[numthreads(64, 1, 1)]
void csBlend(uint3 id : SV_DispatchThreadID) {
    uint2 p;
    if (!besideOf(id.x, p)) return;
    const Apart own = aparts()[id.x];
    const float open = unpackHalf2(own.open).x;
    float3 light = -(1.0 - open) * glints()->fill.rgb;
    for (uint k = firstOf(own), end = k + piecesOf(own); k < end; ++k) {
        const Piece s = pieces()[k];
        light += unpackHalf2(s.ray).y * fromSharedExponent(s.tint) * fromSharedExponent(says(g.frame->evens)[k].light);
    }
    shows(0u)[id.x] = halves(float4(light, open));
}
[shader("compute")]
[numthreads(64, 1, 1)]
void csMix(uint3 id : SV_DispatchThreadID) {
    uint2 pixel;
    if (g.pass >= g.frame->mixes || !besideOf(id.x, pixel)) return;
    const int2 p = int2(pixel);
    const Apart own = aparts()[id.x];
    const int step = 1 << g.pass;
    const SurfaceCamera v = *camera();
    const float3 normal = fromOctahedral(own.normal, 16), place = placeOf(v, p, own.depth);
    const float near = unpackHalf2(own.open).y, lobe = g.frame->blends * own.width, wide = v.perspective != 0.0 ? v.pixel * own.depth : v.pixel;
    float4 all = 0.0;
    float sum = 0.0;
    for (int i = 0; i < 25; ++i) {
        const int2 by = int2(i % 5, i / 5) - 2;
        const uint j = i == 12 ? id.x : apartAt(p + by * step);
        if (j == ~0u) continue;
        const Apart a = aparts()[j];
        if (a.draw != own.draw) continue;
        const float3 way = placeOf(v, p + by * step, a.depth) - place, lean = fromOctahedral(a.normal, 16) - normal;
        const float turned = turnedBy(lean, way, near, unpackHalf2(a.open).y);
        const float w = kSpread[abs(by.x)] * kSpread[abs(by.y)] * exp(-abs(dot(way, normal)) / (wide * (1.0 + float(step))) - turned / (lobe * lobe + 1e-12));
        if (w < 1e-4) continue;
        all += w * fromHalves(shows(g.pass)[j]), sum += w;
    }
    shows(g.pass + 1u)[id.x] = sum > 0.0 ? halves(all / sum) : shows(g.pass)[id.x];
}
[shader("compute")]
[numthreads(64, 1, 1)]
void csShow(uint3 id : SV_DispatchThreadID) {
    uint2 p;
    Surface f;
    uint time, times;
    if (!listedAt(id.x, p, f, time, times)) return;
    const Asking v = askingOf(p, f);
    float4 bright = fromHalves(shows(g.frame->mixes)[id.x]);
    if (!v.lone) bright = amidst(p, f, bright);
    keep(p, f.index, float4(otherOf(bright, closedSky(v)), v.weight));
    if (f.index == kFirstSurface) table()->near.Store(int2(p), unpackHalf2(aparts()[id.x].open).y);
}
[shader("compute")]
[numthreads(8, 8, 1)]
void csTell(uint3 group : SV_GroupID, uint3 thread : SV_GroupThreadID) {
    const uint2 p = tileAt(group, thread);
    if (any(p >= places())) return;
    const uint here = p.y * places().x + p.x;
    const Side side = g.sides[here];
    if (side.draw == 0u) return;
    Told o;
    o.heard = g.kept[here], o.depth = side.depth, o.normal = side.normal, o.width = max(weightOf(side).y, 1e-6);
    toldBy(table()->record)[here] = o;
}

// ---- a view of the same things ----------------------------------------------------------------------------------------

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
    float weight, errors, counts, open;
    float turns;  // of the record that isn't `beside`: how far what is mirrored lies from that of the next place, squared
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
        if (!beside) o.turns = max(dot(x, x), dot(y, y));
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
        o.open += w * unpackHalf2(its.open).x, o.other += w * fromHalves(its.other), o.near += w * unpackHalf2(its.near), o.weight += w, o.errors += w * w * e.x * e.x, o.counts += w * w / e.y;
    }
}
Sought soughtBy(Asking v) {
    Sought s = { v.s.position, 2.0 * dot(v.s.toEye, v.s.normal) * v.s.normal - v.s.toEye, -1.0, -1.0, 0.0, -1.0 };
    return s;
}
static const float kFinds = 2.0;  // the least that a finding rests on: half a ray
Kept keptOf(Found o) {
    const float all = 1.0 / o.weight;
    Kept its;
    its.open = packHalf2(o.open * all, 0.0), its.other = halves(o.other * all), its.near = packHalf2(o.near.x * all, o.near.y * all);
    its.off = packHalf2(sqrt(o.errors) * all, o.weight * o.weight / max(o.counts, 1e-9));
    return its;
}
// Whether another view's record knows what a place mirrors, which then stands in this one's.
bool saidBefore(uint here, Surface f, Asking v) {
    if (g.frame->asks == 0.0) return false;
    Sought s = soughtBy(v);
    Found o = (Found)0;
    findIn(o, table()->of[0], s, v.s.width, false);
    const float most = g.frame->asks * v.s.width;
    if (o.weight < kFinds || o.turns > most * most) return false;
    Told t;
    t.heard = keptOf(o), t.depth = f.depth, t.normal = octahedral(v.s.normal, 16), t.width = max(v.s.width, 1e-6);
    toldBy(table()->record)[here] = t;
    return true;
}
[shader("compute")]
[numthreads(8, 8, 1)]
void csFind(uint3 id : SV_DispatchThreadID, uint3 group : SV_GroupID, uint at : SV_GroupIndex) {
    if (at == 0u) groupAsked = 0u;
    GroupMemoryBarrierWithGroupSync();
    begin(id.xy);
    if (all(id.xy < places())) {
        const int2 pixel = pixelOf(int2(id.xy));
        const uint here = id.y * places().x + id.x;
        const Surfaces surfaces = { table()->others, table()->k, table()->s, table()->more };
        g.sides[here].draw = 0u;
        if (all(pixel < int2(size())) && surfaceCount(surfaces, pixel) != 0u) {
            const Surface f = surfaceAt(surfaces, pixel, 0u);
            const Asking v = askingOf(uint2(pixel), f);
            if (v.weight > 0.0 && !v.lone) {
                Sought s = soughtBy(v);
                Found o = (Found)0;
                findIn(o, table()->of[0], s, v.s.width, false);  // this frame's own, or one of the same things and camera
                if (o.weight > 0.0) s.near = o.near.x / o.weight;
                for (uint i = 1; i < g.frame->records; ++i) findIn(o, table()->of[i], s, v.s.width, true);
                if (o.weight >= kFinds) {  // else its pixels send some
                    g.kept[here] = keptOf(o), g.sides[here] = sideOf(f, v);
                    InterlockedAdd(groupAsked, 1u);
                }
            }
        }
    }
    GroupMemoryBarrierWithGroupSync();
    if (at == 0u && groupAsked != 0u) askedIn(group.xy);
}

// What a place shows at last, held between the second least and the second most that the eight about it have of the same side: a dot by
// itself is chance, and a line goes on into two of them.
float4 held(uint2 p, Side own, Kept* from, float4 other) {
    const float3 normal = fromOctahedral(own.normal, 16);
    float4 least = 1e9, less = 1e9, most = -1e9, more = -1e9;
    uint count = 0u;
    for (int y = -1; y <= 1; ++y)
        for (int x = -1; x <= 1; ++x) {
            const int2 q = int2(p) + int2(x, y);
            if (x == 0 && y == 0 || any(q < 0) || any(q >= int2(places()))) continue;
            const uint j = uint(q.y) * places().x + uint(q.x);
            const Side s = g.sides[j];
            const float3 lean = fromOctahedral(s.normal, 16) - normal;
            if (s.draw != own.draw || dot(lean, lean) > .25) continue;
            const float4 v = brightOf(from[j]);
            less = min(less, max(least, v)), least = min(least, v), more = max(more, min(most, v)), most = max(most, v), ++count;
        }
    return count >= 4u ? clamp(other, less, more) : count >= 2u ? clamp(other, least, most) : other;
}

// Over the picture: a pixel's mean with those of its surface about it, as far as a lobe looks the same way from there. After
// the study of light by paths for film (its csShineOver).
[shader("compute")]
[numthreads(8, 8, 1)]
void csOver(uint3 group : SV_GroupID, uint3 thread : SV_GroupThreadID) {
    const uint2 all = places(), p = tileAt(group, thread);
    if (any(p >= all)) return;
    const uint here = p.y * all.x + p.x;
    const Side side = g.sides[here];
    Kept* from = g.kept + (g.pass & 1u) * all.x * all.y;
    if (side.draw == 0u) return;
    Kept o = from[here];
    const float2 own = weightOf(side);
    const int apart = 1 << g.pass;
    if (g.pass < g.frame->overs) {
        const SurfaceCamera v = *camera();
        const float pixel = float(g.frame->grid) * (v.perspective != 0.0 ? v.pixel * side.depth : v.pixel), lobe = g.frame->turns * own.y;
        const float3 at = placeOf(v, pixelOf(int2(p)), side.depth), normal = fromOctahedral(side.normal, 16);
        float about, nearest;
        const float2 off2 = offAbout(from, int2(p), side, apart, about, nearest);
        const float grey = g.pass < g.frame->patches ? about : unpackHalf2(o.other.y).y, unsure = g.frame->chance * g.frame->chance * (off2.x + off2.y) + 1e-12;
#ifdef VIEW_LAYERS
        // Along the way in which the lobe is drawn out what it mirrors is the same much further off.
        const float narrower = own.y / max(float(side.weight >> 8 & 255u) * (1.0 / 255.0), 1e-3), drawn = min(narrower * narrower, 1.0), turn = float((side.lit >> 8 & 255u) + .5) * (3.14159265 / 256.0);
        const float3x3 axes = openFrame(normal);
        const float3 along = axes[0] * cos(turn) + axes[1] * sin(turn);
#endif
        float4 other = 0.0;
        float open = 0.0;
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
                const float3 way = placeOf(v, pixelOf(q), s.depth) - at, lean = fromOctahedral(s.normal, 16) - normal;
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
                open += unpackHalf2(k.open).x * w, other += fromHalves(k.other) * w, near += unpackHalf2(k.near) * w;
                errors += e * e * w * w, together += e * e * w, sum += w, squares += w * w / max(count, 1e-3);
            }
        if (sum > 0.0) o.open = packHalf2(open / sum, 0.0), o.other = halves(other / sum), o.near = packHalf2(near.x / sum, near.y / sum), o.off = packHalf2(sqrt(g.pass < g.frame->patches ? together / sum : errors / (sum * sum)), sum * sum / squares);
    }
    if (g.pass == 4u) {
        const float4 bright = held(p, side, from, brightOf(o));
        o.other = halves(float4(bright.xyz, fromHalves(o.other).w)), o.open = packHalf2(bright.w, 0.0);
    }
    (g.kept + (g.pass + 1u & 1u) * all.x * all.y)[here] = o;
}

// Each pixel's own, of the places about it that are of the same thing and mirror the same as it does, by its own normal: as sharp as its
// lobe is, or as a pixel itself turns. One for which none stands, a thin tube's or an edge's, sends rays of its own, as a mirror does.
[shader("compute")]
[numthreads(8, 8, 1)]
void csSpread(uint3 id : SV_DispatchThreadID, uint at : SV_GroupIndex) {
    if (at == 0u) groupRest = 0u;
    GroupMemoryBarrierWithGroupSync();
    if (all(id.xy < size())) {
        const uint2 p = id.xy;
        const Surfaces surfaces = { table()->others, table()->k, table()->s, table()->more };
        const SurfaceCamera c = *camera();
        Kept* from = g.kept + places().x * places().y;
        const float2 middle = float2(int2(p) - int(g.frame->grid / 2u)) / float(g.frame->grid);
        const int2 mid = int2(floor(middle + .5));
        const uint count = surfaceCount(surfaces, int2(p));
        listed()[p.y * size().x + p.x] = 0u;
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
            if (v.lone) {
                const uint where = list(p, k, 1u);
                if (k == 0u) listed()[p.y * size().x + p.x] = where;
                continue;
            }
            const uint draw = drawOf(SHADED, f.triangle) + 1u;
            const float3 way = 2.0 * dot(v.s.toEye, v.s.normal) * v.s.normal - v.s.toEye;
            const float near = 4.0 * float(g.frame->grid) * surfacePixel(camera(), f);
            float3 aside[9], offs[9];
            float away[9], share[9];
            // How near what is mirrored stands is one and the same for all of them, their mean. By each place's own, one that met something
            // close by would look elsewhere at once, and one that met nothing would not: the pixels between would take only the latter's.
            float stands = 0.0, all = 0.0;
            for (int i = 0; i < 9; ++i) {
                const int2 q = mid + int2(i % 3, i / 3) - 1;
                away[i] = -1.0, aside[i] = offs[i] = 0.0;
                const float2 d = abs(middle - float2(q)), part = select(d < .5, .75 - d * d, .5 * (1.5 - d) * (1.5 - d));
                share[i] = max(part.x * part.y, 1e-3);
                if (g.frame->grid == 1u && i != 4 || any(q < 0) || any(q >= int2(places()))) continue;
                const uint j = uint(q.y) * places().x + uint(q.x);
                const Side s = g.sides[j];
                if (s.draw != draw) continue;
                const float3 there = placeOf(c, pixelOf(q), s.depth), off = there - v.s.position, normal = fromOctahedral(s.normal, 16);
                if (abs(dot(off, v.flat)) > near) continue;
                const float3 eye = normalize(c.perspective != 0.0 ? c.origin - there : -c.ahead);
                aside[i] = (2.0 * dot(eye, normal) * normal - eye) - way, offs[i] = off, away[i] = 0.0;
                stands += share[i] * unpackHalf2(from[j].near).x, all += share[i];
            }
            stands /= max(all, 1e-6);
            int best = -1;
            for (int i = 0; i < 9; ++i) {
                if (away[i] < 0.0) continue;
                aside[i] += offs[i] * stands, away[i] = dot(aside[i], aside[i]);
                if (best < 0 || away[i] < away[best]) best = i;
            }
            float turns = 0.0;  // of what is mirrored, from one pixel to the next: its square
            if (best >= 0)
                for (int along = 1; along <= 3; along += 2) {
                    const int place = along == 1 ? best % 3 : best / 3;
                    float least = 1e9;
                    for (int to = -1; to <= 1; to += 2) {
                        if (place + to < 0 || place + to > 2 || away[best + to * along] < 0.0) continue;
                        const float3 d = aside[best + to * along] - aside[best];
                        least = min(least, dot(d, d));
                    }
                    if (least < 1e8) turns += least / float(g.frame->grid * g.frame->grid);
                }
            // Along a tube's edge a pixel turns away faster than the places say. The next one serves there all the same: a few rays of its
            // own would draw the edge in dots.
            const float slides = surfacePixel(camera(), f) * stands;
            bool serves = best >= 0 && !(g.frame->own != 0u && g.frame->slides > 0.0 && slides > g.frame->slides * v.s.width);
            if (serves && g.frame->own != 0u && away[best] > 9.0 * (v.s.width * v.s.width + turns)) {
                const int2 q = mid + int2(best % 3, best / 3) - 1;
                const float3 lean = fromOctahedral(g.sides[uint(q.y) * places().x + uint(q.x)].normal, 16) - v.s.normal;
                const float most = min(.1 + 3.0 * v.s.width, .5);
                serves = dot(lean, lean) < most * most;
            }
            if (!serves) {
                if (g.frame->own != 0u) {
                    const uint where = list(p, k, 1u);
                    if (k == 0u) listed()[p.y * size().x + p.x] = where;
                }
                else {
                    keep(p, f.index, 0.0);
                    if (k == 0u) table()->near.Store(int2(p), 0.0);
                }
                continue;
            }
            const float lobe = g.frame->found * v.s.width, within = lobe * lobe + away[best];
            float4 bright = 0.0;
            float close = 0.0, sum = 0.0;
            for (int i = 0; i < 9; ++i) {
                if (away[i] < 0.0) continue;
                const int2 q = mid + int2(i % 3, i / 3) - 1;
                const float w = share[i] * exp(-away[i] / within);
                const Kept its = from[uint(q.y) * places().x + uint(q.x)];
                bright += w * brightOf(its), close += w * unpackHalf2(its.near).y, sum += w;
            }
            keep(p, f.index, float4(otherOf(bright / sum, closedSky(v)), v.weight));
            if (k == 0u) table()->near.Store(int2(p), close / sum);
        }
    }
    GroupMemoryBarrierWithGroupSync();
    if (at == 0u && groupRest != 0u) InterlockedMax(g.own[kRest], groupRest);
}
