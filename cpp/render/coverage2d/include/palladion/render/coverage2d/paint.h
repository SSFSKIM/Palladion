// What a draw paints a pixel with, and how that meets what lies below: the scalar definition, which the kernels repeat
// in coverage2d_paint.slang. Coverage and blends are integers; a gradient and a picture are read in binary32 by single
// operations that every device rounds alike, in one order. So every executor has the same bits.
//
//  * A draw has one colour at a pixel, taken at its centre and scaled by the opacity. A gradient's is its list's, straight
//    between two entries. Where the pixel, seen along the gradient, meets a hard stop (or any entry, for a gradient
//    squeezed so small that its corners show), it is the list's mean over that extent instead: |grad t| wide, which for a
//    gradient along an axis is what the pixel covers.
//  * A paint may lie on the drawing at rest: then the pixel's centre is taken back there through a net of triangles, and
//    the paint is placed and read in a frame at rest, one pixel of which is about as large as the output's.
//  * A field's is its list's at the depth t in the edge that its sets of distances give, as the mean over what t changes
//    across the pixel.
//  * A form's is that of its lights, laid over one another: each its list's at the depth t that the light on the form has
//    there, the form being worked out at the pixel (coverage2d_form.slang).
//  * A fragment is replaced by a colour that blends normally with an alpha of exactly one, else blended. The point
//    alphas take the same alpha.
//  * Blends are the W3C compositing document's, on premultiplied encoded values, for any alpha below; each result
//    saturates at one. `plus` adds light and leaves the alpha.
#pragma once
#include <array>
#include <bit>
#include <atomic>
#include <cstdint>
#include <cstring>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <tuple>
#include <unordered_map>
#include <vector>

#include "palladion/render/coverage2d/paint_layout.h"
#include "palladion/scene/description.h"

namespace palladion::render::coverage2d {

using C4 = std::array<uint32_t, 4>;
constexpr C4 kClear{};

// A stop list's colours under one spread, as the kernels read them.
struct ColourList {
  std::vector<uint32_t> words;
  ir::Hash stops;
  schema::Spread spread;
  bool opaque = false, hard = false;  // has it a hard stop?
  bool plain = false;                 // every cell holds its colours
  uint32_t bits = 0;                  // PAINT_BITS
  float fine = 0;                     // with a reach past this a pixel needs the mean at every corner, else at hard stops alone
  C4 first, last, mean;               // before the first stop, after the last, and over the whole period
  uint32_t entries() const { return words[LIST_ENTRIES]; }
};
// The straight pieces keep within a quarter of a code of 1023 of the colours between two stops. Kept for the lists used
// last, so a list that holds still is made once. Any thread.
std::shared_ptr<const ColourList> colour_list(const scene::StopList& stops, schema::Spread spread);
// A list's colour at a place in [0, 1].
C4 list_colour(const ColourList& list, float at);

struct PlacedGradient {
  uint32_t net = 0;                         // 1 + its place among the nets; 0: it does not lie at rest
  std::array<float, 3> form{};              // T
  float reach = 0;                          // PLACE_REACH
  std::array<uint32_t, PLACE_WORDS> place{};  // a radial one's
  float light = 1;                            // PLACE_LIGHT
  std::shared_ptr<const ColourList> list;
  // With PAINT_PLACED: the grain's image, by its place among the pictures, as strong as it is, and the places of the stops; none without one.
  uint32_t grain = 0;
  float strength = 0;
  std::vector<float> stops;
};

// Whether every pixel of a tile has its centre's colour, though the gradient is PAINT_RARE: no hard stop and no bend past what
// a cell holds comes near (paint_layout.h EVEN_*). Then the tile is drawn as if it were not.
bool even_gradient(uint32_t what, const PlacedGradient& g, uint32_t tile_x, uint32_t tile_y);

// What a picture is read from, by the name of all that it depends on. It is made when it is first asked for, by whoever
// asks, on any thread: a frame's upload, a device's resident store, or a reader on the CPU.
class PictureWords {
 public:
  virtual ~PictureWords() = default;
  virtual std::shared_ptr<const std::vector<uint32_t>> make() const = 0;  // `words` of them; not kept here
  const ir::Hash name;
  const size_t words;
  const uint32_t nanos;  // about what a byte of it takes a core to make
  // It is made of an image alone, not of how a frame shows it: a drawing of a film, which other frames may well show too.
  const bool drawing;

