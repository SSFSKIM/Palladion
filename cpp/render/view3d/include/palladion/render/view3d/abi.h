#pragma once
#include <cstdint>

namespace palladion::render::view3d::abi {

// places.slang: where a draw stands in the scene's world at a step, and what it looks like. Neither has the camera or the
// exposure in it, so what holds still has the same ones in every frame.
struct Place {
  float turn[9];           // the matrix without the translation, column after column
  float high[3], low[3];   // the translation as the sum of two
  std::uint32_t word;      // kMirrors; the other bits are its writer's
};
inline constexpr std::uint32_t kMirrors = 1;
inline constexpr std::uint32_t kBends = 4;  // of a copy's, whose bit 1 says that it moves, and whose row is from bit 3 on
struct Look {
  float base[4], emission[4], params[4];
  std::uint32_t meta[4];  // as DrawRecord's; none of them mirrors
};
static_assert(sizeof(Place) == 64 && sizeof(Look) == 64);
// Draws that follow one another, whose places and looks lie together.
struct Run {
  std::uint64_t places, looks;
  std::uint32_t first, pad;  // the draw of the first of each
};
static_assert(sizeof(Run) == 24);
inline constexpr std::uint32_t kRunFrom = 13;  // of Chunk::looks and places: the run, over the flags of its draw
inline constexpr std::uint32_t kMostRuns = 1u << (32 - kRunFrom);

// Per recording only. Handles follow pointers and scalars in both Slang targets.
// raster.slang: `first` is the number of the first triangle, less one, or 6 * first_glyph for cards.
struct Raster {
  std::uint64_t step, draws, runs, chunks, meshes;
  std::uint32_t first, bits;
  std::uint64_t glyphs, curves, words;
  std::uint64_t heads, counter, nodes;
  std::uint64_t shaded, others;  // the first of a build whose fragments light what is transparent
  std::uint64_t opaque_depth, opaque_draw;
};
static_assert(sizeof(Raster) == 128);

// shade.slang: what a view's triangles are drawn and shaded from. The same at every step.
struct Chunk {
  std::uint32_t draw, place;    // the place in the numbers of its run: of what stands once, the draw
  std::uint32_t looks, places;  // the runs that have the draw's look and the place, from kRunFrom on, over the draw's flags
  std::uint32_t mesh;           // of the meshes', DrawSet::meshes and then its surfaces given as a formula
  std::uint32_t indices;        // the first of the chunk's
  std::uint32_t triangles;
  std::uint32_t points;         // words from the mesh's vertices to the form's that a copy has
};
static_assert(sizeof(Chunk) == 32);
struct Mesh {
  std::uint64_t vertices, indices;  // a formula's surface's at the step
};
static_assert(sizeof(Mesh) == 16);
struct Shaded {  // then a Mesh each, and after them a Run each
  std::uint64_t step, draws, runs, chunks, more, copies;  // `more`: the chunks after the first `count`; `copies`: those after them
  std::uint32_t bits, count, pictures, pad;               // `pictures`: how many are of `more`, cards', whose CardPictures follow
};
static_assert(sizeof(Shaded) == 64);
// copies.slang.
struct CopyDraw {
  std::uint64_t which, matrices, values, forms, boxes;
  std::uint32_t which_stride, matrix_stride;  // words
  std::uint32_t rows, child;
  std::uint32_t first_unit, units, kind;
  std::uint32_t first_step;
  Chunk chunk;  // with all of its triangles
  std::uint32_t chunks;
  std::uint32_t own[5];  // words in `values` of the first row's colour, metalness, roughness, emission and opacity; UINT32_MAX: `look`'s
  std::uint32_t params, param_count;  // among the CopyParams after the steps
  std::uint32_t form_words;  // from the points of a form to the next one's; 0: there is one
  std::uint32_t bends;       // kBends, where a form changes its shape in the shutter
  std::uint32_t rungs[3][2];  // of its mesh's coarser lists, by a word's upper four bits: where among its indices, and how many triangles
  Look look;             // which every copy has but for these
  std::uint32_t thins, pad;  // far copies may be fewer and larger
};
static_assert(sizeof(CopyDraw) == 240);
// copy_rungs.slang: a draw whose copies may be coarser than its mesh, or one whose words are only handed on (`which` null).
struct RungDraw {
  std::uint64_t which, matrices, forms;  // of the shutter's middle; `forms` null where its copies have one
  std::uint32_t rows, child, first_unit, first;  // `first`: of its words
  float space[9];     // from where its rows' matrices lead to the camera, by rows
  float at[3];        // and there that place's origin
  float below[9];     // from the mesh to where they begin, by rows
  float middle[3];    // of the mesh's box there
  float reach;        // from there to any corner of it, before the row's matrix
  float far[3];       // of each list (shapes/coarser.h), in the mesh's units
  float half[3];      // of the mesh's box where the rows begin, half its sides, of copies that thin; or 0
  std::uint32_t pad;
};
static_assert(sizeof(RungDraw) == 168);
struct RungPush {
  std::uint64_t draws, out;
  float per_metre, flat;  // how many pixels a metre is at the distance of one, at most; and at any, where the view is no perspective
  float most;             // of a pixel that a copy may be off
  std::uint32_t count, base, end;
  float focal;            // as per_metre, at least
  std::uint32_t pad;
};
struct CopyStep {
  float clip[4][4];  // by columns
  float box[3][4];
  Place place;
  float below[3][4];
  float whole[3], focal;  // the middle of the box about all that is copied together, in the copied thing's space; pixels a unit has one unit away
  float half[3], pad;     // and half its size
};
static_assert(sizeof(CopyStep) == 256);
struct CopyHead {
  std::uint32_t draws, steps, units, bits;
  std::uint32_t places, looks_at;
  std::uint32_t size[2];
  std::uint32_t first_unit[5], first_chunk[5];
  float reach[2];
  std::uint32_t chunks_at, places_at, own_at, own_stride, params_at, pad[3];
};
static_assert(sizeof(CopyHead) == 112);
/// The first row's value of a number that a shader is called with, a word in the draw's `values`; and the words to the next row's, with
/// kBareParam where it may be infinite or no number (scene::Copied::Param::bare).
struct CopyParam {
  std::uint32_t at, width;
};
inline constexpr std::uint32_t kBareParam = 1u << 31;
inline constexpr std::uint32_t kCopiesShown = 16;  // the word of the product that says how many places there are
// The words that the arguments of a kind's draw begin at, four a kind: all its copies; and the same in one of two places, by whether no
// copy of the kind mirrors or some do, with nothing to draw in the other.
inline constexpr std::uint32_t kCopiesFacing = 20, kCopiesAsking = 36, kCopiesChunks = 52;  // and then the chunks
// copied.slang: where to read where copies stand at some steps.
struct CopiedPlaces {
  std::uint32_t first, bits, chunks, now, then[8];
  float origin_high[3], origin_low[3];
  std::uint32_t between, pad;
};
static_assert(sizeof(CopiedPlaces) == 80);
struct CopiesPush {
  std::uint64_t draws, head, scratch, out;
  std::uint32_t base, end;
};
inline constexpr std::uint32_t kCardChunk = UINT32_MAX;  // Chunk::mesh of a card's picture, whose CardPicture is `indices`
// card_picture.slang: after the cards' chunks, one for each card read as a picture, and then the words of their places.
struct CardPicture {
  float plane[4];
  std::uint32_t draw, id;  // its chunk's first number
  std::uint32_t place;     // words from the first CardPicture
  std::uint32_t products;  // of the addresses after Shaded, the first picture's
  float across[4], from[2];  // cells to pixels
  std::uint32_t rest;      // of the addresses after Shaded, those that follow the pictures': an indirect draw's four words, the bins, their words
  float depth;             // everywhere on it; or kLeaning: then `plane` has the depth, what it gains by a pixel along x, along y, and its number at the corner of the picture
};
static_assert(sizeof(CardPicture) == 64);
inline constexpr float kLeaning = -1;
// sort_cards.slang: some tiles of one part of one card's picture.
struct SortCards {
  std::uint64_t shaded, bins, runs;
  std::uint32_t card, product;
  std::uint32_t x0, y0, x1, y1;
  std::uint32_t x, y, across, apart;
};
static_assert(sizeof(SortCards) == 64);
inline constexpr std::uint32_t kRunTiles = 16;  // the most tiles of one run
inline constexpr std::uint32_t kRunBytes = 8, kCardDraws = 32;  // of a run, and of what follows the pictures' addresses
inline constexpr std::uint32_t kBin = 8;  // px
inline constexpr std::uint32_t kFlatNodes = 8;  // the most nodes that flat things joining a list ask for at once
struct Addresses {  // addresses.slang's
  std::uint64_t from, to;
  std::uint32_t words, pad;  // of 8 bytes
};
static_assert(sizeof(Addresses) == 24);
inline constexpr std::uint32_t kAddressWords = 64;  // a group's

// images.slang: a draw's images are entries of this size among the step's records, the first of them what its corners hold,
// then its images in the order of their kinds, then its lines.
inline constexpr std::uint32_t kInPatches = 4;
struct ImageHead {
  std::uint32_t uv[2], tangent;  // in words from `skin`; of a formula's surface `uv` is instead how many corners it has from side to
                                 // side of a fold, and the ways across which it is folded (exprnodes/layout.h); or of one that is cut by
                                 // the picture where its shares begin, from the draw's vertices, and kInPatches
  std::uint32_t color;           // likewise linear r, g, b and opacity at each corner, or 0
  std::uint32_t across, down;    // the samples of a formula's grid; 0 for a mesh
  std::uint64_t skin;            // of a mesh the address of what lies on it, which only an attempt's CPU work knows
  std::uint32_t value;           // in words from the draw's vertices: a number at each corner that the surface's colour follows; or 0
  std::uint32_t bits;            // kHead...
  std::uint32_t place[2];        // of the number, as floats: times the first and the second added is its place in the colours of it. Or,
                                 // with kHeadScale, first the first record of a scale's colours; without a `value` the stride is then the
                                 // coordinate before the model that it takes for its number
};
// Whether SurfaceLines come after the images; whether its image is a sky's (scene::shows_sky); from kHeadCuts on how many cutters
// take part of the draw away, whose shapes come after those with as many CutterPlaces; whether a scale gives its colour; from kHeadStride on how many words the
// numbers are apart; and from kHeadLater on, 1 for the first kind of image after Cut, those of its images whose kind a look's flags
// have no room for.
inline constexpr std::uint32_t kHeadLines = 1, kHeadSky = 2, kHeadCuts = 2, kHeadScale = 32, kHeadStride = 8, kHeadLater = 16;
inline constexpr std::uint32_t kHeadLayers = 1u << 31;  // SurfaceLayers come after the lines
inline constexpr std::uint32_t kHeadMarks = 64;         // and last a MarkList, then for each mark a CutterPlace, a MarkLook, a MarkShape and its image, and a MarkTree of many
struct SurfaceImage {
  float u[3], strength, v[3];
  std::uint32_t bits;
  std::uint64_t image, sampler;  // handles
};
struct SurfaceLayers {  // scene::SurfaceLayers, the sheen's colour as it is stated
  float coat, coat_roughness, anisotropy, turn;
  float sheen[3], sheen_roughness;
  std::uint32_t pad[4];
};
struct SurfaceLines {  // after the images'
  float color[3], opacity;  // in linear light
  float every[2], from[2];  // a line where every * (u, v from 0 to 1) + from is a whole number; 0 and a half for none
  float width;              // px
  std::uint32_t pad[3];
};
struct CutterShapes {
  std::uint32_t shape[4];  // schema::CutterShape
  std::uint32_t pad[8];
};
struct CutterPlace {
  float rows[3][4];  // from the draw's own space to the cutter's; one that takes nothing at the step is a half space far off
};
struct MarkList {
  std::uint32_t count, sheet;
  float glass;
  std::uint32_t tree, pad[8];
};
// Which of many marks may reach a place (shaders/view3d/mark_tree.slang).
struct MarkTree {
  std::uint32_t always, own, scene;
  float spread_own, spread_scene;
  std::uint32_t pad[7];
};
struct MarkNode {
  float lo[3];
  std::uint32_t steps, boxes[12], child[8];
};
static_assert(sizeof(MarkTree) == 48 && sizeof(MarkNode) == 96);
// What is painted onto a surface (shaders/view3d/marks.slang).
inline constexpr std::uint32_t kMarkColours = 1, kMarkMetals = 2, kMarkRoughens = 4, kMarkGlows = 8, kMarkCoats = 16, kMarkSheer = 32, kMarkMultiplies = 64,
                               kMarkShades = 128, kMarkPictured = 256, kMarkFromScene = 512, kMarkFront = 1024, kMarkBack = 2048, kMarkCoatRoughens = 4096;
struct MarkLook {
  float color[3], opacity, emission[3], metalness, roughness, coat, coat_roughness;
  std::uint32_t bits;
};
struct MarkShape {
  float half[2], near, far, soft, full, none;
  std::uint32_t pad[5];
};
static_assert(sizeof(MarkList) == 48 && sizeof(MarkLook) == 48 && sizeof(MarkShape) == 48);
static_assert(sizeof(ImageHead) == 48 && sizeof(SurfaceImage) == 48 && sizeof(SurfaceLines) == 48 && sizeof(CutterShapes) == 48 && sizeof(CutterPlace) == 48);
// shaders/rays/let_by.slang: an image that lets light through its surface, for a kernel that asks rays.
struct RayImage {
  SurfaceImage image;
  std::uint64_t mesh;         // its range's address; 0 for a formula
  std::uint32_t uv, indices;  // in words from there; of a formula, whether its triangles wind the other way about
  std::uint32_t across, down, more;  // down: of a mesh 0, or where its vertices are elsewhere scene::Shape::uv_area's bits, which are not 0
  float opacity;
  // Of a field, across is triangles per row; the image filter reads a row's constant size from the
  // same resident range as engine.rows. The volume is the part of its scale from inside the copied group.
  std::uint64_t sizes;
  std::uint32_t width;
  float volume;
  std::uint64_t selected, pad;  // original row numbers, if the rows are partitioned by child
};
static_assert(sizeof(RayImage) == 112);
// And the cutters that take part of a surface away: what lies in one of them takes nothing of a ray.
struct RayCuts {
  std::uint32_t count, shape[4];
  std::uint32_t next;  // what is left of the surface takes this: a draw's word without cutters
  std::uint32_t marks, first;  // so many RayMarks, from so many bytes behind this on
  float pane;
  std::uint32_t tree, pad[2];  // a MarkTree of theirs, so many bytes behind this
  CutterPlace places[4];
};
static_assert(sizeof(RayCuts) == 240);
struct RayMark {
  CutterPlace to;
  MarkShape shape;
  SurfaceImage image;
  std::uint64_t mesh;
  std::uint32_t indices, bits;  // 1: it has an image; 2: on a sheet; 4: from the scene; 8, 16: on its front, its back
  float opacity;
  std::uint32_t pad[3];
};
static_assert(sizeof(RayMark) == 176);

// resolve.slang: entities is zero without an ID output. report points to the edge
// pool header (16 bytes, capacity in words), then max layers and truncated walk.
// All row ranges of one view share that header and address the full-width image.
// pixels.slang names the same number.
inline constexpr std::uint32_t kTilesPerRow = 64;
inline constexpr std::uint32_t kNear = 4;  // fragments.slang's
// The side in pixels of a group of csPixels and csTilePixels.
inline constexpr std::uint32_t kPixelsSide = 8;
// first_row: csResolve's first row, with its first group of eight columns in the high half;
// csPixels' the same (and its end in width, columns and then rows);
// a page's ticket capacity, of a tail or of lists.
struct Resolve {
  std::uint64_t step, draws, heads, nodes, entities, report, store;
  std::uint32_t first_row, width;
  std::uint64_t lines;  // a LinesSeen, or 0
  std::uint64_t opaque_color /* where the kernel shades: Shaded's address */, opaque_draw;
  std::uint64_t ow, s, edge, entity;
  std::uint64_t opaque_depth;  // where cards are read as pictures
};
static_assert(sizeof(Resolve) == 128);
// lines_over.slang: the picture of a view's lines, of those that are light and of those that are shown as they are.
struct LinesSeen {
  std::uint64_t light[2], more[2];  // handles
  std::uint32_t pictures, pad;      // a bit for each that there is; kLinesLater: the pass that lays cards over a lit view lays them too
};
inline constexpr std::uint32_t kLinesLater = 4;
static_assert(sizeof(LinesSeen) == 40);

// edge_types.slang: of the passes that clean the edges of a sharp view (edge_step.h). EdgeFrame follows the step's records;
// then an EdgeRing for each mesh and each formula's surface, and the tables of the look.
struct EdgeFrame {
  std::uint64_t half;
  float apart;
  std::uint32_t look, triangles, pixels, shares, tables;
  float depth[2], pixel, perspective;
  std::uint32_t shades;
  float exposure, peak;
  std::uint32_t width;
};
static_assert(sizeof(EdgeFrame) == 64);
struct EdgeRing {
  std::uint64_t sides;
  std::uint32_t across, cells;  // twice the cells, and one more where exactly one of the domain's ranges runs backwards
};
static_assert(sizeof(EdgeRing) == 16);
struct EdgePatches {
  std::uint32_t count, closed, bases[2];
};
static_assert(sizeof(EdgePatches) == 16);
struct EdgeCounts {
  std::uint32_t asked[3], cut, room[4];  // of triangles, pixels and shares
};
static_assert(sizeof(EdgeCounts) == 32);
struct Edges {
  std::uint64_t shaded, frame, tiles, open, many, picked, triangles, parts;
  std::uint32_t from[2], to[2];
  std::uint64_t store, ow, s, edge, ids, depth;
};
static_assert(sizeof(Edges) == 128);
struct EdgesStore {
  std::uint64_t frame, counts, picked, parts, report, store, ow, s, edge;
};
static_assert(sizeof(EdgesStore) == 72);

}  // namespace palladion::render::view3d::abi
