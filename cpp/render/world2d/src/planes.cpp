#include "palladion/render/world2d/planes.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <map>
#include <numbers>
#include <stdexcept>
#include <string>

#include "palladion/scene/encoder.h"
#include "nine.h"
#include "palladion/render/world2d/keys.h"
#include "palladion/scene/planes.h"

namespace palladion::render::world2d {
namespace {

using U = std::uint32_t;
U bits(double v) { return std::bit_cast<U>(float(v)); }

/// Numbers of the shutter's steps, which lie in the middles of equal parts of it, at its opening and its closing: by the
/// parabola through the first, the middle and the last.
template <std::size_t N>
std::array<std::array<double, N>, 2> at_the_ends(const std::vector<std::array<double, N>>& steps, const std::array<double, N>& middle) {
  std::array<std::array<double, N>, 2> out;
  const double h = .5 - .5 / double(steps.size());
  for (std::size_t k = 0; k < N; ++k) {
    const double a = steps.front()[k], b = steps.back()[k], along = .25 * (b - a) / h, bent = steps.size() > 2 ? (.5 * (a + b) - middle[k]) * .25 / (h * h) : 0;
    out[0][k] = middle[k] - along + bent, out[1][k] = middle[k] + along + bent;
  }
  return out;
}

/// A card's plane in the middle of the shutter: between two steps the mean of theirs, whose numbers are polynomials in time.
struct Seen {
  coverage2d::PlaneMap map;             // to the frame's pixels
  Nine to{};                            // the same from the first one's middle
  std::array<double, 3> far{}, disc{};  // PlanePicture
  std::array<Nine, 2> ways{};
  std::array<double, 3> gains{};
};
/// One that turns past its edge while the shutter is open, or that the eye goes through, is seen from both of its sides, and in
/// between it is a line: no map takes one of its pictures to the other. It is then what is seen of it from the side that is seen
/// for longer, as if the shutter were open meanwhile.
std::optional<Seen> seen_in_the_middle(const scene::Card& card, const scene::View& view, int width, int height) {
  const std::size_t steps = std::max(card.plane.size(), view.steps.size());
  const double unit = double(view.frame_size[1]) / height;
  // In pixels, from the first one's middle, y down.
  const auto by_pixel = [&](const scene::Linear2& f) { return std::array<double, 3>{f.x * unit, -f.y * unit, f.at(.5 * (1 - width) * unit, .5 * (height - 1) * unit)}; };
  struct Step {
    int side = 0;  // 0: from its edge
    Nine m{};
    std::array<double, 3> far{}, disc{};
  };
  std::vector<Step> all(steps);
  for (std::size_t step = 0; step < steps; ++step) {
    const auto at = scene::plane_seen(card, view, step);
    if (!at) continue;
    Step& s = all[step];
    for (std::size_t k = 0; k < 3; ++k) {
      const double w = at->to_picture[6 + k];
      s.m[k] = at->to_picture[k] / unit + .5 * (width - 1) * w, s.m[3 + k] = -at->to_picture[3 + k] / unit + .5 * (height - 1) * w, s.m[6 + k] = w;
    }
    s.side = determinant(s.m) < 0 ? -1 : 1;
    s.far = by_pixel(at->nearness), s.disc = by_pixel({at->blur.x / unit, at->blur.y / unit, at->blur.one / unit});
  }
  std::size_t first = 0, many = 0;  // the longest run from one side; of two, the later
  for (std::size_t from = 0, to; from < steps; from = to) {
    for (to = from + 1; to < steps && all[to].side == all[from].side;) ++to;
    if (all[from].side && to - from >= many) first = from, many = to - from;
  }
  if (!many) return std::nullopt;
  Nine to{};
  std::array<double, 3> third{};
  Seen out;
  for (const std::size_t half : {first + (many - 1) / 2, first + many / 2}) {
    const Step& s = all[half];
    const auto& plane = card.plane[std::min(half, card.plane.size() - 1)];
    for (std::size_t k = 0; k < 9; ++k) to[k] += .5 * s.m[k];
    for (std::size_t k = 0; k < 3; ++k) third[k] += .5 * double(plane[k == 2 ? 15 : 4 * k + 3]), out.far[k] += .5 * s.far[k], out.disc[k] += .5 * s.disc[k];
  }
  out.to = to;
  const double area = determinant(to);
  if (!(area != 0) || !std::isfinite(area)) return std::nullopt;
  for (std::size_t k = 0; k < 3; ++k) out.map.x[k] = to[k] + .5 * to[6 + k], out.map.y[k] = to[3 + k] + .5 * to[6 + k], out.map.w[k] = to[6 + k];
  // Before the eye, as far as it may come at least, and on the side of the drawing that its layout's eye saw.
  std::array<double, 3> before;
  for (std::size_t k = 0; k < 3; ++k) before[k] = to[6 + k] - double(card.layer->nearest) * third[k];
  out.map.keep = {before, out.map.w};
  if (third[0] != 0 || third[1] != 0) out.map.keep.push_back(third);
  out.ways.fill({1, 0, 0, 0, 1, 0, 0, 0, 1});
  if (many < 2) return out;
  std::vector<Nine> back;  // by step: from the pixels to the drawing, times the determinant
  std::vector<std::array<double, 3>> fars;
  for (std::size_t k = first; k < first + many; ++k) back.push_back(adjoint(all[k].m)), fars.push_back(all[k].far);
  Nine middle = back[(many - 1) / 2];
  for (std::size_t k = 0; k < 9; ++k) middle[k] = .5 * (middle[k] + back[many / 2][k]);
  const auto ends = at_the_ends(back, middle);
  // In the middle it is the picture's own places: so by what takes it to those, for the means of two steps are no inverse of
  // one another to the last digit.
  const Nine home = adjoint(middle);
  const double scale = determinant(middle);
  for (std::size_t k = 0; k < 2; ++k) {
    out.ways[k] = product(home, ends[k]);
    for (double& v : out.ways[k]) v /= scale;
  }
  const auto far = at_the_ends(fars, out.far);
  for (std::size_t k = 0; k < 3; ++k) out.gains[k] = far[1][k] - far[0][k];
  return out;
}

/// Where a pixel looks in the middle's picture at an end of the shutter; nothing where the plane isn't seen there.
std::optional<std::array<double, 2>> looks_at(const Nine& way, double x, double y) {
  const double w = way[6] * x + way[7] * y + way[8];
  if (!(w > 1e-3)) return std::nullopt;
  return std::array<double, 2>{(way[0] * x + way[1] * y + way[2]) / w, (way[3] * x + way[4] * y + way[5]) / w};
}
/// Calls `take` with places all over the frame where the plane is seen in the middle of the shutter.
template <class Take>
void over_the_frame(const std::array<double, 3>& far, int width, int height, Take&& take) {
  for (int j = 0; j <= 8; ++j)
    for (int i = 0; i <= 8; ++i) {
      const double x = (width - 1) * i / 8., y = (height - 1) * j / 8.;
      if (far[0] * x + far[1] * y + far[2] > 0) take(x, y);
    }
}
/// Whether two drawings of one plane go the same way over the shutter, to a thirtieth of a pixel.
bool go_alike(const PlanePicture& a, const Seen& b, int width, int height) {
  bool alike = true;
  over_the_frame(a.far, width, height, [&](double x, double y) {
    for (std::size_t k = 0; k < 2; ++k) {
      const auto p = looks_at(a.ways[k], x, y), q = looks_at(b.ways[k], x, y);
      alike = alike && p.has_value() == q.has_value() && (!p || std::hypot((*p)[0] - (*q)[0], (*p)[1] - (*q)[1]) < 1. / 32);
    }
  });
  return alike;
}

/// How far a pixel at (x, y) of the frame looks for what the lens shows there, px.
double reach_at(const PlanePicture& p, double x, double y) {
  const double grows = std::hypot(p.disc[0], p.disc[1]);
  return std::min(std::fabs(p.disc[0] * x + p.disc[1] * y + p.disc[2]) / (1 - grows), p.widest);
}
/// What is drawn of a plane beside the frame, and what is blurred there: tiles to its left, above, to its right and below.
struct Around {
  std::array<std::int32_t, 4> drawn{}, shown{};
};
Around around(PlanePicture& p, int width, int height) {
  Around out;
  // Where the frame looks while the shutter is open.
  std::array<double, 4> box{0, 0, double(width - 1), double(height - 1)};
  double most = 0;
  over_the_frame(p.far, width, height, [&](double x, double y) {
    for (const auto& way : p.ways)
      if (const auto at = looks_at(way, x, y)) {
        most = std::max(most, std::hypot((*at)[0] - x, (*at)[1] - y));
        // The parabola goes past the farther of its ends by an eighth; no farther than the frame is high.
        const double dx = std::clamp(1.125 * ((*at)[0] - x), -double(height), double(height)), dy = std::clamp(1.125 * ((*at)[1] - y), -double(height), double(height));
        box = {std::min(box[0], x + dx), std::min(box[1], y + dy), std::max(box[2], x + dx), std::max(box[3], y + dy)};
      }
  });
  p.smeared = most > 1e-3;
  if (p.smeared)
    for (std::size_t i = 0; i < 4; ++i) out.shown[i] = std::max(std::int32_t(std::ceil(((i < 2 ? -box[i] : box[i] - (i == 2 ? width - 1 : height - 1)) + 2) / 16)), 0);
  out.drawn = out.shown;
  const std::array<double, 4> corner{reach_at(p, box[0], box[1]), reach_at(p, box[2], box[1]), reach_at(p, box[0], box[3]), reach_at(p, box[2], box[3])};  // it has no maximum between
  const double reach = *std::ranges::max_element(corner);
  p.blurred = reach > .02;  // less is nothing in any of its pixels
  if (!p.blurred) return out;
  while (p.levels < PLANE_MOST_LEVELS && reach > (PLANE_REACH - .5) * double(1u << p.levels)) ++p.levels;
  const std::array<double, 4> side{std::max(corner[0], corner[2]), std::max(corner[0], corner[1]), std::max(corner[1], corner[3]), std::max(corner[2], corner[3])};
  for (std::size_t i = 0; i < 4; ++i) out.drawn[i] += std::int32_t(std::ceil((side[i] + 1) / 16));
  return out;
}
std::int32_t floor_to(std::int32_t v, std::int32_t by) { return (v >= 0 ? v : v - by + 1) / by * by; }

static_assert(16 * kKeyPart == KEY_PART_CELLS);
/// A picture while its layers are found.
struct Making {
  PlanePicture p{.first = {INT32_MAX, INT32_MAX}};
  Around past;
  std::array<std::int32_t, 2> last{INT32_MIN, INT32_MIN};
  std::vector<coverage2d::LayerPlace> places;  // of its sheets, from the frame's first tile
  std::vector<ir::Hash> names;
  struct Read {
    std::size_t sheet = 0;                // whose key it is
    Nine map{};                           // from the frame's pixels to the key's cells
    std::vector<std::array<std::int32_t, 2>> squares;  // of the key's picture that it reads, by row,
    std::vector<std::shared_ptr<const KeptPart>> parts;  // and what is in each
  };
  std::vector<Read> reads;
  /// Whether the frame sees any of it.
  bool finish(int width, int height);
};
bool Making::finish(int width, int height) {
  if (places.empty()) return false;
  // On a grid of the frame's for all of its levels, so that one that is moved doesn't have its cells elsewhere.
  const std::int32_t whole = p.levels > 4 ? 1 << (p.levels - 4) : 1;
  for (std::size_t i = 0; i < 2; ++i) p.first[i] = floor_to(p.first[i], whole), last[i] = -floor_to(-last[i], whole);
  for (std::size_t k = 0; k < places.size(); ++k) {
    U* const w = p.sheets.data() + SHEET_WORDS * k;
    const auto& at = places[k];
    w[SHEET_CORNER] = U(at.x - p.first[0]), w[SHEET_CORNER + 1] = U(at.y - p.first[1]), w[SHEET_ACROSS] = at.across, w[SHEET_ACROSS + 1] = at.down;
  }
  p.tiles = {U(last[0] - p.first[0]), U(last[1] - p.first[1])};
  for (const Read& r : reads) {
    std::array<std::int32_t, 4> range{INT32_MAX, INT32_MAX, INT32_MIN, INT32_MIN};
    for (const auto& s : r.squares) range = {std::min(range[0], s[0]), std::min(range[1], s[1]), std::max(range[2], s[0]), std::max(range[3], s[1])};
    const std::array<double, 2> square{range[0] * double(KEY_PART_CELLS), range[1] * double(KEY_PART_CELLS)};
    Nine m = r.map;
    for (std::size_t k = 0; k < 3; ++k) m[k] -= square[0] * m[6 + k], m[3 + k] -= square[1] * m[6 + k];
    for (std::size_t k = 0; k < 9; k += 3) m[k + 2] += 16. * (m[k] * p.first[0] + m[k + 1] * p.first[1]);
    const std::size_t at = p.keys.size();
    p.sheets[SHEET_WORDS * r.sheet + SHEET_FIRST] = U(p.sheets.size() + at);
    const std::size_t across = std::size_t(range[2] - range[0] + 1), down = std::size_t(range[3] - range[1] + 1);
    p.keys.resize(at + KEY_WORDS + KEY_PART_WORDS * across * down, KEY_NONE);
    for (std::size_t k = 0; k < 9; ++k) p.keys[at + k] = bits(m[k]);
    p.keys[at + KEY_ACROSS] = U(across), p.keys[at + KEY_DOWN] = U(down), p.keys[at + KEY_DOWN + 1] = 0;
    for (std::size_t k = 0; k < r.parts.size(); ++k) {
      const auto& part = r.parts[k];
      U* const w = p.keys.data() + at + KEY_WORDS + KEY_PART_WORDS * (std::size_t(r.squares[k][1] - range[1]) * across + std::size_t(r.squares[k][0] - range[0]));
      w[0] = U(std::ranges::find(p.reads, part->name()) - p.reads.begin());
      if (w[0] == p.reads.size()) p.reads.push_back(part->name());
      w[1] = U(part->first()[0] - kKeyPart * range[0]), w[2] = U(part->first()[1] - kKeyPart * range[1]);
      w[3] = part->shape().tiles[0] | part->shape().tiles[1] << 16;
    }
  }
  p.shown_first = p.first, p.shown_tiles = p.tiles;
  scene::Encoder e("palladion.world2d.plane.v1");
  e.u32(U(width)).u32(U(height)).hashes(names).u32(p.levels);
  if (!p.keys.empty()) e.hashes(p.reads).count(p.keys).raw(p.keys.data(), 4 * p.keys.size());
  for (const std::int32_t n : past.drawn) e.u32(U(n));
  for (const double v : p.far) e.f32(float(v));
  if (p.blurred) {  // what the frame sees of it, blurred
    const std::array<double, 2> low{-16. * past.shown[0], -16. * past.shown[1]}, high{width + 16. * past.shown[2], height + 16. * past.shown[3]};
    double most = 0;
    for (const double x : {std::clamp(16. * p.first[0], low[0], high[0]), std::clamp(16. * last[0], low[0], high[0])})
      for (const double y : {std::clamp(16. * p.first[1], low[1], high[1]), std::clamp(16. * last[1], low[1], high[1])}) most = std::max(most, reach_at(p, x, y));
    most = std::min(most + p.widest * std::hypot(p.disc[0], p.disc[1]), p.widest);  // it may still grow outside of it
    const auto tiles = std::int32_t(std::ceil((most + 1) / 16));
    const std::array<std::int32_t, 2> frame{(width + 15) / 16, (height + 15) / 16};
    for (std::size_t i = 0; i < 2; ++i) {
      p.shown_first[i] = std::max(p.first[i] - tiles, -past.shown[i]);
      p.shown_tiles[i] = U(std::max(std::min(last[i] + tiles, frame[i] + past.shown[2 + i]) - p.shown_first[i], 0));
    }
    if (!p.shown_tiles[0] || !p.shown_tiles[1]) return false;
    for (const double v : p.disc) e.f32(float(v));
    e.f32(float(p.widest));
    for (std::size_t i = 0; i < 2; ++i) e.u32(U(p.shown_first[i])).u32(p.shown_tiles[i]);
  }
  p.name = e.done();
  return true;
}

/// A plane by its own axes, from a map of a drawing on it to the scene: where the drawing's own middle lies there, its x and
/// the normal.
struct Axes {
  using Three = std::array<double, 3>;
  Three from{}, x{}, y{}, z{};
  static double dot(const Three& a, const Three& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
  template <class Map>  // four columns of four
  static std::optional<Axes> of(const Map& m) {
    Axes out;
    if (!(std::fabs(double(m[15])) > 1e-9)) return std::nullopt;
    std::array<Three, 2> along;
    for (std::size_t k = 0; k < 3; ++k) out.from[k] = double(m[12 + k]) / double(m[15]);
    for (std::size_t c = 0; c < 2; ++c)
      for (std::size_t k = 0; k < 3; ++k) along[c][k] = (double(m[4 * c + k]) - out.from[k] * double(m[4 * c + 3])) / double(m[15]);
    const auto& [u, v] = along;
    const Three n{u[1] * v[2] - u[2] * v[1], u[2] * v[0] - u[0] * v[2], u[0] * v[1] - u[1] * v[0]};
    const double a = std::sqrt(dot(u, u)), area = std::sqrt(dot(n, n));
    if (!(a > 0) || !(area > 1e-9 * a * std::sqrt(dot(v, v)))) return std::nullopt;
    for (std::size_t k = 0; k < 3; ++k) out.x[k] = u[k] / a, out.z[k] = n[k] / area;
    out.y = {out.z[1] * out.x[2] - out.z[2] * out.x[1], out.z[2] * out.x[0] - out.z[0] * out.x[2], out.z[0] * out.x[1] - out.z[1] * out.x[0]};
    return out;
  }
  /// A drawing's (x, y, 1) to these axes, times the third number of its own map.
  template <class Map>
  Nine to_axes(const Map& m) const {
    Nine out;
    for (std::size_t c = 0; c < 3; ++c) {
      const std::size_t at = c == 2 ? 12 : 4 * c;
      const double w = double(m[at + 3]);
      Three p;
      for (std::size_t k = 0; k < 3; ++k) p[k] = double(m[at + k]) - w * from[k];
      out[c] = dot(x, p), out[3 + c] = dot(y, p), out[6 + c] = w;
    }
    return out;
  }
  PlaneEye eye(const scene::Mat4& view) const {  // view_from_world
    PlaneEye out;
    Three at{};
    for (std::size_t k = 0; k < 3; ++k) {
      for (std::size_t r = 0; r < 3; ++r) at[k] -= double(view[4 * k + r]) * double(view[12 + r]);
      at[k] -= from[k];
    }
    out.at = {dot(x, at), dot(y, at), dot(z, at)};
    for (std::size_t r = 0; r < 3; ++r) {
      const double sign = r == 2 ? -1 : 1;
      const Three way{sign * double(view[r]), sign * double(view[4 + r]), sign * double(view[8 + r])};
      out.axes[r] = {dot(x, way), dot(y, way), dot(z, way)};
    }
    return out;
  }
};

/// A layer on a plane as the frame sees it, and how it is drawn: for the frame, or as one of a run of neighbours that stand still.
struct Lying {
  const scene::Card* card = nullptr;
  Seen seen;
  std::size_t of = 0;  // which picture's it is
  bool still = false;  // a picture of it may be kept,
  bool plain = false;  // and one with its neighbours': it only lies there, wholly shown
  std::int32_t run = -1;
};
struct Run {
  std::vector<Nine> to_axes;  // by layer
  PlaneKey key;
  std::vector<std::shared_ptr<const KeptPart>> parts;
  std::uint64_t bytes = 0;
};

scene::PictureContent content_of(const scene::Card& c) { return {.draws = c.content->draws, .groups = c.content->groups, .hash = c.content->hash}; }

/// A number that is the same in every frame though what it is made from is rounded in each: of 18 bits.
double steady(double v, double size) {
  const double step = std::exp2(std::ceil(std::log2(size)) - 18);
  return std::round(v / step) * step;
}

class Keeper {
 public:
  Keeper(const scene::FrameDescription& frame, int width, int height, const coverage2d::CpuResources& resources, coverage2d::LayerCells& boxes)
      : view_(*frame.view), width_(width), height_(height), resources_(resources), boxes_(boxes) {
    const std::size_t steps = view_.steps.size();
    const auto lens = [&](std::size_t k) { return height_ / 2 / std::tan(double(view_.steps[k].vertical_fov) / 2); };
    focal_ = .5 * (lens((steps - 1) / 2) + lens(steps / 2));
    const auto& shift = view_.steps[steps / 2].shift;
    widest_ = std::hypot(.5 * width + std::fabs(double(shift[0])) * height, .5 * height + std::fabs(double(shift[1])) * height) / focal_;
  }