 protected:
  PictureWords(const ir::Hash& n, size_t w, uint32_t ns, bool d) : name(n), words(w), nanos(ns), drawing(d) {}
};
template <class T>
class Later : public PictureWords {
 public:
  Later(const ir::Hash& name, uint32_t w, uint32_t h, size_t words, std::function<std::shared_ptr<const T>()> from)
      : PictureWords(name, words, T::kNanos, T::kDrawing), width(w), height(h), from_(std::move(from)) {}
  std::shared_ptr<const std::vector<uint32_t>> make() const override {
    auto made = at_.load(std::memory_order_acquire) ? kept_ : from_();
    return {made, &made->words};
  }
  const T& operator*() const {  // kept from here on
    if (const T* at = at_.load(std::memory_order_acquire)) return *at;
    std::lock_guard lock(mutex_);
    if (!kept_) kept_ = from_();
    at_.store(kept_.get(), std::memory_order_release);
    return *kept_;
  }
  const T* operator->() const { return &**this; }
  const uint32_t width, height;

 private:
  std::function<std::shared_ptr<const T>()> from_;
  mutable std::mutex mutex_;
  mutable std::shared_ptr<const T> kept_;
  mutable std::atomic<const T*> at_{nullptr};
};

// A blurred picture's cells (soft.h makes them).
struct Cells {
  static constexpr uint32_t kNanos = 4;  // PictureWords::nanos, with the drawing of its content
  static constexpr bool kDrawing = false;
  uint32_t width = 0, height = 0;
  bool colour = false;
  std::vector<uint32_t> words;  // paint_layout.h
  ir::Hash name;                // of all that made them
  static uint32_t pitch(uint32_t width, bool colour) { return colour ? 2 * width : (width + 1) / 2; }
  uint32_t pitch() const { return pitch(width, colour); }
  uint32_t at(uint32_t x, uint32_t y, uint32_t channel) const {  // channel 3 of an alpha alone is its one
    const uint32_t w = words[size_t(y) * pitch() + (colour ? 2 * x + channel / 2 : x / 2)];
    return (colour ? channel : x) & 1 ? w >> 16 : w & 0xffffu;
  }
};
struct ImageCopy;  // image.h
class AlphaMap;    // paint_tiles.h
// A field's set as the kernels read it (paint_layout.h).
struct FieldCells {
  static constexpr uint32_t kNanos = 1;  // PictureWords::nanos
  static constexpr bool kDrawing = true;
  uint32_t width = 0, height = 0;
  std::vector<uint32_t> words;
};
struct LayerView;  // layer_read.h
// What a shader of the package makes for a draw (graph::kPackagePaint): the frame's pixels from (x, y) on. `turn` is what a place
// in the shader's space gains by a pixel along x, then along y, `box_turn` the same of its share of the shape's box, and `from`
// has the two at the first pixel's middle. Where it lies in the frame is no part of what is made.
struct ShaderPicture {
  std::shared_ptr<const scene::ShaderCall> call;
  std::array<float, 4> turn{}, from{}, box_turn{};
  uint32_t width = 0, height = 0, x = 0, y = 0;
  bool same(const ShaderPicture& o) const;
};
struct PlacedPicture {
  std::array<uint32_t, PICTURE_WORDS> place{};       // a blurred picture's or an image's, without its addresses
  std::shared_ptr<const Later<Cells>> kept, narrow;  // either may be missing
  std::shared_ptr<const Later<Cells>> points;        // the narrow one's alphas at the four positions, with PICTURE_POINTS
  std::array<std::shared_ptr<const Later<ImageCopy>>, 2> copies;  // of an image, whose place it then is
  std::shared_ptr<const AlphaMap> alphas, own_alphas;  // how those of an image with some, or of `kept`, and of `narrow` lie, where that is known
  std::shared_ptr<const Later<FieldCells>> cells;    // of a field's set, whose place it then is
  std::shared_ptr<const ColourList> list;            // of a field's first set
  uint32_t net = 0;                                  // the same: 1 + its place among the nets
  std::shared_ptr<const LayerView> layer;            // it is a kept layer's, and none of the above
  std::optional<ShaderPicture> shader;               // it is a shader's, and none of the above
  std::shared_ptr<const std::array<uint32_t, VIEW_WORDS>> view;  // it is a view's: its place
  std::array<int, 4> reach{};                        // the pixels it can show in: from, up to
  std::array<const std::shared_ptr<const PictureWords>, PLACE_ADDRESSES> sources() const;  // as its addresses, null where there is none
};

// A drawing at rest under a step's camera: its net's words (paint_layout.h) and the frame at rest that they lead to.
struct PlacedNet {
  class Words {  // held by all copies in common
   public:
    Words() = default;
    Words(std::vector<uint32_t> w) : of_(std::make_shared<const std::vector<uint32_t>>(std::move(w))) {}
    size_t size() const { return of_ ? of_->size() : 0; }
    uint32_t operator[](size_t i) const { return (*of_)[i]; }
    const uint32_t* begin() const { return of_ ? of_->data() : nullptr; }  // a contiguous range, so it is a span to who asks
    const uint32_t* end() const { return begin() + size(); }

