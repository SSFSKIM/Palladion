// The picture behind a lens that is open, and through a shutter, from one view in the middle of the shutter (view3d/lens.h):
// each pixel asks from several places, a place being a point of the lens and a moment, what is seen of the view from there.
//
// What goes with one pose (poses.slang) is, from a place, a straight line over the view that runs evenly in one over the
// distance, and so in the disc that a point spreads to: `a + b c`, c in px, positive before the focus (lineOf). Along that
// line the walk looks for the first thing that stands as near as the line is there, by cells of the view that hold the
// nearest and the farthest in them, large ones first (next); of all poses that come to the pixel's tile the nearest thing found
// is what the place sees. A pixel of the view has two parts, what is near and what lies behind it, so that a thing's edge
// doesn't mix with what it stands before.
//
//   csTake            the view as the walk reads it: near and far part of each pixel, the discs, the poses
//                     (csOpen before it: whether any pixel shows nothing)
//   csLess            a smaller copy, by halves, and the bounds of the walk's cells
//   csOwn             what each tile of 16 px holds: its discs, its poses, how far each goes over the picture
//   csReach, csClass  what comes to each tile of the picture; its class, by the least soft of what is soft there: asked at every
//                     pixel, every second or every fourth one each way, or not at all where nothing soft comes; and whether
//                     something in focus does, or all is as the view has it
//   csAsk0 to csAsk2    what is soft, by the class
//   csFocus           what is in focus or nearly so
//   csTogether        all of them in one, as a stored view
//
// Where the frame has something in its air (lens_air.slang, which has the entries that ask it) the view shows its things as they are, and the air is laid
// before each of them here: by each place for what it meets, along its own line and at its own moment, and by csAirOf for what is in focus.
//
// A pixel asks few places, and those of 4 x 4 pixels together are an even set (Lens's `where`): what is soft is the mean of the
// pixels about, which has all of them. That mean makes a disc wider, so the places are spread over one that is smaller by as much (lensOf).
// What is in focus has discs of a few pixels at most, too small for such a mean, and a pixel's own places are too few for a thin
// bright line: they'd be other ones in each pixel, and the line a comb. So there it goes the other way round: each pixel of the
// view gives its light to the pixels that its small disc and its short way while the shutter is open cover, by how much of each,
// which is all of its light and the same everywhere. Things in focus that go farther are asked for by places again.
#include "../tier1/half16.slang"
#include "../common/palladion/tile_list.slang"
#include "poses.slang"
#include "../common/palladion/disc.slang"
#include "palladion/tile_light.slang"
#include "draw_code.slang"
#include "surfaces.slang"
#include "../regions/area_record.slang"
#include "../regions/gap_words.slang"

#ifdef LENS_AIR  // of the kernels only those that ask the air
#define KERNEL
#else
#define KERNEL [shader("compute")]
#endif

static const uint kTile = 16u, kLevels = 7u;
static const uint kOwn = 16u, kFew = 24u;      // poses: of a tile's own, and of those that come to it; of more than that those that go most alike are one,
static const uint kAlikes = 8u;                // and a place looks for them by so many ways at most
static const uint kPlaces = 8u;
static const float kFar = 16.0;  // px: what goes farther while the shutter is open is asked for at moments that divide its way (evenly), by all of them
static const uint kFast = 4u;     // of a tile's `plain`: something soft does
static const uint kNone_ = 0u, kEach = 1u, kHalf = 2u, kQuarter = 3u, kClasses = 4u;  // how often a tile's soft things are asked for
static const uint kFocus = 0u, kAlong = 4u, kUnderPanes = 4u, kLists = 8u;  // the lists of the tiles: with something in focus in the place of the first class; then those where something in
// focus goes far; and the classes once more, of those where something is transparent
static const uint kSmall = 64u;
static const float kSmallMost = 2.5, kWayMost = 4.0;  // px, of disc and of way, at the end of Lens's `small`
static const float kPi = 3.14159265358979;
static const float3 kLuminance = float3(0.2627, 0.6780, 0.0593);  // of light, as light_colour.slang has it

struct Lens {
    uint2 size, picture;    // px: of the view, its margin and all, and of the picture in its middle
    uint margin, drawn;     // 1 where some surface shows a colour as it is, by no light: then what a texture has of light it has once more, below
                            // that, as that colour and how much of the pixel it is that no light comes from (`below`)
    uint records;           // of the light's store
    uint pad0;
    float kr, focus;        // disc = kr (1 / distance - focus), in px, in the middle of the shutter
    float2 depth;           // and the raster's depth = depth.x + depth.y / distance
    float2 open, middle, close;  // when the shutter opens, in its middle and when it closes: disc = x depth + y
    uint2 room;             // for how many lamps there is room, and for how many entries of tiles that they come to
    float4 background;
    float4 small[kSmall];   // csFocus's: by the disc its radius over the pixels, and one over all that it covers of them; by the way its length there
    // For each of 4 x 4 pixels its places one after another: of the lens (right, down, of a unit disc), the moment, 0 to 1, and which of
    // engine.lens.mirrors' points lies nearest. And the same with half as many, for what is soft over many pixels.
    float4 where[3][3][16u * kPlaces];
    uint4 count;            // how many of them a tile has, by its light (Tile's `plain`)
};
// A pose in a tile: its nearest and farthest disc, and where to it goes over the picture while the shutter is open: least and most, px.
// Of what bends it is one group of its places, which go nearly alike: from here to where they are when the shutter opens and closes (Ways).
// `way`: from the tile's middle to where it is then. `marks`: which poses it stands for (markOf): of too many several go as one, by the way of one of them.
struct Go { float first, last; uint set; float moves; float4 box, way; uint marks, pad[3]; };
struct Own {
    float first, last, widest, least;  // its nearest and farthest disc, the widest, and the least soft one
    float hidden, shows;               // the least soft of what is hidden in it; the farthest that shows
    uint n;
    float focus;                       // the softest of what is in focus or nearly so, hidden or not: -1 for none. The four before are of what is softer
    float much, light, square;          // of its places, by 4 x 4 px: how much there is, and the sums of its light and of that's square
    uint seen;                         // the poses of its pixels, a bit each (markOf)
    Go go[kOwn];
};
// Of 4 x 4 tiles what goes farthest and is softest, behind all of the tiles' own.
struct Block { float4 box; float reach; uint n, pad[2]; };
static const float kReach = 512.0;  // px: how far anything is looked for
static const float kSharp = 1.5, kSoft = 2.4;  // px of disc: up to where a thing is in focus, from where on it is soft; between the two it is some of both
static const uint kBlock4 = 4u;
struct Comer { float first, last, moves; uint set, whose, marks; };
// The nearest first; `moves`: how far while the shutter is open, px; `whose`: a tile of the view and one of its own, 4 bits; `marks`: a bit for each pose
// that it stands for (markOf). And those that go nearly one way as one, by the nearest one's. `n`: of the first, and 16 bits up of the second.
struct Come {
    uint n;
    Comer its[kFew], ways[kAlikes];
};
uint setsIn(uint n) { return n & 0xffffu; }
uint groupsIn(uint n) { return n >> 16u; }
uint markOf(uint set) { return 1u << (((set & 0xffffffu) * 0x9e3779b1u) >> 27u); }
bool has(uint marks, uint set) { return (marks & markOf(set)) != 0u; }
// `sides`: which of its 3 x 3 are of the next coarser class; `plain`: 1 where one thing comes to it, without an edge, 2 where nothing soft does (it is
// of its neighbours' class, for their means read over the border); `focus`: how many pixels far what
// is in focus spreads there and one more, 0 for nothing in focus, kAsItIs for all as the view has it; `moves`: 1 where that moves, 2 where it goes far.
struct Tile { float first, last, least; uint kind, sides, plain, focus, moves; };
static const uint kAsItIs = 100u;
struct Edge { float reach, far, nearest, pad; };  // lens_open.slang's, of a tile of the view: 0 in `reach` where it has none
struct State { uint reach, open, pad[2]; uint groups[3], left; };  // and after it the places of the pixels that several surfaces share, x | y << 16: groups of a dispatch over them, and how many
  // how far anything of the view reaches, px, a float's bits; whether some pixel shows nothing

// What is small and far brighter than all about it (csLamps): its light, of 4 x 4 pixels of the view or of more, over its disc in px; and where it is over the view,
// and its disc, when the shutter opens, in its middle and when it closes; `half_`: half as wide as it is itself, px, by which its disc's rim is soft;
// `before`: how much nearer the surface comes that it is on, px of disc: that hides nothing of it.
struct Lamp { float3 light; float reach; float2 at[3]; float disc[3]; float half_, before; uint kind; };
// `kind`: what is one lamp lies in several tiles of the view, and is several lights of a long one: those beside each other are joined by the strongest of
// them, to one that is as wide as they are together (csLead, csJoin). What it has of the others, in whole parts of its own, for they come in any order:
static const uint kLeads = 1u, kJoined = 2u;
struct LampSum { uint light[3], much; int at[2]; uint square, before; };
struct Lamps { uint n, pad0; uint2 room; uint pad[12]; };  // how many there are; for how many there is room, and for how many entries of tiles: a frame that has more is drawn again with more (lens.cpp's judge). After it the lamps, and a sum for each
// By the picture's tiles that they come to: a dispatch over those that any comes to, and how many entries there are; and after it the last entry of each tile, one more;
// the tiles that have any; and the entries, a lamp and the entry of its tile before it.
struct LampTiles { uint tiles[3], used; };

// What a pass reads and writes: addresses, and handles, nothing where it doesn't. A texture's handle is what the pass uses it as, so a
// pass reads the same words as one of three: textures that it reads, that it writes, or that it reads and writes.
#define REFS(NAME, FLOAT4, UINT4, UINT2, UINT, FLOAT2) struct NAME { \
    Lens* lens; Posed* posed; uint* chunks; uint4* rest; uint4* store; \
    Own* own; Come* come; Tile* first; Tile* tiles; uint* queue; State* state; Ways* ways; \
    Own* paneOwn; Come* paneCome; Tile* paneFirst; Edge* edges; uint64_t panes; uint* shines; uint* paneShines; \
    DescriptorHandle<UINT2> k, s; DescriptorHandle<UINT> more; DescriptorHandle<FLOAT4> light, lightOw; DescriptorHandle<UINT> edge; \
    DescriptorHandle<UINT2> k2, s2; DescriptorHandle<FLOAT4> light2, light2Ow; \
    DescriptorHandle<FLOAT4> near, far, discs; DescriptorHandle<UINT2> sets; DescriptorHandle<FLOAT4> bounds; \
    DescriptorHandle<FLOAT4> near0, far0, none0, near1, far1, none1, near2, far2, none2, focus, focusMore, focusPane; \
    DescriptorHandle<FLOAT4> outOw, outS; DescriptorHandle<UINT> outEdge; \
    DescriptorHandle<FLOAT4> glass, glassDisplay; DescriptorHandle<FLOAT2> glassNear; DescriptorHandle<FLOAT4> wholeOw, wholeS; \
    DescriptorHandle<FLOAT4> pane, paneDiscs; DescriptorHandle<UINT2> paneSets; DescriptorHandle<FLOAT4> paneBounds; \
    DescriptorHandle<FLOAT4> tint, turn0, turn1, paneTint, paneTurn0, paneTurn1; DescriptorHandle<FLOAT2> when, paneWhen, motion; \
    DescriptorHandle<SamplerState> between; DescriptorHandle<FLOAT4> glow; float2* shine; Lamps* lamps; LampTiles* lampTiles; DescriptorHandle<UINT2> shown; uint* outStore; \
    uint64_t air, bodies; DescriptorHandle<FLOAT4> airOne0, airOne1, air0, air1; }
// `rest`: engine.surfaces' records of the view; `store`: of its light, four samples each; k2 to light2: of what lies behind its nearest
// surfaces, where that is there; `first`: the picture's tiles before their neighbours were asked, and `tiles` then; `queue`:
// tile_list.slang's; `ways`: of what bends, a pixel of the view each, then the same of what is transparent; near to bounds: the view as csTake and csLess leave it, every level in one texture (levelAt); near0 to none0:
// of the pixels, near1 to none1 of every second one each way, near2 to none2 of every fourth; focus to focusPane: csFocus's; motion, shown: engine.shutter.need's, of each pixel's nearest thing alone. `panes`: 1 where something transparent stands
// before the view, a layer of its own (engine.shutter.glass); glass to wholeS are what that node has made, and pane to paneBounds and paneOwn to
// paneFirst the same of it as near, discs, sets, bounds, own, come and first of what is solid. tint to paneWhen: engine.lens.mirrors' of the
// view, and of the layer. `air`, `bodies`: air.slang's of the shutter and what has been walked through in it; airOne0 to
// air1: what the air makes of the view's near parts in focus and of the far ones, of a pixel's own places and then of those about it (AirLaid).
REFS(Refs, Texture2D<float4>, Texture2D<uint4>, Texture2D<uint2>, Texture2D<uint>, Texture2D<float2>);
REFS(Written, WTexture2D<float4>, WTexture2D<uint4>, WTexture2D<uint2>, WTexture2D<uint>, WTexture2D<float2>);
REFS(Kept, RWTexture2D<float4>, RWTexture2D<uint4>, RWTexture2D<uint2>, RWTexture2D<uint>, RWTexture2D<float2>);
struct Push { uint64_t refs; uint which, pane; };  // `pane`: the pass is asked of what is transparent
[[vk::push_constant]] ConstantBuffer<Push> g;
Refs* refs() { return (Refs*)g.refs; }
Written* written() { return (Written*)g.refs; }
Kept* kept() { return (Kept*)g.refs; }
Lens* lens() { return refs()->lens; }
typealias In4 = DescriptorHandle<Texture2D<float4>>;

// The view goes on to whole cells of 64 px, so that every smaller copy is exact.
uint2 whole() { return (lens()->size + 63u) & ~63u; }
uint2 tilesOfView() { return (lens()->size + kTile - 1u) / kTile; }
uint2 tilesOfPicture() { return (lens()->picture + kTile - 1u) / kTile; }
uint tileIndex(uint2 tile) { return tile.y * tilesOfPicture().x + tile.x; }
uint ownIndex(uint2 tile) { return tile.y * tilesOfView().x + tile.x; }
// Where a level lies in its texture: the first one, and to its right the others, one below the other. Of the bounds, which begin at
// level 1, only those.
int2 levelAt(uint l) { const uint2 all = whole(); return l == 0u ? int2(0) : int2(all.x, all.y - (all.y >> (l - 1u))); }
// The whole of a texture of light, px, and how far down in it the colours that no light makes lie.
float2 sheet() { const uint2 all = whole(); return float2(all.x + all.x / 2u, all.y << lens()->drawn); }
int3 below() { return int3(0, whole().y, 0); }
int2 boundsAt(uint l) { const uint h = whole().y; return int2(0, h - (h >> (l - 1u))); }

// ---- how soft ----
// The mean over 4 x 4 pixels makes a disc wider: its square by 6, or less where the thing is nearly sharp and the mean is of
// fewer. So the places lie on a disc less that. A mean of every 2nd or 4th pixel adds more yet.
static const float kLeast = 0.3;
static const float kLess[3] = { 0.0, 21.0, 101.0 };
float keptOf(float c) { const float a = c * c, b = a - kLeast - 6.0; return sign(c) * sqrt(max(0.5 * (b + sqrt(b * b + 4.0 * kLeast * a)), 0.0)); }
float tight<let step : uint>(float c) { if (step == 0u) return c; const float s = sqrt(max(c * c - kLess[step], 0.0)); return c < 0.0 ? -s : s; }
float lensOf<let step : uint>(float c) { return tight<step>(keptOf(c)); }
float discAt(float distance) { return discOf(float2(lens()->kr, lens()->focus), distance); }

// ---- from a place of the lens and a moment ----
struct Line { float2 a, b; };  // the place of the view at a disc c: a + b c
Line lineOf(uint set, float t, float2 px, float2 o) {
    Lens* p = lens();
    const float2 then = t < 0.5 ? lerp(p->open, p->middle, 2.0 * t) : lerp(p->middle, p->close, 2.0 * t - 1.0);
    if (posesIn(set) <= 1u) return { px + o * (then.y + then.x * (p->depth.x + p->depth.y * p->focus)), o * (then.x * p->depth.y / p->kr) };
    PoseRows r = {};
    if (!bends(set)) r = poseAt(rowsOf(refs()->posed), set, t);
    // At that moment the pixel shows, from `o`, what a pinhole would show at px + o times its disc then. So the disc's part is
    // taken off the place, and what is left is `comes`, which is linear in the depth.
    const float4 disc = then.x * (r.depth + float4(0, 0, 1, 0)) + then.y * (r.w + float4(0, 0, 0, 1));
    r.x -= o.x * disc;
    r.y -= o.y * disc;
    const float2 u = float2(1.0 + r.x.x - px.x * r.w.x, r.x.y - px.x * r.w.y);
    const float2 v = float2(r.y.x - px.y * r.w.x, 1.0 + r.y.y - px.y * r.w.y);
    const float2 still = px * (1.0 + r.w.w) - float2(r.x.w, r.y.w), by = px * r.w.z - float2(r.x.z, r.y.z);
    const float det = u.x * v.y - u.y * v.x, one = abs(det) < 1e-6 ? 0.0 : 1.0 / det;
    const float2 far = float2(still.x * v.y - u.y * still.y, u.x * still.y - still.x * v.x) * one;
    const float2 grows = float2(by.x * v.y - u.y * by.y, u.x * by.y - by.x * v.x) * one;
    Line l;
    l.a = one == 0.0 ? float2(kNoPlace) : far + grows * (p->depth.x + p->depth.y * p->focus);
    l.b = grows * p->depth.y / p->kr;
    return l;
}
// Of what bends and goes from here as `way` says.
Line bentLine(float4 way, float t, float2 px, float2 o) { return { px - onWay(way.xy, way.zw, 2.0 * t - 1.0), o }; }
Go* goIn(Own* of, uint which) { return (Go*)(uint64_t(of) + 48u) + which; }  // after its twelve words
Go* goOf(uint whose) { return goIn(refs()->own + (whose >> 4u), whose & 15u); }
Go* paneGoOf(uint whose) { return goIn(refs()->paneOwn + (whose >> 4u), whose & 15u); }
// The raster's depth of what has a disc.
float deepOf(float c) { return lens()->depth.x + lens()->depth.y * (clamp(c, -400.0, 400.0) / lens()->kr + lens()->focus); }
// Where a pose brings what is at `at` in that depth, from there: when the shutter opens, and when it closes.
float4 endsOf(uint set, float4 way, float2 at, float deep) {
    if (bends(set)) return way;
    if (posesIn(set) <= 1u) return 0.0;
    PoseRows* rows = rowsOf(refs()->posed);
    return clamp(float4(goes(poseAt(rows, set, 0.0), at, deep).xy, goes(poseAt(rows, set, 1.0), at, deep).xy) - at.xyxy, -8192.0, 8192.0);
}
float mostOf(float4 v) { return max(max(abs(v.x), abs(v.y)), max(abs(v.z), abs(v.w))); }
// The way of what bends, at a pixel of the view that shows some of it. engine.shutter.need has written that of the pixel's nearest thing and no other: where
// something else stands before a part of it, as a hair or an edge does, it goes as it does in the nearest pixel round about where it is the nearest.
bool isNearest(int2 at, uint set) { return all(at >= 0) && all(at < int2(lens()->size)) && refs()->shown.Load(int3(at, 0)).y == set; }
float4 wayAt(uint2 at, uint set, uint layer) {
    int2 from = int2(at);
    if (layer == 0u && !isNearest(from, set)) {
        int2 found = from;
        [loop] for (uint k = 0; k < 24u && all(found == from); ++k) {
            const int ring = k < 8u ? 1 : 2, n = int(k < 8u ? k : k - 8u), side = n / (2 * ring), along = n % (2 * ring) - ring;
            const int2 on = from + (side == 0 ? int2(along, -ring) : side == 1 ? int2(ring, along) : side == 2 ? int2(-along, ring) : int2(-ring, -along));
            if (isNearest(on, set)) found = on;
        }
        if (all(found == from)) return 0.0;
        from = found;
    }
    const uint3 w = refs()->ways[layer * lens()->size.x * lens()->size.y + uint(from.y) * lens()->size.x + uint(from.x)].packed;
    return float4(unpackHalf2(w.x), unpackHalf2(w.y));
}
// The places lie on a smaller disc than the thing's (lensOf), and the line is one of true discs, for by those its things stand where they stand, however
// far they go for a px of disc. So the lens's part of it is too long, which for what stands about `mid` is as much everywhere, and is put right where
// something is met (putRight).
float2 tooFar<let step : uint>(float2 o, float c) { return o * (c - lensOf<step>(c)); }
Line shorter<let step : uint>(Line l, float2 o, float mid) { l.a -= tooFar<step>(o, mid); return l; }
float2 putRight<let step : uint>(float2 at, float2 o, float c, float mid) { return clamp(at + tooFar<step>(o, mid) - tooFar<step>(o, c), 0.01, float2(lens()->size) - 0.01); }

// ---- the view as the walk reads it ----
static const float kNone = 0.004;  // of a pixel: as good as none of it
static const uint kMirrors = 4u, kPaneMirrors = 8u;  // of `panes`: whether something polished is there, that lamps and skies shine in
static const uint kAired = 64u, kAirShows = 128u;  // whether something is in the air, and something of it is shown as it is, not as light
#ifdef LENS_AIR
static const bool kAir = true;
#else
static const bool kAir = false;
#endif
bool draws<let shown : bool>() { return shown && lens()->drawn != 0u; }
// Of a pixel by itself, in the discs' last place, which can be read between pixels: where the four hold one number, they hold one thing. It is the near part's
// pose, from 1 up to 2, and less than 0 where something else lies behind that; no pose of its own is told where two have one number (tagOf's 1023).
float tagOf(uint set) { return 1.0 + float(set == kNothing ? 1023u : (set & 0xffffffu) % 1023u) / 1024.0; }
void put(int2 at, float4 near, float4 far, float2 discs, uint2 sets, float4 nearDrawn = float4(0), float4 farDrawn = float4(0)) {
    written()->near.Store(at, near);
    written()->far.Store(at, far);
    if (lens()->drawn != 0u) { written()->near.Store(at + below().xy, nearDrawn); written()->far.Store(at + below().xy, farDrawn); }
    if (near.a <= kNone) { discs.x = discs.y; sets.x = sets.y; }
    const bool alone = near.a >= 0.996 && discs.x == discs.y && sets.x == sets.y;
    written()->discs.Store(at, float4(discs, near.a, alone ? tagOf(sets.x) : -tagOf(sets.x)));
    written()->sets.Store(at, sets);
}
uint setOf(uint triangle) { return setsOf(refs()->posed)[drawIn(refs()->chunks, triangle)]; }
// Whether some pixel shows nothing: then what lies behind the last surface of a pixel is the empty background. Where none does, a
// scene that is closed all round, nothing is known to lie there, and a line that finds nothing is no answer.
KERNEL
[numthreads(8, 8, 1)]
void csOpen(uint3 i : SV_DispatchThreadID) {
    if (all(i.xy < lens()->size) && refs()->k.Load(int3(i.xy, 0)).y >> 28u == 0u) InterlockedOr(refs()->state->open, 1u);
}
// How a surface that mirrors lamps or a sky looks different from all of the lens, and over the shutter, than from the middle of both: what `turned` says
// of a place is the difference to that.
float4 allOf(float4 turn0, float4 turn1, float2 when, float4 tint) {
    return float4(tint.rgb / max(dot(tint.rgb, kLuminance), 1e-6), dot(turn0 + turn1, float4(0.125)) + (when.x + when.y) / 6.0);
}
// Whether something in the tile about a place of the view is polished so that lamps or skies look different in it from the lens's other points.
bool shinesAt<let pane : bool>(uint2 at) { return (pane ? refs()->paneShines : refs()->shines)[ownIndex(at / kTile)] != 0u; }
float3 turnedMean<let pane : bool>(int3 at) {
    Refs* r = refs();
    if (!shinesAt<pane>(uint2(at.xy))) return 0.0;
    const float4 tint = (pane ? r->paneTint : r->tint).Load(at);
    if (tint.a <= 0.0) return 0.0;
    const float4 all = allOf((pane ? r->paneTurn0 : r->turn0).Load(at), (pane ? r->paneTurn1 : r->turn1).Load(at), (pane ? r->paneWhen : r->when).Load(at), tint);
    return all.rgb * all.a;
}
// `drawn`: its colour that no light makes, and how much of `light.a` no light comes from.
struct Part { float4 light, drawn; float disc; uint set; };
float4 drawnOf(float4 ow) { return float4(ow.rgb, 1.0 - ow.a); }
// What the pixel shows behind the only surface that it has.
Part behindIt<let shown : bool>(int3 at, Part near, float nothing, bool open) {
    Refs* r = refs();
    if (g.which != 0u) {
        const uint2 k = r->k2.Load(at);
        if (k.y >> 28u != 0u) {
            float4 light = r->light2.Load(at);
            if ((r->panes & kAired) != 0u) light.a = r->light2Ow.Load(at).a;  // it says how near it is there
            if (light.a > 0.2) return { float4(light.rgb / light.a, 1.0), float4(0), discAt(asfloat(k.x)), setOf(r->s2.Load(at).y) };
            if (shown && k.y >> 28u == 1u) return { float4(light.rgb, 1.0), drawnOf(r->light2Ow.Load(at)), discAt(asfloat(k.x)), setOf(r->s2.Load(at).y) };
        }
    }
    if (open) return { float4(0), float4(0), nothing, kNothing };
    return near;
}
// Past the edge of a lid, that goes down while the shutter is open, its eye is seen, which touches it. But the hidden layer begins as far behind the lid as the
// lens sees past the nearest edge (lens_open.slang), which is behind the eye too, and a line that goes between the two would meet a street. So where something
// that touches the pixel's thing from behind shows so near that the two part by as much while the shutter is open, it is what lies behind the pixel.
static const int2 kAbout[16] = { int2(2, 0), int2(-2, 0), int2(0, 2), int2(0, -2), int2(1, 1), int2(-1, 1), int2(1, -1), int2(-1, -1),
    int2(5, 2), int2(-5, -2), int2(-2, 5), int2(2, -5), int2(2, 4), int2(-2, -4), int2(-4, 2), int2(4, -2) };