  /// Whether what is seen of it, `around` tiles beside the frame, is all before the place where it begins to fade.
  void looks(Lying& l, const Around& around) const {
    const scene::Card& c = *l.card;
    l.still = c.still && std::ranges::none_of(c.content->draws, [](const scene::Draw2& d) { return scene::shader_of(d) || (d.picture && d.picture->view); });
    const auto box = l.still ? boxes_.box(content_of(c), resources_) : std::nullopt;
    if (!box) return void(l.still = false);
    if (!c.rests || c.layer->opacity != 1 || c.layer->brightness != 1) return;
    Nine to = l.seen.to;
    const auto axes = Axes::of(*c.rests);
    if (!axes) return;
    l.plain = nearest_seen(product(to, inverse(axes->to_axes(*c.rests))), mapped(axes->to_axes(*c.rests), *box), window(around)) >= 2 * double(c.layer->nearest);
  }
  /// The picture of neighbours that a frame may read; nothing where they are better drawn for it.
  std::optional<Run> run(std::span<const Lying* const> of, const Around& around, U number) const {
    const scene::Card& c = *of.front()->card;
    const std::size_t steps = std::max(c.plane.size(), view_.steps.size());
    const auto plane = [&](std::size_t k) -> const scene::Mat4& { return c.plane[std::min(k, c.plane.size() - 1)]; };
    const auto eye = [&](std::size_t k) { return view_.steps[std::min(k, view_.steps.size() - 1)].view_from_world; };
    Run out;
    if (c.rests) {
      const auto axes = Axes::of(*c.rests);
      if (!axes) return std::nullopt;
      for (const Lying* l : of) out.to_axes.push_back(axes->to_axes(*l->card->rests));
    } else {
      const auto axes = Axes::of(plane(steps / 2));
      if (!axes) return std::nullopt;
      Nine m = axes->to_axes(plane(steps / 2));
      const double size = std::hypot(m[0], m[3]), turns = std::fabs(m[8]);
      for (const std::size_t k : {0, 1, 3, 4}) m[k] = steady(m[k], size);
      m[2] = m[5] = 0;
      for (const std::size_t k : {6, 7, 8}) m[k] = steady(m[k], turns);
      out.to_axes.push_back(m);
    }
    KeyAsk ask;
    ask.to_pixels = product(of.front()->seen.to, inverse(out.to_axes[0]));
    ask.window = window(around);
    ask.box = {HUGE_VAL, HUGE_VAL, -HUGE_VAL, -HUGE_VAL};
    for (std::size_t k = 0; k < of.size(); ++k) {
      const auto box = mapped(out.to_axes[k], *boxes_.box(content_of(*of[k]->card), resources_));
      ask.box = {std::min(ask.box[0], box[0]), std::min(ask.box[1], box[1]), std::max(ask.box[2], box[2]), std::max(ask.box[3], box[3])};
    }
    if (!std::ranges::all_of(ask.box, [](double v) { return std::isfinite(v); })) return std::nullopt;
    ask.nearest = double(c.layer->nearest);
    const auto seen = [&](std::size_t k) -> std::optional<PlaneEye> {
      const auto axes = Axes::of(plane(k));
      if (!axes) return std::nullopt;
      return axes->eye(eye(k));
    };
    const auto a = seen((steps - 1) / 2), b = seen(steps / 2), first = seen(0), last = seen(steps - 1);
    if (!a || !b || !first || !last) return std::nullopt;
    ask.middle = *a, ask.opens = *first, ask.closes = *last;
    for (std::size_t i = 0; i < 3; ++i) {
      ask.middle.at[i] = .5 * (a->at[i] + b->at[i]);
      for (std::size_t k = 0; k < 3; ++k) ask.middle.axes[k][i] = .5 * (a->axes[k][i] + b->axes[k][i]);
    }
    ask.focal = focal_, ask.widest = widest_, ask.cells = coverage2d::fine_frame(width_, height_) ? 2 : std::numbers::sqrt2;
    for (std::size_t i = 0; i < 3; ++i) ask.stagger[i] = std::fmod(number * std::array{.6180339887498949, .4142135623730951, .7320508075688772}[i], 1.);
    auto key = plane_key(ask);
    if (!key) return std::nullopt;
    out.key = std::move(*key);
    // Its name: what is drawn, in order, and from where.
    const bool alone = of.size() == 1, coloured = !alone && std::ranges::any_of(of, [](const Lying* l) { return l->card->layer->blend == schema::BlendMode::Multiply; });
    scene::Encoder e("palladion.world2d.key.v1");
    e.count(of);
    for (std::size_t k = 0; k < of.size(); ++k)
      e.hash(of[k]->card->content->hash).raw(out.to_axes[k].data(), sizeof out.to_axes[k]).u32(alone ? 0 : 1 + U(of[k]->card->layer->blend));
    e.raw(out.key.to_cells.data(), sizeof out.key.to_cells).u32(U(coloured));
    const ir::Hash whole = e.done();
    for (const auto& at : out.key.parts) {
      std::array<std::int32_t, 2> low;
      std::array<U, 2> tiles;
      for (std::size_t i = 0; i < 2; ++i) {
        low[i] = std::max(at[i] * kKeyPart - 1, out.key.cover[i]);
        tiles[i] = U(std::min((at[i] + 1) * kKeyPart + 1, out.key.cover[2 + i]) - low[i]);
      }
      scene::Encoder own("palladion.world2d.key.part.v1");
      own.hash(whole).u32(U(low[0])).u32(U(low[1])).u32(tiles[0]).u32(tiles[1]);
      std::vector<KeptPart::Drawing> drawings;
      for (std::size_t k = 0; k < of.size(); ++k) {
        const Nine to = product(out.key.to_cells, out.to_axes[k]);
        KeptPart::Drawing& d = drawings.emplace_back();
        d.content = content_of(*of[k]->card), d.blend = alone ? schema::BlendMode::Normal : of[k]->card->layer->blend;
        std::array<double, 3> before, third{out.to_axes[k][6], out.to_axes[k][7], out.to_axes[k][8]};
        for (std::size_t i = 0; i < 3; ++i) {
          d.map.x[i] = to[i] - 16. * low[0] * to[6 + i], d.map.y[i] = to[3 + i] - 16. * low[1] * to[6 + i], d.map.w[i] = to[6 + i];
          before[i] = to[6 + i] - out.key.nearest * third[i];
        }
        d.map.keep = {before, d.map.w};
        if (third[0] != 0 || third[1] != 0) d.map.keep.push_back(third);
      }
      out.parts.push_back(std::make_shared<const KeptPart>(own.done(), low, tiles, coloured, std::move(drawings)));
      out.bytes += out.parts.back()->bytes();
    }
    return out;
  }