   private:
    std::shared_ptr<const std::vector<uint32_t>> of_;
  } words;
  scene::Affine2d frame{};      // the drawing's coordinates at rest to that frame's pixels, y down
  std::array<double, 4> box{};  // all that a pixel can lie at there: x0, y0, x1, y1
  uint32_t within = 0;          // of a plane: 1 + the place among the nets of the draw's own, which is laid out in it
  bool leans = false;           // the drawing is on a plane, and what a pixel covers of it differs from place to place
  double fine = 1, covers = 1;  // of a plane: scene::OnPlane's, the latter of the output's pixels
  uint32_t creases = 0;         // the word of its map of the tiles whose pixels may show more than one place (CREASES_*); 0: none do
  uint32_t laps = 0;            // the same of those alone where parts lie over one another, which is all that a paint of SHEET_READ asks
  uint32_t tile = 16;           // how wide those are: of a net in a plane no narrower than its cells, for that frame can be very large
  uint32_t shared(uint32_t what) const { return SHEET_READ(what) ? laps : creases; }  // the one of the two that a paint asks
  // `f(x, y)` of each that such a map names itself; and whether pixels may in any from x0, y0 to x1, y1, both included.
  void each_crease(uint32_t map, auto&& f) const {
    if (!map) return;
    const uint32_t* w = words.begin() + map;
    const uint32_t pitch = ((w[CREASES_SIZE] & 0xffff) + 31) / 32;
    for (uint32_t k = 0; k < pitch * (w[CREASES_SIZE] >> 16); ++k)
      for (uint32_t left = w[CREASES_BITS + k]; left; left &= left - 1)
        f((w[CREASES_FROM] & 0xffff) + 32 * (k % pitch) + uint32_t(std::countr_zero(left)), (w[CREASES_FROM] >> 16) + k / pitch);
  }
  bool creased_in(uint32_t map, uint32_t x0, uint32_t y0, uint32_t x1, uint32_t y1) const {
    if (!map) return false;
    const uint32_t* w = words.begin() + map;
    const uint32_t across = w[CREASES_SIZE] & 0xffff, down = w[CREASES_SIZE] >> 16;
    const auto in = [](uint32_t at, uint32_t from, uint32_t many) { return at < from ? 0 : std::min(at - from, many - 1); };
    const uint32_t left = in(x0, w[CREASES_FROM] & 0xffff, across), right = in(x1, w[CREASES_FROM] & 0xffff, across);
    for (uint32_t y = in(y0, w[CREASES_FROM] >> 16, down); y <= in(y1, w[CREASES_FROM] >> 16, down); ++y)
      for (uint32_t k = left / 32; k <= right / 32; ++k)
        if (w[CREASES_BITS + y * ((across + 31) / 32) + k] & (k == left / 32 ? ~0u << left % 32 : ~0u) & (k == right / 32 ? ~0u >> (31 - right % 32) : ~0u)) return true;
    return false;
  }
};
// The place at rest of a pixel's centre, less half a pixel as pixels' numbers are, and what it gains by a pixel along x,
// then along y.
struct RestPlace {
  float x, y;
  std::array<float, 4> turn{1, 0, 0, 1};
};
RestPlace plane_at(std::span<const uint32_t> net, float x, float y);  // on a plane (PLANE_*), of a pixel's number
// Where a pixel of the output lies: in the frame that the draw is laid out in, which is the output's or on a plane; and in
// its paint, through its own net. `bent`: what that net alone gives.
struct PixelPlace {
  RestPlace on, at;
  std::array<float, 4> bent{1, 0, 0, 1};
  bool leans = false;
};
// Where a pixel lies at rest: in one part of the drawing, or, where that has folded over itself, in two, the one on top first. What lights a
// part is found at its middle; its paint is read at so many places as it is squeezed there, of which each counts for some of 64. On a plane
// it is read at one, since each reader there takes in all that a pixel covers.
class RestPlaces {
 public:
  // Of a pixel that lies at `on` where the net is laid out; without a net, that place alone.
  RestPlaces(const RestPlace& on, bool leans, std::span<const uint32_t> net);
  bool bent() const { return net_; }
  uint32_t parts() const { return shared_ ? 2 : 1; }
  uint32_t share(uint32_t part) const { return parts_[part].counts; }  // of the pixel, of 64
  uint32_t size(uint32_t part) const { return parts_[part].along * parts_[part].across; }
  PixelPlace middle(uint32_t part) const { return place(parts_[part]); }
  PixelPlace at(uint32_t part, uint32_t i, uint32_t& counts) const;