Part touching<let shown : bool>(int3 at, Part near, Part far) {
    Refs* r = refs();
    if (g.which == 0u || near.disc - far.disc < 1.0) return far;
    const float2 moves = r->motion.Load(at);
    const float under = 0.1 + 0.01 * abs(near.disc), most = 0.6 + 0.04 * abs(near.disc);
    [loop] for (uint k = 0; k < 16u; ++k) {
        const int3 q = at + int3(kAbout[k], 0);
        if (any(q.xy < 0) || any(q.xy >= int2(lens()->size))) continue;
        const uint2 of = r->k.Load(q);
        const float disc = discAt(asfloat(of.x)), behind = near.disc - disc;
        if (of.y >> 28u != 1u || behind < -under || behind > most) continue;
        if (0.5 * distance(r->motion.Load(q), moves) < max(length(float2(kAbout[k])) - 1.0, 0.75)) continue;
        const uint set = setOf(r->s.Load(q).y);
        if (set == near.set) continue;
        const float4 light = r->light.Load(q);
        return { float4(light.rgb / max(light.a, 1e-3), 1.0), shown ? drawnOf(r->lightOw.Load(q)) : float4(0), min(disc, near.disc - 0.02), set };
    }
    return far;
}
// Whether two things that touch go on together, as the pieces of a figure do. What bends is taken to, for of the one behind the way isn't known.
bool goAlike(uint a, uint b, float2 at, float disc) {
    if (bends(a) && bends(b)) return true;
    return !bends(a) && !bends(b) && mostOf(endsOf(a, 0.0, at, deepOf(disc)) - endsOf(b, 0.0, at, deepOf(disc))) < 0.5;
}
// One of a pixel's surfaces, and how much of the pixel it has.
struct Piece { float3 light; float4 drawn; float disc, much; uint set; bool first; };
void insert(inout Piece its[6], inout uint n, Piece x) {  // the nearest first
    uint to = n++;
    for (; to > 0u && its[to - 1u].disc < x.disc; --to) its[to] = its[to - 1u];
    its[to] = x;
}
// `rest`: of a pixel that several surfaces share, which take a while: they are only listed first, and false returned.
bool take<let shown : bool, let rest : bool>(uint3 i) {
    if (any(i.xy >= whole())) return true;
    Refs* r = refs();
    const int3 at = int3(min(i.xy, lens()->size - 1u), 0);
    const uint2 k = r->k.Load(at);
    const uint count = min(k.y >> 28u, 4u);
    const float nothing = -lens()->kr * lens()->focus;
    const bool open = r->state->open != 0u;
    if (count == 0u) {  // what the air sends there, if anything
        const float4 there = r->lightOw.Load(at);
        put(int2(i.xy), float4(0), float4(r->light.Load(at).rgb, there.a), nothing, kNothing, float4(0), float4(there.rgb - lens()->background.rgb * (1.0 - there.a), 0.0));
        return true;
    }
    const uint2 s = r->s.Load(at);
    const bool aired = (r->panes & kAired) != 0u;
    float4 light = r->light.Load(at);
    const float4 ow = shown || aired ? r->lightOw.Load(at) : float4(0, 0, 0, 1);
    if (aired) light.a = ow.a;
    const float3 more_ = (r->panes & kMirrors) != 0u ? turnedMean<false>(at) : float3(0);
    const uint edge = r->edge.Load(at);
    const bool cleaned = (edge & kByArea) != 0u;
    // Something transparent that shows beside a nearer solid isn't in the layer before the view, but in the picture of both alone: what the view hasn't
    // of that goes to the part behind.
    const float2 glass = (r->panes & 1u) != 0u ? r->glassNear.Load(at) : float2(0);
    const bool mixed = glass.x < 0.0 && glass.y != 0.0 && !aired;  // that picture has the air before it
    if (!cleaned && !mixed && count == 1u && ((s.x >> 22u & 15u) == 15u || !open)) {
        const bool own = !shown || ow.a > 1e-3;
        const Part near = { float4(own ? max(light.rgb / max(light.a, 1e-3) + more_, 0.0) : light.rgb, 1.0), shown ? drawnOf(ow) : float4(0), discAt(asfloat(k.x)), setOf(s.y) };
        const Part far = touching<shown>(at, near, behindIt<shown>(at, near, nothing, open));
        put(int2(i.xy), near.light, far.light, float2(near.disc, far.disc), uint2(near.set, far.set), near.drawn, far.drawn);
        return true;
    }
    if (!rest) return false;
    // Several surfaces, or one and nothing beside it: each with its samples' own light, or with the light and the area that the view's cleaned edges
    // give it, the nearest first.
    Piece its[6] = {};
    uint left = 15u, n = 0u;
    if (cleaned) {
        uint4* record = r->store + 4u * ((edge & ~kByArea) - 1u);
        const AreaShares areas = areaShares(record);
        const uint first = drawIn(r->chunks, s.y) + 1u;
        const uint4 draws = record[kAreaDraws], depths = record[kAreaDepths], fifth = record[kAreaFifthOf];
        const float alone = min(float(placesAlone(record)) / 64.0, areas.fifth);
        for (uint j = 0; j < 6u; ++j) {  // the surfaces that its samples see, each once, and what none of them sees, which may be of two
            if (j < 4u ? (areas.surface >> (2u * j) & 3u) != j : j == 5u && alone <= 0.0) continue;
            const uint draw = j < 4u ? draws[j] : j == 4u ? fifth.x : fifth.z;
            Piece x;
            x.disc = draw == 0u ? nothing : lens()->middle.x * asfloat(j < 4u ? depths[j] : j == 4u ? fifth.y : fifth.w) + lens()->middle.y;
            x.much = 0.0; x.first = draw == first;
            x.light = 0.0;
            x.drawn = 0.0;
            for (uint b = j; b < 6u; ++b) {
                if (j < 4u ? b > 3u || (areas.surface >> (2u * b) & 3u) != j : b == 5u && alone <= 0.0) continue;
                const float w = b < 4u ? areas.own[b] : b == 4u ? areas.fifth : j == 5u ? alone : -alone;
                const uint4 v = record[b < 5u ? b : kAreaAlone];
                x.much += w;
                x.light += float3(unpackHalf2(v.z), unpackHalf2(v.w).x) * w;
                if (shown) x.drawn += drawnOf(float4(unpackHalf2(v.x), unpackHalf2(v.y))) * w;
            }
            if (x.much <= 0.004) continue;
            x.light = max(x.light, 0.0) / x.much; x.drawn = max(x.drawn, 0.0) / x.much;
            if (x.first) x.light = max(x.light + more_, 0.0);
            x.set = draw == 0u ? kNothing : setsOf(r->posed)[draw - 1u];
            insert(its, n, x);
        }
        left = 0u;
    }
    const bool each = edge - 1u < lens()->records;
    const uint more = count > 1u ? r->more.Load(at) : 0u;
    for (uint j = 0; j < count && !cleaned; ++j) {
        const uint4 w = j == 0u ? uint4(k, s) : r->rest[more + j - 1u];
        const uint samples = w.z >> 22u & 15u & left;
        if (samples == 0u) continue;
        left &= ~samples;
        Piece x;
        x.much = float(countbits(samples)); x.disc = discAt(asfloat(w.x)); x.first = j == 0u; x.set = setOf(w.w);
        x.light = light.rgb / max(light.a, 1e-3);
        x.drawn = shown ? drawnOf(ow) : float4(0);
        if (each) {
            x.light = 0.0;
            x.drawn = 0.0;
            for (uint b = 0; b < 4u; ++b) if ((samples >> b & 1u) != 0u) {
                const uint4 v = r->store[4u * (edge - 1u) + b];
                x.light += float3(unpackHalf2(v.z), unpackHalf2(v.w).x) / x.much;
                if (shown) x.drawn += drawnOf(float4(unpackHalf2(v.x), unpackHalf2(v.y))) / x.much;
            }
        }
        if (j == 0u) x.light = max(x.light + more_, 0.0);
        insert(its, n, x);
    }
    if (left != 0u && open) {
        Piece x = {};
        x.disc = nothing; x.set = kNothing; x.much = float(countbits(left));
        its[n++] = x;
    }
    // Two parts: cut where the discs lie farthest apart; things that move otherwise lie apart whatever their discs are.
    uint cut = n;
    float widest = 0.5;
    for (uint j = 1; j < n; ++j) {
        const float apart = its[j - 1u].disc - its[j].disc;
        const float gap = apart + (its[j].set == kNothing ? 1e3 : its[j].set != its[j - 1u].set && !(apart < 0.3 && goAlike(its[j].set, its[j - 1u].set, float2(i.xy) + 0.5, its[j].disc)) ? 4.0 : 0.0);
        if (gap > widest) { widest = gap; cut = j; }
    }
    float4 part[2] = { float4(0), float4(0) }, drawn[2] = { float4(0), float4(0) };
    float2 discs = 0.0;
    uint2 sets = 0u;
    float2 most = 0.0;
    float weight[2] = { 0.0, 0.0 };
    for (uint j = 0; j < n; ++j) {
        const uint which = j < cut ? 0u : 1u;
        const float w = its[j].much;
        part[which] += float4(its[j].light * w, its[j].set == kNothing ? 0.0 : w);
        if (shown) drawn[which] += its[j].drawn * w;
        discs[which] += its[j].disc * w;
        weight[which] += w;
        if (w > most[which]) { most[which] = w; sets[which] = its[j].set; }
    }
    discs /= float2(max(weight[0], 1e-3), max(weight[1], 1e-3));
    if (mixed) {
        const uint which = cut == n ? 0u : 1u;
        part[which].rgb += (r->wholeS.Load(at).rgb - light.rgb) * (weight[0] + weight[1]);
        if (shown) drawn[which] += (drawnOf(r->wholeOw.Load(at)) - drawnOf(ow)) * (weight[0] + weight[1]);
    }
    if (cut == n) {  // all of it is near
        const Part near = { part[0] / max(weight[0], 1e-3), drawn[0] / max(weight[0], 1e-3), discs.x, sets.x }, far = touching<shown>(at, near, behindIt<shown>(at, near, nothing, open));
        put(int2(i.xy), near.light, far.light, float2(near.disc, far.disc), uint2(near.set, far.set), near.drawn, far.drawn);
        return true;
    }
    const float all = weight[0] + weight[1];
    // Two things close together before one that lies far behind both, a hair beside a hair before a face: they are the near part, or the face had a hole there.
    if (widest < 2.0 && !mixed) {
        const Part near = { (part[0] + part[1]) / all, (drawn[0] + drawn[1]) / all, (discs.x * weight[0] + discs.y * weight[1]) / all, weight[1] > weight[0] ? sets.y : sets.x };
        Part far = behindIt<shown>(at, near, nothing, open);
        const float clear = near.disc - 4.0 * widest;
        if (far.set == kNothing || far.disc >= clear) {  // a third one is behind both: what the pixels about show then
            float best = -1e9;
            int3 whom = at;
            for (int j = 0; j < 9; ++j) {
                const int3 q = at + int3(j % 3 - 1, j / 3 - 1, 0);
                if (any(q.xy < 0) || any(q.xy >= int2(lens()->size)) || r->edge.Load(q) != 0u) continue;
                const uint2 of = r->k.Load(q);
                const float disc = discAt(asfloat(of.x));
                if (of.y >> 28u == 1u && disc < clear && disc > best) { best = disc; whom = q; }
            }
            if (best > -1e8) { const float4 its_ = r->light.Load(whom); far = { float4(its_.rgb / max(its_.a, 1e-3), 1.0), shown ? drawnOf(r->lightOw.Load(whom)) : float4(0), best, setOf(r->s.Load(whom).y) }; }
        }
        if (far.set != kNothing && far.disc < clear) {
            put(int2(i.xy), near.light, far.light, float2(near.disc, far.disc), uint2(near.set, far.set), near.drawn, far.drawn);
            return true;
        }
    }
    put(int2(i.xy), part[0] / all, part[1] / weight[1], discs, sets, drawn[0] / all, drawn[1] / weight[1]);
    return true;
}
static const uint kRow = 256u;  // the groups over the pixels that are listed lie in rows of so many
groupshared uint groupLeft[2];
groupshared uint groupFirst;
void takeOrList(uint3 i, uint lane, bool taken) {
    State* to = refs()->state;
    if (lane < 2u) groupLeft[lane] = 0u;
    GroupMemoryBarrierWithGroupSync();
    if (!taken) InterlockedOr(groupLeft[lane >> 5u], 1u << (lane & 31u));
    GroupMemoryBarrierWithGroupSync();
    const uint2 left = uint2(groupLeft[0], groupLeft[1]);
    const uint all = countbits(left.x) + countbits(left.y);
    if (all == 0u) return;
    if (lane == 0u) {
        uint n;
        InterlockedAdd(to->left, all, n);
        const uint groups = (n + all + 63u) / 64u;
        InterlockedMax(to->groups[0], min(groups, kRow));
        InterlockedMax(to->groups[1], (groups + kRow - 1u) / kRow);
        InterlockedMax(to->groups[2], 1u);
        groupFirst = n;
    }
    GroupMemoryBarrierWithGroupSync();
    if (!taken) ((uint*)(to + 1))[groupFirst + (lane < 32u ? countbits(left.x & ((1u << lane) - 1u)) : countbits(left.x) + countbits(left.y & ((1u << (lane - 32u)) - 1u)))] = i.x | i.y << 16u;
}
KERNEL
[numthreads(8, 8, 1)]
void csTake(uint3 i : SV_DispatchThreadID, uint lane : SV_GroupIndex) { takeOrList(i, lane, take<false, false>(i)); }
KERNEL
[numthreads(8, 8, 1)]
void csTakeDrawn(uint3 i : SV_DispatchThreadID, uint lane : SV_GroupIndex) { takeOrList(i, lane, take<true, false>(i)); }
bool listedPixel(uint3 group, uint lane, out uint3 i) {
    State* from = refs()->state;
    const uint n = 64u * (group.y * kRow + group.x) + lane;
    i = 0u;
    if (n >= from->left) return false;
    const uint at = ((uint*)(from + 1))[n];
    i = uint3(at & 0xffffu, at >> 16u, 0u);
    return true;
}
KERNEL
[numthreads(64, 1, 1)]
void csTakeRest(uint3 group : SV_GroupID, uint lane : SV_GroupIndex) { uint3 i; if (listedPixel(group, lane, i)) take<false, true>(i); }
KERNEL
[numthreads(64, 1, 1)]
void csTakeRestDrawn(uint3 group : SV_GroupID, uint lane : SV_GroupIndex) { uint3 i; if (listedPixel(group, lane, i)) take<true, true>(i); }

