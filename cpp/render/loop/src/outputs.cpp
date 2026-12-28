#include "palladion/render/loop/outputs.h"

#include <algorithm>
#include <cstddef>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <mutex>
#include <stdexcept>
#include <string>

#include "palladion/ir/hash.h"
#include "palladion/graph/registry.h"
#include "palladion/render/regions/composite.h"
#include "palladion/shaders/pld_loop_shaders.h"

namespace palladion::render::loop {
namespace {

using namespace graph;
using U = std::uint32_t;
namespace push = shaders::push::outputs;

// The pushed blocks as record writes them, against the shader tool's layout of outputs.slang's.
static_assert(sizeof(abi::Rgba8) == push::gRgba8::size && sizeof(abi::Rgba8) <= gpu::kPushBytes);
static_assert(offsetof(abi::Rgba8, bytes) == push::gRgba8::offset::bytes);
static_assert(offsetof(abi::Rgba8, width) == push::gRgba8::offset::width);
static_assert(offsetof(abi::Rgba8, row0) == push::gRgba8::offset::row0);
static_assert(offsetof(abi::Rgba8, rows) == push::gRgba8::offset::rows);
static_assert(offsetof(abi::Rgba8, picture) == push::gRgba8::offset::picture);
static_assert(sizeof(abi::Nv12) == push::gNv12::size && sizeof(abi::Nv12) <= gpu::kPushBytes);
static_assert(offsetof(abi::Nv12, bytes) == push::gNv12::offset::bytes);
static_assert(offsetof(abi::Nv12, src_width) == push::gNv12::offset::srcWidth);
static_assert(offsetof(abi::Nv12, rows) == push::gNv12::offset::rows);
static_assert(offsetof(abi::Nv12, pair0) == push::gNv12::offset::pair0);
static_assert(offsetof(abi::Nv12, pairs) == push::gNv12::offset::pairs);
static_assert(offsetof(abi::Nv12, picture) == push::gNv12::offset::picture);
static_assert(offsetof(abi::Nv12, cells) == push::gNv12::offset::cells);
static_assert(offsetof(abi::Nv12, output) == push::gNv12::offset::output);
static_assert(sizeof(abi::Planes) == push::gPlanes::size && sizeof(abi::Planes) <= gpu::kPushBytes);
static_assert(offsetof(abi::Planes, rows) == push::gPlanes::offset::rows);
static_assert(offsetof(abi::Planes, width) == push::gPlanes::offset::width);
static_assert(offsetof(abi::Planes, pair0) == push::gPlanes::offset::pair0);
static_assert(offsetof(abi::Planes, picture) == push::gPlanes::offset::picture);
static_assert(offsetof(abi::Planes, luma) == push::gPlanes::offset::luma);
static_assert(offsetof(abi::Planes, chroma) == push::gPlanes::offset::chroma);
static_assert(offsetof(abi::Planes, cells) == push::gPlanes::offset::cells);
static_assert(offsetof(abi::Planes, output) == push::gPlanes::offset::output);

// The passes: each output kind's, the surface kinds' linear ones, and engine.out.surface10's for the outputs beside sRGB.
enum class Out : std::uint8_t { Rgba8, Nv12, Planes, Planes10, PlanesWide, Linear, Linear10, LinearWide };
constexpr bool wide(Out o) { return o == Out::LinearWide || o == Out::PlanesWide; }
constexpr bool linear(Out o) { return o == Out::Linear || o == Out::Linear10 || o == Out::LinearWide; }
constexpr bool planar(Out o) { return o == Out::Planes || o == Out::Planes10 || o == Out::PlanesWide; }
constexpr U bits_of(Out o) { return o == Out::Linear10 || o == Out::Planes10 || wide(o) ? 10 : 8; }
constexpr Out out_of(OutputKind k) {
  return k == OutputKind::Rgba8 ? Out::Rgba8 : k == OutputKind::Nv12 ? Out::Nv12 : k == OutputKind::Surface10 ? Out::Planes10 : Out::Planes;
}
constexpr OutputKind kind_of(Out o) {
  return o == Out::Rgba8 ? OutputKind::Rgba8 : o == Out::Nv12 ? OutputKind::Nv12 : bits_of(o) == 10 ? OutputKind::Surface10 : OutputKind::Surface;
}
const char* implementation_of(Out o) {
  switch (o) {
    case Out::Linear: return kLinearSurfaceImplementation;
    case Out::Linear10: return kLinearSurface10Implementation;
    case Out::LinearWide: return kWideLinearSurface10Implementation;
    case Out::PlanesWide: return kWideSurface10Implementation;
    default: return output_implementation(kind_of(o));
  }
}
// The video's output, for the passes of those beside sRGB.
ir::OutputTransform output_of(Out o, const void* frame) {
  return wide(o) ? static_cast<const regions::CompositeFrame*>(frame)->output() : ir::OutputTransform::Srgb;
}

constexpr U groups(std::uint64_t n, U size) { return U((n + size - 1) / size); }

// A 4x2 block can own three whole words only when every row starts at a word boundary.
constexpr bool packable(U even_width) { return even_width % 4 == 0; }
constexpr char kVulkanCodes[] = "vulkan_codes";

Cost cost_of(Out k, gpu::DeviceClass c);

Fragment plan(Out k, const PlanContext& pc) {
  using enum gpu::Access;
  PassTemplate p;
  p.name = k == Out::Rgba8 ? "rgba8" : k == Out::Nv12 ? "nv12" : linear(k) ? "linear" : "planes";
  p.uses.push_back({SlotRef::input(0), Read, gpu::kStageCompute});
  if (planar(k)) {
    p.uses.push_back({SlotRef::output(Port::Main, 0), Write, gpu::kStageCompute});
    p.uses.push_back({SlotRef::output(Port::Main, 1), Write, gpu::kStageCompute});
  } else {
    p.uses.push_back({SlotRef::output(), Write, gpu::kStageCompute});
  }
  p.cost = cost_of(k, pc.device_class);
  const RowCells* cells = linear(k) ? &kWideCells : planar(k) ? &kPlaneCells : nullptr;
  p.cut = CutAxis{output_axis(kind_of(k)), finest_pairs(bits_of(k), cells), std::nullopt};
  Fragment f;
  if (cells) {
    p.uses.push_back({SlotRef::own(0), Write, gpu::kStageCompute});
    f.slots = {row_cells_slot(*cells)};
    f.judged = {{cells->point, {0}}};
  }
  if (wide(k)) {
    p.uses.push_back({SlotRef::own(U(f.slots.size())), Read, gpu::kStageCompute});
    f.slots.push_back({"output", gpu::SlotKind::Bytes, gpu::Memory::Stream});
    f.cpu = true;
  }
  f.passes.push_back(std::move(p));
  return f;
}

// The work counts: the axis (rows, or row pairs of the even extent), each unit's worst being itself, and the pixels the
// pass computes, a unit's worst being its rows' (one row of the picture, or two of the even extent).
Sizes sizes(Out k, const SizeContext& c) {
  Sizes s;
  if (!c.width || !c.height) {
    s.error = "an output kind of an empty picture";
    return s;
  }
  if (k == Out::Rgba8) {
    s.counts = {{kRowsAxis, c.height, 1}, {kPixelsCount, std::uint64_t(c.width) * c.height, c.width}};
    if (c.slot_bytes_limit && rgba8_bytes(c.width, c.height) > c.slot_bytes_limit)
      s.error = "engine.out.rgba8 needs one contiguous slot of " + std::to_string(rgba8_bytes(c.width, c.height)) +
                " bytes, past the slot limit";
    return s;
  }
  const Extent e = even_extent(c.width, c.height);
  s.counts = {{kPairsAxis, e.height / 2, 1}, {kPixelsCount, std::uint64_t(e.width) * e.height, 2ull * e.width}};
  // Chroma at the top left reads the column and the row before a block too: 9 texels for its 4 of a plane, 15 for 8.
  const bool sited = chroma_top_left(output_of(k, c.frame));
  if (sited && planar(k)) s.counts.back() = {kPixelsCount, 9ull * (e.width / 2) * (e.height / 2), 9ull * (e.width / 2)};
  // Padded rows are packed at any width: each texel coded once, the last block's repeated columns included.
  if (linear(k)) {
    const std::uint64_t codes_per_pair = (sited ? 15ull : 8ull) * ((e.width + 3) / 4);
    s.counts.push_back({kVulkanCodes, codes_per_pair * (e.height / 2), codes_per_pair});
    s.slots = {row_cells_bytes(kWideCells, c.width, c.height)};
    const std::uint64_t bytes = linear_surface_bytes(c.width, c.height, bits_of(k));
    if (c.slot_bytes_limit && bytes > c.slot_bytes_limit)
      s.error = std::string(output_kind_id(kind_of(k))) + " needs one contiguous plane of " + std::to_string(bytes) +
                " bytes, past the slot limit";
  }
  if (planar(k)) s.slots = {row_cells_bytes(kPlaneCells, c.width, c.height)};
  if (wide(k)) s.slots.push_back(output_block(output_of(k, c.frame)).size_bytes());
  if (k == Out::Nv12) {
    const std::uint64_t codes_per_pair = (packable(e.width) ? 2ull : 4ull) * e.width;
    // A straddling CbCr word codes the next row's first 2x2 too, unless this is the only pair.
    const auto worst = codes_per_pair + (!packable(e.width) && e.height > 2 ? 4 : 0);
    s.counts.push_back({kVulkanCodes, codes_per_pair * (e.height / 2), worst});
  }
  if (k == Out::Nv12 && c.slot_bytes_limit && nv12_bytes(c.width, c.height) > c.slot_bytes_limit)
    s.error = "engine.out.nv12 needs one contiguous slot of " + std::to_string(nv12_bytes(c.width, c.height)) +
              " bytes, past the slot limit";
  return s;
}

std::vector<std::vector<std::uint64_t>> outputs(Out k, const SizeContext& c) {
  if (k == Out::Rgba8) return {{rgba8_bytes(c.width, c.height)}, {}};
  if (k == Out::Nv12) return {{nv12_bytes(c.width, c.height)}, {}};
  if (linear(k)) return {{linear_surface_bytes(c.width, c.height, bits_of(k))}, {}};
  return {{0, 0}, {}};  // the surface's planes are textures
}

void record(Out k, RecordContext& c, const PictureOf& picture_of) {
  for (U u = 0; u < c.uses.size(); ++u)
    if (c.uses[u].size() != 1) throw std::runtime_error(std::string(implementation_of(k)) + " received a split product");
  auto* e = c.open();
  if (!e) return;
  const std::uint64_t begin = c.chunk.begin, end = c.chunk.end;
  const std::uint64_t picture = picture_of ? picture_of(c, *e) : e->handle(c.uses[0][0]);
  if (end <= begin) {
    e->end();
    return;
  }
  const U units = U(end - begin);
  const bool vk = c.device.deviceClass() == gpu::DeviceClass::VulkanCore;
  if (k == Out::Rgba8) {
    const abi::Rgba8 p{e->address(c.uses[1][0]), c.width, c.height, U(begin), units, picture};
    const auto& group = vk ? abi::kWideGroup : abi::kRgba8Group;
    e->dispatch(c.pipelines[vk ? 1 : 0], &p, sizeof p, groups(c.width, group[0]), groups(units, group[1]));
  } else {
    const Extent x = even_extent(c.width, c.height);
    const abi::Rows rows = abi::video_rows_block(bits_of(k), output_of(k, c.frame));
    const std::uint64_t block = wide(k) ? e->address(c.uses[linear(k) ? 3 : 4][0]) : 0;
    if (k == Out::Nv12 || linear(k)) {
      // The linear plane's bytes are the slot's, which the layer holds equal to the surface's (gpu.h, Bindings).
      abi::Nv12 p{};
      p.bytes = e->address(c.uses[1][0]);
      p.width = x.width;
      p.height = x.height;
      p.src_width = c.width;
      p.src_height = c.height;
      p.rows = rows;
      p.pair0 = U(begin);
      p.pairs = units;
      p.picture = picture;
      if (linear(k)) p.cells = e->address(c.uses[2][0]);
      p.output = block;
      p.pitch = linear(k) ? surface_pitch(c.width, bits_of(k)) : x.width;
      const bool packed = linear(k) || (vk && packable(x.width));
      const auto& group = !packed ? abi::kNv12Group : bits_of(k) == 10 ? abi::kWideGroup10 : abi::kWideGroup;
      const auto threads = packed ? (x.width + 3) / 4 : nv12_threads(x.width);
      e->dispatch(c.pipelines[packed && k == Out::Nv12 ? 1 : 0], &p, sizeof p, groups(threads, group[0]), groups(units, group[1]));
    } else {
      check_bound_planes(c, 1, 2);
      abi::Planes p{};
      p.rows = rows;
      p.width = x.width;
      p.height = x.height;
      p.src_width = c.width;
      p.src_height = c.height;
      p.pair0 = U(begin);
      p.pairs = units;
      p.picture = picture;
      p.cells = e->address(c.uses[3][0]);
      p.luma = e->handle(c.uses[1][0]);
      p.chroma = e->handle(c.uses[2][0]);
      p.output = block;
      e->dispatch(c.pipelines[0], &p, sizeof p, groups(x.width / 2, abi::kPlanesGroup[0]),
                  groups(units, abi::kPlanesGroup[1]));
    }
  }
  e->end();
}

constexpr Cost::Fs fs(std::uint64_t v) { return Cost::Fs::fs(v); }
constexpr std::uint64_t kNs = 1'000'000;  // femtoseconds

}  // namespace

void check_bound_planes(const RecordContext& c, U luma_use, U chroma_use) {
  const auto texture = [&](U use) -> const gpu::TextureDesc& {
    const gpu::PassDecl& p = c.graph.passes[c.pass];
    return c.graph.slots[c.graph.uses[p.firstUse + c.uses[use].at(0)].slot].texture;
  };
  const gpu::TextureDesc &luma = texture(luma_use), &chroma = texture(chroma_use);
  const Extent x = even_extent(c.width, c.height);
  if (luma.width != x.width || luma.height != x.height || chroma.width != x.width / 2 || chroma.height != x.height / 2)
    throw std::runtime_error("an output of two planes: the surface's planes are " + std::to_string(luma.width) + "x" +
                             std::to_string(luma.height) + " and " + std::to_string(chroma.width) + "x" +
                             std::to_string(chroma.height) + ", not the picture's even extent " +
                             std::to_string(x.width) + "x" + std::to_string(x.height) + " and its half");
}

const char* output_implementation(OutputKind k) {
  switch (k) {
    case OutputKind::Rgba8: return "loop.out.rgba8";
    case OutputKind::Nv12: return "loop.out.nv12";
    case OutputKind::Surface: return "loop.out.surface";
    case OutputKind::Surface10: return "loop.out.surface10";
  }
  return "?";
}

const char* output_form(OutputKind k) {
  switch (k) {
    case OutputKind::Rgba8: return kRgba8Form;
    case OutputKind::Nv12: return kNv12Form;
    case OutputKind::Surface: return kSurfaceForm;
    case OutputKind::Surface10: return kSurface10Form;
  }
  return "?";
}

const char* output_axis(OutputKind k) { return k == OutputKind::Rgba8 ? kRowsAxis : kPairsAxis; }
std::uint32_t output_rows_per_unit(OutputKind k) { return k == OutputKind::Rgba8 ? 1 : 2; }

Extent even_extent(std::uint32_t width, std::uint32_t height) { return {width + (width & 1u), height + (height & 1u)}; }

std::uint64_t rgba8_bytes(std::uint32_t width, std::uint32_t height) { return 4ull * width * height; }

std::uint64_t nv12_bytes(std::uint32_t width, std::uint32_t height) {
  const Extent e = even_extent(width, height);
  const std::uint64_t bytes = std::uint64_t(e.width) * e.height * 3 / 2;
  return (bytes + 3) / 4 * 4;
}

std::uint32_t surface_pitch(std::uint32_t width, std::uint32_t bits) {
  return (even_extent(width, 0).width * (bits > 8 ? 2 : 1) + 255) / 256 * 256;
}

std::uint64_t linear_surface_bytes(std::uint32_t width, std::uint32_t height, std::uint32_t bits) {
  return std::uint64_t(surface_pitch(width, bits)) * even_extent(width, height).height * 3 / 2;
}

std::uint64_t row_cells_bytes(const RowCells& of, std::uint32_t width, std::uint32_t height) {
  const Extent e = even_extent(width, height);
  return (of.hash ? 16ull : 8ull) * groups(e.width, of.width) * groups(e.height, of.height);
}

SlotTemplate row_cells_slot(const RowCells& of) {
  SlotTemplate s;
  s.role = of.point;
  s.memory = gpu::Memory::Readback;
  return s;
}

Judgement judge_row_cells(std::uint32_t, std::span<const std::span<const std::byte>> words) {
  static const char* const path = std::getenv("PLD_TRIAL_CELLS");  // trial_out.h
  if (path && !words.empty()) {
    static std::mutex m;
    static std::ofstream out(path);
    std::uint64_t kinds[4]{};
    for (std::size_t at = 0; at + 16 <= words[0].size(); at += 16) {
      U two[2];
      std::memcpy(two, words[0].data() + at, sizeof two);
      kinds[0] += two[0] & 0xffffu, kinds[1] += two[0] >> 16, kinds[2] += two[1] & 0xffffu, kinds[3] += two[1] >> 16;
    }
    const std::string digest = ir::blake3(std::span(reinterpret_cast<const std::uint8_t*>(words[0].data()), words[0].size())).hex();
    const std::lock_guard l(m);
    out << digest << ' ' << kinds[0] << ' ' << kinds[1] << ' ' << kinds[2] << ' ' << kinds[3] << std::endl;
  }
  return {};
}

FoldedRows fold_row_cells(const RowCells& of, std::span<const std::byte> cells, std::uint32_t width, std::uint32_t height) {
  static_assert(std::ranges::all_of(kRowCells, [](const RowCells& c) { return kRowBand % c.height == 0 && kPlaceWidth % c.width == 0; }));
  if (cells.size() < row_cells_bytes(of, width, height)) throw std::invalid_argument("fewer cells than the picture's");
  const Extent e = even_extent(width, height);
  const U across = groups(e.width, of.width);
  const std::size_t places = std::size_t(places_across(e.width)) * row_bands(e.height);
  FoldedRows out{RowHashes(of.hash ? places : 0), SmallPicture(3 * places)};
  std::size_t place = 0;
  for (U y = 0; y < e.height; y += kRowBand) {
    const U h = std::min(kRowBand, e.height - y);
    for (U x = 0; x < e.width; x += kPlaceWidth, ++place) {
      const U w = std::min(kPlaceWidth, e.width - x);
      U lo = 0, hi = 0;
      std::uint64_t sums = 0;
      for (U j = 0; j < h; j += of.height) {
        std::size_t at = std::size_t((y + j) / of.height) * across + x / of.width;
        for (U i = 0; i < w; i += of.width, ++at) {
          // The hash halves add up apart, as in a cell. The sums add as one word (row_cells.slang).
          const std::byte* cell = cells.data() + (of.hash ? 16 : 8) * at;
          if (of.hash) {
            U hash[2];
            std::memcpy(hash, cell, 8);
            lo += hash[0], hi += hash[1];
            cell += 8;
          }
          std::uint64_t codes;
          std::memcpy(&codes, cell, 8);
          sums += codes;
        }
      }
      if (of.hash) out.rows[place] = std::uint64_t(hi) << 32 | lo;
      // Codes of 10 bits are four times those of 8. Each chroma plane has a quarter as many samples as luma.
      const auto mean = [](U sum, U divisor) { return std::uint8_t(std::min(255u, (sum + divisor / 2) / divisor)); };
      out.small[place] = mean(U(sums & 0x1fffff), 4 * w * h);
      out.small[places + place] = mean(U((sums >> 21) & 0x7ffff), w * h);
      out.small[2 * places + place] = mean(U(sums >> 40), w * h);
    }
  }
  return out;
}

VideoRows video_rows(std::uint32_t bits, ir::OutputTransform output) {
  // videoTags (cpp/media/include/palladion/media/video.h): BT.709's luma weights Kr = 0.2126 and Kb = 0.0722, limited
  // range (luma 219 codes from 16, chroma 224 about 128), applied to the sRGB-encoded R'G'B'. Each coefficient is made
  // in binary64, then rounded to binary32.
  // PQ's weights are BT.2020's, Kr = 0.2627 and Kb = 0.0593.
  const bool pq = output == ir::OutputTransform::Pq;
  const double kr = pq ? 0.2627 : 0.2126, kb = pq ? 0.0593 : 0.0722, kg = 1.0 - kr - kb;
  // A limited range of n bits is the one of 8 with every code times 2^(n - 8) (BT.709-6, item 4.6).
  const double unit = double(1u << (bits - 8)), ys = 219.0 * unit, yo = 16.0 * unit, cs = 224.0 * unit;
  // Cb = (B' - Y') / (2 (1 - kb)), Cr = (R' - Y') / (2 (1 - kr)), each in [-1/2, 1/2].
  const double y[3] = {kr, kg, kb};
  const double cb[3] = {-kr / (2 * (1 - kb)), -kg / (2 * (1 - kb)), 0.5};
  const double cr[3] = {0.5, -kg / (2 * (1 - kr)), -kb / (2 * (1 - kr))};
  VideoRows r{};
  for (int i = 0; i < 3; ++i) {
    r.y[i] = float(y[i] * ys);
    r.cb[i] = float(cb[i] * cs);
    r.cr[i] = float(cr[i] * cs);
  }
  r.y[3] = float(yo);
  r.cb[3] = r.cr[3] = float(128.0 * unit);
  return r;
}

abi::Rows abi::video_rows_block(std::uint32_t bits, ir::OutputTransform output) {
  const VideoRows v = video_rows(bits, output);
  Rows r{};
  for (int i = 0; i < 4; ++i) r.y[i] = v.y[i], r.cb[i] = v.cb[i], r.cr[i] = v.cr[i];
  return r;
}

// Each kind's estimate of one dispatch, per class: Provisional, conservative, until a timed row calibrates it (M2's
// entry item; each sits on the provisional list of the loop's guard). Every term is a figure scaled from a measured one,
// named here:
//   fixed    apple_tile 6.5 us and vulkan_core 8 us: the high end of N3's L8 added dispatch costs, as engine.composite
//            declares them (cpp/render/regions/src/composite.cpp).
//   pixels   per texel (even extent for NV12), except Vulkan raw NV12 prices each sRGB conversion (vulkan_codes).
//     apple_tile, from the composite's Fold.Matrix rate on the mini (7aba48366: up to 898 ps a texel a step for a kernel
//     moving about 132 bytes a texel a step), about 7 ps a byte, doubled for the code's eight-step search on each
//     channel and margin:
//       rgba8    20 bytes a texel (16 read, 4 written): 140 ps, declared 300 ps;
//       nv12     each texel loaded and coded twice (its luma word and its CbCr word), 32 read and 1.5 written: 235 ps,
//                declared 500 ps;
//       surface  each texel loaded and coded once, 16 read and 1.5 written to the planes: 125 ps, declared 300 ps.
//     vulkan_core: n4-loop-output-pair at 68436b0c2 on L4, clocks held at 2040/6251 MHz. Dense medians in ms
//     at 1080p / 4K; ps per texel rounded up to cover all seven shapes, dense and sparse, plus the fixed term:
//       rgba32  0.632 / 2.522  direct Readback, 310 ps;
//       pack32  0.278 / 1.085  direct Readback, 140 ps;
//       planes  0.273 / 1.087  R8/RG8 device textures, excluding capture and encoding, 140 ps.
//     For non-word-aligned rows charge 280 ps per texel (word64 0.559 / 2.148 on aligned rows; the
//     fallback codes each texel twice). These are provisional active-clock estimates, not idle wake-up bounds.
// One dispatch a chunk (Cost::dispatches 1): record makes exactly one.
//       linear   pack32's work into device memory instead of Readback: charged as pack32.
//       10 bits  in either surface form 84 ps a texel at most on an L4 while chroma was a mean. Sharpened (samples10.slang) it takes
//                up to 8 ps more (four shots at 1080p and 4K, 240 frames, medians of three), and is charged 36, which it took while
//                luma was held over the group's barrier. apple_tile, untimed: those 36 scaled as the wide samples' figures are,
//                2.1 times, doubled.
//       wide     an output beside sRGB, each texel of which takes a matrix and a table from memory. vulkan_core: nine rounds on
//                an L4 with its clocks asked for at 2040/6251 MHz, the worst round's median 0.153 / 0.651 ms, so 78 ps
//                a texel; PQ, whose texels are counted as often as they are coded, 41 ps. apple_tile: 164 ps at most on
//                the mini beside other work, doubled as the others are. Before chroma was sharpened, which is added.
Cost output_cost(OutputKind k, gpu::DeviceClass c) { return cost_of(out_of(k), c); }
Cost linear_surface_cost(std::uint32_t bits) { return cost_of(bits == 10 ? Out::Linear10 : Out::Linear, gpu::DeviceClass::VulkanCore); }
Cost wide_surface_cost(bool one_plane, gpu::DeviceClass c) { return cost_of(one_plane ? Out::LinearWide : Out::PlanesWide, c); }

namespace {
Cost cost_of(Out k, gpu::DeviceClass c) {
  const bool apple = c == gpu::DeviceClass::AppleTile;
  std::uint64_t pixel_fs = 0;
  switch (k) {
    case Out::Rgba8: pixel_fs = apple ? 300'000 : 310'000; break;
    case Out::Nv12:
    case Out::Linear: pixel_fs = apple ? 500'000 : 140'000; break;
    case Out::Linear10: pixel_fs = 140'000; break;
    case Out::LinearWide: pixel_fs = 120'000; break;
    case Out::Planes: pixel_fs = apple ? 300'000 : 140'000; break;
    case Out::Planes10: pixel_fs = apple ? 450'000 : 140'000; break;
    case Out::PlanesWide: pixel_fs = apple ? 480'000 : 120'000; break;
  }
  Cost cost;
  cost.fixed = fs(apple ? 6'500 * kNs : 8'000 * kNs);
  cost.counts = {{!apple && (k == Out::Nv12 || linear(k)) ? kVulkanCodes : kPixelsCount, fs(pixel_fs)}};
  cost.dispatches = 1;
  cost.provenance = Cost::Provenance::Provisional;
  return cost;
}
}  // namespace

void register_output_forms(Registry& r) {
  std::string error;
  auto require = [&](bool ok) {
    if (!ok) throw std::logic_error("register_output_forms: " + error);
  };
  Component rgba8;
  rgba8.name = "rgba8";
  rgba8.kind = gpu::SlotKind::Bytes;
  rgba8.record_bytes = 4;
  rgba8.memory = gpu::Memory::Readback;
  Component nv12 = rgba8;
  nv12.name = "nv12";
  Component luma;
  luma.name = "luma";
  luma.format = gpu::Format::R8Unorm;
  luma.usage = gpu::kTexStorage;
  Component chroma = luma;
  chroma.name = "chroma";
  chroma.format = gpu::Format::RG8Unorm;
  require(r.add_form({kRgba8Form, {rgba8}, "", false}, &error));
  require(r.add_form({kNv12Form, {nv12}, "", false}, &error));
  require(r.add_form({kSurfaceForm, {luma, chroma}, "", true}, &error));
  luma.format = gpu::Format::R16Unorm;
  chroma.format = gpu::Format::RG16Unorm;
  require(r.add_form({kSurface10Form, {luma, chroma}, "", true}, &error));
  Component linear = nv12;
  linear.memory = gpu::Memory::Scratch;  // the surface's own device memory: nothing reads this for a surface form
  require(r.add_form({kLinearSurfaceForm, {linear}, "", true}, &error));
  linear.name = "p010";
  require(r.add_form({kLinearSurface10Form, {linear}, "", true}, &error));
  regions::add_package_picture(r);
}

namespace {
Implementation make_implementation(Out k, std::shared_ptr<const gpu::ShaderModule> module = shaders::outputs(), PictureOf picture = {}) {
  Implementation i;
  i.kind = output_kind_id(kind_of(k));
  i.id = implementation_of(k);
  i.classes = {gpu::DeviceClass::AppleTile, gpu::DeviceClass::VulkanCore};
  if (linear(k)) i.classes = {gpu::DeviceClass::VulkanCore};
  i.forms = {!linear(k) ? output_form(kind_of(k)) : bits_of(k) == 10 ? kLinearSurface10Form : kLinearSurfaceForm, "",
             {regions::picture_forms()}};
  i.exec.modules = {module};
  const char* entry = k == Out::Rgba8        ? "csRgba8"
                      : k == Out::Nv12       ? "csNv12"
                      : k == Out::Linear     ? "csPack32"
                      : k == Out::Linear10   ? "csPack10"
                      : k == Out::LinearWide ? "csPackWide"
                      : k == Out::Planes10   ? "csPlanes10"
                      : k == Out::PlanesWide ? "csPlanesWide"
                                             : "csPlanes";
  i.exec.pipelines = {gpu::ComputePipelineDesc{module, entry, i.id}};
  if (k == Out::Rgba8 || k == Out::Nv12) {
    const char* wide = k == Out::Rgba8 ? "csRgba32" : "csPack32";
    i.exec.pipelines.push_back(gpu::ComputePipelineDesc{module, wide, i.id + ".wide"});
  }
  i.exec.plan = [k](std::span<const NodeShape>, const PlanContext& pc) { return plan(k, pc); };
  i.exec.sizes = [k](const SizeContext& c) { return sizes(k, c); };
  i.exec.outputs = [k](const SizeContext& c) { return outputs(k, c); };
  i.exec.record = [k, picture = std::move(picture)](RecordContext& c) { record(k, c, picture); };
  if (linear(k) || planar(k)) i.exec.judge = judge_row_cells;
  if (wide(k))
    i.exec.cpu = [k](const CpuContext& c) {
      const auto block = output_block(output_of(k, c.frame));
      std::memcpy(c.stream[1].data(), block.data(), block.size_bytes());
    };
  return i;
}
}  // namespace

Implementation output_implementation_of(OutputKind k) { return make_implementation(out_of(k)); }
Implementation linear_surface_implementation(U bits) { return make_implementation(bits > 8 ? Out::Linear10 : Out::Linear); }
Implementation wide_surface_implementation(bool one_plane) { return make_implementation(one_plane ? Out::LinearWide : Out::PlanesWide); }

std::vector<Implementation> output_implementations_over(const std::shared_ptr<const gpu::ShaderModule>& module, const PictureOf& picture) {
  std::vector<Implementation> all;
  for (Out k : {Out::Rgba8, Out::Nv12, Out::Planes, Out::Planes10, Out::PlanesWide, Out::Linear, Out::Linear10, Out::LinearWide})
    all.push_back(make_implementation(k, module, picture));
  return all;
}

void choose_output(schema::PresetT& preset) {
  if (ir::output_transform_of(preset.settings->output_transform).value_or(ir::OutputTransform::Srgb) == ir::OutputTransform::Srgb) return;
  for (const auto& line : preset.class_preferences) {
    if (line->node != output_kind_id(OutputKind::Surface10)) continue;
    line->implementations = {kWideSurface10Implementation};
    if (line->device_class == schema::DeviceClass::vulkan_core)
      line->implementations.insert(line->implementations.begin(), kWideLinearSurface10Implementation);
  }
}

std::string surface_refusal(const Form& form, const gpu::Surface& surface, U width, U height) {
  const std::string what = "the sink's surface for form '" + form.id + "'";
  if (surface.planes() != form.components.size())
    return what + " has " + std::to_string(surface.planes()) + " planes, not the form's " +
           std::to_string(form.components.size());
  for (std::size_t i = 0; i < form.components.size(); ++i) {
    const Component& c = form.components[i];
    const gpu::PlaneDesc& p = surface.plane(i);
    const std::string plane = what + "'s plane " + std::to_string(i) + " ('" + c.name + "')";
    if (p.kind != c.kind) return plane + " is not of the component's kind";
    if (c.kind != gpu::SlotKind::Texture) {
      // The linear forms: a plane's bytes fix its pitch, since the height is the picture's.
      const U bits = form.id == kLinearSurface10Form ? 10 : 8;
      const std::uint64_t want =
          bits == 10 || form.id == kLinearSurfaceForm ? linear_surface_bytes(width, height, bits) : p.bytes;
      if (p.bytes != want)
        return plane + " is of " + std::to_string(p.bytes) + " bytes, not the " + std::to_string(want) + " of rows " +
               std::to_string(surface_pitch(width, bits)) + " bytes apart";
      continue;
    }
    if (p.texture.format != c.format)
      return plane + " is of format " + std::to_string(int(p.texture.format)) + ", not the component's " +
             std::to_string(int(c.format));
    if ((p.texture.usage & c.usage) != c.usage) return plane + " lacks the component's usage";
    // A component is one 2D texture of one level and one sample (the kernels' RWTexture2D): an array, a mip chain or
    // a multisampled plane would bind a view of another type.
    if (p.texture.layers != 1 || p.texture.levels != 1 || p.texture.samples != 1)
      return plane + " has " + std::to_string(p.texture.layers) + " layers, " + std::to_string(p.texture.levels) +
             " levels and " + std::to_string(p.texture.samples) + " samples, not one of each";
  }
  if (form.id == kSurfaceForm || form.id == kSurface10Form) {
    const Extent x = even_extent(width, height);
    const gpu::TextureDesc &luma = surface.plane(0).texture, &chroma = surface.plane(1).texture;
    if (luma.width != x.width || luma.height != x.height || chroma.width != x.width / 2 ||
        chroma.height != x.height / 2)
      return what + " has planes " + std::to_string(luma.width) + "x" + std::to_string(luma.height) + " and " +
             std::to_string(chroma.width) + "x" + std::to_string(chroma.height) + ", not the picture's even extent " +
             std::to_string(x.width) + "x" + std::to_string(x.height) + " and its half";
  }
  return {};
}

void register_output_kinds(Registry& r) {
  register_output_forms(r);
  std::string error;
  for (OutputKind k : {OutputKind::Rgba8, OutputKind::Nv12, OutputKind::Surface, OutputKind::Surface10}) {
    Implementation i = output_implementation_of(k);
    bool ok = r.add_implementation(i, &error);
    if (k == OutputKind::Surface || k == OutputKind::Surface10) {
      const Implementation one = linear_surface_implementation(k == OutputKind::Surface10 ? 10 : 8);
      ok = ok && r.add_implementation(one, &error);
      ok = ok && r.prefer(i.kind, gpu::DeviceClass::AppleTile, {i.id}, &error);
      ok = ok && r.prefer(i.kind, gpu::DeviceClass::VulkanCore, {one.id, i.id}, &error);
    } else {
      for (auto cls : i.classes) ok = ok && r.prefer(i.kind, cls, {i.id}, &error);
    }
    for (const bool one_plane : {true, false})
      if (k == OutputKind::Surface10) ok = ok && r.add_implementation(wide_surface_implementation(one_plane), &error);
    if (!ok) throw std::logic_error("register_output_kinds: " + error);
  }
}

}  // namespace palladion::render::loop
