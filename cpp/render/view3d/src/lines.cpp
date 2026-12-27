#include "palladion/render/view3d/lines.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <stdexcept>
#include <string>

#include "palladion/render/regions/context.h"
#include "palladion/render/rows/drawing.h"
#include "palladion/render/view3d/prepare.h"
#include "palladion/scene/moments.h"
#include "palladion/shaders/pld_view3d_shaders.h"

namespace palladion::render::view3d {
namespace {

using namespace graph;
using U = std::uint32_t;
using Bytes = std::uint64_t;
using scene::Lines;
constexpr U kFold = 32768, kGroup = 64, kBlock = 256, kKeys = 512;  // lines.slang's
static_assert(sizeof(abi::LinesPush) == shaders::push::lines::gPush::size && sizeof(abi::LinesSort) == shaders::push::lines::gSort::size);

constexpr U over(U n, U each) { return (n + each - 1) / each; }

// ---- where a view sees what lies in the scene, counted from its origin
using M34 = std::array<std::array<double, 4>, 3>;  // rows
M34 of_columns(const scene::Mat4& m) {
  M34 out;
  for (std::size_t r = 0; r < 3; ++r)
    for (std::size_t c = 0; c < 4; ++c) out[r][c] = m[4 * c + r];
  return out;
}
M34 after(const M34& a, const M34& b) {  // b, then a
  M34 out;
  for (std::size_t r = 0; r < 3; ++r)
    for (std::size_t c = 0; c < 4; ++c) out[r][c] = a[r][0] * b[0][c] + a[r][1] * b[1][c] + a[r][2] * b[2][c] + (c == 3 ? a[r][3] : 0);
  return out;
}
double determinant(const M34& m) {
  return m[0][0] * (m[1][1] * m[2][2] - m[1][2] * m[2][1]) - m[0][1] * (m[1][0] * m[2][2] - m[1][2] * m[2][0]) + m[0][2] * (m[1][0] * m[2][1] - m[1][1] * m[2][0]);
}
M34 inverse(const M34& m) {
  const double det = determinant(m);
  if (!(std::fabs(det) > 0)) throw std::invalid_argument("view.steps: the camera has no place");
  M34 out;
  for (std::size_t r = 0; r < 3; ++r)
    for (std::size_t c = 0; c < 3; ++c) {
      const std::size_t r1 = (c + 1) % 3, r2 = (c + 2) % 3, c1 = (r + 1) % 3, c2 = (r + 2) % 3;
      out[r][c] = (m[r1][c1] * m[r2][c2] - m[r1][c2] * m[r2][c1]) / det;
    }
  for (auto& row : out) row[3] = -(row[0] * m[0][3] + row[1] * m[1][3] + row[2] * m[2][3]);
  return out;
}
void put(float (&to)[3][4], const M34& m) {
  for (std::size_t r = 0; r < 3; ++r)
    for (std::size_t c = 0; c < 4; ++c) to[r][c] = float(m[r][c]);
}
template <class T>
const T& at_step(const std::vector<T>& all, U k) {
  return all.size() == 1 ? all.front() : all.at(k);
}
// How long one of the camera's own units is in the scene's.
double unit_of(const M34& view) {
  const M34 world = inverse(view);
  return std::hypot(world[0][2], world[1][2], world[2][2]);
}
// Which way the camera looks is ahead, the picture's y runs down, and lengths are the scene's.
M34 looked_at(const M34& view, double unit) {
  M34 m = view;
  for (std::size_t r = 0; r < 3; ++r)
    for (double& v : m[r]) v *= r == 0 ? unit : -unit;
  return m;
}

const ViewLines& lines_of(const void* frame) {
  const auto& l = regions::FrameContext::from(frame).producers.lines;
  if (!l) throw std::invalid_argument("the frame context holds no lines (view3d::ViewLines)");
  return *l;
}

enum Slot : U { Input, Draws, Sums, Keys, Moved, Counts, Lying };
/// From Count on for each of two digits.
enum Pass : U { Head, Points, Scan, Blocks, Superblocks, Finish, Along, Slide, Lie, Over, Count = Over + 3, Total, TotalBlocks, TotalSuperblocks, Place };
constexpr U kDigit = Place - Count + 1;
constexpr std::array kEntries{"linesHead", "linesPoints", "linesScan", "linesFinish", "linesAlong", "linesSlide", "linesLying", "linesOver", "linesCount", "linesTotal", "linesPlace"};
constexpr std::array kEntryOf{0u, 1u, 2u, 2u, 2u, 3u, 4u, 5u, 6u, 7u, 7u, 7u, 8u, 9u, 9u, 9u, 10u};  // of each pass

Bytes input_bytes(const ViewLines& l) { return Bytes(l.words()) * 4; }
U key_blocks(const ViewLines& l) { return l.head.ordered ? l.head.steps * over(l.head.points, kKeys) : 0; }  // each has 256 counts
Bytes keys_bytes(const ViewLines& l) { return l.head.ordered ? 8 * Bytes(l.points()) : 0; }
Bytes counts_bytes(const ViewLines& l) { return 4 * (Bytes(key_blocks(l)) * 257 + over(key_blocks(l), kBlock)); }
Bytes lying_bytes(const ViewLines& l) { return Bytes(l.head.lies) * l.head.steps * (32 + 2 * 4); }  // lines.slang's Lying, and how near it counts as
Bytes sums_bytes(const ViewLines& l) { return 16 * Bytes(over(l.points(), kBlock) + over(l.points(), kBlock * kBlock)); }

Fragment plan(const NodeShape& node) {
  using enum gpu::Access;
  constexpr U cs = gpu::kStageCompute;
  Fragment f;
  f.cpu = true;
  f.slots = {{"lines", gpu::SlotKind::Bytes, gpu::Memory::Stream}, {"draws", gpu::SlotKind::Bytes, gpu::Memory::Stream}, {"sums"}, {"keys"}, {"moved"}, {"counts"}, {"lying"}};
  const auto pass = [&](Pass p, const char* name, std::vector<UseTemplate> uses, const char* axis, Bytes unit) {
    PassTemplate t;
    t.name = name, t.uses = std::move(uses);
    t.uses.push_back({SlotRef::output(Port::Main), p == Head ? Write : ReadWrite, cs});
    if (p == Points || p == Along || p == Slide) {
      t.uses.push_back({SlotRef::own(Draws), Read, cs}), t.table = Draws;
      for (U k = 0; k < node.inputs[0].size(); ++k) t.uses.push_back({SlotRef::input(0, std::int32_t(k)), Read, cs});
    }
    // Provisional: the fixed term is engine.rows'; a unit is a group.
    t.cost = Cost{Cost::Fs::fs(25'000'000'000), Cost::Fs::fs(unit), {}};
    if (axis) t.cut = CutAxis{axis, 1, std::nullopt};
    f.passes.push_back(std::move(t));
  };
  const UseTemplate sums{SlotRef::own(Sums), ReadWrite, cs};
  pass(Head, "lines.head", {{SlotRef::own(Input), Read, cs}}, "words", 1'000'000);
  pass(Points, "lines.points", {}, "units", 48'000'000);
  pass(Scan, "lines.scan", {{SlotRef::own(Sums), Write, cs}}, "blocks", 48'000'000);
  pass(Blocks, "lines.blocks", {sums}, "superblocks", 48'000'000);
  pass(Superblocks, "lines.superblocks", {sums}, nullptr, 0);
  pass(Finish, "lines.finish", {{SlotRef::own(Sums), Read, cs}}, "units", 12'000'000);
  pass(Along, "lines.along", {}, "units", 48'000'000);
  pass(Slide, "lines.slide", {}, "units", 24'000'000);
  for (const char* name : {"lines.lying", "lines.over.1", "lines.over.2", "lines.over.3"}) {  // nothing of it where none are looked at
    PassTemplate t;
    t.name = name, t.uses = {{SlotRef::own(Lying), f.passes.size() == Lie ? Write : ReadWrite, cs}, {SlotRef::output(Port::Main), Read, cs}};
    t.cost = Cost{Cost::Fs::fs(25'000'000'000), Cost::Fs::fs(400'000'000), {}};
    t.cut = CutAxis{"lying", 1, std::nullopt};
    f.passes.push_back(std::move(t));
  }
  for (const U round : {0u, 1u}) {  // nothing of it where no order is asked for: its slots are not there
    const SlotRef from = SlotRef::own(round ? Moved : Keys), counts = SlotRef::own(Counts);
    const auto sort = [&](std::string name, std::vector<UseTemplate> uses, const char* axis) {
      PassTemplate t;
      t.name = "lines." + name + (round ? ".high" : ".low"), t.uses = std::move(uses);
      t.cost = Cost{Cost::Fs::fs(25'000'000'000), Cost::Fs::fs(48'000'000), {}};
      if (axis) t.cut = CutAxis{axis, 1, std::nullopt};
      f.passes.push_back(std::move(t));
    };
    const SlotRef all = SlotRef::output(Port::Main);
    sort("count", {{counts, Write, cs}, {from, round ? Read : Write, cs}, {all, Read, cs}, {SlotRef::own(Lying), Read, cs}}, "key blocks");
    for (const auto& [name, axis] : {std::pair{"total", "key blocks"}, {"total blocks", "key superblocks"}, {"total superblocks", nullptr}})
      sort(name, {{counts, ReadWrite, cs}, {all, Read, cs}}, axis);
    if (round == 0) sort("place", {{SlotRef::own(Moved), Write, cs}, {counts, Read, cs}, {from, Read, cs}, {all, Read, cs}}, "key blocks");
    else sort("place", {{all, ReadWrite, cs}, {counts, Read, cs}, {from, Read, cs}}, "key blocks");
  }
  return f;
}

Sizes sizes(const SizeContext& c) {
  Sizes s;
  try {
    const ViewLines& all = lines_of(c.frame);
    if (const Bytes most = all.bytes(); c.slot_bytes_limit && most > c.slot_bytes_limit)
      s.error = "engine.lines: the lines need " + std::to_string(most) + " bytes as one buffer; the device binds at most " + std::to_string(c.slot_bytes_limit);
    if (c.nodes.front()->inputs[0].size() != all.works.size() + all.makers) s.error = "engine.lines: the frame's rows are not the node's inputs";
    if (!s.error.empty()) return s;
    s.counts = {{"words", over(all.words(), kGroup), std::nullopt}, {"units", over(all.points(), kGroup), std::nullopt},
                {"blocks", over(all.points(), kBlock), std::nullopt}, {"superblocks", over(all.points(), kBlock * kBlock), std::nullopt},
                {"key blocks", std::max(key_blocks(all), 1u), std::nullopt}, {"key superblocks", std::max(over(key_blocks(all), kBlock), 1u), std::nullopt},
                {"lying", std::max(over(all.head.lies * all.head.steps, kGroup), 1u), std::nullopt}};
    if (!all.head.ordered) s.absent = {Keys, Moved, Counts};
    if (!all.head.lies) s.absent.push_back(Lying);
    s.slots = {input_bytes(all), all.draws.size() * sizeof(abi::LineDraw), sums_bytes(all), keys_bytes(all), keys_bytes(all), counts_bytes(all), lying_bytes(all)};
  } catch (const std::exception& e) {
    s.error = e.what();
  }
  return s;
}

void upload(const CpuContext& c) {
  const ViewLines& all = lines_of(c.frame);
  std::byte* to = c.stream[Input].data();
  const auto put = [&](const void* from, std::size_t bytes) { std::memcpy(to, from, bytes), to += bytes; };
  put(&all.head, sizeof all.head);
  put(all.cameras.data(), all.cameras.size() * sizeof(abi::LineCamera));
  for (const auto& d : all.draws) put(&d.draw, sizeof d.draw);
  put(all.places.data(), all.places.size() * sizeof(abi::LineStep));
  put(all.lies.data(), all.lies.size() * 4);
}

void record(RecordContext& c) {
  const ViewLines& all = lines_of(c.frame);
  const U pass = c.template_index;
  const bool sorts = pass >= Lie;
  if (sorts && !(pass < Count ? all.head.lies : all.head.ordered)) {  // the last writes the product, and there is no order to put there
    if (auto* e = c.open()) e->end();
    return;
  }
  auto* e = c.open();
  if (!e) return;
  const auto address = [&](SlotRef slot) {
    const auto it = std::ranges::find(c.tmpl.uses, slot, &UseTemplate::slot);
    return it == c.tmpl.uses.end() || (slot == SlotRef::own(Lying) && !all.head.lies) ? Bytes(0) : e->address(c.uses[std::size_t(it - c.tmpl.uses.begin())][0]);
  };
  if (sorts) {
    const U round = pass < Count ? 0 : (pass - Count) / kDigit, which = pass < Count ? pass : Count + (pass - Count) % kDigit;
    const U level = which >= Total && which <= TotalSuperblocks ? which - Total : which >= Over && which < Count ? which - Over : 0;
    abi::LinesSort push{address(SlotRef::output(Port::Main)), address(SlotRef::own(round ? Moved : Keys)), address(SlotRef::own(Moved)), address(SlotRef::own(Counts)),
                        address(SlotRef::own(Lying)), U(c.chunk.begin), U(c.chunk.end), level, round};
    if (which == TotalSuperblocks) push.base = 0, push.end = 1;
    const U count = push.end - push.base;
    e->dispatch(c.pipelines[kEntryOf[which]], &push, sizeof push, std::min(count, kFold), over(count, kFold));
    e->end();
    return;
  }
  abi::LinesPush push{address(SlotRef::output(Port::Main)), 0, address(SlotRef::own(Input)), address(SlotRef::own(Sums)),
                      U(c.chunk.begin), U(c.chunk.end), pass >= Scan && pass <= Superblocks ? pass - Scan : 0, all.words()};
  if (pass == Points || pass == Along || pass == Slide) {
    const TableRow row = c.table(*e);
    if (row.bytes.empty()) return;  // the recording is refused
    const auto rows_at = [&](U work) { return e->address(c.uses[c.uses.size() - all.works.size() - all.makers + work][0]); };
    for (std::size_t i = 0; i < all.draws.size(); ++i) {
      const auto& d = all.draws[i];
      abi::LineDraw to = d.draw;
      if (d.places != UINT32_MAX) to.places = rows_at(d.places);
      if (d.made != UINT32_MAX) to.made = rows_at(U(all.works.size()) + d.made);
      if (d.looks != UINT32_MAX) to.looks = rows_at(d.looks);
      if (d.copies != UINT32_MAX) {
        const rows::Layout l = rows::layout_of(*all.works[d.copies]);
        to.matrices = rows_at(d.copies) + 4 * l.matrices, to.which = rows_at(d.copies) + 4 * l.which;
      }
      std::memcpy(row.bytes.data() + i * sizeof to, &to, sizeof to);
    }
    push.draws = row.address;
  }
  if (pass == Superblocks) push.base = 0, push.end = 1;
  const U count = push.end - push.base;
  e->dispatch(c.pipelines[kEntryOf[pass]], &push, sizeof push, std::min(count, kFold), over(count, kFold));
  e->end();
}

}  // namespace

std::uint64_t ViewLines::bytes() const {
  const Bytes all = Bytes(words()) + Bytes(points()) * (abi::kLinePointWords + abi::kLineSlidWords + (head.ordered ? 1 : 0));
  return (all + 3) / 4 * 16;  // the form's records
}

std::shared_ptr<const ViewLines> ViewLines::of(const scene::FrameDescription& d, U width, U height, U margin, bool whole, const rows::Drawings* made) {
  if (!has_lines(d)) return nullptr;
  const scene::Scene3& s = *d.scene3;
  auto out = std::make_shared<ViewLines>();
  if (made) out->makers = U(made->work.size());
  const U steps = U(scene::scene3_steps(d)), own = height - 2 * margin;  // the frame's height
  abi::LinesHead& h = out->head;
  h.steps = whole ? 1 : steps, h.given = steps, h.middle[0] = float(width) / 2, h.middle[1] = float(height) / 2, h.size[0] = float(width), h.size[1] = float(height);
  const auto& cameras = d.view->steps;
  h.perspective = cameras.front().projection == schema::Projection::Perspective;
  h.moves = steps > 1 && cameras.size() > 1;
  std::vector<M34> seen;
  for (U k = 0; k < steps; ++k) {
    const scene::CameraStep& camera = at_step(cameras, k);
    const M34 view = of_columns(camera.view_from_world);
    const double unit = unit_of(view);
    seen.push_back(looked_at(view, unit));
    const double focal = h.perspective ? own / 2. / std::tan(double(camera.vertical_fov) / 2) : own / double(camera.ortho_height) / unit;
    // The lens moves the picture: as much as a view is seen aside that leans, the more the farther off, or that stands aside.
    for (std::size_t r = 0; r < 2; ++r) {
      const double by = (r == 0 ? 1. : -1.) * double(camera.shift[r]) * own / focal;
      if (h.perspective)
        for (std::size_t c = 0; c < 4; ++c) seen.back()[r][c] += by * seen.back()[2][c];
      else seen.back()[r][3] += by;
    }
    abi::LineCamera c{};
    put(c.view, seen.back()), put(c.back, inverse(seen.back()));
    c.focal = float(focal);
    const auto depth = raster_depth(camera);
    c.depth[0] = depth[0], c.depth[1] = depth[1];
    c.near = float(std::max(double(camera.near), 1e-6) * unit);
    out->cameras.push_back(c);
  }
  const double exposure = 1 / (1.2 * std::exp2(double(d.view->exposure_ev100)));  // prepare.cpp's
  const auto work = [&](const std::shared_ptr<const eval::RowWork>& w) {
    // Placing makes matrices and picks the child even of rows that nothing is wanted of.
    if (!w || (!w->ask->placing && w->ask->plan.wanted.empty())) return UINT32_MAX;
    const auto it = std::ranges::find(out->works, w->hash, [](const auto& x) { return x->hash; });
    if (it == out->works.end()) out->works.push_back(w);
    return U(std::ranges::find(out->works, w->hash, [](const auto& x) { return x->hash; }) - out->works.begin());
  };
  Bytes points = 0;
  for (const Lines& l : s.lines) {
    Draw to{};
    abi::LineDraw& a = to.draw;
    to.places = work(l.places), to.looks = work(l.looks), to.copies = work(l.copied ? l.copied->places : nullptr);
    if (l.made && made) {
      to.made = made->of_line.at(out->draws.size());
      a.made_fields = l.made_fields;
    }
    if (l.made ? to.made == UINT32_MAX : to.places == UINT32_MAX) throw std::invalid_argument("lines: nothing says where the rows are (entity " + std::to_string(l.entity) + ")");
    const rows::Layout places = rows::layout_of(*l.places);
    const rows::Layout looks = l.looks ? rows::layout_of(*l.looks) : rows::Layout{};
    std::ranges::fill(a.at, Lines::kNone);
    for (U k = 0; k < Lines::kOf; ++k)
      if (const U v = l.values[k]; v != Lines::kNone) {
        if (l.from_shader(k)) {
          const auto& layout = made->work.at(to.made).layout;
          a.at[k] = U(layout.kept.at(v));
          if (k < Lines::Line) a.stride[k] = layout.steps > 1 ? layout.rows * l.made->columns.at(v).width : 0;
          continue;
        }
        const rows::Layout& in = k < Lines::Line ? places : looks;
        a.at[k] = U(in.kept.at(v));
        const eval::RowPlan& plan = (k < Lines::Line ? l.places : l.looks)->ask->plan;
        if (k < Lines::Line) a.stride[k] = places.steps > 1 ? places.rows * plan.values[plan.wanted[v]].width : 0;
      }
    if (to.copies != UINT32_MAX) {
      const rows::Layout in = rows::layout_of(*l.copied->places);
      a.matrix_stride = U(in.matrices_of(1) - in.matrices), a.which_stride = U(in.which_of(1) - in.which), a.child = l.copied->child;
      a.count = in.rows * l.rows;
      points += Bytes(in.rows) * l.rows;
    } else {
      a.count = l.rows, points += l.rows;
    }
    if (const Bytes most = std::min<Bytes>(kMostLinePoints, Bytes(kBlock) * kBlock * kBlock / h.steps); points > most) {
      std::string whose;
      for (const Lines& x : s.lines) whose += (whose.empty() ? "" : ", ") + std::to_string(Bytes(x.rows) * (x.copied ? rows::layout_of(*x.copied->places).rows : 1)) + " of entity " + std::to_string(x.entity);
      throw std::invalid_argument("lines: a frame of " + std::to_string(steps) + " shutter steps draws at most " + std::to_string(most) +
                                  " rows of all its Lines and their copies together, and this one has " + whose + "; give them fewer rows, or let fewer show at once");
    }
    a.first = U(points - a.count), a.rows = l.rows;
    a.shown = l.domain == schema::RadiometricDomain::DisplayReferred;
    a.flags = (l.dots ? abi::kLineDots : 0) | (l.closed ? abi::kLineClosed : 0) | (l.covers ? abi::kLineCovers : 0) | (l.in_space ? abi::kLineSpace : 0) |
              (l.color_encoded ? abi::kLineEncoded : 0) | (l.color_width == 4 ? abi::kLineAlpha : 0) | (whole && scene::rows_come_or_go(l) ? abi::kLineComes : 0) | U(l.cap) << abi::kLineCapFrom;
    (a.shown ? out->shown : out->light) = true;
    for (std::size_t c = 0; c < 3; ++c) a.color[c] = float(l.color[c] * (a.shown ? 1. : exposure));  // as it is stated: the row's comes to it first
    a.color[3] = l.opacity;
    a.width = l.in_space ? l.width : float(double(l.width) / d.view->frame_size[1] * own);
    a.most = l.most_smear, a.blur = l.blur;
    for (U k = 0; k < steps; ++k) {
      const scene::Pose& p = at_step(l.pose, k);
      M34 model = of_columns(p.turn);
      for (std::size_t r = 0; r < 3; ++r) model[r][3] = p.at[r] - s.origin[r];
      M34 from_origin{{{1, 0, 0, l.origin[0]}, {0, 1, 0, l.origin[1]}, {0, 0, 1, l.origin[2]}}};
      abi::LineStep step{};
      double scale = std::cbrt(std::fabs(determinant(model)));
      if (l.copied) {
        const M34 below = of_columns(at_step(l.copied->below, k));
        put(step.space, after(seen[k], model)), put(step.below, after(below, from_origin));
        scale *= std::cbrt(std::fabs(determinant(below)));
      } else {
        put(step.space, after(after(seen[k], model), from_origin));
      }
      step.scale = float(scale * std::cbrt(std::fabs(determinant(seen[k]))));
      const scene::Vec2 part = at_step(l.part, k);
      step.part[0] = part[0], step.part[1] = part[1];
      out->places.push_back(step);
    }
    out->draws.push_back(to);
  }
  h.draws = U(out->draws.size()), h.points = U(points);
  h.ordered = std::ranges::any_of(s.lines, &Lines::covers);  // what only adds may do so in any order
  h.cameras_at = sizeof h / 4;
  h.draws_at = h.cameras_at + steps * U(sizeof(abi::LineCamera) / 4);
  h.steps_at = h.draws_at + h.draws * U(sizeof(abi::LineDraw) / 4);
  h.lies_at = h.steps_at + h.draws * steps * U(sizeof(abi::LineStep) / 4);
  // Only what covers can hide what it lies on, and it takes two lines.
  std::vector<U> fewest;
  for (U i = 0; i < h.draws; ++i) {
    out->draws[i].draw.lies = Lines::kNone;
    if (s.lines[i].covers) fewest.push_back(i);
  }
  std::ranges::stable_sort(fewest, {}, [&](U i) { return out->draws[i].draw.count; });
  if (fewest.size() > 1 || (fewest.size() == 1 && (s.lines[fewest[0]].dots || s.lines[fewest[0]].copied || s.lines[fewest[0]].values[Lines::Line] != Lines::kNone)))
    for (U all = 0; const U i : fewest) {
      if ((all += out->draws[i].draw.count) > kMostLyingPoints) break;
      out->draws[i].draw.lies = 0;
    }
  for (Draw& d : out->draws)
    if (d.draw.lies != Lines::kNone) {
      d.draw.lies = U(out->lies.size());
      for (U k = 0; k < d.draw.count; ++k) out->lies.push_back(d.draw.first + k);
    }
  h.lies = U(out->lies.size());
  h.points_at = h.lies_at + h.lies;
  h.slid_at = h.points_at + out->points() * abi::kLinePointWords;
  h.order_at = h.slid_at + out->points() * abi::kLineSlidWords;
  return out;
}

NodeRef add_lines(GraphBuilder& b, const scene::FrameDescription& d, U width, U height, U margin, bool whole, const rows::Drawings* made) {
  std::vector<graph::Input> rows;
  const auto lines = ViewLines::of(d, width, height, margin, whole, made);
  for (const auto& w : lines->works) rows.push_back(graph::Input::of(b.add(rows::kKind, {Value::of(w->hash)})));
  if (made)
    for (const auto& drawing : made->work) {
      std::vector<graph::Input> poses;
      for (const auto& hash : drawing.groups)
        poses.push_back(graph::Input::of(b.add(shapes::kKind, {Value::of(hash)})));
      rows.push_back(graph::Input::of(b.add(rows::kDrawing, {Value::of(drawing.hash), Value::u32(drawing.layout.steps)}, {poses})));
    }
  return b.add(kLines, {Value::of(d.view->hash), Value::of(d.scene3->hash), Value::u32(width), Value::u32(height), Value::u32(margin), Value::u32(whole)}, {rows});
}

void register_lines_kind(Registry& r) {
  NodeKind k;
  k.id = kLines;
  k.stage = Stage::Data;
  k.conversion = Conversion::None;
  k.scene_form = SceneForm::None;
  PortDecl rows;
  rows.name = "rows";
  rows.domain = Domain::Data;
  rows.structure = Structure::Records;
  rows.list = true;
  k.inputs = {rows};
  const auto param = [](std::string name, ParamType type) {
    ParamDecl p;
    p.name = std::move(name), p.type = type;
    return p;
  };
  k.params = {param("view", ParamType::Hash), param("scene3", ParamType::Hash), param("width", ParamType::U32), param("height", ParamType::U32), param("margin", ParamType::U32), param("whole", ParamType::U32)};
  k.output = fixed(ProductType{Domain::Data, Structure::Records, graph::Coverage::None, {}});
  k.ids = false;
  k.reuse = Reuse::Shared;
  k.stochastic = false;
  k.frame_cache = false;
  ensure_lines_form(r);
  std::string error;
  if (!r.add_kind(std::move(k), &error)) throw std::logic_error("lines: " + error);
}

void ensure_lines_form(Registry& r) {
  if (r.form(kLinesForm)) return;
  Component bytes;
  bytes.name = "lines";
  bytes.kind = gpu::SlotKind::Bytes;
  bytes.record_bytes = 16;
  std::string error;
  if (!r.add_form({kLinesForm, {bytes}, ""}, &error)) throw std::logic_error("lines: " + error);
}

void register_lines(Registry& r) {
  const auto module = shaders::lines();
  Implementation i;
  i.kind = kLines;
  i.id = "lines";
  i.group = "lines";
  i.classes = {gpu::DeviceClass::AppleTile, gpu::DeviceClass::VulkanCore};
  i.forms = {kLinesForm, "", {std::vector<std::string>{rows::kForm}}};
  i.exec.modules = {module};
  for (const char* entry : kEntries)
    i.exec.pipelines.push_back(gpu::ComputePipelineDesc{module, entry, entry});
  i.exec.plan = [](std::span<const NodeShape> nodes, const PlanContext&) { return plan(nodes.front()); };
  i.exec.sizes = sizes;
  i.exec.outputs = [](const SizeContext& c) { return std::vector<std::vector<Bytes>>{{lines_of(c.frame).bytes()}}; };
  i.exec.cpu = upload;
  i.exec.record = record;
  std::string error;
  if (!r.add_implementation(std::move(i), &error)) throw std::logic_error("lines: " + error);
  for (const auto cls : {gpu::DeviceClass::AppleTile, gpu::DeviceClass::VulkanCore})
    if (!r.prefer(kLines, cls, {"lines"}, &error)) throw std::logic_error("lines: " + error);
}

}  // namespace palladion::render::view3d