// ---- lamps ----
// What is small and far brighter than all about it, a lamp at night or a glint on water, is met by few of a pixel's places or by none: its disc would have a grain
// and a rim in steps. So its light is taken out of the view, down to the mean of what lies about it, by 4 x 4 pixels, and each pixel that the disc of
// these comes to asks for them by themselves: how long it lies in the disc while the shutter is open, and what stands before them on its line there.
// Small is what is so beside its disc: something as wide as that is met by enough of the places, and has parts that hide one another.
static const float2 kBrighter = float2(4.0, 2.5), kMoreThan = float2(8.0, 4.0);  // times the mean about it, and so much more for all of it; and the same of what is hidden, of whose mean less is known
static const float kLeastLamp = 0.5;  // and at least so bright (1 is what most looks show as nearly white)
Lamp* lampAt(uint k) { return (Lamp*)(refs()->lamps + 1) + k; }
LampSum* sumAt(uint k) { return (LampSum*)lampAt(lens()->room.x) + k; }
uint2* lampsIn() { const uint2 n = tilesOfView(); return (uint2*)(refs()->shine + n.x * n.y); }  // of each tile of the view: its first lamp, and how many
uint* overLamps() { const uint2 n = tilesOfView(); return (uint*)(lampsIn() + n.x * n.y); }  // a dispatch over them
uint* lampsOfTiles() { return (uint*)(refs()->lampTiles + 1); }
uint* tilesWithLamps() { const uint2 n = tilesOfPicture(); return lampsOfTiles() + n.x * n.y; }
uint2* lampEntries() { const uint2 n = tilesOfPicture(); return (uint2*)(lampsOfTiles() + 2u * n.x * n.y); }
static const float kStreak = 6.0;
uint sideOf(float disc) { return disc > 48.0 ? 16u : disc > 20.0 ? 8u : 4u; }  // how wide a cell is of whose light one lamp is made, px
float wayOfLamp(Lamp x) { return length(x.at[0] - x.at[1]) + length(x.at[2] - x.at[1]); }
groupshared float4 sharedLamps[2][256];  // of the near part and of the far one: what is taken out, and its disc
groupshared float sharedMean;
groupshared float3 sharedRow[16];
groupshared uint sharedMany, sharedBase;
groupshared uint sharedKept, sharedLow[2], sharedHigh[2];  // the last two: the least disc of what is taken out and the largest
KERNEL
[numthreads(16, 16, 1)]
void csShine(uint3 i : SV_DispatchThreadID, uint3 group : SV_GroupID, uint3 in : SV_GroupThreadID, uint k : SV_GroupIndex) {
    float3 its = 0.0;  // of all of the pixel; and of what lies farthest in it, and the disc of that
    if (all(i.xy < lens()->size)) {
        // What is hidden counts too: of a bright wall behind a rail little shows, and yet it is no lamp.
        const float4 near = refs()->near.Load(int3(i.xy, 0)), far = refs()->far.Load(int3(i.xy, 0)), d = refs()->discs.Load(int3(i.xy, 0));
        const float behind = dot(far.rgb, kLuminance);
        its.x = max(dot(near.rgb + far.rgb * (1.0 - near.a), kLuminance), behind);
        const bool two = d.w < 0.0 && far.a > 0.5;
        its.y = two || near.a <= kNone ? behind : dot(near.rgb, kLuminance) / near.a; its.z = clamp(two || near.a <= kNone ? d.y : d.x, -1e4, 1e4);
    }
    sharedLamps[0][k].xyz = its;
    GroupMemoryBarrierWithGroupSync();
    if (in.y == 0u) {
        float3 row = 0.0;
        for (uint j = 0; j < 16u; ++j) row += sharedLamps[0][16u * j + in.x].xyz;
        sharedRow[in.x] = row;
    }
    GroupMemoryBarrierWithGroupSync();
    if (k == 1u && all(group.xy == 0u)) { uint* to = overLamps(); to[0] = 0u; to[1] = 1u; to[2] = 1u; }
    if (k != 0u || any(group.xy >= tilesOfView())) return;
    float3 all_ = 0.0;
    for (uint j = 0; j < 16u; ++j) all_ += sharedRow[j];
    all_ /= 256.0;
    refs()->shine[ownIndex(group.xy)] = float2(all_.x, asfloat(packHalf2(min(all_.y, 6e4), all_.z)));
}
// How much nearer the surface comes on which a lamp is, about it: as far as it goes on without a leap.
float reliefOf(Kept* r, uint2 from, uint part, uint set, float disc) {
    float most = 0.0;
    for (uint way = 0; way < 4u; ++way) {
        float last = disc;
        for (int k = 1; k < 13; ++k) {
            const int2 q = int2(from) + (way == 0u ? int2(1, 0) : way == 1u ? int2(-1, 0) : way == 2u ? int2(0, 1) : int2(0, -1)) * k;
            if (any(q < 0) || any(q >= int2(lens()->size))) break;
            const float4 d = r->discs[uint2(q)];
            if (d.w < 0.0) break;  // an edge
            const uint2 sets = r->sets[uint2(q)];
            const float next = sets.x == set && d.z > kNone && (sets.y != set || abs(d.x - last) < abs(d.y - last)) ? d.x : sets.y == set ? d.y : 1e4;
            if (abs(next - last) > 0.05 * abs(last) + 0.25) break;
            last = next; most = max(most, next - disc);
        }
    }
    return most;
}
// The mean of the view about a pixel, over about as much as the disc is wide.
float meanAbout(float2 at, float disc, float wide) {
    const float2 on = at / float(kTile) - 0.5, f = frac(on);
    const int2 low = int2(floor(on)), most = int2(tilesOfView()) - 1;
    float2 row = 0.0;
    for (uint k = 0; k < 4u; ++k) {
        const uint2 e = uint2(k & 1u, k >> 1u);
        row[e.y] += refs()->shine[ownIndex(uint2(clamp(low + int2(e), int2(0), most)))].x * (e.x == 0u ? 1.0 - f.x : f.x);
    }
    return lerp(lerp(row.x, row.y, f.y), wide, saturate((abs(disc) - 8.0) / 24.0));
}
// The mean of what is hidden over 5 x 5 tiles, where that is there about as far off as something with that disc or farther. What stands nearer is not beside
// it: a window behind a face lies in a dark street, whatever light is on the face. And of what isn't known there nothing is said, it counts as dark.
float meanHidden(int2 tile, float disc) {
    const int2 all_ = int2(tilesOfView());
    float about = 0.0, n = 0.0;
    [loop] for (int j = 0; j < 25; ++j) {
        const int2 q = tile + int2(j % 5, j / 5) - 2;
        if (any(q < 0) || any(q >= all_)) continue;
        const float2 far = unpackHalf2(asuint(refs()->shine[ownIndex(uint2(q))].y));
        about += far.x * saturate(1.0 - (far.y - disc) / max(abs(disc), 4.0)); n += 1.0;
    }
    return about / max(n, 1.0);
}
// How much of its light is taken out: down to the mean, and little of what is hardly bright enough, or hardly soft.
float lampOf(float4 light, float share, float disc, float2 at, float wide, bool hidden) {
    const float y = dot(light.rgb, kLuminance) / max(share, 1e-3);
    if (share <= kNone || abs(disc) < kSoft || y <= kLeastLamp) return 0.0;
    const float mean = max(hidden ? meanHidden(int2(at / float(kTile)), disc) : lerp(meanAbout(at, disc, wide), wide, saturate(y - 1.0)), 0.02), times = y / mean, least = hidden ? kBrighter.y : kBrighter.x, more = hidden ? kMoreThan.y : kMoreThan.x;  // of what is brighter than white each place shows
    return max(1.0 - lerp(least, 1.0, saturate((times - least) / more)) / times, 0.0) * smoothstep(kSoft, 4.0, abs(disc));
}
KERNEL
[numthreads(16, 16, 1)]
void csLamps(uint3 i : SV_DispatchThreadID, uint3 group : SV_GroupID, uint3 in : SV_GroupThreadID, uint k : SV_GroupIndex) {
    Kept* r = kept();
    Lamps* lamps = r->lamps;
    const int2 tiles_ = int2(tilesOfView());
    if (k == 0u) {
        float2 about = 0.0;
        for (int j = 0; j < 25; ++j) { const int2 q = int2(group.xy) + int2(j % 5, j / 5) - 2; if (all(q >= 0) && all(q < tiles_)) about += float2(r->shine[ownIndex(uint2(q))].x, 1.0); }
        sharedMean = about.x / max(about.y, 1.0);
        sharedKept = 0u; sharedMany = 0u;
        sharedLow = { ~0u, ~0u }; sharedHigh = { 0u, 0u };
        if (all(group.xy == 0u)) lamps->room = lens()->room;
    }
    GroupMemoryBarrierWithGroupSync();
    const float mean = sharedMean;
    const bool here = all(i.xy < lens()->size);
    float4 near = 0.0, far = 0.0;
    float2 out_ = 0.0;
    bool alone = false;  // the far part is the near one once more
    sharedLamps[0][k] = 0.0; sharedLamps[1][k] = 0.0;
    // Of what is hidden nothing is known here but that it may be there: the brightest pixel that shows says nothing of it, so it is looked at in each tile.
    if (here) {
        near = r->near[i.xy]; far = r->far[i.xy];
        const float4 d = r->discs[i.xy];
        const uint2 sets = r->sets[i.xy];
        alone = d.z >= 0.996 && d.x == d.y && sets.x == sets.y;
        const bool two = d.w < 0.0 && !alone && far.a > 0.5;
        out_ = float2(lampOf(near, near.a, d.x, float2(i.xy) + 0.5, mean, false), two ? lampOf(far, 1.0, d.y, float2(i.xy) + 0.5, mean, true) : 0.0);
        sharedLamps[0][k] = float4(near.rgb * out_.x, d.x);
        sharedLamps[1][k] = float4(far.rgb * out_.y, d.y);
        if (out_.x > 0.0) { InterlockedMin(sharedLow[0], asuint(abs(d.x))); InterlockedMax(sharedHigh[0], asuint(abs(d.x))); }
        if (out_.y > 0.0) { InterlockedMin(sharedLow[1], asuint(abs(d.y))); InterlockedMax(sharedHigh[1], asuint(abs(d.y))); }
    }
    GroupMemoryBarrierWithGroupSync();
    // The larger the disc, the more of what lies side by side is one lamp: its rim is as soft as the lamp is wide.
    uint2 wide = 4u;  // of the one part, and of the other
    for (uint e = 0; e < 2u; ++e) { const float low = asfloat(sharedLow[e]); if (sharedLow[e] != ~0u && asfloat(sharedHigh[e]) < 1.25 * low) wide[e] = sideOf(low); }
    const uint part = k >> 4u;
    const uint2 cell = uint2(k & 3u, k >> 2u & 3u) * wide[part & 1u];
    bool has_ = false;
    uint slot = 0u;
    Lamp its = {};
    if (k < 32u && all(cell < 16u)) {  // one of its cells, of the one part or of the other
        const uint side = wide[part];
        float3 light = 0.0;
        float2 at = 0.0;
        float disc = 0.0, much = 0.0, most = 0.0, square = 0.0, pixels = 0.0;
        uint2 from = 0u;
        [loop] for (uint j = 0; j < side * side; ++j) {
            const uint2 q = cell + uint2(j % side, j / side);
            const float4 x = sharedLamps[part][q.y * 16u + q.x];
            const float y = dot(x.rgb, kLuminance);
            if (y <= 0.0) continue;
            light += x.rgb; at += y * (float2(group.xy * 16u + q) + 0.5); disc += y * x.a; much += y; pixels += 1.0; square += y * dot(float2(q) + 0.5, float2(q) + 0.5);
            if (y > most) { most = y; from = group.xy * 16u + q; }
        }
        if (much > 0.0) {
            at /= much; disc /= much;
            const float2 in_ = at - float2(group.xy * 16u);
            const float half_ = sqrt(1.5 * max(square / much - dot(in_, in_), 0.0) + 0.25);  // of a square as wide
            const float over_ = 1.0 / (kPi * disc * disc);
            // What a pixel gets of it alone is seen beside what is there. Of a cell that is small because the tile holds other discs too it is asked by as much less.
            // And of what is hidden a smaller copy's cell shows what is known there for all of it (csLess), so a bright strip counts for as much, too.
            const float part_ = min(float(side) / float(sideOf(abs(disc))), 1.0);
            if (much * (part == 1u ? float(side * side) / pixels : 1.0) * over_ > 0.01 * (mean + 0.05) * part_ * part_) {
                const uint2 sets = r->sets[from];
                const uint set = part == 0u ? sets.x : sets.y;
                const float deep = deepOf(disc);
                Lamp x = {};
                x.light = light * over_; x.half_ = half_; x.before = reliefOf(r, from, part, set, disc);
                float2 low = 1e9, high = -1e9;
                for (uint e = 0; e < 3u; ++e) {
                    const float2 then = e == 0u ? lens()->open : e == 1u ? lens()->middle : lens()->close;
                    float3 there = float3(at, deep);
                    if (bends(set)) { if (part == 0u && e != 1u) { const float4 way = wayAt(from, set, 0u); there.xy += e == 0u ? way.xy : way.zw; } }
                    else if (posesIn(set) > 1u) there = goes(poseAt(rowsOf(r->posed), set, 0.5 * float(e)), at, deep);
                    x.at[e] = clamp(there.xy, -16384.0, 16384.0);
                    x.disc[e] = then.x * there.z + then.y;
                    x.reach = max(x.reach, abs(x.disc[e]) + half_ + 0.5);
                    low = min(low, x.at[e]); high = max(high, x.at[e]);
                }
                const float2 margin = float(lens()->margin), first_ = clamp((low - x.reach - margin) / 16.0, 0.0, float2(tilesOfPicture())), last_ = clamp((high + x.reach - margin) / 16.0, -1.0, float2(tilesOfPicture()) - 1.0);
                const int2 span = max(int2(floor(last_)) - int2(floor(first_)) + 1, 0);
                // What goes over many of its discs is a streak, which so few moments don't make: that is the places' still.
                const bool streak = wayOfLamp(x) > kStreak * max(abs(disc), 1.0);
                if (!streak) InterlockedOr(sharedKept, 1u << k);
                if (!streak && all(span > 0)) { InterlockedAdd(sharedMany, 1u, slot); has_ = true; its = x; }  // else its disc doesn't come to the picture, and no place has to look for it
            }
        }
    }
    GroupMemoryBarrierWithGroupSync();
    if (k == 0u && all(int2(group.xy) < tiles_)) {
        const uint many = sharedMany;
        uint base = 0u;
        if (many != 0u) {
            InterlockedAdd(lamps->n, many, base);
            InterlockedMax(overLamps()[0], (min(base + many, lens()->room.x) + 63u) / 64u);
        }
        sharedBase = base;
        lampsIn()[ownIndex(group.xy)] = uint2(base, many);
    }
    GroupMemoryBarrierWithGroupSync();
    if (has_ && sharedBase + slot < lens()->room.x) *lampAt(sharedBase + slot) = its;
    if (!here) return;
    const uint2 of = uint2(in.x / wide.x + 4u * (in.y / wide.x), 16u + in.x / wide.y + 4u * (in.y / wide.y));  // what is too faint stays in the view
    if (out_.x > 0.0 && (sharedKept >> of.x & 1u) != 0u) {
        r->near[i.xy] = float4(near.rgb * (1.0 - out_.x), near.a);
        if (alone) r->far[i.xy] = float4(far.rgb * (1.0 - out_.x), far.a);  // or a smaller copy's cell would show it there still
    }
    if (out_.y > 0.0 && (sharedKept >> of.y & 1u) != 0u) r->far[i.xy] = float4(far.rgb * (1.0 - out_.y), far.a);
}
// Nearer than this, px of disc, stands what may hide some of it: not what it lies on.
float untilOf(Lamp x) { return x.disc[1] + max(0.5 + 0.06 * abs(x.disc[1]), x.before + 0.4); }
float bowOf(Lamp x) { return 0.125 * length(x.at[0] - 2.0 * x.at[1] + x.at[2]); }  // how far its way lies beside the two straight ones between its three places
float2 onSegment(float2 a, float2 b, float2 p) { const float2 d = b - a; return a + d * saturate(dot(p - a, d) / max(dot(d, d), 1e-6)); }
// The lines from a square of the view to a lamp of the disc `c`, px: the square's middle and half of it, and the same of where the lamp is.
struct ToLamp {
    float2 middle, half_, lamp, wide;
    float c;
    // The square over the view that they pass at the disc d.
    float2 at(float d, out float2 half) {
        const float s = d / (abs(c) < 0.5 ? (c < 0.0 ? -0.5 : 0.5) : c);
        half = half_ * abs(1.0 - s) + wide * abs(s);
        return middle + (lamp - middle) * s;
    }
};
// The level of the view where these squares of it lie in four cells each way, and those.
uint cellsOf(float2 low, float2 high, uint most, out int2 from, out int2 to) {
    const float2 size = max(high - low, 1.0);
    const uint l = clamp(uint(ceil(log2(max(size.x, size.y) / 3.0))), 1u, most);
    from = max(int2(floor(low)) >> l, int2(0)); to = min(int2(floor(high)) >> l, int2(whole() >> l) - 1);
    return l;
}
// Whether nothing nearer than the disc `until` is met by any of them. `first`: the nearest that there is; `moves`: how far it goes over the view meanwhile, px.
// They come from there step by step, and meet what is about as near as they are, or farther: what is nearer they have passed.
bool openTo(ToLamp to, float first, float until, float moves) {
    static const uint kSteps = 4u;
    [loop] for (uint k = 0; k < kSteps; ++k) {
        const float a = lerp(first, until, float(k) / float(kSteps)), b = lerp(first, until, float(k + 1u) / float(kSteps));
        float2 ha, hb;
        const float2 pa = to.at(a, ha), pb = to.at(b, hb);
        int2 from, last;
        const uint l = cellsOf(min(pa - ha, pb - hb) - moves - 1.0, max(pa + ha, pb + hb) + moves + 1.0, kLevels - 1u, from, last);
        if (any(last - from > 7)) return false;
        const float nearer = max(b - 1.0, until);
        [loop] for (int y = from.y; y <= last.y; ++y) [loop] for (int x = from.x; x <= last.x; ++x) if (refs()->bounds.Load(int3(boundsAt(l) + int2(x, y), 0)).x > nearer) return false;
    }
    return true;
}
// Whether they all end at a surface nearer than that: from where it lies behind all of them to where it lies before all of them it goes on over the
// view that they pass. A step in it that is as small as what isn't told of between two things that touch, a lid and its eye, is no gap there; nor is a
// greater one where all that is known to lie behind it is nearer than that, too.
bool hiddenFrom(ToLamp to, float until, float moves) {
    float before = 0.0, behind = 1e9;  // the two discs
    bool found = false;
    [loop] for (uint k = 0; k < 7u; ++k) {
        float2 ha, hb;
        const float2 pa = to.at(before, ha), pb = found ? to.at(behind, hb) : pa;
        if (!found) hb = ha;
        const float2 low = min(pa - ha, pb - hb) - moves - 1.0, high = max(pa + ha, pb + hb) + moves + 1.0;
        if (any(low < 0.0) || any(high >= float2(lens()->size))) return false;
        int2 from, last;
        const uint l = cellsOf(low, high, kLevels - 2u, from, last);
        if (any(last - from > 7)) return false;
        float nearest = -1e9, farthest = 1e9, above[8];
        bool even = true, deep = true;
        [loop] for (int y = from.y; y <= last.y; ++y) {
            float beside = 0.0;
            [loop] for (int x = from.x; x <= last.x; ++x) {
                const float4 b = refs()->bounds.Load(int3(boundsAt(l) + int2(x, y), 0));
                nearest = max(nearest, b.x);
                if (!found) continue;
                const bool full = refs()->discs.Load(int3(levelAt(l) + int2(x, y), 0)).z > 0.996;
                farthest = min(farthest, full ? b.y : b.w); deep = deep && b.w > until;
                const float step = 2.5 + 0.06 * abs(b.y);
                even = even && full && b.x - b.y < step && (x == from.x || abs(b.y - beside) < step) && (y == from.y || abs(b.y - above[x - from.x]) < step);
                beside = above[x - from.x] = b.y;
            }
        }
        if (!even && !deep || nearest <= until) return false;
        if (!found) {
            found = k > 0u && nearest <= before + 0.1;
            if (!found) before = nearest; else behind = farthest - 0.05;
            if (!found && k > 3u) return false;
        } else if (farthest > behind) return behind > until;
        else behind = farthest - 0.05;
    }
    return false;
}
float lightOfLamp(Lamp x) { return dot(x.light, kLuminance); }
// Whether two are of one lamp, or lie so near each other that their discs are one with a rim as soft as both are wide.
bool beside(Lamp a, Lamp b) {
    const float disc = abs(a.disc[1]);
    if (abs(a.disc[1] - b.disc[1]) > 0.04 * disc + 0.3 || distance(a.at[1], b.at[1]) > min(a.half_ + b.half_ + 3.0, min(0.25 * disc, 12.0))) return false;
    return distance(a.at[0] - a.at[1], b.at[0] - b.at[1]) < 1.5 && distance(a.at[2] - a.at[1], b.at[2] - b.at[1]) < 1.5;
}
bool stronger(Lamp a, Lamp b) {
    const float x = lightOfLamp(a), y = lightOfLamp(b);
    if (x != y) return x > y;
    if (a.at[1].y != b.at[1].y) return a.at[1].y > b.at[1].y;
    return a.at[1].x != b.at[1].x ? a.at[1].x > b.at[1].x : a.disc[1] > b.disc[1];
}
static const float kSumParts = 65536.0, kAtParts = 4096.0, kSquareParts = 1024.0;
// The strongest of those beside it that is stronger than it, or, `leads`, of those of them that lead: or ~0.
uint strongest(uint of, Lamp x, bool leads) {
    uint best = ~0u;
    Lamp its = x;
    const int2 tile = int2(x.at[1] / float(kTile)), most = int2(tilesOfView());
    const uint room = lens()->room.x;
    [loop] for (int k = 0; k < 9; ++k) {
        const int2 q = tile + int2(k % 3, k / 3) - 1;
        if (any(q < 0) || any(q >= most)) continue;
        const uint2 in = lampsIn()[ownIndex(uint2(q))];
        [loop] for (uint j = in.x; j < min(in.x + in.y, room); ++j) {
            if (j == of) continue;
            const Lamp y = *lampAt(j);
            if ((leads && y.kind != kLeads) || !beside(x, y) || !stronger(y, its)) continue;
            best = j; its = y;
            if (!leads) return best;
        }
    }
    return best;
}
KERNEL
[numthreads(64, 1, 1)]
void csLead(uint3 i : SV_DispatchThreadID) {
    if (i.x >= min(refs()->lamps->n, lens()->room.x)) return;
    if (strongest(i.x, *lampAt(i.x), false) == ~0u) lampAt(i.x)->kind = kLeads;
    *sumAt(i.x) = {};
}
KERNEL
[numthreads(64, 1, 1)]
void csJoin(uint3 i : SV_DispatchThreadID) {
    if (i.x >= min(refs()->lamps->n, lens()->room.x)) return;
    const Lamp x = *lampAt(i.x);
    if (x.kind == kLeads) return;
    const uint to = strongest(i.x, x, true);
    if (to == ~0u) return;
    const Lamp y = *lampAt(to);
    LampSum* sum = sumAt(to);
    const float whole_ = lightOfLamp(y), w = lightOfLamp(x) / whole_;
    const float2 aside = x.at[1] - y.at[1];
    [ForceUnroll] for (uint k = 0; k < 3u; ++k) InterlockedAdd(sum->light[k], uint(x.light[k] / whole_ * kSumParts + 0.5));
    [ForceUnroll] for (uint k = 0; k < 2u; ++k) InterlockedAdd(sum->at[k], int(round(w * aside[k] * kAtParts)));
    InterlockedAdd(sum->much, uint(w * kSumParts + 0.5));
    InterlockedAdd(sum->square, uint(w * (dot(aside, aside) + max(x.half_ * x.half_ - 0.25, 0.0) / 1.5) * kSquareParts + 0.5));
    InterlockedMax(sum->before, asuint(x.before));
    lampAt(i.x)->kind = kJoined;
}
KERNEL
[numthreads(64, 1, 1)]
void csLampTiles(uint3 i : SV_DispatchThreadID) {
    LampTiles* to_ = refs()->lampTiles;
    if (i.x >= min(refs()->lamps->n, lens()->room.x)) return;
    Lamp x = *lampAt(i.x);
    if (x.kind == kJoined) return;
    { uint o_; InterlockedAdd(refs()->lamps->pad[0], 1u, o_); }  // trial
    const LampSum sum = *sumAt(i.x);
    if (sum.much != 0u) {
        const float more = float(sum.much) / kSumParts, by = 1.0 / (1.0 + more), own_ = lightOfLamp(x);
        const float2 aside = float2(sum.at[0], sum.at[1]) / kAtParts * by;
        const float square = (max(x.half_ * x.half_ - 0.25, 0.0) / 1.5 + float(sum.square) / kSquareParts) * by - dot(aside, aside);
        x.light += float3(sum.light[0], sum.light[1], sum.light[2]) / kSumParts * own_;
        x.half_ = sqrt(1.5 * max(square, 0.0) + 0.25); x.before = max(x.before, asfloat(sum.before));
        x.reach = 0.0;
        [ForceUnroll] for (uint e = 0; e < 3u; ++e) { x.at[e] += aside; x.reach = max(x.reach, abs(x.disc[e]) + x.half_ + 0.5); }
        *lampAt(i.x) = x;
    }
    const float margin = float(lens()->margin), bow = bowOf(x);
    const int2 tiles_ = int2(tilesOfPicture());
    const int2 low = clamp(int2(floor((min(min(x.at[0], x.at[1]), x.at[2]) - x.reach - bow - margin) / 16.0)), int2(0), tiles_);
    const int2 high = clamp(int2(floor((max(max(x.at[0], x.at[1]), x.at[2]) + x.reach + bow - margin) / 16.0)), int2(-1), tiles_ - 1);
    uint* heads = lampsOfTiles();
    uint2* nodes = lampEntries();
    [loop] for (int y = low.y; y <= high.y; ++y) [loop] for (int c = low.x; c <= high.x; ++c) {
        const float2 middle = (float2(c, y) + 0.5) * 16.0 + margin;
        const float2 a = abs(onSegment(x.at[0], x.at[1], middle) - middle), b = abs(onSegment(x.at[1], x.at[2], middle) - middle);
        if (min(length(max(a - 8.0, 0.0)), length(max(b - 8.0, 0.0))) > x.reach + bow) continue;
        const uint tile = uint(y * tiles_.x + c);
        uint node, before;
        InterlockedAdd(to_->used, 1u, node);
        if (node >= lens()->room.y) return;
        InterlockedExchange(heads[tile], node + 1u, before);
        nodes[node] = uint2(i.x, before);
        if (before == 0u) {
            uint to;
            InterlockedAdd(to_->tiles[0], 1u, to);
            InterlockedMax(to_->tiles[1], 1u); InterlockedMax(to_->tiles[2], 1u);
            tilesWithLamps()[to] = uint(c) | uint(y) << 16u;
        }
    }
}

static const float kHidden = 1e-4;  // what is hidden counts for so little beside what shows
// A level, 1 to kLevels - 1: each 2 x 2 cells of the one before told apart again into what is near and what is far; and the bounds, the
// nearest and the farthest disc of the near parts and of the far ones.
KERNEL
[numthreads(8, 8, 1)]
void csLess(uint3 i : SV_DispatchThreadID) {
    const uint l = g.which;
    if (any(i.xy >= whole() >> l)) return;
    Refs* r = refs();
    const DescriptorHandle<RWTexture2D<float4>> nears = kept()->near, fars = kept()->far, discs = kept()->discs, bounds = kept()->bounds;
    const DescriptorHandle<RWTexture2D<uint2>> sets = kept()->sets;
    const int2 from = levelAt(l - 1u), to = levelAt(l) + int2(i.xy);
    if (l + 1u < kLevels) {
        float4 near[4], far[4];
        uint2 set[4];
        float c[8], w[8];
        for (uint k = 0; k < 4u; ++k) {
            const int2 q = from + int2(2u * i.xy + uint2(k & 1u, k >> 1u));
            const float4 d = discs[q];
            near[k] = nears[q]; far[k] = fars[q]; set[k] = sets[q];
            c[2u * k] = d.x; w[2u * k] = near[k].a; c[2u * k + 1u] = d.y; w[2u * k + 1u] = 1.0 - near[k].a;
        }
        float cut = -1e9, gap = 0.5 * float(1u << l);  // what lies so far apart parts by half a cell of this level
        for (uint a = 0; a < 8u; ++a) {
            if (w[a] < 0.02) continue;
            float next = -1e9;
            for (uint b = 0; b < 8u; ++b) if (w[b] >= 0.02 && c[b] < c[a] && c[b] > next) next = c[b];
            if (next > -1e8 && c[a] - next > gap) { gap = c[a] - next; cut = (c[a] + next) * 0.5; }
        }
        const bool drawn = lens()->drawn != 0u;
        float4 n = 0.0, f = 0.0, drawnN = 0.0, drawnF = 0.0;
        float cn = 0.0, cf = 0.0, wf = 0.0, mostN = 0.0, mostF = 0.0;
        uint2 who = kNothing;
        // Of what is hidden the cell keeps one thing, the softest: who reads so large a cell is on the way to one as soft.
        float softest = 0.0;
        for (uint k = 0; k < 4u; ++k) if (((c[2u * k] > cut && c[2u * k + 1u] <= cut) || cut < -1e8) && w[2u * k] > 0.0 && abs(c[2u * k + 1u]) > abs(softest)) softest = c[2u * k + 1u];
        for (uint k = 0; k < 4u; ++k) {
            const float a = w[2u * k], v = w[2u * k + 1u], ca = c[2u * k], cb = c[2u * k + 1u];
            const bool first = a > 0.0 && ca > cut, second = cb > cut && far[k].a > 0.5;  // the empty background is nobody's near part
            if (first) { n += near[k]; cn += ca * a; }
            else if (a > 0.0) { f += near[k]; wf += a; cf += ca * a; }
            if (second) { n += float4(far[k].rgb * v, v); cn += cb * v; }
            else { f += far[k] * v; wf += v; cf += cb * v; }
            const bool hides = ((first && !second) || cut < -1e8) && abs(cb - softest) < 0.5 * float(1u << l) + 0.5;
            if (drawn) {
                const int2 q = from + int2(2u * i.xy + uint2(k & 1u, k >> 1u)) + below().xy;
                const float4 one = nears[q], other = fars[q];
                if (first) drawnN += one; else drawnF += one;
                if (second) drawnN += other * v; else drawnF += other * v;
                if (hides) drawnF += other * (a * kHidden);
            }
            if (first && a > mostN) { mostN = a; who.x = set[k].x; }
            if (second && v > mostN) { mostN = v; who.x = set[k].y; }
            if (!first && a > mostF) { mostF = a; who.y = set[k].x; }
            if (!second && v > mostF) { mostF = v; who.y = set[k].y; }
            if (hides) {  // what the near part hides, where nothing shows it
                f += far[k] * (a * kHidden); wf += a * kHidden; cf += cb * (a * kHidden);
                if (a * kHidden > mostF) { mostF = a * kHidden; who.y = set[k].y; }
            }
        }
        const float near_ = n.a > 0.016 ? cn / n.a : cf / max(wf, 1e-6);
        nears[to] = n * 0.25;
        fars[to] = f / max(wf, 1e-6);
        if (drawn) { nears[to + below().xy] = drawnN * 0.25; fars[to + below().xy] = drawnF / max(wf, 1e-6); }
        discs[to] = float4(near_, wf > 1e-6 ? cf / wf : cn / max(n.a, 1e-6), n.a * 0.25, 0.0);
        sets[to] = who;
    }
    float4 o = float4(-2e4, 2e4, -2e4, 2e4);
    for (uint k = 0; k < 4u; ++k) {
        const int2 q = int2(2u * i.xy + uint2(k & 1u, k >> 1u));
        const float4 b = l == 1u ? discs[q].xxyy : bounds[boundsAt(l - 1u) + q];
        o = float4(max(o.x, b.x), min(o.y, b.y), max(o.z, b.z), min(o.w, b.w));
    }
    bounds[boundsAt(l) + int2(i.xy)] = o;
}