 private:
  struct Part {
    const uint32_t* triangle = nullptr;
    float l1 = 0, l2 = 0;            // the shares of its second and third corner
    std::array<float, 4> gain{};     // what each gains by a pixel along x, then along y
    uint32_t counts = 64, along = 1, across = 1;
    std::array<float, 4> steps{};  // from place to place, in pixels: along the way it is squeezed most, and across
    float real(size_t i) const { return std::bit_cast<float>(triangle[i]); }
    float place(size_t i) const;
    void spread();
  };
  PixelPlace place(const Part& p) const;
  RestPlace on_;
  bool leans_;
  const uint32_t* net_;
  std::array<Part, 2> parts_;
  bool shared_ = false;
};
// Nets kept across a frame's readers and across frames, by all that they are made from, so that keeping one changes no byte.
// Bounded: what was used longest ago goes first. A copy is the same store.
class NetStore {
 public:
  explicit NetStore(size_t bytes = size_t(64) << 20);
  // As place_net gives it.
  std::optional<PlacedNet> get(const scene::Rest& rest, const scene::Affine2d& px, int width, int height, bool smooth, size_t pixels = 0);
  uint64_t made() const;

 private:
  struct Impl;
  std::shared_ptr<Impl> impl_;
};
// `px` takes the draw's geometry to pixels. Nullopt: no triangle of it has an area, and it paints nothing.
// `smooth`: how places at rest go by a pixel changes from corner to corner (NET_SMOOTH), as a form under light needs it.
// `pixels`: on a plane, the picture's, by which the grid is sized and not by the frame at rest.
std::optional<PlacedNet> place_net(const scene::Rest& rest, const scene::Affine2d& px, int width, int height, bool smooth, size_t pixels = 0);
// A step's nets. One that several draws name in one place is there once.
class Nets {
 public:
  // 1 + its place in `placed`; 0: it paints nothing. `smooth`, `pixels`: as place_net's. `kept`: where it is looked for before it is made.
  uint32_t add(const scene::Rest& rest, const scene::Affine2d& px, int width, int height, bool smooth = false, NetStore* kept = nullptr, size_t pixels = 0);
  // A plane, `px` taking the picture's places to pixels, of which it has `width` by `height`; `within`: the draw's own net.
  uint32_t lean(const scene::OnPlane& plane, const scene::Affine2d& px, int width, int height, uint32_t within);
  std::vector<PlacedNet> placed;

 private:
  std::vector<std::tuple<ir::Hash, scene::Affine2d, int, int, bool, size_t, uint32_t>> known_;
};

struct Placed;
struct Paint {
  std::array<float, 4> color{};  // solid: premultiplied, encoded. A gradient: its opacity in [3]. Any other: what multiplies it
  uint32_t entity = 0;
  uint32_t what = PAINT_SOLID;   // PAINT_WHAT's word
  uint32_t gradient = 0;         // of Paints::gradients, or of its pictures, images and fields' first sets among them, or of its forms
  uint32_t net = 0;              // 1 + its place among Paints::nets, with PAINT_BENT
  uint32_t edge = 0;             // 1 + its place among Paints::edges, with PAINT_EDGE

