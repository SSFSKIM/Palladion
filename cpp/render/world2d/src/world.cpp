#include "palladion/render/world2d/world.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <limits>
#include <numbers>
#include <stdexcept>

#include "palladion/render/coverage2d/maps.h"
#include "palladion/render/coverage2d/paint.h"
#include "palladion/scene/encoder.h"
#include "palladion/scene/hashes.h"
#include "palladion/scene/pictures.h"

namespace palladion::render::world2d {
namespace {

using namespace coverage2d::maps;
using graph::Value;
constexpr double kNoDisc = .7, kAllDisc = 1.4;  // px across: up to here the picture alone, from here on its copies alone
constexpr double kLeastDisc = .5;               // of the wanted width: what a copy's own disc has at least
constexpr double kStepped = 6;                  // px: a smaller disc that changes is mixed from two of fixed widths
/// Px of a cell of a copy that a disc of so many is made for: a pixel at most for a small one, and an eighteenth of a wide one,
/// at whose dark side a little light is many codes.
double cell_of(double disc) { return std::min(std::sqrt((.25 * disc * disc + 4. / 3) / (20. / 3)), std::max(1., disc / 18)); }
/// What a copy's own disc spreads, px², of what it should spread together with cells of `cell` px and their spline.
double spread_of(double disc, double cell) { return disc * disc + 4. / 3 - 20. / 3 * cell * cell; }

std::uint32_t bits(double v) { return std::bit_cast<std::uint32_t>(float(std::fabs(v) < 0x1p-60 ? 0 : v)); }
/// To so many digits that a pan's rounding changes none.
double rounded(double v) { return std::exp2(std::round(1024 * std::log2(v)) / 1024); }
constexpr Affine2d kStay{1, 0, 0, 1, 0, 0};

/// The parts of a picture on a grid of its own that a frame looks at: `tiles` a part each way.
struct Grid {
  std::array<std::int32_t, 2> first{};
  std::array<std::uint32_t, 2> parts{};
  std::uint32_t at = 0;  // word of the table
};
using Range = std::array<std::int64_t, 4>;  // x0, y0, x1, y1, all of them in it

/// The range of parts of `size` cells that hold `box`, or nullopt where it is too far off to be counted.
std::optional<Range> range_of(const Box& box, double size) {
  Range r;
  for (std::size_t i = 0; i < 4; ++i) {
    if (!(std::fabs(box[i]) < 0x1p40)) return std::nullopt;
    r[i] = std::int64_t(std::floor(box[i] / size));
  }
  return r;
}

void write_part(std::vector<std::uint32_t>& table, std::uint32_t at, const LayerPlace& p, std::int64_t x, std::int64_t y, std::uint32_t product) {
  table[at + PART_FIRST] = std::uint32_t(std::int32_t(x)), table[at + PART_FIRST + 1] = std::uint32_t(std::int32_t(y));
  table[at + PART_ACROSS] = p.across, table[at + PART_ACROSS + 1] = p.down, table[at + PART_PRODUCT] = product;
}

/// Adds the kept picture's parts in `in` that show anything to `table`, and to `names` those that it hasn't yet.
Grid parts_in(std::vector<std::uint32_t>& table, std::vector<LayerName>& names, const ir::Hash& content, const Box& box, std::array<float, 2> cells,
              const Range& in) {
  const auto shown = coverage2d::layer_parts(box, cells, in);
  Grid g;
  g.at = std::uint32_t(table.size());
  if (shown.empty()) return g;
  std::array<std::int32_t, 2> last{INT32_MIN, INT32_MIN};
  g.first = {INT32_MAX, INT32_MAX};
  for (const auto& p : shown)
    for (std::size_t i = 0; i < 2; ++i) g.first[i] = std::min(g.first[i], p[i]), last[i] = std::max(last[i], p[i]);
  for (std::size_t i = 0; i < 2; ++i) g.parts[i] = std::uint32_t(last[i] - g.first[i] + 1);
  table.resize(g.at + std::size_t(LAYER_PART_WORDS) * g.parts[0] * g.parts[1]);
  for (const auto& [x, y] : shown) {
    const LayerName name{content, cells, x, y};
    const auto have = std::ranges::find(names, name);
    const std::uint32_t product = std::uint32_t(have - names.begin());
    if (have == names.end()) names.push_back(name);
    const LayerPlace p = *coverage2d::layer_place(box, cells, x, y);
    write_part(table, g.at + LAYER_PART_WORDS * (std::uint32_t(y - g.first[1]) * g.parts[0] + std::uint32_t(x - g.first[0])), p,
               p.x - std::int64_t(g.first[0]) * LAYER_PART, p.y - std::int64_t(g.first[1]) * LAYER_PART, product);
  }
  return g;
}

/// The one kept picture that a content is, if it is one.
const scene::Draw2* kept_picture(const scene::OverlayStep& c) {
  if (c.draws.size() != 1 || !c.groups.empty()) return nullptr;
  const scene::Draw2& d = *c.draws[0];
  const scene::PictureUse* use = d.picture.get();
  if (!use || !use->soft || !(use->kept > 0) || use->tinted || use->inverse || use->soft->alpha || use->soft->sigma != std::array<double, 2>{}) return nullptr;
  if (d.geometry.kind != scene::GeometryRef::Kind::Whole || d.place != scene::Place::Direct || d.stroke || d.blend != schema::BlendMode::Normal) return nullptr;
  return d.color[3] * d.opacity == 1 && d.brightness == 1 ? &d : nullptr;
}
/// What a picture's colours can be beyond their alpha: whether something in there blends by Plus, at any depth but in a
/// mask, how much more than white the brightest draw is, and whether a blend there sums what two have beyond white.
struct Beyond {
  bool adding = false, sums = false;
  double brightness = 1;
  float most() const {
    if (!(brightness > 1)) return 1;
    return sums ? coverage2d::kAboveWhite : float(1.055 * std::pow(brightness, 1 / 2.4) - .055);
  }
};
bool sums(schema::BlendMode m) {
  using B = schema::BlendMode;
  return m == B::Screen || m == B::Overlay || m == B::SoftLight || (m > B::Atop && m != B::Difference);
}
std::vector<const scene::Draw2*> each(const std::vector<scene::Draw2>& draws) {
  std::vector<const scene::Draw2*> all;
  for (const auto& d : draws) all.push_back(&d);
  return all;
}
void look(Beyond& b, std::span<const scene::Draw2* const> draws, std::span<const scene::DrawGroup> groups, double over = 1) {
  const auto masks = [&](std::size_t i) {
    return std::ranges::any_of(groups, [&](const scene::DrawGroup& g) { return g.mask != schema::MaskKind::None && i >= g.mask_first && i < g.last; });
  };
  for (const auto& g : groups) b.adding = b.adding || (g.blend == schema::BlendMode::Plus && !masks(g.first)), b.sums = b.sums || sums(g.blend);
  for (std::size_t i = 0; i < draws.size(); ++i) {
    const scene::Draw2& d = *draws[i];
    const auto* in = d.picture && d.picture->soft ? d.picture->soft->content.get() : nullptr;
    const bool lit = d.brightness > 1;
    b.sums = b.sums || sums(d.blend);
    if (!in && !lit && (b.adding || d.blend != schema::BlendMode::Plus)) continue;
    if (masks(i)) continue;
    b.adding = b.adding || d.blend == schema::BlendMode::Plus;
    b.brightness = std::max(b.brightness, over * double(d.brightness));
    if (in) look(b, each(in->draws), in->groups, over * double(d.brightness));
  }
}
Beyond beyond(const scene::PictureContent& c) {
  Beyond b;
  look(b, each(c.draws), c.groups);
  return b;
}

using Record = std::array<std::uint32_t, WORLD_LAYER_WORDS>;
/// Whether what a pixel sees of two layers goes the same way over the shutter, to a thirtieth of a pixel.
bool move_alike(const Record& a, const Record& b, int width, int height) {
  if (!(a[WORLD_FLAGS] & b[WORLD_FLAGS] & WORLD_IS_SMEARED) || (a[WORLD_FLAGS] | b[WORLD_FLAGS]) & WORLD_IS_MULTIPLY || a[WORLD_GRAIN] != b[WORLD_GRAIN]) return false;
  const auto number = [](const Record& r, std::size_t i) { return double(std::bit_cast<float>(r[i])); };
  for (const std::size_t at : {std::size_t(WORLD_BACK), std::size_t(WORLD_ON)})
    for (std::size_t i = 0; i < 2; ++i)
      for (const int x : {0, width})
        for (const int y : {0, height}) {
          const auto goes = [&](const Record& r) { return number(r, at + i) * x + number(r, at + 2 + i) * y + number(r, at + 4 + i); };
          if (!(std::fabs(goes(a) - goes(b)) < 1. / 32)) return false;
        }
  return true;
}

/// Where a frame sees a layer, and through what.
struct Sight {
  const scene::SeenLayer* layer = nullptr;
  const scene::Draw2* own = nullptr;  // the kept picture that it is read from; null: it is drawn for the frame
  Affine2d m{}, back{};               // from that picture's space, or the layer's, to pixels in the middle of the shutter, and back
  Box box{};                          // of what there is, in that space
  std::array<Affine2d, 2> gains{};    // what a pixel gains to where the middle shows what it sees at the shutter's ends
  bool smeared = false;
  bool nears = false;  // or goes away, over the shutter
  std::optional<std::uint32_t> plane;  // or which picture of the planes is this layer's (SeenLayer::leans), and nothing else here is
  Box looks{};      // the part of the plane of pixels that the frame sees while the shutter is open
  double disc = 0;  // px
};

struct Maker {
  const int width, height;
  const float unit;  // px of a unit of the frame, as coverage2d counts them
  const std::array<double, 2> aside;  // coverage2d::aside_of
  const CpuResources& resources;
  const std::shared_ptr<LayerCells>& cells;
  std::span<const ir::Hash> afresh;
  FrameWorld& out;
  LightMaker& lamps;
  std::vector<Record> records;
  std::vector<std::uint32_t> parts;  // behind the records
  struct Reads {                     // of a record's words that count from the parts' first
    std::size_t record;
    std::uint32_t word;
  };
  std::vector<Reads> moved;