// ---- what is transparent before it ----
KERNEL
[numthreads(8, 8, 1)]
void csTakePane(uint3 i : SV_DispatchThreadID) {
    if (any(i.xy >= whole())) return;
    Refs* r = refs();
    const int3 at = int3(min(i.xy, lens()->size - 1u), 0);
    const float2 near = r->glassNear.Load(at);
    float4 light = 0.0, drawn = 0.0;
    float disc = 0.0, there = 0.0;
    uint set = kNothing;
    if (near.x > 0.0) {
        light = r->glass.Load(at);
        if ((r->panes & 2u) != 0u) {
            drawn = r->glassDisplay.Load(at);
            const float takes = drawn.a;  // all that is taken, and what of it no light comes from
            drawn.a -= light.a; light.a = takes;
        }
        if ((r->panes & kPaneMirrors) != 0u) light.rgb = max(light.rgb + turnedMean<true>(at), 0.0);
        disc = lens()->middle.x * depthOf(near.x, r->posed->range) + lens()->middle.y;
        set = setsOf(r->posed)[drawOf(near.y)];
        there = 1.0;
    }
    written()->pane.Store(i.xy, light);
    if (lens()->drawn != 0u) written()->pane.Store(i.xy + below().xy, drawn);
    written()->paneDiscs.Store(i.xy, float4(disc, -1e5, there, 0.0));
    written()->paneSets.Store(i.xy, uint2(set));
}
KERNEL
[numthreads(8, 8, 1)]
void csLessPane(uint3 i : SV_DispatchThreadID) {
    const uint l = g.which;
    if (any(i.xy >= whole() >> l)) return;
    const DescriptorHandle<RWTexture2D<float4>> pane = kept()->pane, discs = kept()->paneDiscs, bounds = kept()->paneBounds;
    const DescriptorHandle<RWTexture2D<uint2>> sets = kept()->paneSets;
    const int2 from = levelAt(l - 1u), to = levelAt(l) + int2(i.xy);
    float4 light = 0.0, drawn = 0.0, o = float4(-2e4, 2e4, -2e4, 2e4);
    float disc = 0.0, there = 0.0, most = 0.0;
    uint set = kNothing;
    for (uint k = 0; k < 4u; ++k) {
        const int2 q = int2(2u * i.xy + uint2(k & 1u, k >> 1u));
        const float4 d = discs[from + q];
        light += 0.25 * pane[from + q];
        if (lens()->drawn != 0u) drawn += 0.25 * pane[from + q + below().xy];
        disc += d.x * d.z; there += d.z;
        if (d.z > most) { most = d.z; set = sets[from + q].x; }
        const float2 b = l == 1u ? (d.z > 0.0 ? d.xx : o.xy) : bounds[boundsAt(l - 1u) + q].xy;
        o.x = max(o.x, b.x); o.y = min(o.y, b.y);
    }
    if (l + 1u < kLevels) {
        pane[to] = light;
        if (lens()->drawn != 0u) pane[to + below().xy] = drawn;
        discs[to] = float4(disc / max(there, 1e-6), -1e5, 0.25 * there, 0.0);
        sets[to] = uint2(set);
    }
    bounds[boundsAt(l) + int2(i.xy)] = o;
}

// ---- the tiles ----
uint keyOf(float f) { const uint u = asuint(f); return (u >> 31u) != 0u ? ~u : u | 0x80000000u; }  // in the order of the numbers
float ofKey(uint k) { return asfloat((k >> 31u) != 0u ? k & 0x7fffffffu : ~k); }
static const float kSlow = 3.0;  // px: a longer way of what is in focus is followed (csAlong)
groupshared uint sharedLeast, sharedMost, sharedHidden, sharedShows, sharedFocus, sharedSets;
KERNEL
[numthreads(16, 16, 1)]
void csOwn(uint3 i : SV_DispatchThreadID, uint3 group : SV_GroupID, uint k : SV_GroupIndex) {
    Refs* r = refs();
    if (k == 0u) { sharedLeast = sharedHidden = sharedShows = keyOf(1e4); sharedMost = keyOf(0.0); sharedFocus = keyOf(-1.0); sharedSets = 0u; }
    GroupMemoryBarrierWithGroupSync();
    if (all(i.xy < lens()->size)) {
        const float4 d = r->discs.Load(int3(i.xy, 0));
        float least = 1e4, most = 0.0, shows = 1e4, focus = -1.0;
        if (d.z > kNone) {
            const float size = abs(d.x);
            if (size > kSharp) least = most = abs(keptOf(d.x));
            if (size < kSoft) focus = size;
            shows = d.x;
        }
        if (g.pane != 0u) {}
        else {
            const float size = abs(d.y), kept_ = abs(keptOf(d.y));
            if (size < kSoft) focus = max(focus, size);
            if (d.z < 0.996) { shows = min(shows, d.y); if (size > kSharp) { least = min(least, kept_); most = max(most, kept_); } }
            else if (size > kSharp) InterlockedMin(sharedHidden, keyOf(kept_));
        }
        const uint2 sets = r->sets.Load(int3(i.xy, 0));
        InterlockedOr(sharedSets, (d.z > kNone ? markOf(sets.x) : 0u) | (g.pane == 0u ? markOf(sets.y) : 0u));
        InterlockedMax(sharedFocus, keyOf(focus));
        InterlockedMin(sharedLeast, keyOf(least));
        InterlockedMax(sharedMost, keyOf(most));
        InterlockedMin(sharedShows, keyOf(shows));
    }
    GroupMemoryBarrierWithGroupSync();
    if (any(group.xy >= tilesOfView())) return;
    Own* to = r->own + ownIndex(group.xy);
    if (k == 0u) {
        const float4 b = r->bounds.Load(int3(boundsAt(4u) + int2(group.xy), 0));
        to->first = b.x; to->last = g.pane != 0u ? b.y : b.w; to->widest = ofKey(sharedMost); to->least = ofKey(sharedLeast);
        to->hidden = ofKey(sharedHidden); to->shows = ofKey(sharedShows);
        to->focus = ofKey(sharedFocus); to->seen = sharedSets;
    }
}
static const float kAlike = 1.0;  // px: ways of what bends that are one group
static const float kOneWay = 0.25;  // px: ways of poses that one walk will do for, and a little more where all is soft
// Which of a tile's poses goes most as this one does, that has no place of its own.
uint joined(Go own[kOwn], inout float aside[kOwn], uint set, float4 way, float2 at, float c) {
    const float deep = deepOf(c);
    const float4 mine = endsOf(set, way, at, deep);
    uint to = 0u;
    float least = 1e9;
    for (uint j = 0; j < kOwn; ++j) { const float off = mostOf(endsOf(own[j].set, own[j].way, at, deep) - mine); if (off < least) { least = off; to = j; } }
    aside[to] = max(aside[to], least);
    return to;
}
// Its poses: those of what shows and of what is hidden, which another point of the lens sees.
KERNEL
[numthreads(8, 8, 1)]
void csGoes(uint3 i : SV_DispatchThreadID) {
    if (any(i.xy >= tilesOfView())) return;
    Refs* r = refs();
    Own* to = r->own + ownIndex(i.xy);
    Go own[kOwn] = {};
    float aside[kOwn] = {};  // how far from its way another one goes that it stands for, px
    const float2 middle = float2(i.xy) * float(kTile) + 0.5 * float(kTile);
    uint n = 0u;
    for (uint k = 0; k < (g.pane != 0u ? 64u : 128u); ++k) {
        const int3 q = int3(levelAt(1u) + int2(i.xy) * 8 + int2(k & 7u, k >> 3u & 7u), 0);
        const float4 d = r->discs.Load(q);
        const bool far = k > 63u;
        if (!far && d.z < kNone) continue;
        const uint2 sets = r->sets.Load(q);
        const uint set = far ? sets.y : sets.x;
        const float c = far ? d.y : d.x;
        float4 way = 0.0;
        bool known = false;
        if (bends(set)) {  // its own way, of one of the four pixels; hidden, that of where it shows beside it, or of what stands before it if the two touch
            [loop] for (uint e = 0; e < 4u && !known; ++e) {
                const uint2 on = i.xy * kTile + 2u * uint2(k & 7u, k >> 3u & 7u) + uint2(e & 1u, e >> 1u);
                if (any(on >= lens()->size)) continue;
                const uint2 its = r->sets.Load(int3(on, 0));
                if (!far) { if (its.x == set) { way = wayAt(on, set, g.pane); known = true; } continue; }
                if (its.y != set) continue;
                way = wayAt(on, set, 0u);
                const float4 both = r->discs.Load(int3(on, 0));
                if (all(way == 0.0) && bends(its.x) && both.x - both.y < 0.6 + 0.04 * abs(both.x)) way = wayAt(on, its.x, 0u);
                known = any(way != 0.0);
            }
        }
        uint j = 0u, like = kOwn;
        float least = 1e9;
        for (; j < n; ++j) if (own[j].set == set) {
            if (!bends(set)) break;
            const float4 off = abs(own[j].way - way);
            const float much = known ? max(max(off.x, off.y), max(off.z, off.w)) : 0.0;
            if (much < least) { least = much; like = j; }
        }
        if (bends(set)) { j = like < kOwn && (least < kAlike || n == kOwn) ? like : n; if (j < n) aside[j] = max(aside[j], least); }
        if (j == n && n == kOwn) j = joined(own, aside, set, way, middle, c);
        if (j < n) { own[j].first = max(own[j].first, c); own[j].last = min(own[j].last, c); own[j].marks |= markOf(set); }
        else own[n++] = { c, c, set, 0.0, float4(0), way, markOf(set) };
    }
    // A thing as thin as a pixel may be nobody's most in its cells of two: then each pixel is looked at for what is missing.
    uint missing = to->seen;
    for (uint j = 0; j < n; ++j) missing &= ~own[j].marks;
    for (uint k = 0; k < 512u && missing != 0u; ++k) {
        const uint2 on = i.xy * kTile + uint2(k & 15u, k >> 4u & 15u);
        const bool far = k > 255u;
        if (any(on >= lens()->size) || (far && g.pane != 0u)) continue;
        const uint2 sets = r->sets.Load(int3(on, 0));
        const uint set = far ? sets.y : sets.x;
        if ((markOf(set) & missing) == 0u) continue;
        const float4 d = r->discs.Load(int3(on, 0));
        if (!far && d.z <= kNone) continue;
        const float c = far ? d.y : d.x;
        const float4 way = bends(set) && !far ? wayAt(on, set, g.pane) : float4(0);
        uint j = 0u;
        while (j < n && own[j].set != set) ++j;
        if (j == n && n == kOwn) j = joined(own, aside, set, way, middle, c);
        if (j < n) { own[j].first = max(own[j].first, c); own[j].last = min(own[j].last, c); own[j].marks |= markOf(set); }
        else own[n++] = { c, c, set, 0.0, float4(0), way, markOf(set) };
    }
    float much = 0.0, light = 0.0, square = 0.0;
    for (uint k = 0; k < (g.pane != 0u ? 16u : 32u); ++k) {
        const int3 q = int3(levelAt(2u) + int2(i.xy) * 4 + int2(k & 3u, k >> 2u & 3u), 0);
        const float a = r->discs.Load(q).z, w = k < 16u ? a : 1.0 - a;
        if (w <= 0.02) continue;
        float y = dot((k < 16u ? (g.pane != 0u ? r->pane.Load(q) : r->near.Load(q)) / max(a, 1e-3) : r->far.Load(q)).rgb, kLuminance);
        if (lens()->drawn != 0u) {  // a colour that no light makes counts as the light that would show like it
            const int3 low = q + below();
            const float shown = saturate(dot((k < 16u ? (g.pane != 0u ? r->pane.Load(low) : r->near.Load(low)) / max(a, 1e-3) : r->far.Load(low)).rgb, kLuminance));
            y += shown / max(1.0 - shown, 0.05);
        }
        much += w; light += w * y; square += w * y * y;
    }
    to->much = much; to->light = light; to->square = square;
    float reach = 0.0;
    for (uint j = 0; j < n; ++j) {
        Go go = own[j];
        go.first = min(go.first + 0.3, to->first + 1e-4); go.last = max(go.last - 0.3, to->last - 1e-4);  // of means over 2 x 2 pixels
        const uint moments = bends(go.set) ? 5u : clamp(posesIn(go.set), 1u, 9u);
        float2 lo = 0.0, hi = 0.0, turns = 0.0;  // the last: how much farther another place of the tile goes
        for (uint m = 0; m < moments; ++m) {
            const float t = float(m) / float(max(moments, 2u) - 1u);
            if (bends(go.set)) { const float2 by = onWay(go.way.xy, go.way.zw, 2.0 * t - 1.0); lo = min(lo, by); hi = max(hi, by); continue; }
            if (moments == 1u) break;
            const PoseRows r = poseAt(rowsOf(refs()->posed), go.set, t);
            turns = max(turns, 0.5 * float(kTile) * float2(abs(r.x.x) + abs(r.x.y), abs(r.y.x) + abs(r.y.y)));
            for (uint e = 0; e < 2u; ++e) {
                const float deep = lens()->depth.x + lens()->depth.y * (clamp(e == 0u ? go.first : go.last, -400.0, 400.0) / lens()->kr + lens()->focus);
                const float2 by = clamp(goes(r, middle, deep).xy - middle, -8192.0, 8192.0);
                lo = min(lo, by); hi = max(hi, by);
            }
        }
        if (!bends(go.set)) go.way = endsOf(go.set, 0.0, middle, deepOf(0.5 * (go.first + go.last)));
        const float2 more = 0.02 * (hi - lo) + turns + (bends(go.set) ? kAlike : 0.0) + aside[j], far = max(abs(lo - more), abs(hi + more));
        go.box = float4(lo - more, hi + more);
        go.moves = length(hi - lo);
        reach = max(reach, max(abs(go.first), abs(go.last)) + max(far.x, far.y));
        to->go[j] = go;
    }
    to->n = n;
    InterlockedMax(r->state->reach, asuint(reach));
}
uint2 blocksOfView() { return (tilesOfView() + kBlock4 - 1u) / kBlock4; }
Block* blockAt(uint2 block) { const uint2 all = tilesOfView(); return (Block*)(refs()->own + all.x * all.y) + (block.y * blocksOfView().x + block.x); }
KERNEL
[numthreads(8, 8, 1)]
void csBlocks(uint3 i : SV_DispatchThreadID) {
    if (any(i.xy >= blocksOfView())) return;
    Block o = {};
    for (uint k = 0; k < kBlock4 * kBlock4; ++k) {
        const uint2 tile = i.xy * kBlock4 + uint2(k % kBlock4, k / kBlock4);
        if (any(tile >= tilesOfView())) continue;
        Own* its = refs()->own + ownIndex(tile);
        const uint n = its->n;
        for (uint j = 0; j < n; ++j) {
            const Go go = its->go[j];
            o.box = o.n == 0u ? go.box : float4(min(o.box.xy, go.box.xy), max(o.box.zw, go.box.zw));
            o.reach = max(max(o.reach, its->focus + 1.0), max(abs(go.first), abs(go.last)));
            ++o.n;
        }
    }
    *blockAt(i.xy) = o;
}
// Whether something of `from` comes to a square of `wide` px that lies `to` px from its middle, half of both together `half_`.
bool comesTo(Block from, float2 to, float half_, float nearest) {
    const float2 aside = max(abs(to + 0.5 * (from.box.xy + from.box.zw)) - half_ - 0.5 * (from.box.zw - from.box.xy), 0.0), straight = max(abs(to) - half_, 0.0);
    return length(aside) - 1.0 <= from.reach || (nearest > 2.0 && dot(straight, straight) < nearest * nearest);
}
// A small disc over the pixels, by its size: a pixel d away from its middle has as much of it as saturate(x + 0.5 - |d|) y. And a way's length there.
float2 smallOf(float size) {
    const float at = min(size / kSmallMost, 1.0) * float(kSmall - 1u);
    const uint k = min(uint(at), kSmall - 2u);
    return lerp(lens()->small[k].xy, lens()->small[k + 1u].xy, at - float(k));
}
float wayOver(float way) {
    const float at = min(way / kWayMost, 1.0) * float(kSmall - 1u);
    const uint k = min(uint(at), kSmall - 2u);
    return lerp(lens()->small[k].z, lens()->small[k + 1u].z, at - float(k));
}
// From which softness on every 2nd and every 4th pixel will do.
static const float kHalves = 8.0, kQuarters = 20.0;
static const float kTwice = 0.085, kFourTimes = 0.18;  // from which unrest on a tile has so many more places
// How many places a tile's pixels have: a few of them make a grain, which shows by how unlike the light is that comes to the tile; in codes of the
// picture, by a look like most.
float unrestOf(float much, float light, float square) {
    const float mean = light / max(much, 1e-3), apart = sqrt(max(square / max(much, 1e-3) - mean * mean, 0.0));
    return 0.45 * pow(mean / (1.0 + mean), 0.45) * apart / max(mean * (1.0 + mean), 1e-4);
}
uint levelOf(float unrest) {
    return unrest < kTwice ? 0u : unrest < kFourTimes ? 1u : 2u;
}
[shader("compute")]
[numthreads(8, 8, 1)]
void csReach(uint3 i : SV_DispatchThreadID) {
    if (any(i.xy >= tilesOfPicture())) return;
    Refs* r = refs();
    const int2 size = int2(tilesOfView()), at = int2(i.xy + lens()->margin / kTile);
    const int most = int(ceil(min(asfloat(r->state->reach), kReach) / float(kTile))) + 1;
    Own* mine = r->own + ownIndex(uint2(at));
    const float nearest = mine->first, shows = mine->shows;
    float first = -2e4, last = 2e4, least = 1e4, open = 1e4;
    float focus = -1.0, goes = 0.0;  // of what is in focus: the widest disc, the longest way
    bool edges = false, soft = false;
    float much = 0.0, light = 0.0, square = 0.0, unrest = 0.0;
    // The poses that come: all of them, but of too many one stands for those that go nearly as it does (`within`, px).
    Comer its_[kFew] = {};
    bool inFocus[kFew] = {};
    float4 ends[kFew] = {};
    uint n = 0u;
    float within = 0.25;
    bool joint = false;
    const float2 middle = float2(at) * float(kTile) + 0.5 * float(kTile);
    // The tiles round it; where something far off may come, by blocks of them, of which most have nothing that does.
    const bool wide = most > 6;
    const int side = 2 * most + 1;
    const int2 low = max(at - most, 0) / int(kBlock4), blocks = min(at + most, size - 1) / int(kBlock4) - low + 1;
    const int parts = wide ? blocks.x * blocks.y : 1, each = wide ? int(kBlock4 * kBlock4) : side * side;
    [loop] for (int part = 0; part < parts; ++part) {
        const int2 block = low + int2(part % blocks.x, part / blocks.x);
        if (wide) {
            const Block from_ = *blockAt(uint2(block));
            if (from_.n == 0u || !comesTo(from_, (float2(block * int(kBlock4) - at) + 0.5 * float(kBlock4 - 1u)) * 16.0, 40.0, nearest)) continue;
        }
    [loop] for (int k = 0; k < each; ++k) {
        const int2 q = wide ? block * int(kBlock4) + int2(k % int(kBlock4), k / int(kBlock4)) : at + int2(k % side, k / side) - most, by = q - at;
        if (any(q < 0) || any(q >= size) || any(abs(by) > most)) continue;
        Own* its = r->own + ownIndex(uint2(q));
        { const float2 off = max(abs(float2(by)) * 16.0 - 16.0, 0.0); if (dot(off, off) < nearest * nearest) open = min(open, its->shows); }
        const float itsWidest = its->widest, itsLeast = its->least, itsFocus = its->focus;
        const uint own = its->n;
        bool comes = false;
        float into = 0.0, moves = 0.0;  // how far over this tile it comes at most, px; the longest way
        for (uint j = 0; j < own; ++j) {
            const Go go = its->go[j];
            const float2 off = max(abs(float2(by) * 16.0 + 0.5 * (go.box.xy + go.box.zw)) - 16.0 - 0.5 * (go.box.zw - go.box.xy), 0.0);
            const float away = sqrt(dot(off, off)) - 1.0, reach = max(abs(go.first), abs(go.last));
            const bool sharp = itsFocus >= 0.0 && itsFocus + 1.0 >= away && min(go.first, kSoft) >= max(go.last, -kSoft);
            if (sharp) { focus = max(focus, itsFocus); goes = max(goes, go.moves); }
            if (reach < away) continue;
            comes = true;
            into = max(into, reach - away); moves = max(moves, go.moves);
            const float nearer = abs(go.first) >= away ? go.first : -away;
            first = max(first, nearer); last = min(last, go.last);
            edges = edges || r->edges[ownIndex(uint2(q))].reach > 0.0;
            if (itsWidest > 0.0 && itsWidest + 0.5 >= away && reach > 1.0) { soft = true; least = min(least, max(itsLeast, away)); }
            const bool bend = bends(go.set);
            uint m = n, like = n;
            float least_ = 1e9;
            for (uint k_ = 0; k_ < n; ++k_) if (joint || its_[k_].set == go.set) {
                if (!bend && its_[k_].set == go.set) { m = k_; break; }
                const float off = mostOf(ends[k_] - go.way);
                if (off < least_) { least_ = off; like = k_; }
            }
            if (m == n && least_ < (joint ? within : 0.5)) m = like;
            if (m == n && n == kFew) {
                joint = true;
                while (n == kFew) {
                    within *= 2.0;
                    for (uint a = 0; a < n; ++a) for (uint b = a + 1u; b < n;) {
                        if (mostOf(ends[a] - ends[b]) >= within) { ++b; continue; }
                        its_[a].first = max(its_[a].first, its_[b].first); its_[a].last = min(its_[a].last, its_[b].last); its_[a].moves = max(its_[a].moves, its_[b].moves);
                        its_[a].marks |= its_[b].marks; inFocus[a] = inFocus[a] || inFocus[b];
                        --n; its_[b] = its_[n]; inFocus[b] = inFocus[n]; ends[b] = ends[n];
                    }
                }
                m = n;
                for (uint k_ = 0; k_ < n; ++k_) if (mostOf(ends[k_] - go.way) < within) m = k_;
            }
            if (m == n) { its_[n] = { -2e4, 2e4, 0.0, go.set, ownIndex(uint2(q)) << 4u | j, 0u }; ends[n] = go.way; inFocus[n] = false; ++n; }
            its_[m].first = max(its_[m].first, nearer); its_[m].last = min(its_[m].last, go.last); its_[m].moves = max(its_[m].moves, go.moves); its_[m].marks |= go.marks;
            if (sharp) inFocus[m] = true;
        }
        if (comes) {
            much += its->much; light += its->light; square += its->square;
            // Where the discs are small one tile's things may be all that a pixel sees: by how much of a disc and of its way the tile fills.
            const float radius = max(itsWidest > 0.0 ? itsLeast : 0.0, 1.0), area = kPi * radius * radius + 2.0 * radius * moves;
            if (itsWidest > 0.0) unrest = max(unrest, unrestOf(its->much, its->light, its->square) * sqrt(min(256.0 / area, 1.0) * saturate(into / min(2.0 * radius + moves, 16.0))));
        }
    }
    }
    // Whether something in focus goes far, as keepsOf tells it: of what bends by all of it.
    bool far = false;
    for (uint j = 0; j < n; ++j) if (inFocus[j]) for (uint k = 0; k < n; ++k) if (its_[k].set == its_[j].set && its_[k].moves > kSlow) far = true;
    if (g.pane != 0u && far) { soft = true; least = min(least, 1.0); }  // what is transparent is then asked for by places
    // The nearest first: what they show ends the search among the others.
    for (uint j = 1; j < n; ++j) {
        const Comer x = its_[j];
        uint k = j;
        for (; k > 0u && its_[k - 1u].first < x.first; --k) its_[k] = its_[k - 1u];
        its_[k] = x;
    }
    // Where what is near ends within its disc, some of the lens sees past it what it hides here.
    if (g.pane == 0u && nearest > 2.0 && open < shows - 1.0) least = min(least, mine->hidden);
    bool inAir = false;
#ifdef LENS_AIR
    if (g.pane == 0u) { const AirTile its = airTileOf(i.xy); inAir = its.there; least = min(least, its.fine); }
#endif
    Tile t = {};
    t.first = first; t.last = last; t.least = least;
    t.plain = !edges && n == 1u && !joint && !bends(its_[0].set) ? 1u : 0u;
    for (uint j = 0; j < n; ++j) if (its_[j].moves > kFar) t.plain |= kFast;
    t.kind = !soft ? kNone_ : least < kHalves ? kEach : least < kQuarters ? kHalf : kQuarter;
    t.moves = far ? 2u : goes > 0.05 ? 1u : 0u;
    t.plain |= levelOf(max(unrest, unrestOf(much, light, square))) << 8u;
    if (focus >= 0.0) t.focus = !soft && !far && focus < 0.5 && goes < 0.2 && !inAir ? kAsItIs : 1u + uint(clamp(int(ceil(smallOf(focus).x + 0.5 + (t.moves != 0u ? 0.5 * wayOver(goes) : 0.0))) - 1, 0, 3));
    const uint index = tileIndex(i.xy);
    r->first[index] = t;
    Come* come = r->come + index;
    for (uint j = 0; j < n; ++j) if (bends(its_[j].set)) for (uint k = 0; k < n; ++k) if (its_[k].set == its_[j].set) its_[j].moves = max(its_[j].moves, its_[k].moves);  // one word for all of what bends
    for (uint j = 0; j < n; ++j) come->its[j] = its_[j];
    // A place's walk by one pose finds what goes by another too where the two ways are the same to a part of a pixel, over the tile and over its depths;
    // where that leaves more ways than a place goes, to more than that.
    const float deep[2] = { deepOf(first), deepOf(last) };
    float4 nears[kFew], fars[kFew];
    for (uint j = 0; j < n; ++j) {
        const float4 way = goOf(its_[j].whose)->way;
        nears[j] = endsOf(its_[j].set, way, middle, deep[0]);
        fars[j] = endsOf(its_[j].set, way, middle, deep[1]);
    }
    uint which[kAlikes];
    Comer ways[kAlikes];
    uint groups = 0u;
    [loop] for (float alike = kOneWay + 0.03 * min(least, 60.0); ; alike *= 2.0) {
        bool fits = true;
        groups = 0u;
        for (uint j = 0; j < n && fits; ++j) {
            uint k = groups;
            float nearest_ = alike;
            for (uint m = 0; m < groups; ++m) {
                const float off = max(mostOf(nears[j] - nears[which[m]]), mostOf(fars[j] - fars[which[m]]));
                if (off < nearest_) { nearest_ = off; k = m; }
            }
            if (k == kAlikes) { fits = false; break; }
            if (k == groups) { ways[k] = its_[j]; which[k] = j; ++groups; continue; }
            ways[k].first = max(ways[k].first, its_[j].first); ways[k].last = min(ways[k].last, its_[j].last); ways[k].moves = max(ways[k].moves, its_[j].moves); ways[k].marks |= its_[j].marks;
        }
        if (fits) break;
    }
    for (uint j = 0; j < groups; ++j) come->ways[j] = ways[j];
    come->n = n | groups << 16u;
}
// The classes, no two neighbours more than one step apart. A coarser class is asked for one tile on: its mean reads over its border. And so is what
// is soft beside a tile that it doesn't come to. What is transparent has its own say.
uint classOf(int2 tile) {
    const uint k = tileIndex(uint2(clamp(tile, int2(0), int2(tilesOfPicture()) - 1))), a = refs()->first[k].kind;
    if ((refs()->panes & 1u) == 0u || setsIn(refs()->paneCome[k].n) == 0u) return a;
    const uint b = refs()->paneFirst[k].kind;
    return min(a, b) == kNone_ ? max(a, b) : min(a, b);
}
KERNEL
[numthreads(8, 8, 1)]
void csClass(uint3 i : SV_DispatchThreadID) {
    Refs* r = refs();
    const uint2 across = tilesOfPicture();
    const uint room = across.x * across.y;
    if (i.y == 0u && i.x < kLists) openTileList(r->queue, i.x, kLists, room);
    if (any(i.xy >= across)) return;
    uint raw[81], wide[49], final[25];
    for (int k = 0; k < 81; ++k) raw[k] = classOf(int2(i.xy) + int2(k % 9, k / 9) - 4);
    for (int k = 0; k < 49; ++k) {
        const int m = (k / 7 + 1) * 9 + k % 7 + 1;
        uint c = raw[m];
        if (c == kNone_) for (int y = -1; y < 2; ++y) for (int x = -1; x < 2; ++x) { const uint n = raw[m + y * 9 + x]; if (n != kNone_) c = c == kNone_ ? n : min(c, n); }
        wide[k] = c;
    }
    for (int k = 0; k < 25; ++k) {
        const int m = (k / 5 + 1) * 7 + k % 5 + 1;
        uint c = wide[m];
        if (c > 1u) for (int y = -1; y < 2; ++y) for (int x = -1; x < 2; ++x) if (wide[m + y * 7 + x] != kNone_) c = min(c, wide[m + y * 7 + x] + 1u);
        final[k] = c;
    }
    // Which classes are read here, by it or by one of those beside it: their means reach over the border, of a tile of every second pixel too where it goes
    // over into every fourth one.
    const uint mine = final[12];
    uint sides = 0u, read = 0u;
    for (uint k = 0; k < 9u; ++k) {
        const uint m = (k / 3u + 1u) * 5u + k % 3u + 1u, c = final[m];
        if (mine != kNone_ && c == mine + 1u) sides |= 1u << k;
        read |= 1u << c;
        if (c == kHalf) for (uint e = 0; e < 9u; ++e) if (final[m + e / 3u * 5u + e % 3u - 6u] == kQuarter) read |= 1u << kQuarter;
    }
    Tile t = r->first[tileIndex(i.xy)];
    t.kind = mine; t.sides = sides;
    if (raw[40] == kNone_) t.plain |= 2u;
    if ((r->panes & 1u) != 0u) {
        const Tile pane = r->paneFirst[tileIndex(i.xy)];
        if (pane.focus != 0u) t.focus = t.focus == 0u || t.focus == kAsItIs ? pane.focus : pane.focus == kAsItIs ? t.focus : max(t.focus, pane.focus);
        t.moves = max(t.moves, pane.moves);
        t.plain = (t.plain & 255u) | max(t.plain >> 8u, pane.plain >> 8u) << 8u;
    }
    if (t.focus == kAsItIs && mine != kNone_) t.focus = 1u;
    r->tiles[tileIndex(i.xy)] = t;
    if (t.focus != 0u && t.focus != kAsItIs) fileTile(r->queue, t.moves == 2u ? kAlong : kFocus, kLists, room, i.xy);
    const uint list = (r->panes & 1u) != 0u && setsIn(r->paneCome[tileIndex(i.xy)].n) != 0u ? kUnderPanes : 0u;
    if (mine == kEach || (mine == kNone_ && (read & 1u << kEach) != 0u)) fileTile(r->queue, list + kEach, kLists, room, i.xy);
    if ((read & 1u << kHalf) != 0u) fileTile(r->queue, list + kHalf, kLists, room, i.xy);
    if ((read & 1u << kQuarter) != 0u) fileTile(r->queue, list + kQuarter, kLists, room, i.xy);
}
uint apart(uint v) { v &= 0x55u; v = (v | v >> 1u) & 0x33u; return (v | v >> 2u) & 0xfu; }
// The tile of a thread, and its pixel, of 16 >> step each way: in Morton's order, so that threads side by side look side by side.
uint2 pixelOf<let step : uint>(uint list, uint group, uint thread, out uint2 tile) {
    tile = tileOf(refs()->queue, list, group);
    return tile * (kTile >> step) + uint2(apart(thread), apart(thread >> 1u));
}