  uint32_t kind() const { return what & 15u; }
  uint32_t blend() const { return PAINT_BLEND(what); }
  bool pictured() const { return (kind() >= PAINT_PICTURE && kind() <= PAINT_LAYER) || kind() == PAINT_SHADER || kind() == PAINT_VIEW; }
  bool whole() const { return edge || kind() == PAINT_PICTURE || kind() == PAINT_LAYER; }  // drawn where it reaches, and not by a shape of its own
  std::array<int, 4> reach(const Placed& of) const;
  bool plain() const { return !(what & PAINT_NOT_PLAIN); }  // solid and normal
  bool opaque() const { return plain() ? color[3] == 1 : (what & PAINT_OPAQUE) != 0; }
};

// A form under its lights (paint_layout.h), without the words of its net, its lists and the row of what lies under it.
struct WideField;
struct PlacedForm {
  std::shared_ptr<const WideField> wide;
  scene::FormUse::Return returning = scene::FormUse::Return::None;
  float gives = 1;
  std::vector<uint32_t> words;
  std::vector<std::shared_ptr<const ColourList>> lists;  // by light
  uint32_t net = 0;                                      // 1 + its place among the nets
  std::optional<Paint> under;                            // FORM_UNDER
};

// A soft edge (paint_layout.h), without the words of its list and of the row that it lies under.
struct PlacedEdge {
  std::vector<uint32_t> words;
  std::shared_ptr<const ColourList> list;  // null: the share inside
  std::array<int, 4> reach{};              // the pixels it can show in: from, up to
  uint32_t kind = PAINT_SOFT, gradient = 0, net = 0;  // of the paint that it is on (Paint)
};

// What a step's draws are painted with.
struct Placed {
  std::vector<PlacedEdge> edges;
  std::vector<PlacedForm> forms;
  std::vector<PlacedGradient> gradients;
  std::vector<PlacedPicture> pictures;
  Nets nets;
};
inline std::array<int, 4> Paint::reach(const Placed& of) const { return edge ? of.edges[edge - 1].reach : of.pictures[gradient].reach; }

// Is the mean of blends the blend of the means, where one side varies?
constexpr bool linear_blend(uint32_t mode) { return BLEND_LINEAR(mode); }
constexpr float kAboveWhite = 1 << ABOVE_BITS;  // the most that a colour above white is held at

struct GroupTable;  // groups.h

// A step's, by draw, then those of draws that took over groups (groups.h).
struct Paints {
  std::span<const Paint> draws;
  std::span<const PlacedGradient> gradients;
  std::span<const PlacedPicture> pictures{};
  std::span<const PlacedNet> nets{};
  std::span<const PlacedForm> forms{};
  std::span<const PlacedEdge> edges{};
  std::optional<C4> base;  // what the draws lie on, opaque; nothing where absent
  const GroupTable* groups = nullptr;
  bool above = false;  // colours may pass white: they are held in units of kAboveWhite (paint_layout.h, ABOVE_BITS)