 private:
  using Box = std::array<double, 4>;
  std::array<double, 4> window(const Around& a) const { return {-16. * a.drawn[0], -16. * a.drawn[1], width_ - 1 + 16. * a.drawn[2], height_ - 1 + 16. * a.drawn[3]}; }
  static Nine inverse(const Nine& m) {
    Nine out = adjoint(m);
    const double by = determinant(m);
    for (double& v : out) v /= by;
    return out;
  }
  static Box mapped(const Nine& m, const Box& box) {
    Box out{HUGE_VAL, HUGE_VAL, -HUGE_VAL, -HUGE_VAL};
    for (const double x : {box[0], box[2]})
      for (const double y : {box[1], box[3]}) {
        const auto p = through(m, x, y);
        if (!(p[2] > 0)) return {-HUGE_VAL, -HUGE_VAL, HUGE_VAL, HUGE_VAL};
        out = {std::min(out[0], p[0] / p[2]), std::min(out[1], p[1] / p[2]), std::max(out[2], p[0] / p[2]), std::max(out[3], p[1] / p[2])};
      }
    return out;
  }
  const scene::View& view_;
  int width_, height_;
  const coverage2d::CpuResources& resources_;
  coverage2d::LayerCells& boxes_;
  double focal_ = 0, widest_ = 0;
};

std::invalid_argument undrawn(const scene::Card& c, const std::string& what) { return std::invalid_argument("world2d: the layer of entity " + std::to_string(c.entity) + " lies on a plane, and " + what); }
constexpr char kUnplaced[] = "something in it is not placed by a map of its own, which is not drawn there yet";

U flags_of(schema::BlendMode blend) { return blend == schema::BlendMode::Plus ? WORLD_IS_PLUS : blend == schema::BlendMode::Multiply ? WORLD_IS_MULTIPLY : 0; }

}  // namespace

KeptPart::KeptPart(const ir::Hash& name, const std::array<std::int32_t, 2>& first, const std::array<std::uint32_t, 2>& tiles, bool coloured, std::vector<Drawing> drawings)
    : LaterCards(scene::Encoder("palladion.world2d.key.cards.v1").hash(name).done(), std::uint32_t(drawings.size()) * (1 + coverage2d::kMostStrips)), drawings_(std::move(drawings)) {
  shape_.name = name, shape_.first = first, shape_.tiles = tiles, shape_.coloured = coloured, shape_.cards = true;
}
void KeptPart::lay(const coverage2d::CpuResources& resources) const {
  std::call_once(once_, [&] {
    PlanePicture made = shape_;
    const bool folds = std::ranges::any_of(drawings_, [](const Drawing& d) { return coverage2d::DrawnCards::folds(d.content); });
    std::vector<coverage2d::DrawnCard> drawn;
    std::vector<coverage2d::DrawnCards::Input> laid;
    for (const Drawing& d : drawings_) {
      auto card = coverage2d::plane_card(d.content, d.map, 16 * int(made.tiles[0]), 16 * int(made.tiles[1]), resources);
      if (!card) throw std::invalid_argument(std::string("world2d: a layer lies on a plane, and ") + kUnplaced);
      if (!card->place.across) {
        if (drawn.empty() && &d == &drawings_.back()) card->place = {.across = 1, .down = 1, .drawn_across = 1, .drawn_down = 1};  // none shows: a tile of nothing
        else continue;
      }
      auto in = coverage2d::DrawnCards::lay(*card, resources, nullptr, nullptr, folds);
      if (!in.upload) throw std::invalid_argument("world2d: a layer that is kept lies on a plane, and " + in.upload.refusal);
      const auto& at = card->place;
      made.sheets.resize(made.sheets.size() + SHEET_WORDS);
      U* const w = made.sheets.data() + made.sheets.size() - SHEET_WORDS;
      w[SHEET_CORNER] = U(at.x), w[SHEET_CORNER + 1] = U(at.y), w[SHEET_ACROSS] = at.across, w[SHEET_ACROSS + 1] = at.down;
      w[SHEET_ALPHA] = w[SHEET_GAIN] = bits(1), w[SHEET_FLAGS] = flags_of(d.blend);
      drawn.push_back(std::move(*card)), laid.push_back(std::move(in));
    }
    auto cards = std::make_shared<const coverage2d::DrawnCards>(std::move(drawn), std::move(laid));
    for (std::size_t k = 0; k < cards->laid().size(); ++k) made.sheets[SHEET_WORDS * k + SHEET_FIRST] = U(cards->laid()[k].first / 4);
    picture_ = std::move(made), cards_ = std::move(cards);
  });
}
const PlanePicture& KeptPart::picture(const coverage2d::CpuResources& resources) const { return lay(resources), picture_; }
const coverage2d::DrawnCards& KeptPart::cards(const coverage2d::CpuResources& resources) const { return lay(resources), *cards_; }

FramePlanes frame_planes(const scene::FrameDescription& frame, int width, int height, const coverage2d::CpuResources& resources,
                         coverage2d::LayerCells& boxes, std::uint64_t most, coverage2d::bin::PathStore* paths, coverage2d::SoftStore* soft) {
  FramePlanes out;
  if (!frame.scene3) return out;
  std::map<std::pair<U, U>, std::vector<const scene::Card*>> by;  // plane; or 0, and the rank of an upright layer that is one
  for (const scene::Card& c : frame.scene3->cards)
    if (c.layer) by[{c.layer->ground, c.layer->ground ? 0 : c.layer->rank}].push_back(&c);
  std::vector<Making> made;
  std::vector<Lying> lying;
  for (auto& [of, cards] : by) {
    std::ranges::sort(cards, {}, [](const scene::Card* c) { return c->layer->rank; });
    // Its distance and its disc are those of the first that is drawn, for all.
    std::optional<std::pair<std::array<double, 3>, std::array<double, 3>>> plane;
    std::array<double, 3> gains{};
    for (const scene::Card* c : cards) {
      const scene::CardLayer& l = *c->layer;
      if (!(l.opacity > 0) || c->content->draws.empty()) continue;
      const auto seen = seen_in_the_middle(*c, *frame.view, width, height);
      if (!seen) continue;
      if (std::ranges::any_of(c->content->draws, [](const scene::Draw2& d) { return scene::shader_of(d); })) throw undrawn(*c, "a shader's paint is not drawn there yet");
      const bool first = !plane;
      if (first) plane = {seen->far, seen->disc}, gains = seen->gains;
      if (first || !go_alike(made.back().p, *seen, width, height)) {
        Making& m = made.emplace_back();
        m.p.far = plane->first, m.p.disc = plane->second, m.p.gains = gains, m.p.ways = seen->ways, m.p.number = of.first, m.p.leans = of.second;
        m.p.widest = scene::layer_lens(*frame.view).widest * height / double(frame.view->frame_size[1]);
        m.past = around(m.p, width, height);
      }
      lying.push_back({.card = c, .seen = *seen, .of = made.size() - 1});
    }
  }
  if (lying.empty()) return out;

  // Neighbours that stand still are drawn once, as far as there is room.
  std::vector<Run> runs;
  if (std::ranges::any_of(lying, [](const Lying& l) { return l.card->still; })) {
    const Keeper keeper(frame, width, height, resources, boxes);
    for (Lying& l : lying) keeper.looks(l, made[l.of].past);
    for (std::size_t first = 0, end; first < lying.size(); first = end) {
      for (end = first + 1; end < lying.size() && lying[first].plain && lying[end].plain && lying[end].of == lying[first].of;) ++end;
      if (!lying[first].still) continue;
      std::vector<const Lying*> of;
      for (std::size_t k = first; k < end; ++k) of.push_back(&lying[k]);
      const PlanePicture& p = made[lying[first].of].p;
      auto run = keeper.run(of, made[lying[first].of].past, p.number ? p.number : p.leans);
      if (!run) continue;
      for (std::size_t k = first; k < end; ++k) lying[k].run = std::int32_t(runs.size());
      out.bytes += run->bytes;
      runs.push_back(std::move(*run));
    }
    while (out.bytes > most) {
      const auto largest = std::ranges::max_element(runs, {}, &Run::bytes);
      out.bytes -= largest->bytes, largest->bytes = 0;
      for (Lying& l : lying)
        if (l.run == largest - runs.begin()) l.run = -1;
    }
  }

  // One node draws all the others, whose product a plane's picture reads: where one has groups or paints, all go through their passes.
  const bool folds = std::ranges::any_of(lying, [&](const Lying& l) { return l.run < 0 && coverage2d::DrawnCards::folds(content_of(*l.card)); });
  std::vector<coverage2d::DrawnCard> drawn;
  std::vector<coverage2d::DrawnCards::Input> laid;
  for (std::size_t k = 0; k < lying.size(); ++k) {
    const Lying& of = lying[k];
    const scene::CardLayer& l = *of.card->layer;
    Making& m = made[of.of];
    PlanePicture& p = m.p;
    const auto& past = m.past.drawn;
    coverage2d::LayerPlace at;
    U first = 0, flags = flags_of(l.blend);
    double alpha = l.opacity;
    scene::Encoder e("palladion.world2d.sheet.v1");
    if (of.run >= 0) {
      if (k && lying[k - 1].run == of.run) continue;
      Run& run = runs[std::size_t(of.run)];
      const std::array<int, 2> tiles{(width + 15) / 16, (height + 15) / 16};
      std::array<std::int32_t, 4> box;
      for (std::size_t i = 0; i < 2; ++i) {
        box[i] = std::max(std::int32_t(std::floor(run.key.seen[i] / 16 - .1)), -past[i]);
        box[2 + i] = std::min(std::int32_t(std::floor(run.key.seen[2 + i] / 16 + .1)) + 1, tiles[i] + past[2 + i]);
      }
      if (box[0] >= box[2] || box[1] >= box[3]) continue;
      at.x = box[0], at.y = box[1], at.across = U(box[2] - box[0]), at.down = U(box[3] - box[1]);
      const bool alone = run.to_axes.size() == 1, coloured = run.parts.front()->shape().coloured;
      if (!alone) flags = 0;
      flags |= SHEET_IS_KEPT | (coloured ? SHEET_IS_COLOURED : 0);
      p.coloured = p.coloured || coloured || (alone && l.blend == schema::BlendMode::Multiply);
      m.reads.push_back({m.places.size(), run.key.read, run.key.parts, run.parts});
      for (const auto& part : run.parts)
        if (std::ranges::none_of(out.kept, [&](const auto& have) { return have->name() == part->name(); })) out.kept.push_back(part);
      e.u32(U(at.x)).u32(U(at.y)).u32(at.across).u32(at.down);
    } else {
      coverage2d::PlaneMap map = of.seen.map;  // to the pixels from the first that is drawn on
      for (std::size_t i = 0; i < 3; ++i) map.x[i] += 16 * past[0] * map.w[i], map.y[i] += 16 * past[1] * map.w[i];
      const auto card = coverage2d::plane_card(content_of(*of.card), map, width + 16 * (past[0] + past[2]), height + 16 * (past[1] + past[3]), resources);
      if (!card) throw undrawn(*of.card, kUnplaced);
      if (!card->place.across) continue;
      auto in = coverage2d::DrawnCards::lay(*card, resources, paths, soft, folds);
      if (!in.upload) throw undrawn(*of.card, in.upload.refusal);
      e.hash(card->content->hash).u32(U(card->place.x)).u32(U(card->place.y)).u32(card->place.across).u32(card->place.down);
      for (const auto& row : card->rows) e.hash(row.content->hash).u32(U(row.place.x)).u32(U(row.place.y)).u32(row.place.drawn_across).u32(row.place.drawn_down);
      at = card->place;
      at.x -= past[0], at.y -= past[1];
      p.coloured = p.coloured || l.blend == schema::BlendMode::Multiply, p.cards = true;
      first = U(drawn.size());  // the card, until all are laid out
      drawn.push_back(*card), laid.push_back(std::move(in));
    }
    e.f32(l.opacity).f32(l.brightness).f32(l.nearest).u32(U(l.blend));
    m.names.push_back(e.done());
    p.first = {std::min(p.first[0], at.x), std::min(p.first[1], at.y)};
    m.last = {std::max(m.last[0], at.x + std::int32_t(at.across)), std::max(m.last[1], at.y + std::int32_t(at.down))};
    m.places.push_back(at);
    p.sheets.resize(p.sheets.size() + SHEET_WORDS);
    U* const w = p.sheets.data() + p.sheets.size() - SHEET_WORDS;
    w[SHEET_FIRST] = first;
    w[SHEET_ALPHA] = bits(alpha), w[SHEET_GAIN] = bits(alpha * double(l.brightness)), w[SHEET_NEAREST] = bits(l.nearest), w[SHEET_FLAGS] = flags;
  }
  for (Making& m : made)
    if (m.finish(width, height)) out.pictures.push_back(std::move(m.p));
  if (drawn.empty()) return out;
  out.cards = std::make_shared<coverage2d::DrawnCards>(std::move(drawn), std::move(laid));
  if (out.cards->makers().front().bytes >> 34) throw std::invalid_argument("world2d: the layers on planes take more than sixteen gigabytes");
  for (PlanePicture& p : out.pictures)
    for (std::size_t k = 0; k < p.sheets.size(); k += SHEET_WORDS)
      if (!(p.sheets[k + SHEET_FLAGS] & SHEET_IS_KEPT)) p.sheets[k + SHEET_FIRST] = U(out.cards->laid()[p.sheets[k + SHEET_FIRST]].first / 4);
  return out;
}

std::uint32_t slot_of(const scene::FrameDescription& frame, double far, U number) {
  std::vector<scene::LayerShare> all;
  for (const scene::SeenLayer& l : frame.world) all.push_back({.nearness = 1 / double(l.z), .rank = l.rank});
  all.push_back({.nearness = far, .rank = number, .plane = number});
  const auto order = scene::order_along(all);
  return U(std::ranges::find(order, U(frame.world.size())) - order.begin());
}

}  // namespace palladion::render::world2d