// ---- the walk ----
// A line over the view, and what it needs to step from cell to cell. `spread`: how wide a part of its disc a place stands for; `sweeps`: and how much
// more of the view, px a px of disc, for a thing that goes far while the shutter is open: of the strip that its disc sweeps a place has its share.
struct Way { float2 px, o, per; float spread, sweeps, eps, near; };
float sweepsOf(float spread, float moves) { return moves * spread * spread * ((moves > kFar ? 8.0 : 2.0) / kPi); }
float widthOf(float spread, float sweeps, float c) { return sqrt(spread * spread * c * c + sweeps * abs(c)); }
struct Met { int2 at; uint l; bool near; float hit, a, end, behind; };  // `behind`: with a near part the far one where the line meets that in the same cell too, else 1e9
Way wayOf(Line n, float spread, float moves, out float in, out float out_) {  // from `in` down to `out_` it lies over the view
    Way w;
    const float2 b = select(abs(n.b) < 1e-3, float2(1e-3), n.b);
    const float far = length(b);
    w.px = n.a; w.o = b; w.per = 1.0 / b; w.spread = spread; w.sweeps = sweepsOf(spread, moves); w.eps = 2e-3 / max(far, 0.02); w.near = 1.0 / max(far, 1.0);
    const float2 u = (0.02 - n.a) * w.per, v = (float2(lens()->size) - 0.02 - n.a) * w.per, first = max(u, v), last = min(u, v);
    in = min(first.x, first.y); out_ = max(last.x, last.y);
    return w;
}
static const float kLeastShare = 0.01;  // of a cell that a thing has in it: less is passed by
static const float kSlack = 0.25;  // of a cell: how far from the line a thing may stand that counts as on it
// The next thing that the line meets beyond `c`, by cells, large ones first. At the last level a cell's bounds are its own two discs.
bool next(In4 discs, In4 bounds, Way w, inout float c, inout uint l, float stop, out Met m) {
    m = {};
    bool went = false;
    int2 parent = 0;
    uint held = kLevels;
    const bool2 right = w.o > 0.0;  // as c falls, the place moves against o
    const float2 half = select(right, float2(0), float2(1)), back = select(right, float2(1e-3), float2(-1e-3));
    [loop] for (uint j = 0; j < 48u; ++j) {
        float size = float(1u << l);
        int2 at = int2(floor((w.px + w.o * c - back) / size));
        const float least = max(widthOf(w.spread, w.sweeps, c), 0.71);
        // Out of a cell in a larger one that was found to hold something it goes on to the next in that, if a place has no more than such a cell; else to
        // the next larger one.
        if (went && l + 1u < kLevels && (l != held || any(at >> 1 != parent) || size * 1.41421356 <= least)) { ++l; at >>= 1; size *= 2.0; }
        const bool leaf = l == 0u || (size * 0.70710678 <= least && l + 1u < kLevels);  // the last level has bounds alone
        const float2 to = ((float2(at) + half) * size - w.px) * w.per;  // where the way leaves the cell
        const float end = min(max(to.x, to.y), c) - w.eps, slack = (kSlack * 1.4 * least + 0.3) * w.near;  // in px of disc, by which it goes
        const float4 x = leaf ? discs.Load(int3(levelAt(l) + at, 0)) : bounds.Load(int3(boundsAt(l) + at, 0)), b = leaf ? x.xxyy : x;
        const bool near = (!leaf || x.z > kLeastShare) && b.x >= end && b.y <= c + slack, far = b.z >= end && b.w <= c + slack;
        if (near || far) {
            if (leaf) { m = { at, l, near, near ? b.x : b.z, near ? x.z : 1.0, end, near && far ? b.z : 1e9 }; return true; }
            parent = at; --l; held = l; went = false;
            continue;
        }
        c = end;
        if (c < stop) break;
        went = true;
    }
    return false;
}
// The level at which a place begins that has this far to go over the view, px.
uint startOf(float way) { return way < 1.0 ? 0u : way < 2.5 ? 1u : way < 6.0 ? 2u : 3u; }
// The cells that are as wide as what a place stands for.
uint levelFor<let step : uint>(float c, float spread, float moves) { return uint(clamp(int(0.5 + log2(max(widthOf(spread, sweepsOf(spread, moves), lensOf<step>(c)), 1.0))), 0, int(kLevels) - 2)); }
// The light of what was met, between the four nearest cells where they all hold it, else its own cell's; w: how much of it is there at all.
float4 lightOf<let step : uint, let shown : bool>(bool near, float c, float2 at, int2 cell, uint its, float spread, float moves, out float4 drawn) {
    Refs* r = refs();
    const bool draws_ = draws<shown>();
    drawn = 0.0;
    const uint l = levelFor<step>(c, spread, moves);
    const float size = float(1u << l), slack = kSlack * size + 0.3;
    if (near) {
        const uint2 all = whole();
        const float2 on = float2(levelAt(l)) + clamp(at / size, float2(0.5), float2(all >> l) - 0.5), uv = on / float2(all.x + all.x / 2u, all.y);
        const SamplerState between = r->between;
        const float4 v = r->discs.SampleLevel(between, uv, 0.0);
        if (abs(v.x - c) < slack) {
            const float by = 1.0 / max(v.z, 1e-3);
            if (draws_) drawn = r->near.SampleLevel(between, (on + float2(below().xy)) / sheet(), 0.0) * by;
            return float4(r->near.SampleLevel(between, on / sheet(), 0.0).rgb * by, 1.0);
        }
    }
    // Where they don't, of those of the four that do, each by how near it lies: a place that took its own cell alone would see a bright thin line
    // whole or not at all, and the few places of a pixel make a grain of that. In cells so wide it may be the other part than in its own: water beside a
    // rope is near by itself, and far where the rope is in the cell too.
    {
        const float2 on = clamp(at / size, float2(0.5), float2(whole() >> l) - 0.5) - 0.5;
        const int2 low = int2(floor(on)), most = int2(whole() >> l) - 1;
        const float2 f = on - float2(low);
        float4 sum = 0.0, sumDrawn = 0.0;
        float all = 0.0, has = 0.0;
        for (uint k = 0; k < 4u; ++k) {
            const uint2 e = uint2(k & 1u, k >> 1u);
            const int3 q = int3(levelAt(l) + min(low + int2(e), most), 0);
            const float4 d = r->discs.Load(q);
            const bool first = d.z >= kLeastShare && abs(d.x - c) <= slack, second = !(d.z > 0.996 && (near || d.y == d.x)) && abs(d.y - c) <= slack;
            if (!first && !second) continue;
            const float w = (e.x == 0u ? 1.0 - f.x : f.x) * (e.y == 0u ? 1.0 - f.y : f.y);
            if (near ? first : !second) {  // by how much of the cell it has, or, of what is far, as if it had all of it
                const float by = near ? w : w / d.z;
                sum += r->near.Load(q) * by; has += d.z * by;
                if (draws_) sumDrawn += r->near.Load(q + below()) * by;
            } else {
                const float by = near ? w * (1.0 - d.z) : w;
                sum += r->far.Load(q) * by; has += by;
                if (draws_) sumDrawn += r->far.Load(q + below()) * by;
            }
            all += w;
        }
        if (all > 0.1 && has > 1e-3) {
            if (draws_) drawn = sumDrawn / has;
            return near ? float4(sum.rgb / has, 1.0) : sum / has;
        }
    }
    const int3 q = int3(levelAt(its) + cell, 0);
    if (!near) {
        if (draws_) drawn = r->far.Load(q + below());
        return r->far.Load(q);
    }
    const float4 n = r->near.Load(q);
    if (draws_) drawn = r->near.Load(q + below()) / max(n.a, 1e-3);
    return float4(n.rgb / max(n.a, 1e-3), 1.0);
}
// How much of the cell at `at` is covered by what is nearer than that.
bool coverAt(In4 discs, float2 at, uint l, float nearer, out float much) {
    const float4 d = discs.Load(int3(levelAt(l) + (int2(at) >> l), 0));
    much = d.x <= nearer ? 0.0 : d.y > nearer ? 1.0 : d.z;
    return much > kNone;
}
// What bends, met on its group's way at `at`: where the line meets it on its own, or false: it isn't there. That is found by turns, for its place depends on how far
// off it is and on the way it goes, which are its own at each place. Things that bend beside each other go nearly alike, a lid beside its eye, a sleeve before a
// chest: where the line comes to another of them, it has met that; or it would go between the two and see what lies behind both. `gone`: of `whom` all that is
// nearer has been counted. `covers`: asked is only whether anything nearer than `shut` is before the line.
bool bent<let step : uint, let covers : bool>(inout uint set, float2 px, float2 o, float moment, uint layer, DescriptorHandle<Texture2D<uint2>> sets, In4 discs, inout Met m, inout float2 at, float slack, float gone, uint whom, float shut) {
    const float2 size = float2(lens()->size);
    float c = m.hit;
    uint its = set;
    float2 q = at;
    [loop] for (uint turn = 0; turn < 4u; ++turn) {
        q = clamp(at, 0.01, size - 0.01);
        its = sets.Load(int3(int2(q), 0)).x;
        if (turn == 0u && its != set && m.l > 0u) return true;  // a smaller copy's cell may hold it beside the pixel
        if (!bends(its)) break;
        if (turn > 0u) {
            const float4 d = discs.Load(int3(int2(q), 0));
            if (d.z < kNone) break;
            c = d.x;
        }
        const float4 way = wayAt(uint2(q), its, layer);
        const float2 to = px + o * (covers ? c : lensOf<step>(c)) - onWay(way.xy, way.zw, 2.0 * moment - 1.0);
        if (all(abs(to - q) < 0.5)) {
            at = q;
            if (turn == 0u) return true;
            break;
        }
        at = to;
    }
    if (covers) return coverAt(discs, q, m.l, shut, m.a);
    const int2 cell = int2(q) >> m.l;
    const float4 d = discs.Load(int3(levelAt(m.l) + cell, 0));
    if (!bends(its) || d.z < kNone || (its == whom && d.x > gone - slack) || abs(d.x - c) > slack + 1.0) return false;
    set = its; at = q; m.at = cell; m.hit = d.x; m.a = d.z;
    return true;
}
// How a surface that mirrors lamps or a sky looks different at `at` from the k-th place's part of the lens, and at its moment, than from all of both.
float3 turned<let pane : bool>(float2 at, uint k, float moment) {
    Refs* r = refs();
    if (!shinesAt<pane>(uint2(clamp(at, 0.0, float2(lens()->size) - 1.0)))) return 0.0;
    const SamplerState between = r->between;
    const float2 uv = at / float2(lens()->size);
    const float4 tint = (pane ? r->paneTint : r->tint).SampleLevel(between, uv, 0.0);
    if (tint.a <= 0.0) return 0.0;
    float4 turn;
    if (k < 4u) turn = (pane ? r->paneTurn0 : r->turn0).SampleLevel(between, uv, 0.0); else turn = (pane ? r->paneTurn1 : r->turn1).SampleLevel(between, uv, 0.0);
    const float4 other = k < 4u ? (pane ? r->paneTurn1 : r->turn1).SampleLevel(between, uv, 0.0) : (pane ? r->paneTurn0 : r->turn0).SampleLevel(between, uv, 0.0);
    const float2 when = (pane ? r->paneWhen : r->when).SampleLevel(between, uv, 0.0), by = onWay(when.xx, when.yy, 2.0 * moment - 1.0);
    const float4 all = allOf(turn, other, when, tint);
    return all.rgb * (turn[k & 3u] + by.x - all.a);
}
#ifdef LENS_AIR
#include "lens_air_at.slang"
#endif
// The first of what is transparent that a place sees before `shut`: its light and what it takes; and its disc.
float4 paneOf<let step : uint, let shows : bool>(uint tile, float4 place, float2 px, float spread, float shut, out float disc, out float moves, out float4 drawn) {
    Refs* r = refs();
    Come* come = r->paneCome + tile;
    drawn = 0.0;
    const uint n = setsIn(come->n);
    float4 seen = 0.0;
    disc = -1e9;
    moves = 0.0;
    const float2 o = place.xy;
    for (uint j = 0; j < n; ++j) {
        const float first = come->its[j].first, final = come->its[j].last;
        if (first < max(shut, disc)) break;
        const uint set = come->its[j].set;
        const float about = clamp(0.5 * (first + final), -200.0, 200.0);
        Line line;
        if (bends(set)) line = bentLine(paneGoOf(come->its[j].whose)->way, place.z, px, o); else line = lineOf(set, place.z, px, o);
        float in, out_;
        const Way w = wayOf(shorter<step>(line, o, about), spread, come->its[j].moves, in, out_);
        float c = min(first + 0.01, in);
        const float stop = max(max(max(shut, disc), final - 1.0), out_);
        uint l = startOf(length(w.o) * (c - stop));
        Met m;
        for (uint turns = 0; turns < 8u && c >= stop; ++turns) {
            if (!next(r->paneDiscs, r->paneBounds, w, c, l, stop, m)) { if (c < stop) break; continue; }
            if (!has(come->its[j].marks, r->paneSets.Load(int3(levelAt(m.l) + m.at, 0)).x)) { c = m.end; l = min(m.l + 1u, kLevels - 1u); continue; }
            if (m.hit < max(shut, disc)) break;  // behind what another way has met
            disc = m.hit;
            moves = come->its[j].moves;
            const uint2 all = whole();
            const uint level = uint(clamp(int(0.5 + log2(max(widthOf(spread, w.sweeps, lensOf<step>(m.hit)), 1.0))), 0, int(kLevels) - 2));
            const float2 at = putRight<step>(w.px + w.o * m.hit, o, m.hit, about);
            const float2 on = float2(levelAt(level)) + clamp(at / float(1u << level), float2(0.5), float2(all >> level) - 0.5);
            const SamplerState between = r->between;
            seen = r->pane.SampleLevel(between, on / sheet(), 0.0);
            if (draws<shows>()) drawn = r->pane.SampleLevel(between, (on + float2(below().xy)) / sheet(), 0.0);
            if ((r->panes & kPaneMirrors) != 0u) seen.rgb = max(seen.rgb + turned<true>(at, uint(place.w), place.z), 0.0);
            break;
        }
    }
    return seen;
}
// What one place, or all of a pixel's, sees: before what is in focus and soft, behind it and soft, each pixel's own, and between the two; and of
// the last three how much is the empty background.
struct Sum {
    float4 near, far, nearDrawn, farDrawn;
    float2 none;
    // What is in focus is csFocus's.
    [mutating] void add<let step : uint>(float c, float4 y, float z, float4 drawn) {
        const float soft = smoothstep(kSharp, kSoft, abs(c));
        if (c > 0.0) { near += y * soft; nearDrawn += drawn * soft; } else { far += y * soft; none.x += z * soft; farDrawn += drawn * soft; }
    }
};
// ---- the places ----
struct Seen { float c, a, moves, steep; float2 at; int2 cell; uint l, set, whose; bool near, some, other; };
// What was met by the way of another that goes nearly as it does: whether the place sees it by its own too, and where.
bool byItsOwn<let step : uint>(uint set, float2 px, float4 place, float about, inout Met m, inout float2 on) {
    Refs* r = refs();
    const Line own = shorter<step>(lineOf(set, place.z, px, place.xy), place.xy, about);
    const float2 to = own.a + own.b * m.hit;
    if (any(to < 0.0) || any(to >= float2(lens()->size))) return false;
    const int2 cell = int2(to) >> m.l;
    if (any(cell != m.at)) {
        const int3 q = int3(levelAt(m.l) + cell, 0);
        const uint2 of = r->sets.Load(q);
        const float4 d = r->discs.Load(q);
        const float slack = kSlack * 1.4 * float(1u << m.l) + 0.3;
        if (of.x == set && d.z > kLeastShare && abs(d.x - m.hit) < slack) { m.near = true; m.hit = d.x; m.a = d.z; }
        else if (of.y == set && d.z < 0.996 && abs(d.y - m.hit) < slack) { m.near = false; m.hit = d.y; m.a = 1.0; }
        else return false;
        m.at = cell;
    }
    on = to;
    return true;
}
// Whether what the line meets is there where the line is as near as it, `on`. That may be in a cell which it went through before: a thing counts as met from a
// little before it to a little behind it, so that no line goes through a slope between two cells. Where the other cell shows only what lies farther off, the line
// went by the thing's side, or every thing would be wider by the way that the line goes meanwhile; and what stands there as near as that is what the place sees.
bool isThere(In4 discs, float2 on, bool alone, uint set, inout Met m) {
    const int2 cell = int2(clamp(on, 0.01, float2(lens()->size) - 0.01)) >> m.l;
    if (all(cell == m.at)) return true;
    const int3 q = int3(levelAt(m.l) + cell, 0);
    const float4 d = discs.Load(q);
    const float slack = kSlack * 1.4 * float(1u << m.l) + 0.3;
    if (d.x > m.hit + slack) return d.y == d.x || d.y > m.hit - slack;  // nearer things cover it: what lies behind them may not be known
    if (d.x < m.hit - slack) return false;
    if (alone || refs()->sets.Load(q).x == set) { m.at = cell; m.near = true; m.hit = d.x; m.a = d.z; }
    return m.a > kLeastShare;
}
// The first thing that a place sees, beyond what it has seen before: `gone`, which was of the set `whom`. `covers`: asked is only what stands before something. `any`:
// what a way comes to is asked for by its own way though it goes by another. Seen::other: there was such a one.
Seen first<let step : uint, let covers : bool>(Come* come, uint groups, bool several, float4 place, float2 px, float spread, float last, float shut, float gone, uint whom, bool any = false) {
    Refs* r = refs();
    const DescriptorHandle<Texture2D<uint2>> sets = r->sets;
    const In4 discs = r->discs, bounds = r->bounds;
    Seen best = {};
    best.c = last;
    for (uint j = 0; j < groups; ++j) {
        const Comer its = come->ways[j];
        const float first = its.first, final = its.last;
        if (first < best.c) break;
        const float about = clamp(0.5 * (first + final), -200.0, 200.0);
        const bool bend = bends(its.set);
        Line line;
        if (bend) line = bentLine(goOf(its.whose)->way, place.z, px, place.xy); else line = lineOf(its.set, place.z, px, place.xy);
        float in, out_;
        if (!covers) line = shorter<step>(line, place.xy, about);  // to a lamp it is one of true discs
        const Way w = wayOf(line, spread, its.moves, in, out_);
        float c = min(min(first + 0.01, in), gone - w.eps);
        const float stop = max(max(best.c, final - 1.0), out_);
        if (c < stop) continue;
        if (in < first && in < gone && discs.Load(int3(int2(w.px + w.o * c), 0)).x > c + 1.0) continue;  // it comes in from outside behind what stands at the rim
        uint l = startOf(length(w.o) * (c - stop));
        Met m;
        for (uint turns = 0; turns < 8u; ++turns) {
            if (!next(discs, bounds, w, c, l, stop, m)) { if (c < stop) break; continue; }  // a long way goes on in the next turn
            float2 on = 0.0;
            bool there = true;
            uint set = its.set;
            [loop] for (uint part = 0; part < 2u; ++part) {  // the cell's near part, and where that goes another way its far one
                on = w.px + w.o * m.hit;
                there = true;
                set = its.set;
                if (several || (its.marks & (its.marks - 1u)) != 0u) {
                    const uint2 of = sets.Load(int3(levelAt(m.l) + m.at, 0));
                    set = m.near ? of.x : of.y;
                    there = any || has(its.marks, set);
                    best.other = best.other || !there;
                    if (there && set != its.set && !bends(set)) there = byItsOwn<step>(set, px, place, about, m, on);
                }
                // What has been counted, but not another thing that touches it and that the line comes to now: after a lid that covers some of a pixel its eye.
                if (there && m.near && (set == whom || m.hit > c) && m.hit > gone - 2.0 * (kSlack * 1.4 * float(1u << m.l) + 0.3)) there = false;
                if (there && bends(set) && m.near) there = bent<step, covers>(set, px, place.xy, place.z, 0u, sets, discs, m, on, kSlack * 1.4 * float(1u << m.l) + 0.3, gone, whom, shut);
                if (there && !bends(set)) there = isThere(discs, on, !several, set, m);
                if (there || !m.near || m.behind > 1e8) break;
                m.near = false; m.hit = m.behind; m.a = 1.0;
            }
            if (there && m.hit < best.c) break;  // behind what another way has met
            if (there) {
                best.c = m.hit; best.moves = its.moves; best.a = m.a > 0.98 ? 1.0 : m.a; best.cell = m.at; best.l = m.l; best.near = m.near; best.set = set; best.whose = its.whose; best.steep = length(w.o); best.some = true;
                if (covers && best.a == 1.0) return best;  // what is nearer yet hides no more
                best.at = covers ? on : putRight<step>(on, place.xy, m.hit, about);
                break;
            }
            c = m.end; l = min(m.l + 1u, kLevels - 1u);  // it goes elsewhere
            if (c < stop) break;
        }
    }
    return best;
}
// How fast the places of the view that something shows here go over it at the moment `t`, px in all of the shutter: of `set` at the disc c, from `o`.
float2 speedOf(uint set, uint whose, float t, float2 px, float2 o, float c) {
    if (bends(set)) {
        const float4 w = goOf(whose)->way;
        return w.xy - w.zw - 2.0 * (2.0 * t - 1.0) * (w.zw + w.xy);
    }
    const float2 when = float2(max(t - 0.02, 0.0), min(t + 0.02, 1.0));
    const Line a = lineOf(set, when.x, px, o), b = lineOf(set, when.y, px, o);
    return (b.a - a.a + (b.b - a.b) * c) / (when.y - when.x);
}
// The moments of the places divide the way of what goes far evenly, for one pixel and one point of the lens. The pixels about and the lens's other points
// see it by some px further on, which would make their moments fall on one another and leave gaps, a grain in the picture: so each is as much earlier.
float evenly(float t, float2 aside, float2 speed) { return frac(t - dot(aside, speed) / max(dot(speed, speed), 1.0)); }
// What goes far while the shutter is open is met in large cells, for a place has its share of a long way; but of the cell a place sees only what lies on
// that way, or a thing would be as wide as the cell across it. So: how much of the way through the cell the thing has, and its light there.
void strip<let step : uint, let shown : bool>(inout Seen x, float4 place, float2 px, float spread, inout float4 light, inout float4 drawn) {
    Refs* r = refs();
    const uint fine = uint(clamp(int(0.5 + log2(max(spread * abs(lensOf<step>(x.c)), 1.0))), 0, int(kLevels) - 2));
    if (!x.near || x.l <= fine) return;
    float2 way = speedOf(x.set, x.whose, place.z, px, place.xy, x.c);
    const float far = length(way);
    if (far < 1e-3) return;
    way = select(abs(way) < 1e-4 * far, float2(1e-4), way / far);
    const float size = float(1u << x.l), cells = float(1u << fine), slack = kSlack * 1.4 * size + 0.3;
    const float2 low = float2(x.cell) * size, from = clamp(x.at, low + 0.01, low + size - 0.01), u = (low - from) / way, v = (low + size - from) / way, ins = min(u, v), outs = max(u, v);
    const float begin = max(ins.x, ins.y), end = min(outs.x, outs.y);
    const uint n = clamp(uint(ceil((end - begin) / cells)), 1u, 8u);
    const DescriptorHandle<Texture2D<uint2>> sets = r->sets;
    const In4 discs = r->discs, nears = r->near, fars = r->far;
    const bool draws_ = draws<shown>();
    float3 sum = 0.0;
    float4 sumDrawn = 0.0;
    float has = 0.0;
    for (uint k = 0; k < n; ++k) {
        const float2 at = clamp(from + way * lerp(begin, end, (float(k) + 0.5) / float(n)), 0.01, float2(lens()->size) - 0.01);
        const int3 q = int3(levelAt(fine) + (int2(at) >> fine), 0);
        const float4 d = discs.Load(q);
        const uint2 of = sets.Load(q);
        if (d.z > kNone && of.x == x.set && abs(d.x - x.c) < slack) { has += d.z; sum += nears.Load(q).rgb; if (draws_) sumDrawn += nears.Load(q + below()); }
        if (d.z < 0.996 && of.y == x.set && abs(d.y - x.c) < slack) { const float w = 1.0 - d.z; has += w; sum += fars.Load(q).rgb * w; if (draws_) sumDrawn += fars.Load(q + below()) * w; }
    }
    x.a = has / float(n);
    if (x.a > 0.98) x.a = 1.0;
    if (has <= 1e-3) { x.a = 0.0; return; }
    light = float4(sum / has, 1.0);
    if (draws_) drawn = sumDrawn / has;
}
void asks<let step : uint, let under : bool, let shown : bool>(uint kind, uint group, uint thread) {
    Refs* r = refs();
    Lens* p = lens();
    uint2 tile;
    const bool panes = shown ? g.which != 0u : under;  // the last ones are one kernel for both
    const uint2 at = pixelOf<step>(kind + (panes ? kUnderPanes : 0u), group, thread, tile);
    if (any((at << step) >= p->picture)) return;
    const uint index = tileIndex(tile);
    const Tile t = r->tiles[index];
    Sum sum = {};
    float met = 0.0;
    if ((t.plain & 2u) == 0u) {
        const uint level = (t.plain & kFast) != 0u ? 2u : t.plain >> 8u & 3u, n = p->count[level];
        Come* come = r->come + index;
        const uint poses = setsIn(come->n), groups = groupsIn(come->n);
        const float2 px = (float2(at) + 0.5) * float(1u << step) + float(p->margin);
        const uint2 e = (at ^ uint2(at.y, 0u)) & 3u;
        const uint turn = (e.x & 1u) | (at.y & 1u) << 1u | (e.x & 2u) << 1u | (at.y & 2u) << 2u;  // each 2 x 2 has places that lie apart
        const float last = t.last, spread = sqrt(kPi / float(16u * n));
        const bool mirrors = (r->panes & kMirrors) != 0u;
        // Where all that lies about a pixel as far as its disc and its way go is one thing, and nothing nearer comes, a place sees what stands where its
        // line ends on that, and no walk is needed; and none of it is this pass's where that is in focus.
        bool plain = false, sharp = false;
        Comer one = come->its[0];
        if (!panes && !shown && (t.plain & kFast) == 0u) {
            plain = (t.plain & 1u) != 0u && one.set != kNothing;
            const float4 d = r->discs.Load(int3(int2(px), 0));
            if (!plain && d.z > 0.996) {
                const uint set = r->sets.Load(int3(int2(px), 0)).x;
                bool there = false;
                for (uint j = 0; j < poses && !there; ++j) if (come->its[j].set == set) { one = come->its[j]; there = !bends(set) && set != kNothing; }
                const float far = abs(d.x) + one.moves + 2.0;
                const uint l = uint(max(int(ceil(log2(2.0 * far))), 1));
                if (there && l < kLevels) {
                    const int2 low = clamp(int2(floor((px - far) / float(1u << l))), int2(0), int2(whole() >> l) - 2);
                    float2 all = float2(-2e4, 2e4);
                    for (uint e = 0; e < 4u; ++e) { const float2 b = r->bounds.Load(int3(boundsAt(l) + low + int2(e & 1u, e >> 1u), 0)).xy; all = float2(max(all.x, b.x), min(all.y, b.y)); }
                    const float even = 0.1 * abs(d.x) + 0.3;
                    plain = all.x - all.y < even && t.first < all.x + even;
                    one.first = all.x; one.last = all.y;
                    sharp = plain && max(abs(all.x), abs(all.y)) < kSharp;
                }
            }
        }
        if (sharp) met = float(n);
        else if (plain) {
            const Comer its = one;
            const bool even = its.first - its.last < 0.5;
            const float start = even ? 0.5 * (its.first + its.last) : clamp(r->discs.Load(int3(int2(px), 0)).x, its.last, its.first);
            const uint2 all = whole();
            const SamplerState between = r->between;
            for (uint k = 0; k < n; ++k) {
                const float4 place = p->where[step][level][n * turn + k];
                const Line line = lineOf(its.set, place.z, px, place.xy);
                float c = start;
                float2 on = line.a + line.b * c - tooFar<step>(place.xy, c);
                if (!even) {
                    c = clamp(r->discs.Load(int3(int2(clamp(on, 0.01, float2(p->size) - 0.01)), 0)).x, its.last, its.first);
                    on = line.a + line.b * c - tooFar<step>(place.xy, c);
                }
                const uint l = uint(clamp(int(0.5 + log2(max(spread * abs(lensOf<step>(c)), 1.0))), 0, int(kLevels) - 2));
                const float2 uv = (float2(levelAt(l)) + clamp(clamp(on, 0.01, float2(p->size) - 0.01) / float(1u << l), 0.5, float2(all >> l) - 0.5)) / float2(all.x + all.x / 2u, all.y);
                float4 light = r->near.SampleLevel(between, uv, 0.0);
                light.rgb /= max(light.a, 1e-3);
                if (mirrors) light.rgb = max(light.rgb + turned<false>(on, uint(place.w), place.z), 0.0);
                sum.add<step>(c, float4(light.rgb, 1.0), 0.0, 0.0);
            }
            met = float(n);
        }
        Comer fast = {};
        if ((t.plain & kFast) != 0u) for (uint j = 0; j < groups; ++j) if (come->ways[j].moves > fast.moves) fast = come->ways[j];
        const float about = clamp(0.5 * (fast.first + fast.last), -200.0, 200.0);
        const float2 from = (float2(tile) + 0.5) * float(kTile) + float(p->margin);
        for (uint k = 0; k < n && !plain; ++k) {
            float4 place = p->where[step][level][n * turn + k];
            if (fast.moves > kFar) {
                float c = about;  // of what comes here then: a turn may bring a thing from far off
                float2 aside = px - from + place.xy * lensOf<step>(c);
                if (!bends(fast.set)) {
                    const Line l = lineOf(fast.set, place.z, px, place.xy), middle = lineOf(fast.set, place.z, from, 0.0);
                    for (uint k = 0; k < 2u; ++k) {
                        const float2 q = l.a + l.b * c;
                        if (any(q < 0.0) || any(q >= float2(p->size))) break;
                        const int3 cell = int3(levelAt(3u) + (int2(q) >> 3u), 0);
                        if (r->sets.Load(cell).x == fast.set) c = r->discs.Load(cell).x;
                    }
                    aside = l.a + l.b * c - tooFar<step>(place.xy, c) - middle.a - middle.b * c;
                }
                place.z = evenly(place.z, aside, speedOf(fast.set, fast.whose, place.z, from, 0.0, c));
            }
            float left = 1.0, gone = 1e9, before = -1e9, goes = 0.0;
            float4 pane = 0.0, paneDrawn = 0.0;
            bool some = false;
            uint whom = 0u;
            float covers_ = 0.0;            // how much of the place some light is sent from
            const float3 had = sum.near.rgb + sum.far.rgb;
            // In the air what shows beside a thing in the same cell has a turn of its own, so that the air is asked for at one place here: it is long.
            bool beside = false;
            float besideAt = 0.0;
            float4 besideLight = 0.0, besideDrawn = 0.0;
            for (uint turns = 0; turns < (kAir ? 5u : 4u) && left > kNone; ++turns) {
                const bool other_ = kAir && beside;
                Seen x = {};
                if (!other_) x = first<step, false>(come, groups, poses > 1u, place, px, spread, last - 1.0, last, gone, whom);
                else { x.c = besideAt; x.a = 1.0; x.some = true; }
                if (panes && turns == 0u) pane = paneOf<step, shown>(index, place, px, spread, x.some && x.a == 1.0 ? x.c : -1e8, before, goes, paneDrawn);
                if (!x.some) break;
                some = true;
                if (panes && before >= x.c) {
                    // What goes far is the places' whether it's in focus or not; it stands before all that csFocus has.
                    if (goes > kSlow) { sum.near += pane * left; sum.nearDrawn += paneDrawn * left; } else sum.add<step>(before, pane * left, 0.0, paneDrawn * left);
                    covers_ += (pane.a - paneDrawn.a) * left;
                    left *= 1.0 - pane.a; before = -1e9;
                }
                float4 drawn = besideDrawn, light = besideLight;
                if (!other_) light = lightOf<step, shown>(x.near, x.c, x.at, x.cell, x.l, spread, x.moves, drawn);
                if (x.moves > kFar) strip<step, shown>(x, place, px, spread, light, drawn);
                const float by = left * x.a;
                left -= by;
#ifdef LENS_AIR
                const AirLaid air = airLaid(px, place, nearOf(x.c));
#endif
                if (mirrors && x.near) light.rgb = max(light.rgb + turned<false>(x.at, uint(place.w), place.z), 0.0);
#ifdef LENS_AIR
                sum.none.y += air.lay(light, drawn) * by;
#endif
                sum.add<step>(x.c, float4(light.rgb, 1.0) * by, (1.0 - light.a) * by, drawn * by);
                covers_ += (light.a - drawn.a) * by;
                if (other_) break;
                gone = x.c; whom = x.set;
                // What shows beside it in the same cell, if it's so little behind that the line is still there: the walk, which takes what lies as near as
                // that for the same thing, would go through it.
                if (x.near && left > kNone) {
                    const int3 q = int3(levelAt(x.l) + x.cell, 0);
                    const float4 d = r->discs.Load(q);
                    if (d.z < 0.996 && (x.c - d.y) * x.steep < 1.5 * float(1u << x.l) && r->sets.Load(q).y == x.set && !(panes && before > d.y)) {
                        float4 its = 0.0, other;
                        if (x.l < levelFor<step>(d.y, spread, x.moves)) other = lightOf<step, shown>(false, d.y, x.at, x.cell, x.l, spread, x.moves, its);
                        else {
                            other = r->far.Load(q);
                            if (draws<shown>()) its = r->far.Load(q + below());
                        }
                        if (kAir) { beside = true; besideAt = d.y; besideLight = other; besideDrawn = its; continue; }
                        sum.add<step>(d.y, float4(other.rgb, 1.0) * left, (1.0 - other.a) * left, its * left);
                        covers_ += (other.a - its.a) * left;
                        left = 0.0;
                    }
                }
            }
            if (panes) sum.none.y += dot(sum.near.rgb + sum.far.rgb - had, kLuminance) * saturate(1.0 - covers_ - left);
            if (some) met += 1.0;  // what the view doesn't show: the other places stand for it
        }
    }
    const float by = 1.0 / max(met, 1.0);
    const float4 none = float4(sum.none * by, 0, 0);
    if (step == 0u) { written()->near0.Store(at, sum.near * by); written()->far0.Store(at, sum.far * by); written()->none0.Store(at, none); }
    if (step == 1u) { written()->near1.Store(at, sum.near * by); written()->far1.Store(at, sum.far * by); written()->none1.Store(at, none); }
    if (step == 2u) { written()->near2.Store(at, sum.near * by); written()->far2.Store(at, sum.far * by); written()->none2.Store(at, none); }
    if (draws<shown>()) {
        const uint2 low = at + uint2(0u, (p->picture.y + (1u << step) - 1u) >> step);
        if (step == 0u) { written()->near0.Store(low, sum.nearDrawn * by); written()->far0.Store(low, sum.farDrawn * by); }
        if (step == 1u) { written()->near1.Store(low, sum.nearDrawn * by); written()->far1.Store(low, sum.farDrawn * by); }
        if (step == 2u) { written()->near2.Store(low, sum.nearDrawn * by); written()->far2.Store(low, sum.farDrawn * by); }
    }
}
#define ASKS(NAME, STEP, KIND, THREADS, PANES, DRAWN) [shader("compute")] [numthreads(THREADS, 1, 1)] \
    void NAME(uint3 group : SV_GroupID, uint thread : SV_GroupIndex) { asks<STEP, PANES, DRAWN>(KIND, group.x, thread); }