  Paints(std::span<const Paint> d, std::span<const PlacedGradient> g = {}, std::optional<C4> b = {}, const GroupTable* t = nullptr,
         std::span<const PlacedPicture> p = {}, std::span<const PlacedNet> n = {}, std::span<const PlacedForm> f = {},
         std::span<const PlacedEdge> e = {}, bool white_passed = false)
      : draws(d), gradients(g), pictures(p), nets(n), forms(f), edges(e), base(b), groups(t), above(white_passed) {}
  Paints(const std::vector<Paint>& d) : draws(d) {}
  size_t size() const { return draws.size(); }
  const Paint* data() const { return draws.data(); }
  const Paint& operator[](size_t i) const { return draws[i]; }
  bool plain() const;  // no gradient, no blend: every kernel's older half draws it
};
C4 base_colour(const scene::Vec3& encoded, bool above = false);

// A description's draw, `alpha` being its colour's times its opacity. `px` takes the draw's geometry to pixels, y down.
// The gradients it needs are added to `gradients`; one that shows a single colour becomes solid.
// With a net, `px` is its frame.
Paint paint_of(const scene::Draw2& draw, const scene::Affine2d& px, int width, int height, std::vector<PlacedGradient>& gradients,
               const PlacedNet* net = nullptr);
// What the draw's brightness makes of the colours of `paint`, its own, and `above` the unit that they are in. A factor on
// encoded, premultiplied colours, sRGB's curve taken at the brightness; the alpha keeps. Without `above` it is at most 1.
void light_paint(Paint& paint, std::vector<PlacedGradient>& gradients, float brightness, bool above);
// The draw's geometry to pixels, before any rounding to binary32.
scene::Affine2d to_pixels(const scene::Draw2& draw, const std::optional<scene::OverlayHeader>& header, float px, int width, int height,
                           const std::array<double, 2>& aside = {});
// How far the middle of the frame lies from the middle of a picture of it, in pixels, y down (scene::View::middle).
inline std::array<double, 2> aside_of(const scene::View& v, float px) { return {-double(px) * v.middle[0], double(px) * v.middle[1]}; }
// The colour at pixel (x, y).
C4 colour_at(const Paint& paint, const Paints& of, int x, int y);
inline C4 colour_at(const Paint& paint, std::span<const PlacedGradient> gradients, int x, int y) {
  return colour_at(paint, Paints({}, gradients), x, y);
}

// sRGB-encoded and linear light, premultiplied; what a colour has beyond its alpha is light added to it.
C4 to_linear(const C4& encoded);
C4 to_encoded(const C4& linear);
C4 blend(uint32_t mode, const C4& below, const C4& colour);
inline bool replaces(uint32_t mode, const C4& colour) { return mode == BLEND_NORMAL && colour[3] == 1u << 24; }
// What it lets through of the 3D scene where it covers, at the four positions of a pixel's samples.
std::array<float, 4> keep_of(const Paint& paint, const Paints& of, const C4& colour, int x, int y);

// What of a frame's pictures the device's resident memory holds, by name: the place in the frame's set, and the byte from
// that range's start.
struct NameHash {
  size_t operator()(const ir::Hash& h) const {
    size_t v;
    std::memcpy(&v, h.bytes.data(), sizeof v);
    return v;
  }
};
struct ResidentPlace {
  uint32_t range;
  uint64_t offset;
};
using ResidentPlaces = std::unordered_map<ir::Hash, ResidentPlace, NameHash>;

// What follows the `row_words` of a table's rows: the nets, each gradient's place and each list once. The pictures' places come after
// all else that a step uploads, and behind them the words of those pictures that are not resident, each once.
struct PaintTable {
  std::vector<uint32_t> words;
  std::vector<std::array<uint32_t, 2>> at;  // by gradient: its place, its list, from the table's start
  std::vector<uint32_t> lists, nets, forms, edges;  // by picture: a field's list; by net, by form and by edge: its words

  struct Source {
    std::shared_ptr<const PictureWords> of;
    std::optional<ResidentPlace> resident;
    size_t own = 0;  // else its first word among the frame's own
  };
  std::vector<uint32_t> pictures;  // by picture its PAINT_AT; a kept layer's place is among `words`, not `places`
  std::vector<std::array<uint32_t, PICTURE_WORDS>> places;  // without the addresses
  std::vector<Source> sources;
  std::vector<std::array<uint32_t, PLACE_ADDRESSES>> reads;  // by place and address: 1 + a source; 0: none
  size_t own_words = 0;
  std::vector<ShaderPicture> shaders;  // those that shaders make, each once
  std::vector<uint32_t> made;          // by place: 1 + which of them it is; 0: none
  struct WideDispatch {
    std::shared_ptr<const WideField> field;
    size_t room, input, output;  // word offsets in the uploaded pictures and writable places
    uint32_t sites;
  };
  std::vector<WideDispatch> wide;
  size_t probe_words = 0;
  size_t wide_words = 0;  // of `own_words`, the first: those of `wide`
  size_t place_count() const { return places.size() + 4 * wide.size(); }  // one dispatch per four ordinary places
  size_t picture_words() const { return places.size() * PICTURE_WORDS + own_words; }
  void reside(const ResidentPlaces& resident);  // which of the sources lie there, and so where the others are
  void field_products(std::span<const ir::Hash> names);
  void put_pictures(std::byte* to) const;  // the places, then the words, which are made here
  // The addresses of a picture's place, that of the words behind the places, the set's and those of what shaders make being given.
  std::array<uint64_t, PLACE_ADDRESSES> addresses(size_t place, uint64_t own, std::span<const uint64_t> resident, std::span<const uint64_t> shaded = {}) const;
};
// A draw's soft edge at a pixel, by which its colour is multiplied: the share of it inside, or a list's colour at the depth.
C4 edge_at(const PlacedEdge& edge, std::span<const PlacedPicture> pictures, float fine, const PixelPlace& place);
PaintTable paint_table(const Paints& paints, size_t row_words, const ResidentPlaces* resident = nullptr);
// A draw's row.
std::array<uint32_t, PAINT_WORDS> paint_row(const Paint& paint, const Paints& of, const PaintTable& table);

}  // namespace palladion::render::coverage2d