  Affine2d pixels(const scene::OverlayHeader& h) const {
    return after({double(unit), 0, 0, -double(unit), .5 * width + aside[0], .5 * height + aside[1]}, h.transform);
  }
  // What a lens copy is made of: units, y up, in which it has a box, cells and so many pixels to one.
  struct Source {
    ir::Hash name;
    Box box;
    Affine2d back;                // from the frame's pixels
    std::array<double, 2> scale;  // pixels to a unit
    double coarse = 1;            // the copy's cells, over what they should be
    bool nears = false;           // Sight::nears
    double rest = 0;              // of a kept picture; 0: one drawn for the frame,
    double cells = 1;             // with so many cells to a pixel,
    std::size_t drawn = 0;        // this one,
    std::array<std::int64_t, 2> first{};  // whose first cell is this one of its grid's
    Beyond more;
    const LightMaker::Record* light = nullptr;  // on it; null: none
  };
  std::vector<coverage2d::LayerPicture> pictures;
  std::vector<std::pair<std::size_t, std::size_t>> of_drawn;  // by copy that reads one, which
  void part_words(std::uint32_t word, std::uint32_t at) {
    records.back()[word] = at;
    moved.push_back({records.size() - 1, word});
  }
  std::uint32_t copy(const CopyName& name, const Source& of, const LayerPlace& place);
  void copies(const Source& of, double disc, const Box& looks);
  void lay(const Source& of, CopyName name, std::size_t which, double share, const Box& looks);
  std::optional<Sight> sight(const scene::SeenLayer& l) const;
  void layer(const Sight& at, double coarse);
  void read(const Sight& at, double coarse, const LightMaker::Record* light);
  void draw(const Sight& at, double coarse, const LightMaker::Record* light);
  std::vector<std::uint32_t> planes;  // their records
  std::vector<std::pair<std::size_t, std::size_t>> covers_drawn;  // by cover that reads one, which of `pictures`
  void cast(const scene::WorldCaster& caster);
  void places(const scene::FrameDescription& frame, std::span<const std::uint32_t> of);
};

std::uint32_t Maker::copy(const CopyName& name, const Source& of, const LayerPlace& place) {
  const auto have = std::ranges::find(out.copies, name, &Copy::name);
  if (have != out.copies.end()) return std::uint32_t(have - out.copies.begin());
  Copy& c = out.copies.emplace_back();
  c.name = name, c.place = place;
  c.adding = of.more.adding, c.most = of.more.most();
  std::array<double, 2> r;
  for (std::size_t i = 0; i < 2; ++i) r[i] = .5 * double(name.disc[i]) / double(name.cell[i]);
  const Disc disc = disc_rows(r[0], r[1]);
  c.reach = disc.reach;
  if (std::max(disc.reach[0], disc.reach[1]) > COPY_REACH) throw std::logic_error("world2d: a disc wider than its cells allow");
  if (of.rest > 0) {  // the cells of the picture that it is made from, of the layer's grid
    const std::array<double, 2> wide{double(name.cell[0]) * double(name.cells[0]), double(name.cell[1]) * double(name.cells[1])};
    const Box from{(double(COPY_TILE) * place.x - 1 - disc.reach[0]) * wide[0], (double(COPY_TILE) * place.y - 1 - disc.reach[1]) * wide[1],
                   (double(COPY_TILE) * (place.x + double(place.across)) + 1 + disc.reach[0]) * wide[0],
                   (double(COPY_TILE) * (place.y + double(place.down)) + 1 + disc.reach[1]) * wide[1]};
    const auto in = range_of(from, double(LAYER_PART) * LAYER_TILE);
    if (!in) throw std::invalid_argument("world2d: a layer too large for its lens");
    const Grid g = parts_in(c.table, c.from, of.name, of.box, name.cells, *in);
    for (std::size_t i = 0; i < 2; ++i) c.first[i] = std::int64_t(g.first[i]) * LAYER_PART * LAYER_TILE;
    c.parts = g.parts;
  } else {
    c.first = of.first;
    of_drawn.emplace_back(out.copies.size() - 1, of.drawn);
  }
  c.table.insert(c.table.end(), disc.words.begin(), disc.words.end());
  if (of.light) {  // on a word of four
    c.table.resize((c.table.size() + 3) & ~std::size_t(3));
    c.lit = std::uint32_t(c.table.size());
    c.table.insert(c.table.end(), of.light->begin(), of.light->end());
    c.table[c.lit + LIGHT_PRODUCT] = of.rest > 0 ? std::uint32_t(c.from.size()) : 2;
    c.table.resize(c.lit + COPY_LIT_WORDS);
    // From the copy's cells, y down, with those that its disc reaches, to the frame's pixels by their middles.
    const std::array<double, 2> wide{double(name.cell[0]), double(name.cell[1])};
    const auto to = inverse(after({1 / wide[0], 0, 0, -1 / wide[1], 0, 0}, of.back));
    if (!to) throw std::invalid_argument("world2d: a layer that is lit and has no place in the frame");
    const Affine2d& m = *to;
    const double x = double(COPY_TILE) * place.x - 1 - double(c.reach[0]) + .5, y = double(COPY_TILE) * place.y - 1 - double(c.reach[1]) + .5;
    for (std::size_t i = 0; i < 4; ++i) c.table[c.lit + COPY_LIT_TURN + i] = bits(m[i]);
    for (std::size_t i = 0; i < 2; ++i) c.table[c.lit + COPY_LIT_FROM + i] = bits(m[i] * x + m[2 + i] * y + m[4 + i] - .5);
  }
  return std::uint32_t(out.copies.size() - 1);
}

/// `disc`: px. `looks`: the part of the plane of pixels that the frame sees while the shutter is open.
void Maker::copies(const Source& of, double disc, const Box& looks) {
  auto& w = records.back();
  const double sharp = 1 - std::clamp((disc - kNoDisc) / (kAllDisc - kNoDisc), 0., 1.);
  w[WORLD_SHARE] = bits(sharp);
  w[WORLD_GRAIN] = bits(sharp > 0 ? 1 : std::max(1., .25 * disc));
  // What cells and their spline spread, 5/12 of their square, is taken from the disc, which must keep most of its own; what
  // they spread stands for the pixel's own square. `whole`: sixteen times what a copy spreads in the end, units.
  const auto one = [&](std::size_t which, double share, const std::array<double, 2>& cell, const std::array<double, 2>& whole, const std::array<double, 2>& least) {
    CopyName name{of.name, {}, {}, {}, 0, 0, {}};
    for (std::size_t i = 0; i < 2; ++i) {
      if (of.rest > 0) {
        // The picture's cells: as fine as the copy's own, but no finer than the sharp picture is read from there; and near its
        // own at rest at least, so that light is averaged and not its code.
        const double wanted = std::exp2(-.5 * std::floor(2 * std::log2(2 * of.rest * std::min(cell[i], 1 / of.rest)) + 1e-6));
        name.cells[i] = std::min(coverage2d::layer_cells(of.rest, wanted), std::max(coverage2d::layer_cells(of.rest, of.scale[i] / of.rest), float(of.rest)));
      } else name.cells[i] = float(of.cells);
      name.cell[i] = float(cell[i]);
      name.disc[i] = float(rounded(std::max(std::sqrt(std::max(whole[i] - 20. / 3 * cell[i] * cell[i], 0.)), least[i])));
    }
    lay(of, name, which, (1 - sharp) * share, looks);
  };
  const double fine = of.coarse * cell_of(disc), scale = std::sqrt(of.scale[0] * of.scale[1]), whole = spread_of(disc, 0);
  if (of.nears && disc < kStepped && of.rest > 0 && std::fabs(of.scale[0] - of.scale[1]) <= 1e-3 * scale) {
    // As the camera goes ahead every layer's disc changes with every frame, and a copy for its one width would be made for
    // that frame alone. The small discs, whose copies have the most cells, are mixed from two of fixed widths instead, which
    // last for as long as the disc is between them. Their edges are less than half a pixel apart, too little to be seen as two.
    const double want = whole / (scale * scale), step = std::floor(4 * std::log2(want)), low = std::exp2(step / 4), high = std::exp2((step + 1) / 4);
    const double share = (want - low) / (high - low), most = std::sqrt(.8 * low / (20. / 3));
    const double cell = std::exp2(std::floor(4 * std::log2(of.coarse > 1 ? fine / scale : std::min(fine / scale, most))) / 4);
    // What a copy's own disc keeps under coarser cells follows from its step, to last as long.
    const auto step_of = [&](std::size_t which, double part, double all) {
      const double least = .7 * kLeastDisc * std::sqrt(all);
      one(which, part, {cell, cell}, {all, all}, {least, least});
    };
    if (share < 1 - 1e-3) step_of(0, 1 - share, low);
    if (share > 1e-3) step_of(1, share, high);
    return;
  }
  // The copy is made for this one width and holds for as long as the width does. A wide disc's edge is sharp enough to show
  // two as a rim. What of the numbers is rounding is left out, so that a pan makes no new copies.
  std::array<double, 2> cell, spread, least;
  for (std::size_t i = 0; i < 2; ++i)
    cell[i] = rounded(fine / of.scale[i]), spread[i] = whole / (of.scale[i] * of.scale[i]), least[i] = kLeastDisc * disc / of.scale[i];
  one(0, 1, cell, spread, least);
}

/// The last record's lens copy `which` of two: `share` of what shows through the lens.
void Maker::lay(const Source& of, CopyName name, std::size_t which, double share, const Box& looks) {
  const std::array<double, 2> wide{double(name.cell[0]), double(name.cell[1])};
  const Affine2d to_copy = after({1 / wide[0], 0, 0, -1 / wide[1], 0, 0}, of.back);
  const auto in = range_of(widened(mapped(to_copy, looks), 2, 2), double(COPY_PART) * COPY_TILE);
  if (!in) return;
  const Box seen = widened(of.box, .5 * double(name.disc[0]) + 3 * wide[0], .5 * double(name.disc[1]) + 3 * wide[1]);
  Box reach = mapped({1 / wide[0], 0, 0, -1 / wide[1], 0, 0}, seen);
  if (of.light) {  // it is made for this frame alone, so no more of it than that looks at
    const Box looked = widened(mapped(to_copy, looks), 2, 2);
    reach = {std::max(reach[0], looked[0]), std::max(reach[1], looked[1]), std::min(reach[2], looked[2]), std::min(reach[3], looked[3])};
    if (!(reach[0] < reach[2] && reach[1] < reach[3])) return;
  }
  // Its tiles, and those of the frame's parts.
  std::array<std::int64_t, 4> tiles;
  for (std::size_t i = 0; i < 4; ++i) {
    if (!(std::fabs(reach[i]) < 0x1p30)) throw std::invalid_argument("world2d: a layer too large for its lens");
    tiles[i] = std::int64_t(i < 2 ? std::floor(reach[i] / COPY_TILE) : std::ceil(reach[i] / COPY_TILE));
  }
  const auto part_at = [](std::int64_t v) { return v >= 0 ? v / COPY_PART : -((-v + COPY_PART - 1) / COPY_PART); };
  const Range all{std::max((*in)[0], part_at(tiles[0])), std::max((*in)[1], part_at(tiles[1])), std::min((*in)[2], part_at(tiles[2] - 1)),
                  std::min((*in)[3], part_at(tiles[3] - 1))};
  if (all[0] > all[2] || all[1] > all[3]) return;
  const std::uint32_t across = std::uint32_t(all[2] - all[0] + 1), down = std::uint32_t(all[3] - all[1] + 1), at = std::uint32_t(parts.size());
  const std::uint32_t word = WORLD_COPY + COPY_WORDS * std::uint32_t(which);
  parts.resize(at + std::size_t(LAYER_PART_WORDS) * across * down);
  for (std::int64_t y = all[1]; y <= all[3]; ++y)
    for (std::int64_t x = all[0]; x <= all[2]; ++x) {
      const std::int64_t x0 = std::max(tiles[0], x * COPY_PART), y0 = std::max(tiles[1], y * COPY_PART), x1 = std::min(tiles[2], (x + 1) * COPY_PART),
                         y1 = std::min(tiles[3], (y + 1) * COPY_PART);
      LayerPlace p;
      p.x = std::int32_t(x0), p.y = std::int32_t(y0), p.across = p.drawn_across = std::uint32_t(x1 - x0), p.down = p.drawn_down = std::uint32_t(y1 - y0);
      name.x = std::int32_t(x), name.y = std::int32_t(y);
      if (of.light) {  // and what is made of it goes by where the frame looks
        scene::Encoder e("palladion.world2d.lit-copy.v1");
        name.light = e.hash(lamps.name(*of.light)).u32(std::uint32_t(p.x)).u32(std::uint32_t(p.y)).u32(p.across).u32(p.down).done();
      }
      const std::uint32_t product = copy(name, of, p);
      write_part(parts, at + LAYER_PART_WORDS * std::uint32_t((y - all[1]) * across + (x - all[0])), p, x0 - all[0] * COPY_PART, y0 - all[1] * COPY_PART,
                 product);
    }
  auto& r = records.back();
  for (std::size_t i = 0; i < 4; ++i) r[word + COPY_TURN + i] = bits(to_copy[i]);
  for (std::size_t i = 0; i < 2; ++i)
    r[word + COPY_FROM + i] = bits(.5 * (to_copy[i] + to_copy[i + 2]) + to_copy[i + 4] - double(all[i]) * COPY_PART * COPY_TILE);
  r[word + COPY_ACROSS] = across, r[word + COPY_ACROSS + 1] = down;
  r[word + COPY_SHARE] = bits(share);
  r[WORLD_FLAGS] |= std::uint32_t(WORLD_IS_COPY) << which;
  part_words(word + COPY_PARTS, at);
  out.blurred = true;
}

/// Nullopt: the frame shows nothing of it.
std::optional<Sight> Maker::sight(const scene::SeenLayer& l) const {
  if (!l.content || l.seen.empty()) throw std::invalid_argument("world2d: a layer without a content or a place");
  if (!(l.opacity > 0) || l.content->draws.empty()) return std::nullopt;
  Sight at;
  at.layer = &l;
  const Affine2d whole = pixels(l.seen[l.seen.size() / 2]);
  if (!inverse(whole)) return std::nullopt;  // it is seen from its edge
  const scene::Draw2* own = kept_picture(*l.content);
  const Affine2d of_draw = own ? after(widen(own->transform), own->picture->place) : kStay;
  if (own && scene::reads_kept(after(whole, of_draw)) && std::ranges::find(afresh, own->picture->soft->content->hash) == afresh.end()) at.own = own;
  at.m = at.own ? after(whole, of_draw) : whole;
  const auto back = inverse(at.m);
  const auto box = at.own ? cells->box(*own->picture->soft->content, resources) : cells->box(*l.content, resources);
  if (!back || !box) return std::nullopt;
  at.back = *back, at.box = *box;

  double most = 0;  // px that a pixel's look goes
  at.looks = {0, 0, double(width), double(height)};
  if (l.seen.size() == 3)
    for (std::size_t k = 0; k < 2; ++k) {
      const auto then = inverse(pixels(l.seen[2 * k]));
      if (!then) return std::nullopt;
      Affine2d d = after(whole, *then);
      const Box to = mapped(d, {0, 0, double(width), double(height)});
      d[0] -= 1, d[3] -= 1;
      for (const double x : {.5, width - .5})
        for (const double y : {.5, height - .5}) most = std::max(most, std::hypot(d[0] * x + d[2] * y + d[4], d[1] * x + d[3] * y + d[5]));
      at.gains[k] = d;
      at.looks = {std::min(at.looks[0], to[0]), std::min(at.looks[1], to[1]), std::max(at.looks[2], to[2]), std::max(at.looks[3], to[3])};
    }
  at.smeared = most > 1e-4;
  // What a frame alone tells of a camera that goes ahead, whose layers' discs change from frame to frame.
  at.nears = std::ranges::any_of(at.gains, [](const Affine2d& d) { return std::fabs((d[0] + 1) * (d[3] + 1) - d[1] * d[2] - 1) > 2e-5; });
  if (at.smeared) at.looks = widened(at.looks, .25 * most, .25 * most);  // past its ends, where the parabola turns between them
  at.disc = double(l.blur) * double(unit);
  return at;
}

void Maker::layer(const Sight& at, double coarse) {
  const scene::SeenLayer& l = *at.layer;
  auto& w = records.emplace_back();
  w[WORLD_FLAGS] = l.blend == schema::BlendMode::Plus ? WORLD_IS_PLUS : l.blend == schema::BlendMode::Multiply ? WORLD_IS_MULTIPLY : 0;
  w[WORLD_ALPHA] = bits(l.opacity), w[WORLD_GAIN] = bits(double(l.opacity) * double(l.brightness));
  w[WORLD_GRAIN] = w[WORLD_SHARE] = bits(1);
  if (at.plane) {
    w[WORLD_FLAGS] |= WORLD_IS_LEANING, w[WORLD_PARTS] = *at.plane;
    return;
  }
  if (l.seen.size() == 3)
    for (std::size_t k = 0; k < 2; ++k) {
      const std::uint32_t to = k ? WORLD_ON : WORLD_BACK;
      const Affine2d& d = at.gains[k];
      for (std::size_t i = 0; i < 4; ++i) w[to + i] = bits(d[i]);
      for (std::size_t i = 0; i < 2; ++i) w[to + 4 + i] = bits(.5 * (d[i] + d[i + 2]) + d[i + 4]);
    }
  if (at.smeared) w[WORLD_FLAGS] |= WORLD_IS_SMEARED;
  // Its light, wherever the frame looks at it: through the lens too.
  std::optional<LightMaker::Record> light;
  if (l.lit && lamps) {
    const double beside = .5 * at.disc + (at.disc > kNoDisc ? 4 * coarse * cell_of(at.disc) : 0) + 3;
    const Box shown = mapped(at.m, at.box), looked = widened(at.looks, beside, beside);
    const Box in{std::max(shown[0], looked[0]) - 1, std::max(shown[1], looked[1]) - 1, std::min(shown[2], looked[2]) + 1, std::min(shown[3], looked[3]) + 1};
    if (!(in[0] < in[2] && in[1] < in[3])) {
      records.pop_back();
      return;
    }
    light = lamps.add(*l.lit, *inverse(pixels(l.seen[l.seen.size() / 2])), in);
  }
  at.own ? read(at, coarse, light ? &*light : nullptr) : draw(at, coarse, light ? &*light : nullptr);
  if (light && (records.back()[WORLD_FLAGS] & WORLD_IS_SHARP)) {  // the lens's copies have it in them
    records.back()[WORLD_FLAGS] |= WORLD_IS_LIT, out.lit = true;
    part_words(WORLD_LIGHT, std::uint32_t(parts.size()));
    parts.insert(parts.end(), light->begin(), light->end());
  }
  if (records.back()[WORLD_FLAGS] & (WORLD_IS_SHARP | 3 * WORLD_IS_COPY)) out.smeared = out.smeared || at.smeared;
  else records.pop_back();
}

/// Lays out what a drawing stops of the light: as many cells to a unit as its longer side has room for, in steps, so that what grows keeps them for a while.
void Maker::cast(const scene::WorldCaster& caster) {
  const scene::Draw2* own = caster.picture ? nullptr : kept_picture(*caster.content);
  const std::shared_ptr<const scene::PictureContent> content = caster.picture ? caster.picture : own ? own->picture->soft->content : nullptr;
  const auto box = content ? cells->box(*content, resources) : cells->box(*caster.content, resources);
  if (!box) return;
  const Affine2d to = own ? after(widen(own->transform), own->picture->place) : kStay;
  const double wide = (*box)[2] - (*box)[0], tall = (*box)[3] - (*box)[1], longer = std::max(wide, tall);
  if (!(longer > 0) || !std::isfinite(longer)) return;
  const double k = std::exp2(std::floor(2 * std::log2(((1 << COVER_MOST) - 4) / longer)) / 2);
  Cover c;
  const Box in{k * (*box)[0], -k * (*box)[3], k * (*box)[2], -k * (*box)[1]};  // cells, y down
  for (std::size_t i = 0; i < 2; ++i) {
    if (!(std::fabs(in[i]) < 0x1p30 && std::fabs(in[i + 2]) < 0x1p30)) return;
    c.corner[i] = std::int64_t(std::floor(in[i] - .01));
    c.cells[i] = std::uint32_t(std::int64_t(std::ceil(in[i + 2] + .01)) - c.corner[i]);
    c.logs[i] = std::uint32_t(std::bit_width(c.cells[i] - 1));
  }
  auto& longest = c.logs[c.logs[1] > c.logs[0]];
  longest = std::max<std::uint32_t>(longest, COVER_ENDS + 1);
  scene::Encoder e("palladion.world2d.cover.v1");
  if (content) {
    const std::array<float, 2> per{float(k), float(k)};
    const auto range = range_of(in, double(LAYER_PART) * LAYER_TILE);
    if (!range) return;
    const Grid g = parts_in(c.table, c.from, content->hash, *box, per, *range);
    if (!g.parts[0]) return;
    for (std::size_t i = 0; i < 2; ++i) c.first[i] = std::int64_t(g.first[i]) * LAYER_PART * LAYER_TILE;
    c.parts = g.parts;
    if (std::ranges::none_of(out.contents, [&](const auto& have) { return have->hash == content->hash; })) out.contents.push_back(content);
    c.name = e.hash(content->hash).u64(std::bit_cast<std::uint64_t>(k)).u32(1).done();
  } else {
    c.first = c.corner;
    pictures.push_back(coverage2d::layer_picture(*caster.content, {{k, 0, 0, -k, -double(c.corner[0]), -double(c.corner[1])}, double(caster.stroke) * k}, c.cells[0], c.cells[1], unit));
    c.name = e.hash(pictures.back().step->hash).u64(std::bit_cast<std::uint64_t>(k)).u32(0).u32(c.cells[0]).u32(c.cells[1]).done();
  }
  std::array<double, 16> place = caster.place;
  for (std::size_t r = 0; r < 4; ++r) {
    const double x = caster.place[r], y = caster.place[4 + r];
    place[r] = x * to[0] + y * to[1], place[4 + r] = x * to[2] + y * to[3], place[12 + r] = x * to[4] + y * to[5] + caster.place[12 + r];
  }
  const std::size_t before = lamps.covers.size();
  lamps.cast(caster, place, k, {(*box)[1], (*box)[3]}, caster.stands ? std::min(4 / k, .1 * tall) : 0, std::move(c));
  if (content) return;
  if (lamps.covers.size() > before) covers_drawn.emplace_back(before, pictures.size() - 1);
  else pictures.pop_back();
}

/// The last record's layer from its kept picture.
void Maker::read(const Sight& at, double coarse, const LightMaker::Record* light) {
  auto& w = records.back();
  const std::shared_ptr<const scene::PictureContent> content = at.own->picture->soft->content;
  const Affine2d& m = at.m;
  const Beyond more = beyond(*content);
  if (more.adding) w[WORLD_FLAGS] |= WORLD_IS_ADDING;
  w[WORLD_MOST] = bits(double(more.most()));
  const double rest = double(at.own->picture->kept) * double(unit), sx = std::hypot(m[0], m[1]), sy = std::hypot(m[2], m[3]), both = std::sqrt(sx * sy);
  const bool even = std::fabs(sx - sy) <= 1e-3 * sx;
  const std::array<double, 2> size{even ? both : sx, even ? both : sy};
  if (at.disc > kNoDisc) copies({content->hash, at.box, at.back, size, coarse, at.nears && !light, rest, 1, 0, {}, more, light}, at.disc, at.looks);
  if (at.disc < kAllDisc) {
    // As coverage2d's frame_layers reads one (layer_view.cpp).
    const std::array<float, 2> k{coverage2d::layer_cells(rest, size[0] / rest), coverage2d::layer_cells(rest, size[1] / rest)};
    const Affine2d to = after({k[0], 0, 0, -double(k[1]), 0, 0}, at.back);
    constexpr double kPart = LAYER_TILE * LAYER_PART;
    if (const auto in = range_of(mapped(to, at.looks), kPart)) {
      const Grid g = parts_in(parts, out.read, content->hash, at.box, k, *in);
      if (g.parts[0]) {
        auto& r = records.back();
        const bool turned = std::min(std::fabs(m[0]), std::fabs(m[1])) > 1e-3 * sx;
        const std::array<double, 2> wide{std::max(2., double(k[0]) / size[0]), std::max(2., double(k[1]) / size[1])};
        for (std::size_t i = 0; i < 4; ++i) r[WORLD_PLACE + LAYER_TURN + i] = bits(to[i]);
        for (std::size_t i = 0; i < 2; ++i) r[WORLD_PLACE + LAYER_FROM + i] = bits(.5 * (to[i] + to[i + 2]) + to[i + 4] - double(g.first[i]) * kPart);
        const double c = to[0] / wide[0], n = to[1] / wide[0], reach = (.5 * wide[0] + 1.5) * (std::fabs(c) + std::fabs(n));
        r[LAYER_WIDE] = bits(wide[0]), r[LAYER_PER] = bits(1 / wide[0]), r[LAYER_AXES] = bits(c), r[LAYER_AXES + 1] = bits(n);
        r[LAYER_REACH] = bits(turned ? reach : wide[1]), r[LAYER_REACH + 1] = bits(turned ? reach : 1 / wide[1]);
        r[LAYER_ACROSS] = g.parts[0], r[LAYER_ACROSS + 1] = g.parts[1], r[LAYER_TURNED] = turned;
        r[WORLD_FLAGS] |= WORLD_IS_SHARP;
        part_words(WORLD_PARTS, g.at);
        out.turned = out.turned || turned;
      }
    }
  }
  if (!(records.back()[WORLD_FLAGS] & (WORLD_IS_SHARP | 3 * WORLD_IS_COPY))) return;
  if (std::ranges::none_of(out.contents, [&](const auto& have) { return have->hash == content->hash; })) out.contents.push_back(content);
  const Box shown = mapped(m, at.box);
  const auto side = [](double a, double b, double most) { return std::max(0., std::min(b, most) - std::max(a, 0.)); };
  out.screens += side(shown[0], shown[2], width) * side(shown[1], shown[3], height) / (double(width) * height);
}

/// The last record's layer as a picture drawn for the frame.
void Maker::draw(const Sight& at, double coarse, const LightMaker::Record* light) {
  const scene::SeenLayer& l = *at.layer;
  const double disc = at.disc;
  auto& w = records.back();
  Source of;
  of.light = light;
  look(of.more, l.content->draws, l.content->groups);
  if (of.more.adding) w[WORLD_FLAGS] |= WORLD_IS_ADDING;
  w[WORLD_MOST] = bits(double(of.more.most()));
  // What of it the frame can see, through the lens and over the shutter.
  const Box shown = widened(mapped(at.m, at.box), 1, 1), seen = widened(at.looks, .5 * disc + 3, .5 * disc + 3);
  // Under a wide disc cells of two pixels at most, near what the copy's are, so that light is averaged and not its code.
  of.cells = disc < kAllDisc ? 1 : std::clamp(18 / disc, .5, 1.);
  std::array<std::uint32_t, 2> size;
  for (std::size_t i = 0; i < 2; ++i) {
    const double low = std::floor(std::max(shown[i], seen[i]) * of.cells), high = std::ceil(std::min(shown[i + 2], seen[i + 2]) * of.cells);
    if (!(high > low)) return;
    if (high - low > 65536) throw std::invalid_argument("world2d: a layer's picture too large");
    of.first[i] = std::int64_t(low), size[i] = std::uint32_t(high - low);
  }
  of.drawn = pictures.size();
  pictures.push_back(coverage2d::layer_picture(*l.content, {after({of.cells, 0, 0, of.cells, -double(of.first[0]), -double(of.first[1])}, at.m), l.seen[l.seen.size() / 2].stroke_scale * double(unit) * of.cells},
                                               size[0], size[1], unit));
  if (disc > kNoDisc) {
    scene::Encoder e("palladion.world2d.drawn.v1");
    e.hash(pictures.back().step->hash).u32(size[0]).u32(size[1]).u64(std::uint64_t(of.first[0])).u64(std::uint64_t(of.first[1]));
    of.name = e.done(), of.scale = {1, 1}, of.coarse = coarse, of.back = {1, 0, 0, -1, 0, 0};
    of.box = {double(of.first[0]) / of.cells, -double(of.first[1] + size[1]) / of.cells, double(of.first[0] + size[0]) / of.cells, -double(of.first[1]) / of.cells};
    copies(of, disc, at.looks);
  }
  auto& r = records.back();
  r[WORLD_FLAGS] |= WORLD_IS_OWN;
  if (disc < kAllDisc) {
    r[WORLD_FLAGS] |= WORLD_IS_SHARP;
    r[WORLD_OWN] = std::uint32_t(of.drawn);  // its first tile, once all are laid out
    for (std::size_t i = 0; i < 2; ++i) r[WORLD_OWN + 1 + i] = std::uint32_t(std::int32_t(of.first[i])), r[WORLD_OWN + 3 + i] = size[i];
  }
  if (r[WORLD_FLAGS] & (WORLD_IS_SHARP | 3 * WORLD_IS_COPY)) out.screens += double(size[0]) * size[1] / (of.cells * of.cells) / (double(width) * height);
}

/// Where the planes lie among the records, of which each is layer `of` of the frame's.
void Maker::places(const scene::FrameDescription& frame, std::span<const std::uint32_t> of) {
  double most = 0, gains = 0, passing = 0;
  std::size_t next = 0;
  for (std::size_t k = 0; k < records.size(); ++k) {
    for (; next <= of[k]; ++next) {
      const scene::SeenLayer& l = frame.world[next];
      if (!(1 / double(l.z) > most)) continue;
      most = 1 / double(l.z);
      gains = l.ends[0] > 0 && l.ends[1] > 0 ? 1 / double(l.ends[1]) - 1 / double(l.ends[0]) : 0;
    }
    records[k][WORLD_NEAR] = bits(most), records[k][WORLD_NEARS] = bits(gains);
    passing = std::max(passing, std::fabs(gains));
  }
  const std::uint32_t before = std::uint32_t(out.read.size() + out.copies.size() + (out.drawn ? 2 : 0));  // of the products
  std::uint32_t name = 0;
  for (std::size_t n = 0; n < out.planes.pictures.size(); ++n) {
    const PlanePicture& p = out.planes.pictures[n];
    if (n == 0 || p.leans || p.number != out.planes.pictures[n - 1].number) name = std::uint32_t(n + 1);
    std::array<std::uint32_t, PLANE_WORDS> w{};
    for (std::size_t i = 0; i < 2; ++i) w[PLANE_CORNER + i] = std::uint32_t(16 * p.shown_first[i]), w[PLANE_ACROSS + i] = p.shown_tiles[i];
    for (std::size_t i = 0; i < 3; ++i) w[PLANE_FAR + i] = bits(p.far[i]), w[PLANE_DISC + i] = bits(p.disc[i]);
    w[PLANE_WIDEST] = bits(p.widest);
    w[PLANE_NAME] = name, w[PLANE_PRODUCT] = before + std::uint32_t(n), w[PLANE_PASSING] = bits(passing);
    if (p.coloured) w[PLANE_FLAGS] |= PLANE_IS_COLOURED;
    if (p.smeared) w[PLANE_FLAGS] |= PLANE_IS_SMEARED, out.smeared = true;
    for (std::size_t i = 0; i < 9; ++i) w[PLANE_BACK + i / 3 * 4 + i % 3] = bits(p.ways[0][i]), w[PLANE_ON + i / 3 * 4 + i % 3] = bits(p.ways[1][i]);
    for (std::size_t i = 0; i < 3; ++i) w[PLANE_BACK + 4 * i + 3] = bits(p.gains[i]);
    if (p.leans) w[PLANE_FLAGS] |= PLANE_IS_LAYER;
    else if (std::fabs(p.far[0]) * width + std::fabs(p.far[1]) * height <= 1e-6 * std::fabs(p.far[2]) &&
             std::ranges::all_of(p.gains, [](double v) { return std::fabs(v) < 1e-12; }) &&
             std::ranges::none_of(records, [&](const auto& r) {
               const double way = std::fabs(double(std::bit_cast<float>(r[WORLD_NEARS])));
               return way > 0 && std::fabs(double(std::bit_cast<float>(r[WORLD_NEAR])) - p.far[2]) <= .6 * way;
             })) {
      const std::uint32_t slot = slot_of(frame, p.far[2] + .5 * (p.far[0] * width + p.far[1] * height), p.number);
      w[PLANE_FLAGS] |= PLANE_IS_LEVEL, w[PLANE_SLOT] = std::uint32_t(std::ranges::lower_bound(of, slot) - of.begin());
    }
    for (std::size_t k = 0; k < records.size(); ++k)
      if (p.number && frame.world[of[k]].ground == p.number) records[k][WORLD_STANDS] = name, w[PLANE_FLAGS] |= PLANE_IS_GROUND;
    planes.insert(planes.end(), w.begin(), w.end());
    out.screens += 256. * p.shown_tiles[0] * p.shown_tiles[1] / (double(width) * height);
  }
}
bool has_planes(const scene::FrameDescription& frame) {
  return frame.scene3 && std::ranges::any_of(frame.scene3->cards, [](const scene::Card& c) { return c.layer.has_value(); });
}

}  // namespace

bool world_alone(const scene::FrameDescription& frame) {
  if (!frame.scene3) return !frame.world.empty();
  const scene::Scene3& s = *frame.scene3;
  return (!frame.world.empty() || has_planes(frame)) && s.runs.empty() && s.densities.empty() && s.lines.empty() && !scene::lit(s) &&
         std::ranges::all_of(s.cards, [](const scene::Card& c) { return c.layer.has_value(); });
}

graph::Params copy_params(const CopyName& n) {
  graph::Params p{Value::of(n.content), Value::f32s(n.cells), Value::f32s(n.cell), Value::f32s(n.disc), Value::i32(n.x), Value::i32(n.y)};
  if (n.light != ir::Hash{}) p.push_back(Value::of(n.light));
  return p;
}
CopyName copy_name(std::span<const Value> p) {
  if (p.size() != 6 && p.size() != 7) throw std::invalid_argument("world2d: a copy's node has six parameters, or a seventh, its light");
  return {p[0].hash, {p[1].f[0], p[1].f[1]}, {p[2].f[0], p[2].f[1]}, {p[3].f[0], p[3].f[1]}, p[4].i, p[5].i, p.size() == 7 ? p[6].hash : ir::Hash{}};
}

Disc disc_rows(double rx, double ry) {
  if (!(rx > 0 && ry > 0 && rx < 1e3 && ry < 1e3)) throw std::invalid_argument("world2d: a disc without a size");
  Disc out;
  out.reach = {std::uint32_t(std::max(std::ceil(rx - .5), 0.)), std::uint32_t(std::max(std::ceil(ry - .5), 0.))};
  const int Y = int(out.reach[1]);
  const auto area = [&](double y) {  // of the disc up to y, over its half widths
    const double v = std::clamp(y / ry, -1., 1.);
    return rx * ry * .5 * (v * std::sqrt(1 - v * v) + std::asin(v));
  };
  double sum = 0;
  out.words.push_back(0);
  for (int y = -Y; y <= Y; ++y) {
    const double high = std::min(y + .5, ry) - std::max(y - .5, -ry), half = (area(y + .5) - area(y - .5)) / high, whole = std::floor(half - .5);
    out.words.push_back(std::uint32_t(std::int32_t(whole)));
    out.words.push_back(std::bit_cast<std::uint32_t>(float(half - .5 - whole)));
    out.words.push_back(std::bit_cast<std::uint32_t>(float(high)));
    sum += 2 * half * high;
  }
  out.words[0] = std::bit_cast<std::uint32_t>(float(1 / sum));
  return out;
}

const Copy* FrameWorld::copy(const CopyName& name) const {
  const auto at = std::ranges::find(copies, name, &Copy::name);
  return at == copies.end() ? nullptr : &*at;
}

std::vector<double> coarser(std::span<const Blurred> layers, std::uint64_t most) {
  std::vector<double> out(layers.size(), 1);
  const auto cell = [&](std::size_t i) { return out[i] * cell_of(layers[i].disc); };
  const auto bytes = [&](std::size_t i) { return layers[i].disc > kNoDisc ? 8 * layers[i].copies * layers[i].area / (cell(i) * cell(i)) : 0.; };
  double all = 0;
  for (std::size_t i = 0; i < layers.size(); ++i) all += bytes(i);
  while (all > double(most)) {
    // First where the disc still makes up for it, and of those the one with the most cells across its disc.
    std::optional<std::size_t> next;
    std::pair<bool, double> best;
    for (std::size_t i = 0; i < layers.size(); ++i) {
      if (!(bytes(i) > 0) || out[i] > 8) continue;
      const std::pair<bool, double> is{spread_of(layers[i].disc, cell(i) * std::numbers::sqrt2) >= kLeastDisc * kLeastDisc * layers[i].disc * layers[i].disc, layers[i].disc / cell(i)};
      if (!next || is > best) next = i, best = is;
    }
    if (!next) break;
    all -= bytes(*next), out[*next] *= std::numbers::sqrt2, all += bytes(*next);
  }
  return out;
}

std::shared_ptr<const FrameWorld> frame_world(const scene::FrameDescription& frame, int width, int height, const CpuResources& resources,
                                              const std::shared_ptr<LayerCells>& cells, std::span<const ir::Hash> afresh, std::uint64_t most_copies,
                                              coverage2d::bin::PathStore* paths, coverage2d::SoftStore* soft) {
  const bool leans = has_planes(frame);
  if (frame.world.empty() && !leans) return nullptr;
  if (width <= 0 || height <= 0 || std::max(width, height) > 65535) throw std::invalid_argument("world2d: a frame of no size, or too large");
  auto out = std::make_shared<FrameWorld>();
  scene::Encoder e("palladion.world2d.layers.v1");
  e.count(frame.world);
  for (const auto& l : frame.world) e.hash(l.hash);
  if (const scene::Vec2& at = frame.view->middle; at != scene::Vec2{}) e.f32(at[0]).f32(at[1]);
  if (leans) e.hash(frame.scene3->hash).hash(frame.view->hash);
  if (frame.world_light) e.hash(scene::digest_with({}, *frame.world_light));
  out->hash = e.done();
  out->size = {std::uint32_t(width), std::uint32_t(height)};
  for (std::size_t i = 0; i < 3; ++i) {
    const double v = double(frame.view->background[i]);
    out->background[i] = float(v <= .04045 ? v / 12.92 : std::pow((v + .055) / 1.055, 2.4));
  }
  const float unit = float(width) / frame.view->frame_size[0];
  LightMaker lamps(frame);
  Maker make{width, height, unit, coverage2d::aside_of(*frame.view, unit), resources, cells, afresh, *out, lamps, {}, {}, {}, {}, {}, {}, {}};
  if (frame.world_light)
    for (const auto& c : frame.world_light->casters) make.cast(c);
  if (leans) out->planes = frame_planes(frame, width, height, resources, paths, soft, &lamps);
  std::vector<Sight> seen;
  for (const auto& l : frame.world) {
    if (!l.leans) {
      if (const auto at = make.sight(l)) seen.push_back(*at);
      continue;
    }
    const auto& all = out->planes.pictures;
    const auto at = std::ranges::find_if(all, [&](const PlanePicture& p) { return p.leans == l.rank; });
    if (at == all.end()) continue;
    seen.emplace_back().layer = &l;
    seen.back().plane = std::uint32_t(at - all.begin());
  }
  // The copies are counted by what the frame sees of them and not by whole parts, so that a pan alone doesn't change their
  // cells. It can change their share, by a fifth (read_world).
  std::array<std::vector<Blurred>, 2> blurred;  // of pictures drawn for the frame, and of kept ones
  for (const Sight& at : seen) {
    if (at.plane) continue;  // no copy is made of it here
    const Box own = widened(mapped(at.m, at.box), .5 * at.disc, .5 * at.disc);
    const auto side = [&](std::size_t i) { return std::max(0., std::min(own[i + 2], at.looks[i + 2]) - std::max(own[i], at.looks[i])); };
    blurred[at.own != nullptr].push_back({at.disc, side(0) * side(1), at.nears && at.disc < kStepped ? 2 : 1});
  }
  const std::array coarse{coarser(blurred[0], std::uint64_t{1} << 30), coarser(blurred[1], most_copies)};
  std::array<std::size_t, 2> next{};
  std::vector<std::uint32_t> of;  // by record, its place in the frame's world
  for (const Sight& at : seen) {
    make.layer(at, at.plane ? 1 : coarse[at.own != nullptr][next[at.own != nullptr]++]);
    if (make.records.size() > of.size()) of.push_back(std::uint32_t(at.layer - frame.world.data()));
  }
  out->layers = std::uint32_t(make.records.size());
  if (!make.pictures.empty()) {
    out->drawn = coverage2d::DrawnLayers::make(make.pictures, resources, cells, afresh);
    if (out->drawn->tiles() >> 20) throw std::invalid_argument("world2d: the layers that change take more than four gigabytes");
    for (auto& r : make.records)
      if ((r[WORLD_FLAGS] & (WORLD_IS_OWN | WORLD_IS_SHARP)) == (WORLD_IS_OWN | WORLD_IS_SHARP)) r[WORLD_OWN] = std::uint32_t(out->drawn->pictures()[r[WORLD_OWN]].tile);
    for (const auto& [cover, picture] : make.covers_drawn) lamps.covers[cover].drawn = &out->drawn->pictures()[picture];
    for (const auto& [copy, picture] : make.of_drawn) out->copies[copy].drawn = &out->drawn->pictures()[picture];
    for (const auto& c : out->drawn->contents())
      if (std::ranges::none_of(out->contents, [&](const auto& have) { return have->hash == c->hash; })) out->contents.push_back(c);
  }
  if (leans) make.places(frame, of);
  out->light = lamps.finish();
  // Neighbours that move alike, as all at one distance do.
  const auto between = [&](std::size_t k) {  // a plane may come between it and the one before it
    const Record &a = make.records[k], &b = make.records[k - 1];
    return ((a[WORLD_FLAGS] | b[WORLD_FLAGS]) & WORLD_IS_LEANING) || leans && (a[WORLD_NEAR] != b[WORLD_NEAR] || a[WORLD_NEARS] != b[WORLD_NEARS] || a[WORLD_STANDS] != b[WORLD_STANDS]);
  };
  for (std::size_t front = std::max<std::size_t>(make.records.size(), 1) - 1, k = front; k > 0; --k) {
    if (front - k + 1 < WORLD_TOGETHER && !between(k) && move_alike(make.records[front], make.records[k - 1], width, height)) make.records[k][WORLD_FLAGS] |= WORLD_IS_WITH;
    else front = k - 1;
  }
  // The parts' places are counted from the first of them; the products are one list, the pictures first, then the copies.
  for (const auto& r : make.records)
    if (r[WORLD_FLAGS] & WORLD_IS_LIT) make.parts[r[WORLD_LIGHT] + LIGHT_PRODUCT] = std::uint32_t(out->read.size() + out->copies.size() + (out->drawn ? 2 : 0) + out->planes.pictures.size());
  const std::uint32_t first = out->layers * WORLD_LAYER_WORDS;
  for (const auto& m : make.moved) make.records[m.record][m.word] += first;
  out->table.reserve(first + make.parts.size());
  for (const auto& r : make.records) out->table.insert(out->table.end(), r.begin(), r.end());
  out->table.insert(out->table.end(), make.parts.begin(), make.parts.end());
  out->planes_at = std::uint32_t(out->table.size());
  out->table.insert(out->table.end(), make.planes.begin(), make.planes.end());
  if (out->table.empty()) out->table.push_back(0);
  return out;
}

}  // namespace palladion::render::world2d