#ifdef LENS_AIR
ASKS(csAsk0Air, 0u, kEach, 256, true, true)
ASKS(csAsk1Air, 1u, kHalf, 64, true, true)
ASKS(csAsk2Air, 2u, kQuarter, 16, true, true)
#else
ASKS(csAsk0, 0u, kEach, 256, false, false)
ASKS(csAsk1, 1u, kHalf, 64, false, false)
ASKS(csAsk2, 2u, kQuarter, 16, false, false)
ASKS(csAsk0Pane, 0u, kEach, 256, true, false)
ASKS(csAsk1Pane, 1u, kHalf, 64, true, false)
ASKS(csAsk2Pane, 2u, kQuarter, 16, true, false)
ASKS(csAsk0Drawn, 0u, kEach, 256, true, true)
ASKS(csAsk1Drawn, 1u, kHalf, 64, true, true)
ASKS(csAsk2Drawn, 2u, kQuarter, 16, true, true)
#endif

// The view's own pixel, with what is transparent before it.
void copied(uint2 at, out float4 ow, out float4 light) {
    Refs* r = refs();
    const int3 q = int3(at + lens()->margin, 0);
    const bool pane = (r->panes & 1u) != 0u && r->glassNear.Load(q).y != 0.0;
    if (pane) { ow = r->wholeOw.Load(q); light = float4(r->wholeS.Load(q).rgb, ow.a); }
    else { ow = r->lightOw.Load(q); light = r->light.Load(q); }
}

