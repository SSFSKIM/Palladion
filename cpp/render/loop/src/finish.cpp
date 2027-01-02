#include "palladion/render/loop/finish.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <numbers>
#include <span>
#include <stdexcept>
#include <string>

#include "palladion/render/loop/finish_step.h"
#include "palladion/render/loop/fused_pass.h"
#include "palladion/render/loop/outputs.h"
#include "palladion/render/regions/composite.h"
#include "palladion/shaders/pld_loop_finish_shaders.h"

namespace palladion::render::loop {
namespace {

using namespace graph;
using U = std::uint32_t;
namespace spread_push = shaders::push::finish_spread;

struct SourcePush {
  std::uint64_t records;
  U width, height, row0, rows;
  float level, exposure;
  std::uint64_t overlay, overlay_tiles, picture;
};
static_assert(sizeof(SourcePush) == spread_push::gSource::size);
static_assert(offsetof(SourcePush, picture) == spread_push::gSource::offset::picture);
struct alignas(8) GridPush {
  std::uint64_t spread, records;
  U from, to;
  std::uint64_t veil, input, middle, wide, output, near;
};
static_assert(sizeof(GridPush) == spread_push::g::size);
static_assert(offsetof(GridPush, veil) == spread_push::g::offset::veil);
static_assert(offsetof(GridPush, input) == spread_push::g::offset::input);
static_assert(offsetof(GridPush, near) == spread_push::g::offset::near);
static_assert(sizeof(GridPush) == shaders::push::finish_veil::g::size);
struct GrainPush {
  std::uint64_t tile;
  U seed;
  float cells, gain;
  U pad;
};
static_assert(sizeof(GrainPush) == shaders::push::finish_grain::g::size);
struct StorePush {
  std::uint64_t finish;
  U width, height, row0, rows;
  std::uint64_t output;
};
static_assert(sizeof(StorePush) == shaders::push::finish_store::g::size);
// The blocks that fused_pass::record pushes, with a Finish's address in the place of the rows.
static_assert(sizeof(abi::FusedBytes) == shaders::push::finished_bytes::g::size && sizeof(abi::FusedBytes) == shaders::push::finished_squares::g::size);
static_assert(sizeof(abi::FusedPlanes) == shaders::push::finished_planes::g::size);
static_assert(offsetof(abi::FusedBytes, rows) == shaders::push::finished_bytes::g::offset::finish);
static_assert(offsetof(abi::FusedBytes, overlay_tiles) == shaders::push::finished_bytes::g::offset::overlayTiles);
static_assert(offsetof(abi::FusedBytes, cells) == shaders::push::finished_bytes::g::offset::cells);
static_assert(offsetof(abi::FusedPlanes, rows) == shaders::push::finished_planes::g::offset::finish);
static_assert(offsetof(abi::FusedPlanes, cells) == shaders::push::finished_planes::g::offset::cells);
static_assert(offsetof(abi::FusedPlanes, chroma) == shaders::push::finished_planes::g::offset::chroma);

// finish_picture.slang's flags.
enum Flag : U { kLight = 1, kFilm = 2, kSpread = 4, kGrade = 8, kWide = 16, kCorners = 32, kShoulder = 64 };
constexpr U kBoth = kLight | kFilm;

enum Port : U { kPicturePort, kSourcePort, kFixedPort };
enum Param : U { kStages, kSpreads, kGrains, kValues, kSeed, kOutput, kVeils, kLook, kLens };  // the last: the veil's amount, the camera's half height, the corners', and the contrast's colour (16 numbers are all that `values` holds)
enum Value_ : U { kBloom, kLevel, kHalation, kContrast, kPivot, kSaturation, kShadows, kLights = kShadows + 3, kGrain = kLights + 3, kDither, kExposure, kPeak, kValueCount };  // the last: of the output, for the light half, which has no other word of it

constexpr U groups(std::uint64_t n, U size) { return U((n + size - 1) / size); }
void require(bool ok, const std::string& why) {
  if (!ok) throw std::logic_error("the finish: " + why);
}

// ---- What a fragment of it holds: which passes there are follows from the node's shape alone.

struct Shape {
  bool spreads = false, veils = false, grains = false, joined = false, fixed = false, tiled = false;
  // Its own slots, from `first` on. Those it has not stay unused.
  // The veil lies in `veil` where there is a spread too, and else it is the glow.
  U spread = 0, narrow = 0, across = 0, middle = 0, middle_blurred = 0, wide = 0, wide_blurred = 0;
  U veil_block = 0, veil_light = 0, veil_coarse = 0, veil_wide = 0, veil = 0;
  U glow = 0, grain = 0, row = 0, end = 0;
  U passes = 0;  // before the one that finishes
  bool glows() const { return spreads || veils; }
};
Shape shape_of(bool spreads, bool veils, bool grains, U first) {
  Shape s;
  s.spreads = spreads, s.veils = veils, s.grains = grains;
  U at = first;
  if (spreads)
    for (U* slot : {&s.spread, &s.narrow, &s.across, &s.middle, &s.middle_blurred, &s.wide, &s.wide_blurred}) *slot = at++;
  if (veils)
    for (U* slot : {&s.veil_block, &s.veil_light, &s.veil_coarse, &s.veil_wide}) *slot = at++;
  if (s.glows()) s.glow = at++;
  if (veils) s.veil = spreads ? at++ : s.glow;
  if (grains) s.grain = at++;
  s.row = at++;
  s.end = at;
  s.passes = (grains ? 1 : 0) + (spreads ? 5 : veils ? 4 : 0);
  return s;
}
Shape shape_of(const NodeShape& n, U first) {
  Shape s = shape_of(n.param("spreads")->u != 0, n.param("veils")->u != 0, n.param("grains")->u != 0, first);
  s.joined = n.inputs[kPicturePort].at(0).form == kFinishLight;
  const bool own = n.inputs[kSourcePort].at(0).from != InputShape::From::Absent;
  s.joined = s.joined && !own;
  require(!s.glows() || own || (s.joined && !s.veils), "it spreads light, and neither the picture nor a node of its own holds the small picture");
  const auto& fixed = n.inputs[kFixedPort].at(0);
  s.fixed = fixed.from != InputShape::From::Absent;
  s.tiled = fixed.form == regions::kOverlayTiled;
  return s;
}
Shape shape_of(const Node& n, U first) { return shape_of(n.params[kSpreads].u != 0, n.params[kVeils].u != 0, n.params[kGrains].u != 0, first); }

constexpr char kCells[] = "finish.cells", kCoarse[] = "finish.coarse", kVeilCells[] = "finish.veil",  // a veil's coarse cells take in each other
               kVeilPairs[] = "finish.veil.pairs", kGrainTexels[] = "finish.grain";

constexpr Cost::Fs fs(std::uint64_t v) { return Cost::Fs::fs(v); }
// From each pass's time on the L4 at 1920x1080 and 3840x2160 (pld-finish-run, 2026-12-24), a little above. Apple's: six times those,
// not measured yet.
Cost cost(gpu::DeviceClass c, const char* count, std::uint64_t vulkan_ps, U dispatches = 1) {
  const bool apple = c == gpu::DeviceClass::AppleTile;
  Cost out;
  out.fixed = fs(apple ? 6'500'000'000 : 8'000'000'000);
  out.counts = {{count, fs(1'000 * vulkan_ps * (apple ? 6 : 1))}};
  out.dispatches = dispatches;
  return out;
}
// What finishing a texel adds to coding it.
constexpr std::uint64_t kFinishPs = 38;

// The passes before the one that finishes, with their slots, added to `f`.
void add_passes(Fragment& f, const Shape& s, gpu::DeviceClass cls) {
  using enum gpu::Access;
  constexpr U usage = gpu::kTexStorage | gpu::kTexSampled;
  const auto pass = [&](const char* name, Cost price, std::initializer_list<std::pair<SlotRef, gpu::Access>> uses) {
    PassTemplate p;
    p.name = name;
    for (const auto& [slot, access] : uses) p.uses.push_back({slot, access, gpu::kStageCompute});
    p.cost = std::move(price);
    f.passes.push_back(std::move(p));
  };
  const auto own = [](U slot) { return SlotRef::own(slot); };
  const auto pictures = [&](std::initializer_list<const char*> names) {
    for (const char* name : names) f.slots.push_back({name, gpu::SlotKind::Texture, gpu::Memory::Scratch, gpu::Format::RGBA16Float, usage});
  };
  f.cpu = f.cpu || s.glows();
  if (s.spreads) {
    f.slots.push_back({"spread", gpu::SlotKind::Bytes, gpu::Memory::Stream});
    pictures({"narrow", "across", "middle", "middle blurred", "wide", "wide blurred"});
  }
  if (s.veils) {
    f.slots.push_back({"veil", gpu::SlotKind::Bytes, gpu::Memory::Stream});
    pictures({"veil light", "veil coarse", "veil wide"});
  }
  if (s.glows()) pictures({"glow"});
  if (s.veils && s.spreads) pictures({"veil"});
  if (s.grains) {
    f.slots.push_back({"grain"});
    pass("grain", cost(cls, kGrainTexels, 15), {{own(s.grain), Write}});
  }
  f.slots.push_back({"finish", gpu::SlotKind::Bytes, gpu::Memory::Stream});
  if (!s.glows()) return;
  const SlotRef source = s.joined ? SlotRef::input(kPicturePort, 0, 1) : SlotRef::input(kSourcePort);
  // The veil's passes, one dispatch each. Beside a spread each goes along with that one's in its place, so that no more of them
  // wait for each other than without it.
  const auto veil = [&](U k) {
    if (!s.veils) return;
    using Uses = std::vector<std::pair<SlotRef, gpu::Access>>;
    const auto block = own(s.veil_block), light = own(s.veil_light), coarse = own(s.veil_coarse), wide = own(s.veil_wide);
    const auto add = [&](const char* name, const char* count, std::uint64_t ps, const Uses& uses) {
      const Cost alone = cost(cls, count, ps);
      if (s.spreads) {
        ++f.passes.back().cost->dispatches;
        f.passes.back().cost->counts.push_back(alone.counts[0]);
      } else {
        pass(name, alone, {});
      }
      for (const auto& [slot, access] : uses)
        if (!(s.spreads && slot == source)) f.passes.back().uses.push_back({slot, access, gpu::kStageCompute});
    };
    // (The wide widths' time is that of a picture which is all above white; of one lamp it takes a sixteenth.)
    if (k == 0) add("veil splat", kVeilCells, 1'300, {{block, Read}, {source, Read}, {light, Write}});
    if (k == 1) add("veil down", kVeilCells, 250, {{block, Read}, {light, Read}, {coarse, Write}});
    if (k == 2) add("veil wide", kVeilPairs, 95, {{block, Read}, {coarse, Read}, {wide, Write}});
    if (k == 3) add("veil", kVeilCells, 700, {{block, Read}, {light, Read}, {wide, Read}, {own(s.veil), Write}});
  };
  if (!s.spreads) {
    for (U k = 0; k < 4; ++k) veil(k);
    return;
  }
  pass("splat", cost(cls, kCells, 290), {{own(s.spread), Read}, {source, Read}, {own(s.narrow), Write}});
  veil(0);
  pass("part", cost(cls, kCells, 75, 2), {{own(s.spread), Read}, {own(s.narrow), Read}, {own(s.middle), Write}, {own(s.across), Write}});
  veil(1);
  pass("middle", cost(cls, kCoarse, 500, 2), {{own(s.spread), Read}, {own(s.middle), Read}, {own(s.wide), Write}, {own(s.middle_blurred), Write}});
  veil(2);
  pass("wide", cost(cls, kCoarse, 950), {{own(s.spread), Read}, {own(s.wide), Read}, {own(s.wide_blurred), Write}});
  veil(3);
  pass("gather", cost(cls, kCells, 80), {{own(s.spread), Read}, {own(s.across), Read}, {own(s.middle_blurred), Read}, {own(s.wide_blurred), Read}, {own(s.narrow), Read}, {own(s.glow), Write}});
  if (s.veils) f.passes.back().uses.push_back({own(s.veil), Read, gpu::kStageCompute});
}
// What the pass that finishes reads, in the order in which finish_row does.
std::vector<UseTemplate> finishing_uses(const Shape& s, bool picture) {
  std::vector<UseTemplate> uses;
  const auto read = [&](SlotRef slot) { uses.push_back({slot, gpu::Access::Read, gpu::kStageCompute}); };
  if (picture) read(SlotRef::input(kPicturePort, 0, 0));
  read(SlotRef::own(s.row));
  if (s.glows()) read(SlotRef::own(s.glow));
  if (s.grains) read(SlotRef::own(s.grain));
  if (s.fixed) read(SlotRef::input(kFixedPort, 0, regions::OverlayPixels));
  if (s.fixed && s.tiled) read(SlotRef::input(kFixedPort, 0, regions::OverlayTiles));
  return uses;
}

std::array<U, 2> padded(const std::int32_t (&grid)[2]) { return {U(grid[0]) + 2 * abi::kGlowPad, U(grid[1]) + 2 * abi::kGlowPad}; }

void add_sizes(Sizes& z, const Shape& s, U width, U height) {
  z.slots.resize(s.end);
  z.extents.resize(s.end);
  if (s.spreads) {
    const abi::SpreadBlock d = design_spread(width, height, 0, 0);
    z.slots[s.spread] = sizeof d;
    const auto narrow = padded(d.grid[0]), middle = padded(d.grid[1]), wide = padded(d.grid[2]);
    for (U slot : {s.narrow, s.across, s.glow}) z.extents[slot] = narrow;
    for (U slot : {s.middle, s.middle_blurred}) z.extents[slot] = middle;
    for (U slot : {s.wide, s.wide_blurred}) z.extents[slot] = wide;
    const auto cells = [](std::array<U, 2> e) { return std::uint64_t(e[0]) * e[1]; };
    z.counts.push_back({kCells, cells(narrow), std::nullopt});
    z.counts.push_back({kCoarse, cells(middle) + cells(wide), std::nullopt});
  }
  if (s.veils) {
    const abi::VeilBlock d = design_veil(width, height, 1);
    z.slots[s.veil_block] = sizeof d;
    const auto light = padded(d.grid[0]), coarse = padded(d.grid[1]);
    for (U slot : {s.veil_light, s.veil}) z.extents[slot] = light;
    for (U slot : {s.veil_coarse, s.veil_wide}) z.extents[slot] = coarse;
    const std::uint64_t cells = std::uint64_t(coarse[0]) * coarse[1];
    z.counts.push_back({kVeilCells, std::uint64_t(light[0]) * light[1], std::nullopt});
    z.counts.push_back({kVeilPairs, cells * cells, std::nullopt});
  }
  if (s.grains) {
    z.slots[s.grain] = std::uint64_t(abi::kGrainTile) * abi::kGrainTile * 4;
    z.counts.push_back({kGrainTexels, std::uint64_t(abi::kGrainTile) * abi::kGrainTile, std::nullopt});
  }
  z.slots[s.row] = sizeof(abi::FinishRow);
}

// The finish of a form's nodes: a composite may stand before it (composed).
const Node& finish_of(std::span<const Node* const> nodes) { return *nodes[nodes.front()->kind->id == kFinish ? 0 : 1]; }

const float* values(const Node& n) { return n.params[kValues].f.data(); }

// The pipelines before the finishing pass's own.
enum Pipeline : U { kSplat, kDown, kAcross, kBlur, kGather, kGatherVeil, kVeilWidePipe, kVeilPipe, kGrainPipe, kPipelines };
void add_pipelines(Executable& x, const std::string& id) {
  const auto spread = shaders::finish_spread(), veil = shaders::finish_veil(), grain = shaders::finish_grain();
  x.modules.push_back(spread);
  x.modules.push_back(veil);
  x.modules.push_back(grain);
  for (const char* entry : {"csSplat", "csDown", "csBlurAcross", "csBlur", "csGather", "csGatherVeil"}) x.pipelines.push_back(gpu::ComputePipelineDesc{spread, entry, id + "." + entry});
  for (const char* entry : {"csVeilWide", "csVeil"}) x.pipelines.push_back(gpu::ComputePipelineDesc{veil, entry, id + "." + entry});
  x.pipelines.push_back(gpu::ComputePipelineDesc{grain, "csGrain", id + ".csGrain"});
}

// A pass of add_passes, `index` among them; `first`: where kPipelines' lie.
void record_pass(RecordContext& c, const Shape& s, U index, std::size_t first) {
  auto* e = c.open();
  if (!e) return;
  const Node& n = finish_of(c.nodes);
  const auto run = [&](Pipeline p, const auto& push, U x, U y) { e->dispatch(c.pipelines[first + p], &push, sizeof push, x, y); };
  if (s.grains && index == 0) {
    const GrainScale g = design_grain(c.height);
    run(kGrainPipe, GrainPush{e->address(c.uses[0][0]), n.params[kSeed].u, g.cells, g.gain, 0}, abi::kGrainTile / 8, abi::kGrainTile / 8);
    e->end();
    return;
  }
  const U k = index - (s.grains ? 1 : 0);
  const auto handle = [&](U use) { return e->handle(c.uses[use][0]); };
  if (s.veils && k < 4) {
    // Its uses come last. The source, which a spread's splat has too, is that one's then.
    const abi::VeilBlock v = design_veil(c.width, c.height, 1);
    const auto light = padded(v.grid[0]), coarse = padded(v.grid[1]);
    const bool shares = s.spreads && k == 0;
    U use = U(c.uses.size()) - (k == 3 ? 4 : shares ? 2 : 3);
    GridPush p{};
    p.spread = e->address(c.uses[use++][0]);
    if (k == 0) {
      p.records = e->address(c.uses[shares ? 1 : use++][0]) + glow_source_bytes(c.width, c.height);
      p.output = handle(use);
      run(kSplat, p, groups(light[0], 8), groups(light[1], 8));
    } else {
      p.input = handle(use++);
      p.to = 1;
      if (k == 3) p.wide = handle(use++);
      p.output = handle(use);
      const auto size = k == 3 ? light : coarse;
      run(k == 1 ? kDown : k == 2 ? kVeilWidePipe : kVeilPipe, p, groups(size[0], 8), groups(size[1], 8));
    }
    if (!s.spreads) return e->end();
  }
  const abi::SpreadBlock d = design_spread(c.width, c.height, 0, 0);
  const auto narrow = padded(d.grid[0]), middle = padded(d.grid[1]), wide = padded(d.grid[2]);
  GridPush p{};
  p.spread = e->address(c.uses[0][0]);
  switch (k) {
    case 0:
      p.records = e->address(c.uses[1][0]);
      p.output = handle(2);
      run(kSplat, p, groups(narrow[0], 8), groups(narrow[1], 8));
      break;
    case 1:
      p.input = handle(1);
      p.to = 1;
      p.output = handle(2);
      run(kDown, p, groups(middle[0], 8), groups(middle[1], 8));
      p.output = handle(3);
      run(kAcross, p, groups(narrow[0], 16), groups(narrow[1], 4));
      break;
    case 2:
      p.input = handle(1);
      p.from = 1, p.to = 2;
      p.output = handle(2);
      run(kDown, p, groups(wide[0], 8), groups(wide[1], 8));
      p.output = handle(3);
      run(kBlur, p, groups(middle[0], 8), groups(middle[1], 8));
      break;
    case 3:
      p.input = handle(1);
      p.from = 2;
      p.output = handle(2);
      run(kBlur, p, groups(wide[0], 8), groups(wide[1], 8));
      break;
    default:
      p.input = handle(1), p.middle = handle(2), p.wide = handle(3);
      p.near = handle(4);
      p.output = handle(5);
      if (s.veils) p.veil = handle(6), p.from = design_veil(c.width, c.height, 1).cell / d.cell;
      run(s.veils ? kGatherVeil : kGather, p, groups(narrow[0], 8), groups(narrow[1], 8));
  }
  e->end();
}

// What a finishing pass's row has of the node alone, without the picture, the glow, the grain and what is fixed to the frame.
void own_numbers(const Node& n, U width, U height, abi::FinishRow& r) {
  const float* v = values(n);
  r.width = width;
  r.seed = n.params[kSeed].u;
  r.flags = n.params[kStages].u;
  r.bloom = v[kBloom], r.level = v[kLevel];
  r.contrast = v[kContrast], r.pivot = v[kPivot], r.saturation = v[kSaturation], r.contrast_color = n.params[kLens].f[3];
  std::copy_n(v + kShadows, 3, r.shadows);
  r.shadows[3] = v[kExposure];
  std::copy_n(v + kLights, 3, r.lights);
  r.lights[3] = v[kHalation];
  Finish grade;
  grade.contrast = r.contrast, grade.saturation = r.saturation;
  std::copy_n(r.shadows, 3, grade.shadows.begin());
  std::copy_n(r.lights, 3, grade.lights.begin());
  if (grade.grades()) r.flags |= kGrade;
  if (r.vignette = n.params[kLens].f[2]; r.vignette > 0) r.flags |= kCorners;
  r.middle[0] = .5f * float(width), r.middle[1] = .5f * float(height);
  r.corners[0] = 1 / (r.middle[0] * r.middle[0]), r.corners[1] = 1 / (r.middle[1] * r.middle[1]);
  r.grain_amount = 0.8f * v[kGrain];
  r.dither = v[kDither];
  r.peak = 1;
  const auto output = ir::OutputTransform(n.params[kOutput].u);
  if (output != ir::OutputTransform::Srgb) {
    // The bend is in the output's own primaries (output_codes.slang, outputLight).
    const auto block = output_block(output);
    r.flags |= kWide;
    r.peak = block[9];
    double m[3][3];
    for (int i = 0; i < 9; ++i) m[i / 3][i % 3] = r.to_output[i / 3][i % 3] = block[std::size_t(i)];
    const auto minor = [&](int i, int j) {
      const int a = (i + 1) % 3, b = (i + 2) % 3, p = (j + 1) % 3, q = (j + 2) % 3;
      return m[a][p] * m[b][q] - m[a][q] * m[b][p];
    };
    const double whole = m[0][0] * minor(0, 0) + m[0][1] * minor(0, 1) + m[0][2] * minor(0, 2);
    for (int i = 0; i < 3; ++i)
      for (int j = 0; j < 3; ++j) r.from_output[i][j] = float(minor(j, i) / whole);
  }
  const auto code = [](double light) { return light <= 0.0031308 ? 12.92 * light : 1.055 * std::pow(light, 1 / 2.4) - 0.055; };
  r.top = float(code(v[kPeak]));
  if (r.contrast > 1) {
    const double q = std::clamp(code(r.pivot) / code(v[kPeak]), 1e-4, .999);
    r.pivot = float(std::pow(q / (1 - q), double(r.contrast) - 1));
  }
}

// Writes the finishing pass's row and returns its address. finishing_uses, without the picture, are the pass's from `rest` to `end`.
// The picture is its first use, but where the kernel composes it: `rows`, of the output's conversion, are then in the row too.
std::uint64_t finish_row(RecordContext& c, gpu::PassEncoder& e, const Shape& s, U rest, std::size_t end, const abi::FusedRows* rows = nullptr) {
  const Node& n = finish_of(c.nodes);
  abi::FinishRow r{};
  const TableRow to = c.table(e);
  if (to.bytes.empty()) return 0;
  U use = rest + 1;  // past the row itself
  static_assert(sizeof *rows == sizeof r.video_rows);
  if (rows) std::memcpy(r.video_rows, rows, sizeof *rows);
  else r.picture = e.handle(c.uses[0][0]);
  own_numbers(n, c.width, c.height, r);
  if (s.glows()) {
    // The glow's grid: a veil's own, where there is no more.
    U cell = 0;
    std::array<U, 2> grid;
    if (s.spreads) {
      const abi::SpreadBlock d = design_spread(c.width, c.height, 0, 0);
      cell = d.cell, grid = padded(d.grid[0]);
    } else {
      const abi::VeilBlock d = design_veil(c.width, c.height, 1);
      cell = d.cell, grid = padded(d.grid[0]);
    }
    r.glow = e.handle(c.uses[use++][0]);
    r.smooth = c.device.samplerHandle({});
    r.glow_texel[0] = 1.f / float(grid[0]), r.glow_texel[1] = 1.f / float(grid[1]);
    r.glow_shift = U(std::countr_zero(cell));
    const auto& read = design_glow_read(cell);
    std::memcpy(r.glow_read, read.data(), sizeof r.glow_read);
    r.glow_read_at = to.address + offsetof(abi::FinishRow, glow_read);
    r.flags |= kSpread;
  }
  if (s.grains) r.grain = e.address(c.uses[use++][0]);
  if (use < end) r.overlay = e.address(c.uses[use++][0]);
  if (use < end) r.overlay_tiles = e.address(c.uses[use++][0]);
  if (const U look = n.params[kLook].u; s.glows() && look) {
    r.flags |= kShoulder;
    r.shows = values(n)[kPeak];
    std::memcpy(r.shoulder_at, design_shoulder(look, r.shows).data(), sizeof r.shoulder_at);
    r.shoulder = to.address + offsetof(abi::FinishRow, shoulder_at);
  }
  std::memcpy(to.bytes.data(), &r, sizeof r);
  return to.address;
}

void upload(const CpuContext& c, const Shape& s) {
  const Node& n = finish_of(c.nodes);
  const float* v = values(n);
  if (s.spreads) {
    const abi::SpreadBlock d = design_spread(c.width, c.height, v[kBloom], v[kHalation]);
    std::memcpy(c.stream[s.spread].data(), &d, sizeof d);
  }
  if (s.veils) {
    const auto& veil = n.params[kLens].f;
    abi::VeilBlock d = design_veil(c.width, c.height, veil[1]);
    d.amount = veil[0], d.look = n.params[kLook].u;
    std::memcpy(c.stream[s.veil_block].data(), &d, sizeof d);
  }
}

// ---- The finish as a picture of its own

Implementation stored() {
  Implementation i;
  i.kind = kFinish;
  i.id = "loop.finish";
  i.classes = {gpu::DeviceClass::AppleTile, gpu::DeviceClass::VulkanCore};
  std::vector<std::string> pictures = regions::picture_forms();
  pictures.push_back(kFinishLight);
  i.forms = {regions::kPackagePicture, "", {pictures, {kGlowSource}, {regions::kOverlay, regions::kOverlayTiled}}};
  add_pipelines(i.exec, i.id);
  const auto module = shaders::finish_store();
  i.exec.modules.push_back(module);
  i.exec.pipelines.push_back(gpu::ComputePipelineDesc{module, "csFinish", i.id});
  i.exec.plan = [](std::span<const NodeShape> nodes, const PlanContext& pc) {
    Fragment f;
    const Shape s = shape_of(nodes[0], 0);
    add_passes(f, s, pc.device_class);
    PassTemplate p;
    p.name = "finish";
    p.uses = finishing_uses(s, true);
    p.uses.push_back({SlotRef::output(), gpu::Access::Write, gpu::kStageCompute});
    p.table = s.row;
    p.cost = cost(pc.device_class, "texels", kFinishPs + 40);
    p.cut = CutAxis{"rows", 8, std::nullopt};
    f.passes.push_back(std::move(p));
    return f;
  };
  i.exec.sizes = [](const SizeContext& c) {
    Sizes z;
    add_sizes(z, shape_of(*c.nodes[0], 0), c.width, c.height);
    z.counts.push_back({"rows", c.height, 1});
    return z;
  };
  i.exec.cpu = [](const CpuContext& c) { upload(c, shape_of(*c.nodes[0], 0)); };
  i.exec.record = [](RecordContext& c) {
    const Shape s = shape_of(*c.nodes[0], 0);
    if (c.template_index < s.passes) return record_pass(c, s, c.template_index, 0);
    auto* e = c.open();
    if (!e) return;
    const StorePush p{finish_row(c, *e, s, 1, c.uses.size() - 1), c.width, c.height, U(c.chunk.begin), U(c.chunk.end - c.chunk.begin),
                      e->handle(c.uses.back()[0])};
    e->dispatch(c.pipelines[kPipelines], &p, sizeof p, groups(c.width, 8), groups(p.rows, 8));
    e->end();
  };
  return i;
}

// ---- The finish and an output kind in one: the kind's own passes over a picture that they finish

FusedForm fused(const Implementation& output) {
  FusedForm f;
  f.id = "loop.finished." + output.id;
  f.chain = {{kFinish, "loop.finish", 0, 0}, {output.kind, output.group_id(), 0, 0}};
  f.classes = output.classes;
  f.exec = output.exec;
  f.exec.outputs = {};
  const std::size_t pipelines = f.exec.pipelines.size();
  add_pipelines(f.exec, f.id);
  // The kind's own slots come first, as its functions know them, and its pass last.
  const Fragment kind = output.exec.plan({}, PlanContext{});
  if (kind.passes.size() != 1) throw std::logic_error("the finish: an output kind of several passes");
  const U first = U(kind.slots.size());
  f.exec.plan = [plan = output.exec.plan, first](std::span<const NodeShape> nodes, const PlanContext& pc) {
    Fragment f = plan(nodes.subspan(1), pc);
    PassTemplate p = std::move(f.passes.at(0));
    f.passes.clear();
    const Shape s = shape_of(nodes[0], first);
    for (UseTemplate& u : p.uses) {
      if (u.slot.space == SlotRef::Space::Input) u.slot = SlotRef::input(kPicturePort, 0, 0);
      if (u.slot.space == SlotRef::Space::Output) u.slot.link = 1;
    }
    for (UseTemplate& u : finishing_uses(s, false)) p.uses.push_back(std::move(u));
    p.table = s.row;
    p.name += ".finished";
    for (Cost::CountPrice& c : p.cost->counts) c.price = fs(c.price.value() + 1'000 * kFinishPs * (pc.device_class == gpu::DeviceClass::AppleTile ? 6 : 1));
    add_passes(f, s, pc.device_class);
    f.passes.push_back(std::move(p));
    return f;
  };
  f.exec.sizes = [sizes = output.exec.sizes, first](const SizeContext& c) {
    Sizes z = sizes(c);
    if (z.error.empty()) add_sizes(z, shape_of(*c.nodes[0], first), c.width, c.height);
    return z;
  };
  f.exec.cpu = [cpu = output.exec.cpu, first](const CpuContext& c) {
    if (cpu) cpu(c);
    upload(c, shape_of(*c.nodes[0], first));
  };
  f.exec.record = [record = output.exec.record, pipelines, first](RecordContext& c) {
    const Shape s = shape_of(*c.nodes[0], first);
    if (c.template_index < s.passes) return record_pass(c, s, c.template_index, pipelines);
    record(c);
  };
  return f;
}

// In the place of the picture's handle in an output kind's pushed block: the row's address.
std::uint64_t picture_word(RecordContext& c, gpu::PassEncoder& e) {
  U row = 0;  // past the kind's own uses, the finish's begin with it
  while (!(c.tmpl.uses.at(row).slot == SlotRef::own(*c.tmpl.table))) ++row;
  return finish_row(c, e, shape_of(*c.nodes[0], 0), row, c.uses.size());
}

// ---- The composite of one step, the finish and an output kind in one: fused_outputs.h's form with the finish between its links

FusedForm composed(FusedOutput o) {
  namespace pass = fused_pass;
  namespace step = regions::composite_step;
  const FusedForm two = fused_output(o);
  FusedForm f;
  f.id = "loop.finished." + two.id;
  f.chain = {two.chain[0], {kFinish, "loop.finish", 0, 0}, two.chain[1]};
  f.classes = two.classes;
  const auto module = planar(o) ? shaders::finished_planes() : shaders::finished_bytes(), squares = shaders::finished_squares();
  f.exec.modules = {module};
  for (gpu::ComputePipelineDesc p : pass::pipelines(o, module, f.id)) f.exec.pipelines.push_back(std::move(p));
  if (linear(o)) {  // over a stored view in squares, right behind those, as fused_output has it
    f.exec.modules.push_back(squares);
    f.exec.pipelines.push_back(gpu::ComputePipelineDesc{squares, bits_of(o) == 10 ? "csSquareBlocks10" : "csSquareBlocks", f.id + ".stored"});
  }
  const std::size_t pipelines = f.exec.pipelines.size();
  add_pipelines(f.exec, f.id);
  const bool cells = linear(o) || planar(o);
  const U first = cells ? 2 : 1, own = planar(o) ? 3 : linear(o) ? 2 : 1;  // the finish's first slot; the output's uses, last
  const auto from = [o](const auto& composite) { return linear(o) && composite.inputs[0].at(0).from != decltype(composite.inputs[0].at(0).from)::Absent ? pass::Backdrop::Stored : pass::Backdrop::Read; };
  f.exec.plan = [=](std::span<const NodeShape> nodes, const PlanContext& pc) {
    Fragment f;
    f.cpu = true;
    f.slots = {step::tables()};
    f.passes.push_back(pass::pass(o, pc.device_class, step::uses(0, nodes[0]), 2, from(nodes[0])));
    pass::tell_rows(o, f, from(nodes[0]));
    PassTemplate p = std::move(f.passes.back());
    f.passes.clear();
    const Shape s = shape_of(nodes[1], first);
    require(f.slots.size() == first && !s.joined, "a composed picture has another slot, or a small picture of its own");
    const auto rest = finishing_uses(s, false);
    Fragment before;
    add_passes(before, s, pc.device_class);
    f.slots.insert(f.slots.end(), before.slots.begin(), before.slots.end());
    f.passes = std::move(before.passes);
    p.uses.insert(p.uses.end() - own, rest.begin(), rest.end());
    p.table = s.row;
    p.name += ".finished";
    for (Cost::CountPrice& c : p.cost->counts) c.price = fs(c.price.value() + 1'000 * kFinishPs * (pc.device_class == gpu::DeviceClass::AppleTile ? 6 : 1));
    // The finish's inputs are the second link's.
    const std::size_t composites = step::uses(0, nodes[0]).size();
    const auto ours = [](auto begin, auto end) { for (; begin != end; ++begin) if (begin->slot.space == SlotRef::Space::Input) begin->slot.link = 1; };
    for (PassTemplate& q : f.passes) ours(q.uses.begin(), q.uses.end());
    ours(p.uses.begin() + std::ptrdiff_t(composites), p.uses.end());
    f.passes.push_back(std::move(p));
    return f;
  };
  // A view's own pass makes the picture then, which takes the composite (view3d/plain.h).
  f.exec.fits = [](const FitContext& c) {
    const auto& views = c.nodes[0]->inputs[0];
    return !static_cast<const regions::CompositeFrame*>(c.frame)->plain() || views.empty() || views[0].from == Input::From::Absent || c.within("a picture that its view's pass makes", 1, 0);
  };
  f.exec.sizes = [=](const SizeContext& c) {
    Sizes z = step::sizes(c);
    if (z.error.empty()) z.error = pass::refusal(o, c, true);
    if (!z.error.empty()) return z;
    z.counts = pass::counts(o, c.frame, c.width, c.height);
    if (cells) z.slots.push_back(row_cells_bytes(*pass::cells(o, from(*c.nodes[0])), c.width, c.height));
    add_sizes(z, shape_of(*c.nodes[1], first), c.width, c.height);
    return z;
  };
  f.exec.cpu = [=](const CpuContext& c) {
    pass::upload(o, c, 0);
    upload(c, shape_of(*c.nodes[1], first));
  };
  f.exec.record = [=](RecordContext& c) {
    const Shape s = shape_of(*c.nodes[1], first);
    if (c.template_index < s.passes) return record_pass(c, s, c.template_index, pipelines);
    pass::record(o, c, 0, step::inputs, from(*c.nodes[0]), [&](RecordContext& c, gpu::PassEncoder& e, const abi::FusedRows& rows) {
      U row = 0;
      while (!(c.tmpl.uses.at(row).slot == SlotRef::own(*c.tmpl.table))) ++row;
      return finish_row(c, e, s, row, c.uses.size() - own, &rows);
    });
  };
  if (cells) f.exec.judge = judge_row_cells;
  return f;
}

// ---- The small picture

Implementation source() {
  Implementation i;
  i.kind = kFinishSource;
  i.id = "loop.finish.source";
  i.classes = {gpu::DeviceClass::AppleTile, gpu::DeviceClass::VulkanCore};
  i.forms = {kGlowSource, "", {regions::picture_forms(), {regions::kOverlay, regions::kOverlayTiled}}};
  const auto module = shaders::finish_spread();
  i.exec.modules = {module};
  i.exec.pipelines = {gpu::ComputePipelineDesc{module, "csGlowSource", i.id}, gpu::ComputePipelineDesc{module, "csGlowSourceVeil", i.id + ".veil"}};
  i.exec.plan = [](std::span<const NodeShape> nodes, const PlanContext& pc) {
    Fragment f;
    PassTemplate p;
    p.name = "glow source";
    p.uses = {{SlotRef::input(0), gpu::Access::Read, gpu::kStageCompute}, {SlotRef::output(), gpu::Access::Write, gpu::kStageCompute}};
    if (const auto& over = nodes[0].inputs.at(1).at(0); over.from != InputShape::From::Absent) {
      p.uses.push_back({SlotRef::input(1, 0, regions::OverlayPixels), gpu::Access::Read, gpu::kStageCompute});
      if (over.form == regions::kOverlayTiled) p.uses.push_back({SlotRef::input(1, 0, regions::OverlayTiles), gpu::Access::Read, gpu::kStageCompute});
    }
    p.cost = cost(pc.device_class, "finish.texels", 38);
    p.cut = CutAxis{"finish.rows", 4, std::nullopt};
    f.passes = {std::move(p)};
    return f;
  };
  i.exec.outputs = [](const SizeContext& c) -> std::vector<std::vector<std::uint64_t>> { return {{glow_source_bytes(c.width, c.height, c.nodes[0]->params[2].u != 0)}, {}}; };
  i.exec.sizes = [](const SizeContext& c) {
    Sizes z;
    z.counts = {{"finish.rows", groups(c.height, 4), 1}, {"finish.texels", std::uint64_t(c.width) * c.height, std::uint64_t(c.width) * 4}};
    return z;
  };
  i.exec.record = [](RecordContext& c) {
    auto* e = c.open();
    if (!e) return;
    const SourcePush p{e->address(c.uses[1][0]), c.width, c.height, U(c.chunk.begin), U(c.chunk.end - c.chunk.begin), c.nodes[0]->params[0].f[0], c.nodes[0]->params[1].f[0],
                       c.uses.size() > 2 ? e->address(c.uses[2][0]) : 0, c.uses.size() > 3 ? e->address(c.uses[3][0]) : 0, e->handle(c.uses[0][0])};
    e->dispatch(c.pipelines[c.nodes[0]->params[2].u ? 1 : 0], &p, sizeof p, groups(groups(c.width, 4), 16), groups(p.rows, 4));
    e->end();
  };
  return i;
}

}  // namespace

namespace finish_step {
bool own_light(const Node& n) { return !n.params[kSpreads].u && !n.params[kVeils].u && !n.params[kGrains].u; }
std::vector<UseTemplate> fixed_uses(const NodeShape& n, U link, U stages) {
  const Shape s = shape_of(n, 0);
  std::vector<UseTemplate> uses;
  if (s.fixed) uses.push_back({SlotRef::input(kFixedPort, 0, regions::OverlayPixels, graph::Port::Main, link), gpu::Access::Read, stages});
  if (s.fixed && s.tiled) uses.push_back({SlotRef::input(kFixedPort, 0, regions::OverlayTiles, graph::Port::Main, link), gpu::Access::Read, stages});
  return uses;
}
std::uint64_t row_bytes() { return sizeof(abi::FinishRow); }
void put_row(const Node& n, U width, U height, std::span<std::byte> to) {
  abi::FinishRow r{};
  own_numbers(n, width, height, r);
  r.dither = 0;
  const abi::FusedRows rows = abi::fused_rows();
  std::memcpy(r.video_rows, &rows, sizeof rows);
  std::memcpy(to.data(), &r, sizeof r);
}
float dither_of(const Node& n) { return values(n)[kDither]; }
}  // namespace finish_step

std::uint64_t glow_source_bytes(U width, U height, bool veils) { return (veils ? 24ull : 12ull) * groups(width, 4) * groups(height, 4); }

std::uint64_t finish_seed(std::int64_t time, std::uint64_t seed) {
  std::uint64_t x = std::uint64_t(time) * 0x9E3779B97F4A7C15ull ^ (seed + 0x632BE59BD9B4E019ull);
  for (int i = 0; i < 2; ++i) x = (x ^ x >> 32) * 0xD6E8FEB86659FD93ull;
  return x ^ x >> 32;
}

void register_finish(Registry& r, const std::function<bool(FusedForm&)>& fit) {
  std::string error;
  regions::add_package_picture(r);
  Component light, records;
  light.name = "light", light.format = gpu::Format::RGBA16Float, light.usage = gpu::kTexStorage | gpu::kTexSampled | gpu::kTexCopySrc;
  records.name = "glow source", records.kind = gpu::SlotKind::Bytes, records.record_bytes = 12;
  require(r.add_form({kFinishLight, {light, records}, ""}, &error), error);
  require(r.add_form({kGlowSource, {records}, ""}, &error), error);

  const ProductType table{Domain::Data, Structure::Records, Coverage::None, {}};
  Raster frame;
  frame.grid = Grid::frame();
  const ProductType picture{Domain::DisplayLinear, Structure::PerPixel, Coverage::None, frame};
  const auto port = [](const char* name, Domain d, Structure s, Coverage c, bool optional) {
    PortDecl p;
    p.name = name, p.domain = d, p.structure = s, p.coverage = c, p.optional = optional;
    return p;
  };
  const auto param = [](const char* name, ParamType t, bool shape = false, std::uint8_t count = 1) {
    ParamDecl p;
    p.name = name, p.type = t, p.shape = shape, p.count = count;
    return p;
  };
  NodeKind small;
  small.id = kFinishSource;
  small.stage = Stage::Data;
  small.conversion = Conversion::RenderToTexture;
  small.inputs = {port("picture", Domain::DisplayLinear, Structure::PerPixel, Coverage::None, false), port("overlay", Domain::SrgbEncoded, Structure::PerPixel, Coverage::Overlay, true)};
  small.params = {param("level", ParamType::F32), param("exposure", ParamType::F32), param("veils", ParamType::Bool, true)};
  small.output = fixed(table);
  require(r.add_kind(std::move(small), &error), error);
  NodeKind k;
  k.id = kFinish;
  k.stage = Stage::Frame;
  k.conversion = Conversion::Finish;
  k.inputs = {port("picture", Domain::DisplayLinear, Structure::PerPixel, Coverage::None, false),
              port("glow source", Domain::Data, Structure::Records, Coverage::None, true),
              port("fixed", Domain::SrgbEncoded, Structure::PerPixel, Coverage::Overlay, true)};
  k.params = {param("stages", ParamType::U32), param("spreads", ParamType::Bool, true), param("grains", ParamType::Bool, true),
              param("values", ParamType::F32, false, kValueCount), param("seed", ParamType::U32), param("output", ParamType::U32),
              param("veils", ParamType::Bool, true), param("look", ParamType::U32), param("lens", ParamType::F32, false, 4)};
  k.output = fixed(picture);
  k.reach = [](std::span<const Value> v) { return v[kSpreads].u || v[kVeils].u ? 16384u : 0u; };  // it follows from the frame's height, which no parameter holds
  k.entity = EntityRule::Keep;
  require(r.add_kind(std::move(k), &error), error);

  require(r.add_implementation(source(), &error), error);
  require(r.add_implementation(stored(), &error), error);
  for (const gpu::DeviceClass c : {gpu::DeviceClass::AppleTile, gpu::DeviceClass::VulkanCore}) {
    require(r.prefer(kFinishSource, c, {"loop.finish.source"}, &error), error);
    require(r.prefer(kFinish, c, {"loop.finish"}, &error), error);
  }
  for (const Implementation& output : output_implementations_over(shaders::finish_outputs(), picture_word)) {
    FusedForm form = fused(output);
    if (!fit || fit(form)) require(r.add_fused(std::move(form), &error), error);
  }
  // The outputs beside sRGB compose a pixel more than once where their chroma sits at the top left: they keep the two passes.
  if (r.implementation("engine.composite", "motion.composite"))
    for (const FusedOutput o : kFusedOutputs)
      if (FusedForm form = composed(o); !wide(o) && (!fit || fit(form))) require(r.add_fused(std::move(form), &error), error);
}

NodeRef add_finish_source(GraphBuilder& b, NodeRef light, const Finish& f, Input overlay) {
  return b.add(kFinishSource, {Value::f32(f.bloom_from), Value::f32(f.exposure), Value::boolean(f.veils())}, {{Input::of(light)}, {overlay}});
}

NodeRef add_finish(GraphBuilder& b, NodeRef light, std::optional<NodeRef> source, std::optional<NodeRef> fixed, const Finish& f, const FinishFrame& frame,
                   const std::function<NodeRef(NodeRef)>& effects) {
  if (f.none() && !fixed && !frame.above_white) return effects ? effects(light) : light;
  const auto node = [&](NodeRef over, U stages) {
    const bool first = stages & kLight, last = stages & kFilm, spreads = first && f.spreads(), veils = first && f.veils(), grains = last && f.grain > 0;
    std::array<float, kValueCount> v{};
    v[kExposure] = v[kContrast] = v[kSaturation] = v[kPeak] = 1, v[kPivot] = Finish{}.pivot;
    if (first) {
      v[kExposure] = f.exposure;
      v[kBloom] = f.bloom, v[kLevel] = f.bloom_from, v[kHalation] = f.halation;
      v[kContrast] = f.contrast, v[kPivot] = f.pivot, v[kSaturation] = f.saturation;
      if ((f.contrast > 1 || ((spreads || veils) && frame.look)) && frame.output != ir::OutputTransform::Srgb) v[kPeak] = output_block(frame.output)[9];
      std::ranges::copy(f.shadows, v.begin() + kShadows);
      std::ranges::copy(f.lights, v.begin() + kLights);
    }
    // Just under the step it breaks up: a colour of the output's own codes then keeps its code.
    if (last && !f.none()) v[kGrain] = f.grain, v[kDither] = 0.9f / float((1u << frame.bits) - 1);
    return b.add(kFinish,
                 {Value::u32(stages), Value::boolean(spreads), Value::boolean(grains), Value::f32s(v), Value::u32(grains ? U(frame.grain_seed ^ frame.grain_seed >> 32) : 0),
                  Value::u32(last ? U(frame.output) : 0), Value::boolean(veils), Value::u32(veils || spreads ? frame.look : 0),
                  Value::f32s(std::array{veils ? f.glare : 0.f, veils ? frame.half_height : 0.f, first ? f.vignette : 0.f, first ? f.contrast_color : 1.f})},
                 {{Input::of(over)}, {(spreads || veils) && source ? Input::of(*source) : Input::absent()}, {last && fixed ? Input::of(*fixed) : Input::absent()}});
  };
  if (!effects) return node(light, kBoth);
  const bool first = f.exposure != 1 || f.spreads() || f.veils() || f.grades();
  const NodeRef shown = effects(first ? node(light, kLight) : light);
  return node(shown, kFilm);
}

// ---- The spread's design

namespace {

double spline3(double x) {
  x = std::abs(x);
  return x < 1 ? 2.0 / 3 - x * x + x * x * x / 2 : x < 2 ? (2 - x) * (2 - x) * (2 - x) / 6 : 0;
}

// A kernel of variance `v`, in cells squared: 1 2 1 as often as it goes in, which leaves nothing at the grid's own frequency, and
// the rest by one more of three; a Gaussian where v is large enough that nothing of it is there either. Below 0 it sharpens a
// little, for a picture too small for its cells.
void kernel(double v, abi::SpreadKernel& to, int channel) {
  std::vector<double> half{1};  // from the middle out
  if (v > 2.5) {
    const int reach = std::min(int(std::ceil(3.5 * std::sqrt(v))), int(abi::kSpreadReach));
    double sum = 1;
    for (int i = 1; i <= reach; ++i) half.push_back(std::exp(-i * i / (2 * v))), sum += 2 * half.back();
    for (double& h : half) h /= sum;
  } else {
    const int times = std::max(int(2 * v), 0);
    for (int k = 0; k <= times; ++k) {
      const double side = k < times ? 0.25 : std::max(v - times * 0.5, -0.3) / 2;
      const auto at = [&](std::size_t i) { return i < half.size() ? half[i] : 0.0; };
      std::vector<double> next(half.size() + 1);
      for (std::size_t i = 0; i < next.size(); ++i) next[i] = (1 - 2 * side) * at(i) + side * (at(i + 1) + at(i ? i - 1 : 1));
      half = std::move(next);
    }
  }
  to.reach = std::max(to.reach, U(half.size() - 1));
  for (std::size_t i = 0; i < half.size(); ++i) to.at[i][channel] = float(half[i]);
}

}  // namespace

abi::SpreadBlock design_spread(U width, U height, float bloom, float halation) {
  abi::SpreadBlock d{};
  const double tall = height / 1080.0;
  d.extent[0] = width, d.extent[1] = height;
  d.cells[0] = groups(width, 4), d.cells[1] = groups(height, 4);
  d.bloom = bloom, d.halation = halation;
  // The narrowest width takes a cell and an eighth to two and a quarter.
  d.cell = 2;
  for (double at = 0.9; tall >= at && d.cell < 16; at *= 2) d.cell *= 2;
  for (int i = 0; i < 2; ++i) {
    d.grid[0][i] = std::int32_t(groups(d.extent[i], d.cell));
    d.grid[1][i] = std::int32_t(groups(U(d.grid[0][i]), 4));
    d.grid[2][i] = std::int32_t(groups(U(d.grid[1][i]), 4));
  }
  // Variances in cells of the narrow grid: the splat's spline, each step down, and the splines that read a grid back.
  const double unit = tall * tall / (double(d.cell) * d.cell), splat = (d.cell == 2 ? 4 : 1) * 5.0 / 12, read = kGlowReadVariance;
  const double middle = splat + 3.75, wide = middle + 60;
  const auto left = [&](double w, double have, double cell) { return (w * w * unit - have - read) / (cell * cell); };
  kernel(left(kBloomWidths[0].width, splat, 1), d.narrow, 0);
  kernel(left(kHalationWidths[0].width, splat, 1), d.narrow, 1);
  kernel(left(kBloomWidths[1].width, middle + 16 * read, 4), d.middle, 0);
  kernel(left(kHalationWidths[1].width, middle + 16 * read, 4), d.middle, 1);
  kernel(left(kBloomWidths[2].width, wide + 256 * read, 16), d.wide, 0);
  d.wide.at[0][1] = 1;
  const double all[5] = {kBloomWidths[0].width, kBloomWidths[1].width, kBloomWidths[2].width, kHalationWidths[0].width, kHalationWidths[1].width};
  // In a small picture a width may be finer than what the steps add by themselves, and what lies past the edge is measured by the width that there is.
  const double narrowest = splat - 0.3, middling = middle + 16 * read - 16 * 0.3, widest = wide + 256 * read - 256 * 0.3;
  const double least[5] = {narrowest, middling, widest, narrowest, middling};
  for (int i = 0; i < 5; ++i) d.across[i][0] = float(1 / std::sqrt(2 * std::max(all[i] * all[i] * unit - read, least[i])));
  return d;
}

namespace {
// What a look makes of a grey (shaders/common/palladion/looks.slang), whose peak is `peak`: of `film` and `soft` AgX's curve, of `vivid`
// Khronos's shoulder.
double grey_shown(U look, double x, double peak) {
  if (look == 2) {
    const double start = 0.8 - 0.04, d = peak - start, c = x - (x < 0.08 ? x - 6.25 * x * x : 0.04);
    return c < start ? c : peak - d * d / (c + d - start);
  }
  const bool film = look == 1;
  const double low = film ? -12.969008 : -12.47393, l = std::log2(std::max(x, 1e-10));
  if (peak > 1 && x > 0.18) {
    const bool pq = peak < 50;
    const double slope = film ? (pq ? 0.880816295 : 0.844213988) : (pq ? 0.828911104 : 0.794465718), z = std::exp2(slope * (l + 2.4739312));
    return peak * z / (z + (pq ? 21.92832 : 464.444896));
  }
  const double t = std::clamp((l - low) / 16.499999, 0., 1.);
  double y = 0;
  for (const double c : {-17.86, 78.01, -126.7, 92.06, -28.72, 4.361, -0.1718, 0.002857}) y = y * t + c;
  return std::pow(std::max(y, 0.), film ? 1.2 * 2.2 : 2.2);
}
}  // namespace

const std::array<std::array<float, abi::kShoulder>, 2>& design_shoulder(U look, float peak) {
  using Table = std::array<std::array<float, abi::kShoulder>, 2>;
  constexpr double kBright = 100;
  const auto make = [](U look, double peak) {
    Table t{};
    // The light of which a grey is `v` there.
    const auto light = [&](double v, double at) {
      double from = -20, to = 20;
      for (int i = 0; i < 60; ++i) (grey_shown(look, std::exp2((from + to) / 2), at) < v ? from : to) = (from + to) / 2;
      return std::exp2(to);
    };
    for (U i = 0; i < abi::kShoulder; ++i) {
      const double v = 1 - double(i) / (abi::kShoulder - 1);
      t[0][i] = float(grey_shown(look, light(peak * (1 - v * v), peak), kBright));
      t[1][i] = float(grey_shown(look, light(std::exp2(-4 + 11.0 * i / (abi::kShoulder - 1)), kBright), peak));
    }
    return t;
  };
  static const std::array<std::array<Table, 2>, 3> all{{{make(1, 1), make(1, 1000.0 / 203)}, {make(2, 1), make(2, 1000.0 / 203)}, {make(3, 1), make(3, 1000.0 / 203)}}};
  return all.at(std::clamp(look, 1u, 3u) - 1)[peak > 1];
}

abi::VeilBlock design_veil(U width, U height, float half_height) {
  abi::VeilBlock d{};
  const abi::SpreadBlock spread = design_spread(width, height, 0, 0);
  std::ranges::copy(spread.extent, d.extent), std::ranges::copy(spread.cells, d.cells);
  d.cell = std::min(2 * spread.cell, 16u);
  for (int i = 0; i < 2; ++i) {
    d.grid[0][i] = std::int32_t(groups(d.extent[i], d.cell));
    d.grid[1][i] = std::int32_t(groups(U(d.grid[0][i]), 4));
  }
  const double pixel = 2.0 * double(half_height) / height;
  d.per_pixel = float(pixel);
  // Widths in its own cells: 5/4, and each twice the one before. In degrees at the picture's middle, by the lens.
  constexpr double kDegrees = 180 / std::numbers::pi, kStep = 2 * std::numbers::ln2;  // of the power of e, from one width to the next
  const double cell = d.cell * pixel * kDegrees, read = kGlowReadVariance;
  const double splat = 5.0 / 12, coarse = splat + 3.75 + 16 * read;  // what the steps add by themselves
  const auto height_of = [&](double width_) { const double t = 0.5 / (width_ * width_); return kVeil * kStep * t * std::exp(-t * kVeilCore * kVeilCore); };
  const auto degrees = [&](U i) { return cell * 1.25 * double(1u << i); };
  for (int i = 0; i < 2; ++i) {
    const double w = degrees(U(i)), share = height_of(w) * 2 * std::numbers::pi * w * w / (kDegrees * kDegrees);
    kernel(w * w / (cell * cell) - splat - read, d.narrow, i);
    for (auto& at : d.narrow.at) at[i] *= float(std::sqrt(share));
  }
  for (U i = 0; i < abi::kVeilWide; ++i) {
    const double w = degrees(i + 2), left = w * w - coarse * cell * cell;
    d.wide[i][0] = float(0.5 * std::numbers::log2e / left), d.wide[i][1] = float(height_of(w) * w * w / left);
    d.rest = float(height_of(w) / 3);
  }
  return d;
}

std::array<double, 4> glow_read(double t) {
  return {spline3(t + 1) + (1 - t) / 24, spline3(t) + (3 * t - 2) / 24, spline3(1 - t) + (1 - 3 * t) / 24, spline3(2 - t) + t / 24};
}
using GlowReads = std::array<std::array<float, 4>, 16>;
static GlowReads glow_reads(U px) {
  GlowReads out{};
  for (U i = 0; i < px; ++i) {
    // Between the centres of cells k and k + 1.
    const double at = (i + 0.5) / px - 0.5, k = std::floor(at), t = at - k;
    const auto w = glow_read(t);
    const double l0 = std::round(256 * w[1] / (w[0] + w[1])), h0 = std::round(256 * w[3] / (w[2] + w[3]));
    // Of the places about its own, those that read the narrowest glow, wherever its light lies, most nearly as it does.
    double least = 1e9, low = 0, high = 0, second = 0;
    for (int m = -3; m <= 3; ++m)
      for (int n = -3; n <= 3; ++n) {
        const double l = (l0 + m) / 256, h = (h0 + n) / 256;
        if (l < 0 || l > 1 || h < 0 || h > 1) continue;
        const double b = (t + 1 - l) / (2 + h - l), a = 1 - b;  // the two together lie at t
        const double by[4] = {a * (1 - l) - w[0], a * l - w[1], b * (1 - h) - w[2], b * h - w[3]};
        double off = 0;
        for (int x = -12; x <= 12; ++x) {
          double sum = 0;
          for (int c = 0; c < 4; ++c) sum += by[c] * std::exp(-0.5 * std::pow((c - 1 - t - x * 0.25) / 1.2, 2));
          off = std::max(off, std::abs(sum));
        }
        if (off < least) least = off, low = k - 1 + l, high = k + 1 + h, second = b;
      }
    // From the first texel's edge, past the pad, and just past the 256th for a sampler that cuts off where others round.
    const double from = 0.5 + abi::kGlowPad + 1.0 / 2048;
    out[i] = {float(low + from), float(high + from), float(second), 0};
  }
  return out;
}
const GlowReads& design_glow_read(U px) {
  static const std::array<GlowReads, 4> all{glow_reads(2), glow_reads(4), glow_reads(8), glow_reads(16)};
  return all.at(std::size_t(std::countr_zero(px)) - 1);
}

GrainScale design_grain(U height) {
  const double tall = height / 1080.0, cell = std::max(tall, 1.0);
  double energy = 0;  // of the spline's weights, over the tile's places
  for (U i = 0; i < abi::kGrainTile; ++i) {
    const double at = (i + 0.5) / cell + 1.5;
    for (int j = -1; j <= 2; ++j) {
      const double w = spline3(at - (std::floor(at) + j));
      energy += w * w / abi::kGrainTile;
    }
  }
  // The approved grain is white noise through a Gaussian of 0.62 px at 1080 lines, times 2. In a smaller picture a pixel holds
  // several grains, whose mean is weaker.
  return {float(1 / cell), float(2 * 0.4744 * std::min(tall, 1.0) / energy)};
}

}  // namespace palladion::render::loop