// ---- in focus ----
// The air before a pixel's part (e: 0 near, 1 far), as csAirOf leaves it: `its`, the part's light and how much of the pixel it has, or of the far one
// how much of it isn't empty; and `drawn`, its colour that no light makes.
void airBefore(uint e, int3 q, inout float4 its, inout float4 drawn) {
    Refs* r = refs();
    if ((r->panes & kAired) == 0u) return;
    const DescriptorHandle<Texture2D<float4>> from = e == 0u ? r->air0 : r->air1;
    const float4 a = from.Load(q);
    const float all = e == 0u ? its.a : 1.0, empty = e == 0u ? 0.0 : 1.0 - its.a;
    if ((r->panes & kAirShows) == 0u) {
        its = float4(a.w * its.rgb + a.rgb * all, e == 0u ? its.a : 1.0 - a.w * empty);
        drawn *= a.w;
        return;
    }
    const int3 down = int3(0, lens()->size.y, 0);
    const float4 b = from.Load(q + down), c = from.Load(q + 2 * down);
    const float rest = dot(c.rgb, float3(0.2126, 0.7152, 0.0722)), left = rest * a.w * empty, lit = rest * (a.w * (all - empty - drawn.a) + b.w * all);
    its = float4(c.rgb * (a.w * its.rgb + a.rgb * all), e == 0u ? its.a : 1.0 - left);
    drawn = float4(all - c.rgb * (all - a.w * drawn.rgb - b.rgb * all), all - lit - left);
}
// The tile's pixels of the view and three more round it, each with its parts that are in focus: what is near and what lies behind it, whether that
// shows or not; and what is transparent there. Halves, two a word.
static const uint kRound = 3u, kBlock = kTile + 2u * kRound;
groupshared uint2 blockNear[kBlock * kBlock], blockFar[kBlock * kBlock], blockPane[kBlock * kBlock];
groupshared uint blockDiscs[kBlock * kBlock], blockWeights[kBlock * kBlock];  // of the first two; and what they give is times this
groupshared float blockLets[kBlock * kBlock];  // what something transparent in focus lets through of the two
groupshared uint blockWays[kBlock * kBlock], blockFarWays[kBlock * kBlock], blockPaneDisc[kBlock * kBlock], blockPaneWay[kBlock * kBlock];
// How much of a pixel `d` away a small disc covers that goes `way` while the shutter is open, half of it before the middle; before its weight.
float covers(float2 d, float radius, float2 way) {
    const float all = dot(way, way), along = all > 1e-6 ? clamp(dot(d, way) / all, -0.5, 0.5) : 0.0;
    return saturate(radius + 0.5 - length(d - way * along));
}
// Of a part of disc `size` that goes `way`: its weight, 0 for what isn't in focus, and `way` as it lies over the pixels.
float weightOf(float size, float keeps, int round, inout float2 way) {
    if (size >= kSoft || keeps <= 0.0) return 0.0;
    const float2 small = smallOf(size);
    const float far = length(way);
    if (far < 0.05) { way = 0.0; return small.y * keeps; }
    way *= wayOver(far) / far;
    float all = 0.0;
    for (int y = -round; y <= round; ++y) for (int x = -round; x <= round; ++x) all += covers(float2(x, y), small.x, way);
    return keeps / max(all, 0.25);
}
// Whether it is one that goes far, 0, or is taken here.
float keepsOf(Come* come, uint set) {
    const uint n = min(setsIn(come->n), kFew);
    for (uint j = 0; j < n; ++j) if (come->its[j].set == set) return come->its[j].moves > kSlow ? 0.0 : 1.0;
    return 1.0;
}
static const uint kDeep = 3u;  // layers by the disc, the nearest first: of what shows, and of what may be hidden, which comes after the first
uint layerOf(float disc, uint behind) { return 2u * uint(clamp(int((0.5 - 0.5 * disc / kSoft) * float(kDeep)), 0, int(kDeep) - 1)) + behind; }
// `light`: with how much of it is in focus; `more`: how much is the soft share of what is nearer than the focus, which stands before the rest of it,
// while the other soft share lies behind; `all`: what of the pixel is taken from what is farther, the soft share too, which the places give.
struct Layer {
    float4 light, drawn; float more, all, empty;
    [mutating] void add(float disc, float4 its, uint behind, float w, float4 drawn_ = float4(0)) {  // `behind`: it is there whether it shows or not
        const float soft = smoothstep(kSharp, kSoft, abs(disc)), sharp = w * (1.0 - soft), there = behind == 0u ? its.a : 1.0;
        light += float4(its.rgb, there) * sharp;
        drawn += drawn_ * sharp;
        all += there * w;
        if (disc > 0.0) more += there * w * soft;
        if (behind == 1u) empty += (1.0 - its.a) * sharp;
    }
};
// What is in focus and goes farther than the pixels round here: with pose j of the tile, whose things come here from places that lie along a line of
// the view. Every pixel is taken once that lies as near to it as its disc is wide; for what bends each has its own line.
// How much of the way from a to b the small disc at `d` covers here, px: so the parts of a way add up to it, with no more where they meet.
float covers(float2 d, float radius, float2 a, float2 b) {
    float2 way = b - a;
    float far = length(way);
    if (far < kStill) { far = kStill; way = float2(kStill, 0); }
    way /= far;
    const float2 from = d - a;
    const float along = dot(from, way), aside = abs(from.x * way.y - from.y * way.x), half_ = max(radius, 0.5);
    return saturate(radius + 0.5 - aside) * max(min(along + half_, far) - max(along - half_, 0.0), 0.0) / (2.0 * half_);
}
static const float kStill = 0.05;  // px: a way is taken as so long at least
// What all of them add up to.
float swept(float way, float2 small) { return max(way, kStill) * (small.x < 0.5 ? (small.x + 0.5) * (small.x + 0.5) : 2.0 * small.x); }
// Where a place lies in the view that something shows here at the moment `t`: of pose `set` at the disc c, or on the way `way` of what bends. From here.
float2 cameFrom(uint set, float4 way, float t, float2 px, float c) {
    if (bends(set)) return -onWay(way.xy, way.zw, 2.0 * t - 1.0);
    const Line l = lineOf(set, t, px, float2(0));
    return l.a + l.b * c - px;
}
static const uint kParts = 16u, kSteps = 256u;  // a way that turns is followed in so many straight parts at most, and all of it in so many steps
static const float kTube = 3.0;  // px beside the way that are looked at too, where things of other discs go other ways
// What goes far and all of it alike: its picture, slid along one way that is straight in parts. In the direction in which a part goes farther each of the
// view's columns (or rows) is read once, two of them by one read between them, and between the rows by how near each lies; and a disc of more than a pixel
// by up to four such lines side by side. `known`: the disc that is told last. All of it adds up to one.
static const uint kPairs = 64u;
void alike<let shown : bool>(inout Layer its[2u * kDeep], uint set, float2 px, float2 a, float2 b, float part, inout float known) {
    Refs* r = refs();
    const float2 way = b - a, size = float2(lens()->size), sheet_ = float2(float(whole().x + whole().x / 2u), float(whole().y));
    const uint x = abs(way.x) >= abs(way.y) ? 0u : 1u, y = 1u - x;
    const float low = min(a[x], b[x]), high = max(a[x], b[x]), slope = abs(way[x]) > 1e-3 ? way[y] / way[x] : 0.0, tag = tagOf(set), aside = sqrt(1.0 + slope * slope);
    const int from = int(floor(low + 0.5)), pairs = (int(floor(high + 0.5)) - from + 2) / 2, step = max((pairs + int(kPairs) - 1) / int(kPairs), 1);
    const bool still = high - low < 1.0;
    const SamplerState between = r->between;
    float total = still ? 1.0 : high - low;
    if (!still && step > 1) {
        total = 0.0;
        for (int n = 0; n < pairs; n += step) { const float u = float(from + 2 * n); total += max(min(u + 1.5, high) - max(u - 0.5, low), 0.0); }
    }
    [loop] for (int n = 0; n < (still ? 1 : pairs); n += step) {
        const float u = float(from + 2 * n), one = max(min(u + 0.5, high) - max(u - 0.5, low), 0.0), other = max(min(u + 1.5, high) - max(u + 0.5, low), 0.0);
        const float w = still ? 1.0 : one + other, there = still ? 0.5 * (low + high) : u + other / max(w, 1e-6);
        if (w <= 0.0) continue;
        const float middle = a[y] + (clamp(there, low, high) - a[x]) * slope;
        // A read between rows is as wide as a disc of .8 px by itself; what is wider than that is the lines' part.
        const float wide = sqrt(max(0.25 * known * known - 1.0 / 6.0, 0.0));
        const uint lines = wide < 0.1 ? 1u : clamp(uint(ceil(3.4641 * wide)), 2u, 4u);
        const float apart = lines > 1u ? wide * sqrt(12.0 / float(lines * lines - 1u)) * aside : 0.0, by = w / (total * float(lines)) * part;
        [loop] for (uint line = 0; line < lines; ++line) {
            const float over = middle + (float(line) - 0.5 * float(lines - 1u)) * apart;
            const float2 on = clamp(px + (x == 0u ? float2(there, over) : float2(over, there)), 0.5, size - 0.5);
            const float4 d = r->discs.SampleLevel(between, on / sheet_, 0.0);
            if (abs(d.w - tag) < 3e-4) {  // all four are of it alone
                if (abs(d.x) >= kSoft) continue;
                known = d.x;
                float4 drawn = 0.0;
                if (shown) drawn = r->near.SampleLevel(between, (on + float2(below().xy)) / sheet(), 0.0);
                its[layerOf(d.x, 0u)].add(d.x, r->near.SampleLevel(between, on / sheet(), 0.0), 0u, by, drawn);
                continue;
            }
            const float4 tags = r->discs.GatherAlpha(between, on / sheet_);
            if (!any(abs(abs(tags) - tag) < 3e-4) && all(tags > 0.0)) continue;
            const float2 base = floor(on - 0.5), f = on - 0.5 - base;
            for (uint k = 0; k < 4u; ++k) {
                const uint2 e = uint2(k & 1u, k >> 1u);
                const float share = (e.x == 0u ? 1.0 - f.x : f.x) * (e.y == 0u ? 1.0 - f.y : f.y) * by;
                if (share <= 0.0) continue;
                const int3 q = int3(min(int2(base) + int2(e), int2(lens()->size) - 1), 0);
                const uint2 sets = r->sets.Load(q);
                if (sets.x != set && sets.y != set) continue;
                const float4 discs = r->discs.Load(q);
                if (sets.x == set && discs.z > kNone && abs(discs.x) < kSoft) {
                    known = discs.x;
                    its[layerOf(discs.x, 0u)].add(discs.x, r->near.Load(q), 0u, share, shown ? r->near.Load(q + below()) : float4(0));
                }
                if (sets.y == set && discs.w < 0.0 && abs(discs.y) < kSoft) its[layerOf(discs.y, 1u)].add(discs.y, r->far.Load(q), 1u, share, shown ? r->far.Load(q + below()) : float4(0));
            }
        }
    }
}
// `lets`: what something transparent in focus lets through of it here.
void along<let shown : bool>(inout Layer layers[2u * kDeep], uint2 at, Come* come, uint j, float nearest, float farthest, float lets) {
    Refs* r = refs();
    Lens* p = lens();
    const uint set = come->its[j].set;
    const float2 px = float2(at) + 0.5 + float(p->margin);
    const float first = min(nearest, kSoft), last = max(farthest, -kSoft);
    if (first < last) return;
    const bool bend = bends(set);
    float c = 0.5 * (first + last);
    // How far apart the ways of its nearest and its farthest place end. Where that's a pixel or more each place has its own way, and so it is with what
    // bends; the way is followed from the middle of the shutter, where all begin at the pixel itself, by the disc that was last met on it, at first by
    // that of the thing's nearest place.
    float beside = 0.0;
    if (!bend) beside = 0.5 * (first - last) * max(length(lineOf(set, 0.0, px, 0.0).b), length(lineOf(set, 1.0, px, 0.0).b));
    const bool each = bend || beside > 0.5;
    if (each && !bend) {
        float nearby = 1e9;
        [loop] for (uint l = 0u; l < 6u && nearby > 1e8; l += 2u) for (int y = -1; y < 2; ++y) for (int x = -1; x < 2; ++x) {
            const int2 cell = (int2(px) >> l) + int2(x, y);
            if (any(cell < 0) || any(cell >= int2(whole() >> l))) continue;
            const int3 q = int3(levelAt(l) + cell, 0);
            const uint2 sets = r->sets.Load(q);
            if (sets.x != set && sets.y != set) continue;
            const float2 discs = r->discs.Load(q).xy, off = (float2(cell) + 0.5) * float(1u << l) - px;
            const float disc = sets.x == set && abs(discs.x) < kSoft ? discs.x : discs.y, far = dot(off, off);
            if (far < nearby && abs(disc) < kSoft && (sets.x == set || sets.y == set)) { nearby = far; c = disc; }
        }
    }
    float4 way_ = 0.0;
    if (bend) way_ = goOf(come->its[j].whose)->way;
    const float2 opens = cameFrom(set, way_, 0.0, px, c), closes = cameFrom(set, way_, 1.0, px, c);
    if (any(abs(opens) > 2.0 * kReach) || any(abs(closes) > 2.0 * kReach)) return;
    uint parts = 1u;
    if (bend || !goesStraight(set)) parts = clamp(uint(ceil(sqrt(length(cameFrom(set, way_, 0.5, px, c) - 0.5 * (opens + closes)) / 0.2))), 1u, kParts);
    if (each) parts = (parts + 1u) & ~1u;
    Layer its[2u * kDeep];
    for (uint k = 0; k < 2u * kDeep; ++k) its[k] = {};
    if (!each && (r->panes & kAired) == 0u) {
        float known = c;
        float2 a = opens;
        for (uint part = 0; part < parts; ++part) {
            const float2 b = parts > 1u ? cameFrom(set, way_, float(part + 1u) / float(parts), px, c) : closes;
            alike<shown>(its, set, px, a, b, 1.0 / float(parts), known);
            a = b;
        }
        for (uint k = 0; k < 2u * kDeep; ++k) { layers[k].light += its[k].light * float4(float3(lets), 1.0); if (shown) layers[k].drawn += its[k].drawn * lets; layers[k].more += its[k].more; layers[k].all += its[k].all; layers[k].empty += its[k].empty; }
        return;
    }
    beside = min(beside, kTube);
    const float most = smallOf(max(abs(first), abs(last))).x, least = smallOf(first > 0.0 && last < 0.0 ? 0.0 : min(abs(first), abs(last))).x, wide = most + 0.5;
    // A way of its own may draw a thing out or press it together, and so its pixels lie closer here or farther apart than they do in the view: `lies`, of
    // one that goes on all about, has its ways from the nearest that is known.
    float lies = 0.0, known = c;
    float4 own = way_;
    float2 around = smallOf(max(first > 0.0 && last < 0.0 ? 0.0 : min(abs(first), abs(last)), 0.0));
    float2 a = opens, b = opens;
    [loop] for (uint part = 0; part < parts; ++part) {
        float2 when;
        if (each) {  // out from the middle to the close, and then to the opening
            const uint half_ = max(parts / 2u, 1u), on = part % half_;
            const float side = part < half_ ? 0.5 : -0.5;
            when = 0.5 + side * float2(on, on + 1u) / float(half_);
            if (on == 0u) { known = c; own = way_; }
            a = cameFrom(set, own, when.x, px, known); b = cameFrom(set, own, when.y, px, known);
        } else {
            when = float2(part, part + 1u) / float(parts);
            a = b;
            b = parts > 1u ? cameFrom(set, way_, when.y, px, c) : closes;
        }
        Line from__ = {}, to__ = {};
        if (each && !bend) { from__ = lineOf(set, when.x, px, 0.0); to__ = lineOf(set, when.y, px, 0.0); }
        const uint x = abs(b.x - a.x) >= abs(b.y - a.y) ? 0u : 1u, y = 1u - x;
        const float2 way = b - a;
        const float slope = abs(way[x]) > 1e-3 ? way[y] / way[x] : 0.0, aside = wide * sqrt(1.0 + slope * slope) + beside;
        const int from = int(ceil(min(a[x], b[x]) - wide)), to = int(floor(max(a[x], b[x]) + wide)), step = max((to - from) / int(kSteps / parts), 1);
        float2 all = 0.0;  // of the least and the widest disc: what a surface that goes on all about has
        for (int u = from; u <= to && !each; u += step) {
            const float middle = a[y] + (clamp(float(u), min(a[x], b[x]), max(a[x], b[x])) - a[x]) * slope;
            for (int v = int(ceil(middle - aside)); v <= int(floor(middle + aside)); ++v) {
                const float2 d = x == 0u ? float2(u, v) : float2(v, u);
                all += float2(covers(d, least, a, b), covers(d, most, a, b));
            }
        }
        [loop] for (int n = 0; n <= to - from; n += step) {
            const int u = b[x] >= a[x] ? from + n : to - n;
            const float middle = a[y] + (clamp(float(u), min(a[x], b[x]), max(a[x], b[x])) - a[x]) * slope;
            [loop] for (int v = int(ceil(middle - aside)); v <= int(floor(middle + aside)); ++v) {
                const int2 d = x == 0u ? int2(u, v) : int2(v, u);
                const int3 q = int3(clamp(int2(at + p->margin) + d, int2(0), int2(p->size) - 1), 0);
                const uint2 sets = r->sets.Load(q);
                const bool some = sets.x == set || sets.y == set;
                if (!some && !each) continue;
                const float4 discs = some ? r->discs.Load(q) : float4(0);
                const bool near = sets.x == set && discs.z > kNone, far = sets.y == set && (discs.z < 0.996 || discs.x != discs.y || sets.x != sets.y);
                float2 from_ = a, to_ = b;
                if (each) {
                    if (near && abs(discs.x) < kSoft) { around = smallOf(abs(discs.x)); known = discs.x; } else if (far && abs(discs.y) < kSoft) known = discs.y;
                    if (bend) {
                        if (sets.x == set) own = wayAt(uint2(q.xy), set, 0u);
                        from_ = -onWay(own.xy, own.zw, 2.0 * when.x - 1.0); to_ = -onWay(own.xy, own.zw, 2.0 * when.y - 1.0);
                    } else { from_ = from__.a + from__.b * known - px; to_ = to__.a + to__.b * known - px; }
                    lies += covers(float2(d), around.x, from_, to_) / swept(length(to_ - from_), around);
                }
                for (uint e = 0; e < 2u; ++e) if (e == 0u ? near : far) {
                    const float disc = e == 0u ? discs.x : discs.y;
                    if (abs(disc) >= kSoft) continue;
                    if (each && !bend && disc != known) { from_ = from__.a + from__.b * disc - px; to_ = to__.a + to__.b * disc - px; }
                    const float2 small = smallOf(abs(disc));
                    const float w = covers(float2(d), small.x, from_, to_) / (each ? swept(length(to_ - from_), small) : max(lerp(all.x, all.y, saturate((small.x - least) / max(most - least, 1e-3))), 1e-3));
                    if (w <= 0.0) continue;
                    float4 drawn = 0.0;
                    if (shown) drawn = e == 0u ? r->near.Load(q + below()) : r->far.Load(q + below());
                    float4 light = e == 0u ? r->near.Load(q) : r->far.Load(q);
                    airBefore(e, q, light, drawn);
                    its[layerOf(disc, e)].add(disc, light, e, w, drawn);
                }
            }
        }
    }
    const float by = 1.0 / (each ? max(lies, 0.25 * float(parts)) : float(parts));
    for (uint k = 0; k < 2u * kDeep; ++k) { layers[k].light += its[k].light * float4(float3(lets), 1.0) * by; if (shown) layers[k].drawn += its[k].drawn * (lets * by); layers[k].more += its[k].more * by; layers[k].all += its[k].all * by; layers[k].empty += its[k].empty * by; }
}
void focus<let ways : bool, let shown : bool>(uint2 tile, uint thread, uint2 i) {
    Refs* r = refs();
    Lens* p = lens();
    const uint index = tileIndex(tile);
    const Tile t = r->tiles[index];
    const bool moves = t.moves != 0u, panes = (r->panes & 1u) != 0u && setsIn(r->paneCome[index].n) != 0u;
    const int round = int(t.focus) - 1;
    const int2 from = int2(tile * kTile + p->margin) - int(kRound);
    [loop] for (uint k = thread; k < kBlock * kBlock; k += kTile * kTile) {
        const int2 on = int2(k % kBlock, k / kBlock);
        const int3 q = int3(clamp(from + on, int2(0), int2(p->size) - 1), 0);
        const float4 d = r->discs.Load(q);
        const uint2 sets = r->sets.Load(q);
        float2 c = d.xy, way = 0.0, farWay = 0.0, weight = 0.0;
        const bool near = d.z > kNone, far = d.z < 0.996 || d.x != d.y || sets.x != sets.y;
        if (moves) {
            const float2 go = r->motion.Load(q);
            if (posesIn(sets.x) > 1u) way = go;
            if (sets.y == sets.x) farWay = way;
            else if (far && !bends(sets.y) && posesIn(sets.y) > 1u && abs(c.y) < kSoft) {
                const float deep = p->depth.x + p->depth.y * (c.y / p->kr + p->focus);
                const float2 at = float2(q.xy) + 0.5;
                farWay = goes(poseAt(rowsOf(r->posed), sets.y, 1.0), at, deep).xy - goes(poseAt(rowsOf(r->posed), sets.y, 0.0), at, deep).xy;
            }
        }
        if (near && abs(c.x) < kSoft) weight.x = weightOf(abs(c.x), moves ? keepsOf(r->come + index, sets.x) : 1.0, round, way);
        if (far && abs(c.y) < kSoft) weight.y = weightOf(abs(c.y), moves ? keepsOf(r->come + index, sets.y) : 1.0, round, farWay);
        float4 light = weight.x > 0.0 ? r->near.Load(q) : float4(0), behind = weight.y > 0.0 ? r->far.Load(q) : float4(0), none = 0.0;
        if (weight.x > 0.0) airBefore(0u, q, light, none);
        if (weight.y > 0.0) airBefore(1u, q, behind, none);
        if (shown) blockLets[k] = 1.0;
        if (panes) {
            const float4 e = r->paneDiscs.Load(q);
            float4 pane = 0.0;
            float its = e.x;
            float2 paneWay = 0.0;
            if (e.z > 0.0 && abs(its) < kSoft) {
                const uint set = r->paneSets.Load(q).x;
                if (moves && !bends(set) && posesIn(set) > 1u) {
                    const float deep = p->depth.x + p->depth.y * (its / p->kr + p->focus);
                    paneWay = goes(poseAt(rowsOf(r->posed), set, 1.0), float2(q.xy) + 0.5, deep).xy - goes(poseAt(rowsOf(r->posed), set, 0.0), float2(q.xy) + 0.5, deep).xy;
                }
                const float w = weightOf(abs(its), moves ? keepsOf(r->paneCome + index, set) : 1.0, round, paneWay);
                if (w > 0.0) {
                    pane = r->pane.Load(q);
                    const float takes = pane.a * (1.0 - smoothstep(kSharp, kSoft, abs(its)));
                    light.rgb *= 1.0 - takes;
                    if (shown) blockLets[k] = 1.0 - takes;
                    if (d.z < 0.996) behind.rgb *= 1.0 - takes;
                    pane *= w;
                }
            }
            blockPane[k] = uint2(packHalf2(pane.r, pane.g), packHalf2(pane.b, pane.a));
            blockPaneDisc[k] = asuint(its); blockPaneWay[k] = packHalf2(paneWay.x, paneWay.y);
        }
        blockNear[k] = uint2(packHalf2(light.r, light.g), packHalf2(light.b, light.a));
        blockFar[k] = uint2(packHalf2(behind.r, behind.g), packHalf2(behind.b, behind.a));
        blockDiscs[k] = packHalf2(c.x, c.y); blockWeights[k] = packHalf2(weight.x, weight.y);
        blockWays[k] = packHalf2(way.x, way.y); blockFarWays[k] = packHalf2(farWay.x, farWay.y);
    }
    GroupMemoryBarrierWithGroupSync();
    const uint2 at = tile * kTile + i;
    if (any(at >= p->picture)) return;
    Layer layers[2u * kDeep];
    for (uint k = 0; k < 2u * kDeep; ++k) layers[k] = {};
    float4 pane = 0.0, paneDrawn = 0.0;
    float paneMore = 0.0;  // how much its soft share takes
    [loop] for (int y = -round; y <= round; ++y) [loop] for (int x = -round; x <= round; ++x) {
        const uint k = (i.y + kRound + uint(y)) * kBlock + i.x + kRound + uint(x);
        const float2 weights = unpackHalf2(blockWeights[k]), discs = unpackHalf2(blockDiscs[k]), d = float2(-x, -y);
        for (uint e = 0; e < 2u; ++e) if (weights[e] > 0.0) {
            const float size = abs(discs[e]);
            const float2 way = moves ? unpackHalf2(e == 0u ? blockWays[k] : blockFarWays[k]) : float2(0);
            const float w = weights[e] * covers(d, smallOf(size).x, way);
            if (w <= 0.0) continue;
            const uint2 words = e == 0u ? blockNear[k] : blockFar[k];
            float4 drawn = 0.0;
            if (shown) {
                const int3 q = int3(clamp(int2(at + p->margin) + int2(x, y), int2(0), int2(p->size) - 1), 0) + below();
                drawn = e == 0u ? r->near.Load(q) : r->far.Load(q);
                if ((r->panes & kAired) != 0u) { float4 its = e == 0u ? r->near.Load(q - below()) : r->far.Load(q - below()); airBefore(e, q - below(), its, drawn); }
                if (e == 0u) drawn *= blockLets[k];
                if (e == 1u && blockLets[k] < 1.0 && r->discs.Load(q - below()).z < 0.996) drawn *= blockLets[k];
            }
            layers[layerOf(discs[e], e)].add(discs[e], float4(unpackHalf2(words.x), unpackHalf2(words.y)), e, w, drawn);
        }
        if (panes) {
            const float4 light = float4(unpackHalf2(blockPane[k].x), unpackHalf2(blockPane[k].y));
            if (light.a > 0.0) {
                const float its = asfloat(blockPaneDisc[k]), soft = smoothstep(kSharp, kSoft, abs(its)), w = covers(d, smallOf(abs(its)).x, unpackHalf2(blockPaneWay[k]));
                pane += light * (w * (1.0 - soft)); paneMore += light.a * w * soft;
                // With its weight, which is the light's over what the layer has of it.
                if (shown && w > 0.0) {
                    const int3 q = int3(clamp(int2(at + p->margin) + int2(x, y), int2(0), int2(p->size) - 1), 0);
                    paneDrawn += r->pane.Load(q + below()) * (light.a / max(r->pane.Load(q).a, 1e-4) * w * (1.0 - soft));
                }
            }
        }
    }
    if (ways) {
        Come* come = r->come + index;
        const uint n = min(setsIn(come->n), kFew);
        for (uint j = 0; j < n; ++j) if (come->its[j].moves > kSlow) {
            uint its = j;  // of what bends, once, by the group that goes farthest of those in focus
            float nearest = come->its[j].first, farthest = come->its[j].last;
            if (bends(come->its[j].set)) {
                float most = -1.0;
                bool before = false;
                nearest = -1e9; farthest = 1e9;
                for (uint k = 0; k < n; ++k) if (come->its[k].set == come->its[j].set) {
                    before = before || k < j;
                    if (come->its[k].first < -kSoft || come->its[k].last > kSoft) continue;
                    nearest = max(nearest, come->its[k].first); farthest = min(farthest, come->its[k].last);
                    const float goes = goOf(come->its[k].whose)->moves;
                    if (goes > most) { most = goes; its = k; }
                }
                if (before) continue;
            }
            along<shown>(layers, at, come, its, nearest, farthest, 1.0 - min(pane.a, 1.0));
        }
    }
    // One surface may lie in two layers, and gives each what it has of the pixel: so they fill it side by side, the nearest first.
    float4 light = 0.0, drawn = 0.0;
    float left = 1.0, empty = 0.0, more = 0.0;
    // What may be hidden comes after what shows in the next layer too, where the surface before it may go on.
    static const uint kOrder[2u * kDeep] = { 0u, 2u, 1u, 4u, 3u, 5u };
    for (uint k = 0; k < 2u * kDeep && left > 1e-4; ++k) {
        const Layer l = layers[kOrder[k]];
        if (l.all < 1e-4) continue;
        const float takes = min(l.all, left), by = takes / l.all;
        light += l.light * by; drawn += l.drawn * by; more += l.more * by; empty += l.empty * by;
        left -= takes;
    }
    written()->focus.Store(at, light);
    written()->focusMore.Store(at, float4(more, empty, 1.0 - left, min(paneMore, 1.0)));
    if (panes) written()->focusPane.Store(at, float4(pane.rgb, min(pane.a, 1.0)));
    if (shown) {
        const uint2 low = at + uint2(0u, p->picture.y);
        written()->focus.Store(low, drawn);
        if (panes) written()->focusPane.Store(low, paneDrawn);
    }
}
KERNEL
[numthreads(16, 16, 1)]
void csFocus(uint3 group : SV_GroupID, uint thread : SV_GroupIndex, uint3 i : SV_GroupThreadID) { focus<false, false>(tileOf(refs()->queue, kFocus, group.x), thread, i.xy); }
KERNEL
[numthreads(16, 16, 1)]
void csAlong(uint3 group : SV_GroupID, uint thread : SV_GroupIndex, uint3 i : SV_GroupThreadID) { focus<true, false>(tileOf(refs()->queue, kAlong, group.x), thread, i.xy); }
KERNEL
[numthreads(16, 16, 1)]
void csFocusDrawn(uint3 group : SV_GroupID, uint thread : SV_GroupIndex, uint3 i : SV_GroupThreadID) { focus<false, true>(tileOf(refs()->queue, kFocus, group.x), thread, i.xy); }
KERNEL
[numthreads(16, 16, 1)]
void csAlongDrawn(uint3 group : SV_GroupID, uint thread : SV_GroupIndex, uint3 i : SV_GroupThreadID) { focus<true, true>(tileOf(refs()->queue, kAlong, group.x), thread, i.xy); }

// ---- the lamps' discs ----
// Which part of the way from a to b lies in a circle of radius r about p: from where to where on it.
float2 inCircle(float2 a, float2 b, float2 p, float r) {
    const float2 d = b - a, m = a - p;
    const float A = dot(d, d), B = dot(m, d), D = B * B - A * (dot(m, m) - r * r);
    if (D <= 0.0 || r <= 0.0) return 0.0;
    const float root = sqrt(D);
    return saturate(float2(-B - root, -B + root) / max(A, 1e-6));
}
// How exactly what stands before a lamp cuts its disc, as a share of that: by the lamp's own width, which makes that edge as soft as the disc's rim.
float cutOf(Lamp x) { return clamp(x.half_ / max(abs(x.disc[1]), 1.0), 0.02, 0.2); }
// How much of a place of the view is covered by what is nearer than that. A cell that is covered in part has the edge of something in it: a straight one there,
// that lies as the cells about it say and leaves as much of the cell free as is free. For what stands before a lamp is seen large in its disc, a pixel of the
// view many of the picture's. `soft`: over how much of the view it goes from all to nothing, px.
float edgeAt(In4 discs, float2 at, uint l, float nearer, float soft) {
    const float size = float(1u << l);
    const int2 cell = int2(at) >> l, most = int2(whole() >> l) - 1;
    float a[9];
    [ForceUnroll] for (int k = 0; k < 9; ++k) coverAt(discs, (float2(clamp(cell + int2(k % 3, k / 3) - 1, int2(0), most)) + 0.5) * size, l, nearer, a[k]);
    const float its = a[4];
    if (its <= kNone || its >= 0.996) return its;
    float2 to = { a[2] + 2.0 * a[5] + a[8] - a[0] - 2.0 * a[3] - a[6], a[6] + 2.0 * a[7] + a[8] - a[0] - 2.0 * a[1] - a[2] };  // where it is covered
    const float steep = abs(to.x) + abs(to.y);
    if (steep < 1.0) return its;  // something thin, with an edge on either side
    to /= steep;
    const float less = min(abs(to.x), abs(to.y)), more = 1.0 - less, part = min(its, 1.0 - its);
    float deep = part < 0.5 * less / more ? sqrt(2.0 * less * more * part) : more * part + 0.5 * less;  // from its corner to the edge, of the way across the cell
    if (its > 0.5) deep = 1.0 - deep;
    const float beyond = dot(to, at / size - float2(cell) - 0.5) - 0.5 + deep, half_ = 0.5 * soft * length(to) / size;
    return beyond >= 0.0 ? 0.5 + 0.5 * saturate(beyond / max(min(half_, deep), 1e-3)) : 0.5 - 0.5 * saturate(-beyond / max(min(half_, 1.0 - deep), 1e-3));
}
// How much of what stands at the disc `until` and beyond a pixel sees from the lens's point o at the moment t. `farthest`: nothing that stands before that
// is farther (farthestOf).
float seenPast(uint index, uint groups, bool several, float2 px, float2 o, float t, float until, float farthest, float cut) {
    Refs* r = refs();
    Come* come = r->come + index;
    const float4 place = float4(o, t, 0.0);
    float left = 1.0;
    if ((r->panes & 1u) != 0u && setsIn(r->paneCome[index].n) != 0u) {
        float disc, moves;
        float4 drawn;
        left = 1.0 - paneOf<0u, false>(index, place, px, cut, until, disc, moves, drawn).a;
    }
    if (come->its[0].first <= until) return left;
    float gone = 1e9;
    uint whom = 0u;
    for (uint turns = 0; turns < 6u && left > kNone; ++turns) {
        Seen x = first<0u, true>(come, groups, several, place, px, cut, farthest, until + 1.0, gone, whom);
        // Each by its own way, a line may go between two things that touch, a lid and its eye, and a lamp would shine through there.
        if (!x.some && x.other && turns == 0u) x = first<0u, true>(come, groups, several, place, px, cut, farthest, until + 1.0, gone, whom, true);
        if (!x.some) return left;
        // As soft as the lamp is wide, seen from there; and a pixel of the picture at the least.
        left *= 1.0 - (x.near && x.a < 1.0 ? edgeAt(r->discs, x.at, x.l, until + 1.0, max(2.0 * cut * abs(x.c), max(abs(1.0 - x.c / (abs(until) < 0.5 ? 0.5 : until)), 0.1))) : x.a);
        gone = x.c; whom = x.set;
        // The rest of that pixel, where it shows something that touches this: the line is there still, but by the way of its group it may come out beside it.
        if (x.near && x.a < 1.0) {
            const int3 q = int3(levelAt(x.l) + x.cell, 0);
            const float behind = r->discs.Load(q).y;
            if (behind > until + 1.0 && (x.c - behind) * x.steep < 1.5 * float(1u << x.l) && goAlike(x.set, r->sets.Load(q).y, x.at, behind)) return 0.0;
        }
    }
    return 0.0;  // behind so many things as one looks for here
}
// The lens's point from which a pixel sees what is this far aside in a disc of c px.
float2 pointTo(float2 aside, float c) { const float2 o = aside / (abs(c) < 0.5 ? 0.5 : c); return o / max(length(o), 1.0); }
// A tile's lamps, so many at a time: first it is asked for all of the tile whether a lamp is open to it or hidden from it, at each moment that is asked
// for; then for each 4 x 4 pixels, where that is neither; and what is neither there each pixel asks for itself.
static const uint kLampsAtOnce = 16u, kMoments = 8u;
static const float kLampParts = 4194304.0;
groupshared uint groupLamps[kLampsAtOnce], groupHave, groupNext;
groupshared float groupFarthest[kLampsAtOnce];
groupshared uint groupMoments[kLampsAtOnce];  // of each: how many, and from bits 8 and 16 on at which it is open and hidden
groupshared uint groupOf4[kLampsAtOnce * kMoments];  // of those left, one after another: of each 4 x 4 pixels, 16 bits of open and 16 of hidden
// How often it is asked for: where what stands before the lamp moves it is hidden for a part of the shutter.
float beforeOf(Come* come, uint poses, float until) {
    float before = 0.0;
    for (uint j = 0; j < poses && come->its[j].first > until; ++j) before = max(before, come->its[j].moves);
    return before;
}
// The farthest disc of the things that stand before that: of what lies in part behind it, it.
float farthestOf(Come* come, uint poses, float until) {
    float most = until + 1e4;
    for (uint j = 0; j < poses; ++j) if (come->its[j].first > until) most = min(most, come->its[j].last);
    return max(most - 1.0, until);
}
// Four places of a round lamp of radius 1, two and two across from each other: seen along the picture's rows, its columns or between them they lie evenly apart.
static const float2 kOnLamp[4] = { float2(0.554, 0.23), float2(-0.23, 0.554), float2(-0.554, -0.23), float2(0.23, -0.554) };
uint momentsOf(float before, float way) { return before < 1.0 ? 1u : clamp(uint(ceil(max(before, way) / 3.0)), 1u, kMoments); }
void lampAtMoment(Lamp x, float t, out float2 at, out float c) {
    const float on = 2.0 * t;
    at = x.at[1] + onWay(x.at[0] - x.at[1], x.at[2] - x.at[1], on - 1.0);
    c = on < 1.0 ? lerp(x.disc[0], x.disc[1], on) : lerp(x.disc[1], x.disc[2], on - 1.0);
}
// Whether a lamp is open to a square of the view at the k-th moment, or, `hides`, hidden from all of it.
bool saysOf(Lamp x, uint moments, uint k, float2 middle, float half_, Come* come, float before, bool panes, bool hides) {
    const float until = untilOf(x), first = come->its[0].first;
    if (first <= until) return !hides && !panes;
    if (!hides && panes) return false;
    ToLamp to;
    float2 low, high;
    if (moments > 1u) {
        float2 at;
        lampAtMoment(x, (float(k) + 0.5) / float(moments), at, to.c);
        low = high = at;
    } else {
        to.c = x.disc[1];
        low = min(min(x.at[0], x.at[1]), x.at[2]); high = max(max(x.at[0], x.at[1]), x.at[2]);
    }
    to.lamp = 0.5 * (low + high); to.wide = 0.5 * (high - low) + x.half_;
    // Of the square what lies on its disc.
    const float reach = abs(to.c) + max(x.half_, 0.5 * wayOfLamp(x) / float(moments)) + 1.0;
    const float2 a = max(middle - half_, low - reach), b = min(middle + half_, high + reach);
    if (any(a >= b)) return hides;  // nothing does
    to.middle = 0.5 * (a + b); to.half_ = 0.5 * (b - a);
    return hides ? hiddenFrom(to, until, before) : openTo(to, first, until, before);
}
KERNEL
[numthreads(16, 16, 1)]
void csGlow(uint3 group : SV_GroupID, uint3 in : SV_GroupThreadID, uint lane : SV_GroupIndex) {
    Refs* r = refs();
    const uint word = tilesWithLamps()[group.x];
    const uint2 tile = uint2(word & 0xffffu, word >> 16u), at = tile * kTile + in.xy;
    const uint index = tileIndex(tile);
    Come* come = r->come + index;
    const uint poses = setsIn(come->n), groups = groupsIn(come->n);
    const bool panes = (r->panes & 1u) != 0u && setsIn(r->paneCome[index].n) != 0u;
    const float2 px = float2(at) + 0.5 + float(lens()->margin), low = float2(tile * kTile) + float(lens()->margin);
    const uint block = (in.y >> 2u) * 4u + (in.x >> 2u);
    uint2* nodes = lampEntries();
    uint64_t sum[3] = { 0, 0, 0 };  // in whole parts, for a tile's lamps come in any order
    if (lane == 0u) groupNext = lampsOfTiles()[index];
    GroupMemoryBarrierWithGroupSync();
    [loop] for (uint round = 0; round <= lens()->room.y / kLampsAtOnce; ++round) {
        if (lane == 0u) {
            uint n = 0u, node = groupNext;
            for (; n < kLampsAtOnce && node != 0u; ++n) { const uint2 its = nodes[node - 1u]; node = its.y; groupLamps[n] = its.x; }
            groupHave = n; groupNext = node;
        }
        if (lane < kLampsAtOnce) groupMoments[lane] = 0u;
        if (lane < kLampsAtOnce * kMoments) groupOf4[lane] = 0u;
        GroupMemoryBarrierWithGroupSync();
        const uint have = groupHave;
        {
            const uint e = lane >> 4u, k = lane & 7u;
            if (e < have) {
                const Lamp x = *lampAt(groupLamps[e]);
                const float before = beforeOf(come, poses, untilOf(x));
                const uint moments = momentsOf(before, wayOfLamp(x));
                if ((lane & 15u) == 0u) { InterlockedOr(groupMoments[e], moments); groupFarthest[e] = farthestOf(come, poses, untilOf(x)); }
                const bool hides = (lane & 8u) != 0u;
                if (k < moments && saysOf(x, moments, k, low + 8.0, 8.0, come, before, panes, hides)) InterlockedOr(groupMoments[e], 1u << (k + (hides ? 16u : 8u)));
            }
        }
        GroupMemoryBarrierWithGroupSync();
        uint left[kLampsAtOnce], from[kLampsAtOnce], all = 0u;  // of each lamp the moments that are neither, and which of all of those is its first
        for (uint e = 0; e < kLampsAtOnce; ++e) {
            const uint its = groupMoments[e];
            left[e] = e < have ? (1u << (its & 15u)) - 1u & ~(its >> 8u | its >> 16u) : 0u;
            from[e] = all; all += countbits(left[e]);
        }
        [loop] for (uint task = lane; task < 32u * all; task += 256u) {
            const uint pair = task >> 5u, of = task & 15u;
            const bool hides = (task & 16u) != 0u;
            uint e = 0u;
            while (e + 1u < have && from[e + 1u] <= pair) ++e;
            uint k = 0u, bits = left[e];
            for (uint n = from[e]; n < pair; ++n) bits &= bits - 1u;
            k = firstbitlow(bits);
            const Lamp x = *lampAt(groupLamps[e]);
            const float2 middle = low + float2(of & 3u, of >> 2u) * 4.0 + 2.0;
            if (saysOf(x, groupMoments[e] & 15u, k, middle, 2.0, come, beforeOf(come, poses, untilOf(x)), panes, hides)) InterlockedOr(groupOf4[pair], 1u << (of + (hides ? 16u : 0u)));
        }
        GroupMemoryBarrierWithGroupSync();
        [loop] for (uint e = 0; e < have; ++e) {
            const uint its = groupMoments[e], moments = its & 15u;
            if ((its >> 16u) == (1u << moments) - 1u) continue;
            const Lamp x = *lampAt(groupLamps[e]);
            const float until = untilOf(x), way = wayOfLamp(x), cut = cutOf(x), half_ = moments > 1u ? max(x.half_, 0.5 * way / float(moments)) : x.half_;
            float light = 0.0;
            uint pair = from[e];
            [loop] for (uint k = 0; k < moments; ++k) {
                bool open = (its >> (8u + k) & 1u) != 0u, hidden = (its >> (16u + k) & 1u) != 0u;
                if (!open && !hidden) { const uint of4 = groupOf4[pair++]; open = (of4 >> block & 1u) != 0u; hidden = (of4 >> (16u + block) & 1u) != 0u; }
                if (hidden) continue;
                float share = 0.0, t = (float(k) + 0.5) / float(moments), c;
                float2 to;
                lampAtMoment(x, t, to, c);
                if (moments > 1u || way < 1.0) share = saturate(0.5 + 0.5 * (abs(c) - length(px - to)) / half_);
                else {  // what stands before it doesn't move: all of its way at once
                    float most = 0.0;
                    for (uint part = 0; part < 2u; ++part) {
                        const float size = 0.5 * (abs(x.disc[part]) + abs(x.disc[part + 1u]));
                        for (int j = -2; j < 2; ++j) {
                            const float2 when = inCircle(x.at[part], x.at[part + 1u], px, size + (0.5 * float(j) + 0.25) * x.half_);
                            const float has_ = 0.125 * (when.y - when.x);
                            share += has_;
                            if (has_ > most) { most = has_; t = 0.5 * (float(part) + 0.5 * (when.x + when.y)); lampAtMoment(x, t, to, c); }
                        }
                    }
                }
                if (share <= 0.002) continue;
                if (!open) {  // seen from the lamp's own places, whose mean is as soft an edge as the lamp is wide
                    const uint step = x.half_ < 0.75 ? 4u : moments > 1u ? 2u : 1u;
                    float seen = 0.0;
                    for (uint j = k & (step - 1u) & 1u; j < 4u; j += step) seen += seenPast(index, groups, poses > 1u, px, pointTo(to + (step == 4u ? 0.0 : x.half_ * kOnLamp[j]) - px, c), t, until, groupFarthest[e], step == 4u ? cut : 0.5 * cut);
                    share *= seen * 0.25 * float(step);
                }
                light += share;
            }
            const float3 its_ = min(x.light * (light / float(moments)), 1e6) * kLampParts;
            for (uint k = 0; k < 3u; ++k) sum[k] += uint64_t(its_[k]);
        }
        if (groupNext == 0u) break;
        GroupMemoryBarrierWithGroupSync();
    }
    if (all(at < lens()->picture)) written()->glow.Store(at, float4(float3(float(sum[0]), float(sum[1]), float(sum[2])) / kLampParts, 0.0));
}

// ---- together ----
// The mean over 4 x 4 of an image's pixels: every part of the places once, wherever `at` lies. `none`: how much of `far` is empty; and `thin`, below.
struct Soft { float4 near, far, nearDrawn, farDrawn; float2 none; };
Soft softOf(float2 at, In4 nears, In4 fars, In4 nones, bool open) {
    Soft o = {};
    uint2 size;
    nones.GetDimensions(size.x, size.y);
    const bool drawn = lens()->drawn != 0u;
    const SamplerState between = refs()->between;
    const float2 b = floor(at - 0.5), f = at - 0.5 - b, all = float2(size.x, size.y << lens()->drawn);
    const float2 where[3] = { b - 0.5 - (1.0 - f) / (3.0 - 2.0 * f), b + 1.0, b + 2.5 + f / (1.0 + 2.0 * f) }, much[3] = { (3.0 - 2.0 * f) / 8.0, float2(0.5), (1.0 + 2.0 * f) / 8.0 };
    for (uint y = 0; y < 3u; ++y) for (uint x = 0; x < 3u; ++x) {
        const float2 on = clamp(float2(where[x].x, where[y].y), 0.5, float2(size) - 0.5);
        const float w = much[x].x * much[y].y;
        o.near += nears.SampleLevel(between, on / all, 0.0) * w; o.far += fars.SampleLevel(between, on / all, 0.0) * w;
        if (open || drawn || (refs()->panes & kAired) != 0u) o.none += nones.SampleLevel(between, on / float2(size), 0.0).xy * w;
        if (drawn) {
            const float2 low = (on + float2(0.0, size.y)) / all;
            o.nearDrawn += nears.SampleLevel(between, low, 0.0) * w; o.farDrawn += fars.SampleLevel(between, low, 0.0) * w;
        }
    }
    return o;
}
// What a pixel in focus shows beside the picture of its mean light, for its places are looked at one by one (place_picture.slang): none of it where
// a lens or a way has spread them over other pixels.
float3 gapAt(uint2 at, bool moves) {
    Refs* r = refs();
    const int3 q = int3(at + lens()->margin, 0);
    const uint edge = r->edge.Load(q);
    float3 gap;
    if (edge == 0u) return 0.0;
    uint4* record = r->store + 4u * ((edge & ~kByArea) - 1u);
    if ((edge & kByArea) == 0u) { if (!gapOf(record, gap)) return 0.0; }
    else if ((record[kAreaGap].w & kHasGap) == 0u) return 0.0;
    else gap = asfloat(record[kAreaGap].xyz);
    const float4 d = r->discs.Load(q);
    const float spread = max(max(abs(d.x), d.w < 0.0 && d.z < 0.996 ? abs(d.y) : 0.0), moves ? length(r->motion.Load(q)) : 0.0);  // of either part
    return gap * saturate((1.0 - spread) / 0.7);
}
KERNEL
[numthreads(8, 8, 1)]
void csTogether(uint3 i : SV_DispatchThreadID) {
    Refs* r = refs();
    Lens* p = lens();
    if (any(i.xy >= p->picture)) return;
    const int3 q = int3(i.xy, 0);
    const uint2 tile = i.xy / kTile;
    const uint index = tileIndex(tile), kind = r->tiles[index].kind, sides = r->tiles[index].sides, focus = r->tiles[index].focus;
    const float2 at = float2(i.xy) + 0.5;
    const bool open = r->state->open != 0u;
    const bool drawn = p->drawn != 0u;
    const float3 gap = focus != 0u && (r->panes & kAired) == 0u ? gapAt(i.xy, r->tiles[index].moves != 0u) : float3(0.0);
    float gaps = 1.0;  // how much of it is seen
    float4 o = 0.0, shown = 0.0;  // light, and how much of the pixel is empty; and colour that no light makes, and how much of the pixel is that
    float thin = 0.0;  // of the light's luminance, what is sent by places that something covers in part: by as much as they aren't covered
    bool asItIs = kind == kNone_ && (focus == 0u || focus == kAsItIs);
    if (!asItIs) {
        Soft soft = {};
        float coarser = 0.0;  // how much the next coarser class counts here
        if (kind != kNone_) {
            if (sides != 0u) {
                const float2 in = float2(i.xy % kTile) + 0.5;
                float away = 99.0;
                for (int k = 0; k < 9; ++k) if ((sides >> k & 1u) != 0u) {
                    const int2 by = int2(k % 3, k / 3) - 1;
                    away = min(away, length(select(by < 0, in, select(by > 0, 16.0 - in, float2(0)))));
                }
                coarser = saturate(kind == kEach ? (7.5 - away) / 5.0 : (12.0 - away) / 10.0);
            }
            Soft rough = {};
            if (kind == kQuarter || (kind == kHalf && coarser > 0.0)) rough = softOf(at / 4.0, r->near2, r->far2, r->none2, open);
            else if (coarser > 0.0) rough = softOf(at / 2.0, r->near1, r->far1, r->none1, open);
            if (kind == kQuarter) soft = rough;
            else {
                if (coarser < 1.0) { if (kind == kHalf) soft = softOf(at / 2.0, r->near1, r->far1, r->none1, open); else soft = softOf(at, r->near0, r->far0, r->none0, open); }
                soft.near = lerp(soft.near, rough.near, coarser); soft.far = lerp(soft.far, rough.far, coarser); soft.none = lerp(soft.none, rough.none, coarser);
                if (drawn) { soft.nearDrawn = lerp(soft.nearDrawn, rough.nearDrawn, coarser); soft.farDrawn = lerp(soft.farDrawn, rough.farDrawn, coarser); }
            }
        }
        float4 sharp = 0.0, its = 0.0;  // csFocus's
        if (focus != 0u) { sharp = r->focus.Load(q); its = r->focusMore.Load(q); }
        float4 pane = 0.0;     // what is transparent and in focus: it has dimmed what is in focus behind it
        if (focus != 0u && (r->panes & 1u) != 0u && setsIn(r->paneCome[index].n) != 0u) pane = r->focusPane.Load(q);
        else its.w = 0.0;
        // Before what is in focus stands what is near, but for the soft share of the same things, which is in that too; and behind it, in all that is
        // left of the pixel, what is far.
        // The places have that share, `same`, only where what stands before lets it be seen: so of near.a = before + (1 - before) same what is before is left.
        const float lets = max(1.0 - pane.a - its.w, 0.0), same = its.x * lets + its.w, after = saturate((1.0 - soft.near.a) / max(1.0 - same, 0.02));
        // Where its places hardly find it, what is left is none of it: what is in focus covers a little less than all where it is drawn out.
        const float takes = after * (sharp.a * lets + pane.a), back = soft.far.a > 1e-4 ? min(max(1.0 - soft.near.a - takes, 0.0), 2.0 * soft.far.a) : 0.0;
        const float by = after * lets / max(1.0 - pane.a, 1e-3);
        gaps = by;
        o = float4(soft.near.rgb + sharp.rgb * by + pane.rgb * after, its.y * after * lets);
        if (back > 0.0) o += float4(soft.far.rgb, soft.none.x) * (back / soft.far.a);
        thin = soft.none.y + (pane.a > 0.0 ? dot(pane.rgb, kLuminance) * after * its.y * lets / max(pane.a + sharp.a * lets, 1e-3) : 0.0);
        const float all = soft.near.a + takes + back;
        if (drawn) {
            const int3 low = q + int3(0, p->picture.y, 0);
            shown = soft.nearDrawn;
            if (focus != 0u) shown += r->focus.Load(low) * by;
            if (pane.a > 0.0 || its.w > 0.0) shown += r->focusPane.Load(low) * after;
            if (back > 0.0) shown += soft.farDrawn * (back / soft.far.a);
            shown /= max(all, 0.02);
        }
        if (all > 0.02) { o /= all; thin /= all; } else { asItIs = true; o = 0.0; }
    }
    if (lampsOfTiles()[index] != 0u) o.rgb += r->glow.Load(q).rgb;
    if (p->pad0 == 40u) {  // trial
        const uint2 w = ((uint2*)(p + 1))[i.y * p->picture.x + i.x];
        const uint2 v = ((uint2*)(p + 1))[(i.y + p->picture.y) * p->picture.x + i.x];
        o.rgb = float3(unpackHalf2(w.x), unpackHalf2(w.y).x);
        shown.rgb = float3(unpackHalf2(v.x), unpackHalf2(v.y).x) - p->background.rgb * saturate(o.w);
        if (unpackHalf2(v.y).y > 0.0) shown.a = saturate(1.0 - o.w - unpackHalf2(v.y).y);
        asItIs = false; gaps = 0.0;
    }
    if (p->pad0 > 40u) {  // trial
        const int3 v = int3(i.xy + p->margin, 0);
        const float4 d = r->discs.Load(v);
        o = 0.0; shown = 0.0; thin = 0.0; gaps = 0.0; asItIs = false;
        if (p->pad0 == 41u) o.rgb = r->near.Load(v).rgb / max(d.z, 1e-3);
        if (p->pad0 == 42u) o.rgb = r->far.Load(v).rgb;
        if (p->pad0 == 43u) o.rgb = float3(max(d.y, 0.0), 0.0, max(-d.y, 0.0)) / 20.0;
        if (p->pad0 == 44u) o.rgb = d.z;
        if (p->pad0 == 45u) { const uint s = r->sets.Load(v).y; o.rgb = s == kNothing ? float3(0) : 0.1 + 0.9 * frac(float3(s) * float3(0.618, 0.381, 0.737)); }
        if (p->pad0 == 46u) { const uint n = setsIn(r->come[index].n); o.rgb = float(n) / 8.0; }
        if (p->pad0 == 47u) o.rgb = float3(kind == kEach, kind == kHalf, kind == kQuarter) * (0.2 + 0.4 * float(r->tiles[index].plain >> 8u & 3u));
        if (p->pad0 == 48u) o.rgb = float3(focus == 0u, focus == kAsItIs, focus != 0u && focus != kAsItIs) * (0.3 + 0.35 * float(r->tiles[index].moves));
        if (p->pad0 == 50u) { const uint e = r->edge.Load(v); o.rgb = float3(e != 0u, (e & kByArea) != 0u, r->k.Load(v).y >> 28u > 1u); }
        if (p->pad0 == 52u) o.rgb = (r->near.Load(v).rgb + r->far.Load(v).rgb * (1.0 - d.z)) * 0.02;
        if (p->pad0 == 53u) o.rgb = r->near.Load(v).rgb * 0.02;
        if (p->pad0 == 49u) o.rgb = float3(max(d.x, 0.0), 0.0, max(-d.x, 0.0)) / 20.0;
    }
    if (asItIs) {
        float4 ow, light;
        copied(i.xy, ow, light);
        light.rgb += o.rgb;
        if ((r->panes & 1u) == 0u || r->glassNear.Load(int3(i.xy + p->margin, 0)).y == 0.0) ow.rgb += gap;
        raiseLight(written()->outStore, i.xy, p->picture.x, brightOf(ow.rgb, light.rgb));
        written()->outS.Store(i.xy, light); written()->outOw.Store(i.xy, ow); written()->outEdge.Store(i.xy, 0u);
        return;
    }
    const float there = saturate(1.0 - o.w), lit = clamp(there - shown.a, 0.0, 1.0);
    // Its light is sent by surfaces that cover all of a place, or by something transparent that covers a share of it (place_picture.slang's C).
    const float sent = dot(o.rgb, kLuminance) - thin;
    written()->outS.Store(i.xy, float4(o.rgb, sent > 0.0 && lit < 0.9999 ? -sent : lit));
    const float3 drawnThere = p->background.rgb * (1.0 - there) + shown.rgb + gap * gaps;
    raiseLight(written()->outStore, i.xy, p->picture.x, brightOf(drawnThere, o.rgb));
    written()->outOw.Store(i.xy, float4(drawnThere, lit));
    written()->outEdge.Store(i.xy, 0u);
}
