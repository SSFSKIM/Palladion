#include "palladion/render/package/node.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <map>
#include <set>
#include <span>
#include <stdexcept>
#include <string>
#include <utility>

#include "fields.h"
#include "held.h"
#include "palladion/eval/shaders.h"
#include "palladion/graph/graph.h"
#include "palladion/graph/today.h"
#include "palladion/render/pictures/map.h"
#include "palladion/render/pictures/pictures.h"
#include "palladion/render/regions/context.h"
#include "palladion/scene/shaders.h"

namespace palladion::render::package {
namespace {

using namespace graph;
namespace S = schema;

constexpr std::size_t kTexels = 9;
constexpr std::uint32_t kFinest = 8;  // the rows of the thinnest strip a picture is drawn in
constexpr gpu::Format kFormats[kTexels] = {gpu::Format::R16Float,  gpu::Format::RG16Float,  gpu::Format::RGBA16Float, gpu::Format::R32Float, gpu::Format::RG32Float,
                                           gpu::Format::RGBA32Float, gpu::Format::R32Uint, gpu::Format::RG32Uint,   gpu::Format::RGBA32Uint};
std::string texel_form(std::size_t f) { return std::string(package_texel_kind(S::TexelFormat(f))) + ".v1"; }

void require(bool ok, const std::string& error) {
  if (!ok) throw std::logic_error("package shaders: " + error);
}

/// The handles that are in memory with the values, where those are (cpp/shaderc/src/wrapper.h): a table that each pass writes
/// as it is recorded, since only then a frame knows those of what it makes.
std::size_t held_handles(const Shader& s) {
  std::size_t n = 0;
  if (s.row->fields())
    for (const S::ShaderField* f : *s.row->fields()) n += f->type() == S::ShaderFieldType::Sampler ? 1 : eval::grid_axes(f->type()) ? scene::kFieldTextures : 0;
  return n;
}

ParamDecl param(const char* name, ParamType t) {
  ParamDecl p;
  p.name = name, p.type = t;
  return p;
}
/// What follows from the call and the output's size.
ParamDecl derived(const char* name) {
  ParamDecl p = param(name, ParamType::U32);
  p.shape = p.derived = true;
  return p;
}
PortDecl textures() {
  PortDecl p;
  p.name = "textures";
  p.list = p.tables = true;
  return p;
}
enum Param : std::uint32_t { kCall, kInMemory, kPasses, kSized, kWidth, kHeight };

const regions::FrameContext& context(const void* frame) { return regions::FrameContext::from(frame); }
const FrameData& data_of(const void* frame) {
  const FrameData* d = context(frame).producers.shaders.get();
  if (!d) throw std::invalid_argument("the frame context holds no data of the package's shaders (package::FrameData)");
  return *d;
}
const FrameData::Call& call_of(const FrameData& d, const Node& n) {
  const FrameData::Call* c = d.find(n.params[kCall].hash);
  if (!c) throw std::invalid_argument("the frame's data holds no call " + n.params[kCall].hash.hex() + " of a package's shader");
  return *c;
}

/// An implementation: the package's shaders of its kind, each with its pipeline.
struct Impl {
  std::shared_ptr<const Package> package;
  std::vector<std::int64_t> pipeline;  // by the shader's place in the package, or -1
  bool picture = false;                // it reads the frame's
  gpu::Format format = gpu::Format::RGBA16Float;  // what it makes
};

/// The registry may be of several packages, and the frame's data is of its own.
std::int64_t pipeline_of(const Impl& im, const Shader& shader) {
  const std::int64_t at = im.package->find(shader);
  return at < 0 ? -1 : im.pipeline[std::size_t(at)];
}

/// Measured with shader-cost (../tests/shader_cost.cpp) on an L4 and an M2 Pro. An operation took 45 to 90 fs and 240 to
/// 580; a texel read beside its neighbours 2 to 5 ps on both, one far from them 60 to 70. An Apple GPU ends a dispatch that
/// lasts, so its prices lean to the dear side; reads far apart may take 2.3 times theirs, and the ceiling has 3.6 in hand. The operations are the most a pixel can take, each loop at its limit.
}  // namespace

std::vector<std::string> texel_forms() {
  std::vector<std::string> all;  // by TexelFormat, as register_held reads them
  for (std::size_t f = 0; f < kTexels; ++f) all.push_back(texel_form(f));
  all.push_back(pictures::kMapForm);  // and the map of a view
  return all;
}

graph::Cost::Fs operation_price(gpu::DeviceClass cls) { return Cost::Fs::fs(cls == gpu::DeviceClass::AppleTile ? 600 : 75); }
graph::Cost::Fs read_price() { return Cost::Fs::fs(30'000); }

namespace {

Cost cost(gpu::DeviceClass cls) {
  const std::uint64_t op = operation_price(cls).value();
  Cost c;
  c.fixed = Cost::Fs::fs(5'000'000'000);
  c.counts = {{"operations", Cost::Fs::fs(op)}, {"reads", read_price()}, {std::string(graph::kTexels), Cost::Fs::fs(32 * op)}};
  return c;
}

std::uint32_t number(const NodeShape& s, const char* name) {
  const Value* v = s.param(name);
  return v ? v->u : 0;
}
/// Where the passes that are not the last write: the place among the node's textures.
std::uint32_t scratch_of(std::uint32_t pass, bool sized) { return sized ? pass : pass % 2; }
std::string numbered(const char* name, std::uint32_t pass) { return std::string(name) + "." + std::to_string(pass); }

/// With 32 bits to a number, which a texture's passes hand on.
gpu::Format exact(gpu::Format f) {
  using enum gpu::Format;
  return f == R16Float ? R32Float : f == RG16Float ? RG32Float : f == RGBA16Float ? RGBA32Float : f;
}

Fragment plan(std::span<const NodeShape> shapes, const PlanContext& pc, const Impl& im) {
  using enum gpu::Access;
  const NodeShape& s = shapes[0];
  const bool in_memory = number(s, "in_memory"), sized = number(s, "sized");
  const std::uint32_t passes = std::max(number(s, "passes"), 1u), scratch = in_memory ? 1 : 0;
  Fragment f;
  if (in_memory) {
    f.slots = {{"values", gpu::SlotKind::Bytes, gpu::Memory::Stream}};
  }
  for (std::uint32_t k = 0; k < (sized ? passes - 1 : std::min(passes - 1, 2u)); ++k) {
    SlotTemplate t;
    t.role = numbered("pass", k);
    t.kind = gpu::SlotKind::Texture;
    t.format = im.picture ? im.format : exact(im.format);
    t.usage = gpu::kTexStorage | gpu::kTexSampled;
    f.slots.push_back(std::move(t));
  }
  f.passes.reserve(passes);
  for (std::uint32_t k = 0; k < passes; ++k) {
    PassTemplate p;
    p.name = passes > 1 ? numbered(s.kind.c_str(), k) : s.kind;
    p.kind = gpu::PassKind::Compute;
    const std::uint32_t list = im.picture ? 1 : 0;
    if (im.picture) p.uses.push_back({SlotRef::input(0), Read, gpu::kStageCompute});
    for (std::size_t e = 0; e < s.inputs[list].size(); ++e) p.uses.push_back({SlotRef::input(list, std::int32_t(e)), Read, gpu::kStageCompute});
    if (k) p.uses.push_back({SlotRef::own(scratch + scratch_of(k - 1, sized)), Read, gpu::kStageCompute});
    p.uses.push_back({k + 1 < passes ? SlotRef::own(scratch + scratch_of(k, sized)) : SlotRef::output(), Write, gpu::kStageCompute});
    if (in_memory) {
      p.uses.push_back({SlotRef::own(0), Read, gpu::kStageCompute});
      p.table = 0;
    } else {
      p.flags = gpu::kPassNoAddress;
    }
    p.cost = cost(pc.device_class);
    p.cut = CutAxis{"rows", kFinest, std::nullopt};
    if (sized) {  // by counts of its own: the lowering's are the whole picture's
      std::erase_if(p.cost->counts, [](const auto& c) { return c.name == graph::kTexels; });
      for (auto& c : p.cost->counts) c.name = numbered(c.name.c_str(), k);
      p.cut->extent = numbered("rows", k);
    }
    f.passes.push_back(std::move(p));
  }
  return f;
}

/// What cost() is charged by. Each row is alike, so none is dearer than the counts' share of it.
std::vector<Count> counts(const Shader& shader, const Passes* passes, std::uint32_t width, std::uint32_t height) {
  const auto of = [](std::string name, std::uint64_t each, std::uint32_t w, std::uint32_t h) {
    const std::uint64_t row = std::min(each, (std::uint64_t(1) << 52) / w / h) * w;
    return Count{std::move(name), row * h, row};
  };
  const std::uint64_t operations = shader.row->operations(), reads = shader.row->texture_reads();
  if (!passes || !passes->sized) return {{"rows", height, 1}, of("operations", operations, width, height), of("reads", reads, width, height)};
  std::vector<Count> all;
  for (std::uint32_t k = 0; k < passes->each.size(); ++k) {
    const auto [w, h] = passes->each[k];
    all.push_back({numbered("rows", k), h, 1});
    all.push_back(of(numbered("operations", k), operations + 32, w, h));  // and what a texel costs however little is done (cost)
    all.push_back(of(numbered("reads", k), reads, w, h));
  }
  return all;
}

/// A shader too much for the device is refused here, in words of use to its author.
bool fits(const FitContext& c) {
  if (!c.hard_ceiling_ps || !c.frame) return true;
  const FrameData* d = context(c.frame).producers.shaders.get();
  const FrameData::Call* call = d ? d->find(c.nodes.front()->params[kCall].hash) : nullptr;
  if (!call) return true;  // sizes() says so
  const Shader& shader = d->package().shaders()[call->shader];
  const FinestDispatches all = c.finest(counts(shader, call->passes.get(), c.width, c.height));
  if (!all.error.empty()) return true;
  const auto dearest = std::max_element(all.passes.begin(), all.passes.end(), [](const FinestDispatch& a, const FinestDispatch& b) { return a.ps < b.ps; });
  if (dearest->ps <= c.hard_ceiling_ps) return true;
  c.misfit = {"the shader \"" + shader.name + "\" may take " + std::to_string(shader.row->operations()) + " operations and " + std::to_string(shader.row->texture_reads()) +
                  " texel reads at one pixel, more than this machine's GPU is given time for at " + std::to_string(c.width) + " x " + std::to_string(c.height) +
                  "; lower the limits of its loops, or draw it smaller",
              std::uint32_t(dearest - all.passes.begin()), dearest->ps, c.hard_ceiling_ps, false};
  return false;
}

Sizes sizes(const SizeContext& c, const Impl& im) {
  Sizes s;
  try {
    const FrameData& d = data_of(c.frame);
    const FrameData::Call& call = call_of(d, *c.nodes.front());
    const Shader& shader = d.package().shaders()[call.shader];
    if (pipeline_of(im, shader) < 0) {
      s.error = "the shader \"" + shader.name + "\" is not among those its registry was made for";
      return s;
    }
    const auto& params = c.nodes.front()->params;
    if (params[kPasses].u != (call.passes ? call.passes->each.size() : 0) || params[kSized].u != (call.passes && call.passes->sized)) {
      s.error = "the graph and the frame's data differ in the passes of the shader \"" + shader.name + "\"";
      return s;
    }
    s.counts = counts(shader, call.passes.get(), c.width, c.height);
    s.slots.assign(c.fragment.slots.size(), 0);
    s.extents.assign(c.fragment.slots.size(), {0, 0});
    const std::size_t scratch = params[kInMemory].u ? 1 : 0;
    if (scratch) s.slots[0] = 4 * call.words.size() + 8 * std::max<std::size_t>(held_handles(shader), 1);
    for (std::size_t k = scratch; call.passes && k < s.extents.size(); ++k) s.extents[k] = call.passes->each[k - scratch];
  } catch (const std::exception& e) {
    s.error = e.what();
  }
  return s;
}

/// The handles of a call's fields, in their order: of its textures to `put`, of what lies beside its numbers to `beside`.
/// A texture is one that the package holds or an input of the node's (`made`, by its place among them).
template <class Made, class Put, class Beside>
void put_handles(const Shader& shader, const FrameData::Call& call, std::span<const std::uint64_t> held, Made&& made, Put&& put, Beside&& beside) {
  std::size_t texture = 0, sampler = 0;
  std::uint32_t inputs = 0;
  const auto next = [&]() -> std::uint64_t {
    const std::int64_t place = call.images[texture];
    if (place < 0 && call.of->again(texture)) --inputs;
    ++texture;
    return place < 0 ? made(inputs++) : held[std::size_t(place)];
  };
  if (const auto* fields = shader.row->fields())
    for (const S::ShaderField* f : *fields) {
      if (f->type() == S::ShaderFieldType::Sampler) beside(call.samplers[sampler++]);
      else if (f->type() == S::ShaderFieldType::Texture || f->type() == S::ShaderFieldType::TextureUint) put(next());
      else if (eval::grid_axes(f->type()))
        for (std::uint32_t k = 0; k < scene::kFieldTextures; ++k) beside(next());
    }
}

void record(RecordContext& c, const Impl& im) {
  const FrameData& d = data_of(c.frame);
  const Node& node = *c.nodes.front();
  const FrameData::Call& call = call_of(d, node);
  const Shader& shader = d.package().shaders()[call.shader];
  const bool in_memory = node.params[kInMemory].u;
  std::span<const std::uint64_t> held;  // the handles of the pictures the package holds
  if (std::any_of(call.images.begin(), call.images.end(), [](std::int64_t p) { return p >= 0; })) {
    held = d.residents()->pin(c);
    if (held.size() != d.residents()->size()) return;  // refused
  }
  gpu::PassEncoder* e = c.open();
  if (!e) return;
  // The uses in plan()'s order: the picture, a texture for each that the frame makes, what the pass before wrote, the
  // output, the values.
  const std::uint32_t first = im.picture ? 1 : 0, output = std::uint32_t(c.uses.size()) - (in_memory ? 2 : 1);
  const Passes* passes = call.passes.get();
  const std::uint32_t pass = c.template_index;
  const auto [width, height] = passes ? passes->each[pass] : std::array{c.width, c.height};
  const std::uint32_t rows = c.chunk.end ? std::uint32_t(c.chunk.end - c.chunk.begin) : height, from = c.chunk.end ? std::uint32_t(c.chunk.begin) : 0;
  std::array<std::uint32_t, 32> push{0, from, width, rows};
  std::size_t at = 4;
  if (passes) {
    const auto both = [](std::array<std::uint32_t, 2> e) { return e[0] | e[1] << 16; };
    const std::uint32_t before = pass ? both(passes->each[pass - 1]) : im.picture ? both({c.width, c.height}) : 0;
    for (const std::uint32_t w : {both({width, height}), both({c.width, c.height}), call.of->seed, before, pass, std::uint32_t(passes->each.size())}) push[at++] = w;
  } else {
    for (const std::uint32_t w : {c.width, c.height, call.of->seed, scene::reach_pixels(*call.of, c.height, d.frame_height())}) push[at++] = w;
  }
  const auto put = [&](std::uint64_t v) {
    if (at + 2 > push.size()) throw std::logic_error("package shaders: a pushed block past its room");
    std::memcpy(&push[at], &v, 8);
    at += 2;
  };
  std::byte* held_at = nullptr;  // in memory
  if (in_memory) {
    const TableRow row = c.table(*e);
    if (row.bytes.empty()) return;  // the recording has stopped
    std::memcpy(row.bytes.data(), call.words.data(), call.words.size() * 4);
    held_at = row.bytes.data() + call.words.size() * 4;
    put(row.address);
  } else {
    if (call.words.size() > push.size() - at) throw std::logic_error("package shaders: values past the pushed block's room");
    std::copy(call.words.begin(), call.words.end(), push.begin() + std::ptrdiff_t(at));
    at += call.words.size();
  }
  const auto beside = [&](std::uint64_t handle) {
    if (!in_memory) return put(handle);
    std::memcpy(held_at, &handle, 8);
    held_at += 8;
  };
  put_handles(shader, call, held, [&](std::uint32_t made) { return e->handle(c.uses[first + made][0]); }, put, beside);
  put(e->handle(c.uses[output][0]));
  put(im.picture ? e->handle(c.uses[0][0]) : 0);
  if (passes) put(pass ? e->handle(c.uses[output - 1][0]) : im.picture ? e->handle(c.uses[0][0]) : 0);
  e->dispatch(c.pipelines[std::size_t(pipeline_of(im, shader))], push.data(), std::uint32_t(at * 4), (width + 7) / 8, (rows + 7) / 8);
  e->end();
}

/// A shader's paint (cpp/shaderc/src/wrapper.h): its pixels in memory, and its values there too.
enum PaintParam : std::uint32_t { kPaintCall, kTurn, kFrom, kBoxTurn, kPaintWidth, kPaintHeight };
std::array<std::uint32_t, 2> extent(const Node& n) { return {n.params[kPaintWidth].u, n.params[kPaintHeight].u}; }

Fragment plan_paint(std::span<const NodeShape> shapes, const PlanContext& pc) {
  using enum gpu::Access;
  Fragment f;
  f.slots = {{"values", gpu::SlotKind::Bytes, gpu::Memory::Stream}};
  PassTemplate p;
  p.name = shapes[0].kind;
  p.kind = gpu::PassKind::Compute;
  for (std::size_t e = 0; e < shapes[0].inputs[0].size(); ++e) p.uses.push_back({SlotRef::input(0, std::int32_t(e)), Read, gpu::kStageCompute});
  p.uses.push_back({SlotRef::output(), Write, gpu::kStageCompute});
  p.uses.push_back({SlotRef::own(0), Read, gpu::kStageCompute});
  p.table = 0;
  p.cost = cost(pc.device_class);
  std::erase_if(p.cost->counts, [](const auto& c) { return c.name == graph::kTexels; });  // the node has no raster; paint_counts has it
  p.cut = CutAxis{"rows", kFinest, std::nullopt};
  f.passes.push_back(std::move(p));
  return f;
}
/// Whether a paint is asked at up to sixteen places of a pixel (shaderc's shipped_paint): not one that draws its own edges, nor one so dear
/// that the thinnest strip of a wide picture would last a tenth of a second so. It hangs on the shader alone, so that a picture's size doesn't
/// change how its edges look.
constexpr std::uint64_t kPlaces = 16, kPaintAcross = 4096;
bool asked_often(const Shader& shader) {
  const std::uint64_t each = shader.row->operations() * operation_price(gpu::DeviceClass::AppleTile).value() + shader.row->texture_reads() * read_price().value();
  return !(shader.row->reads() & eval::kAskedOnce) && each < 100'000'000'000'000 / (kPlaces * kFinest * kPaintAcross);
}
std::vector<Count> paint_counts(const Shader& shader, std::array<std::uint32_t, 2> size) {
  auto all = counts(shader, nullptr, size[0], size[1]);
  if (asked_often(shader))
    for (std::size_t k : {1, 2}) all[k].total *= 6, *all[k].worst *= kPlaces;  // four, and the rest along the edges
  const std::uint64_t row = 32 * std::uint64_t(size[0]);
  all[1].total += row * size[1], *all[1].worst += row;
  return all;
}

bool fits_paint(const FitContext& c) {
  if (!c.hard_ceiling_ps || !c.frame) return true;
  const FrameData* d = context(c.frame).producers.shaders.get();
  const FrameData::Call* call = d ? d->find(c.nodes.front()->params[kPaintCall].hash) : nullptr;
  if (!call) return true;  // sizes() says so
  const Shader& shader = d->package().shaders()[call->shader];
  const auto size = extent(*c.nodes.front());
  const FinestDispatches all = c.finest(paint_counts(shader, size));
  if (!all.error.empty() || all.passes.at(0).ps <= c.hard_ceiling_ps) return true;
  c.misfit = {"the paint \"" + shader.name + "\" may take " + std::to_string(shader.row->operations()) + " operations and " + std::to_string(shader.row->texture_reads()) +
                  " texel reads at one pixel, more than this machine's GPU is given time for at " + std::to_string(size[0]) + " x " + std::to_string(size[1]) +
                  "; lower the limits of its loops, or draw the shape smaller",
              0, all.passes[0].ps, c.hard_ceiling_ps, false};
  return false;
}

Sizes sizes_paint(const SizeContext& c, const Impl& im) {
  Sizes s;
  try {
    const FrameData& d = data_of(c.frame);
    const FrameData::Call& call = call_of(d, *c.nodes.front());
    const Shader& shader = d.package().shaders()[call.shader];
    if (pipeline_of(im, shader) < 0) {
      s.error = "the paint \"" + shader.name + "\" is not among the shaders its registry was made for";
      return s;
    }
    s.counts = paint_counts(shader, extent(*c.nodes.front()));
    s.slots = {4 * call.words.size() + 8 * std::max<std::size_t>(held_handles(shader), 1)};
  } catch (const std::exception& e) {
    s.error = e.what();
  }
  return s;
}

void record_paint(RecordContext& c, const Impl& im) {
  const FrameData& d = data_of(c.frame);
  const Node& node = *c.nodes.front();
  const FrameData::Call& call = call_of(d, node);
  const Shader& shader = d.package().shaders()[call.shader];
  std::span<const std::uint64_t> held;
  if (std::any_of(call.images.begin(), call.images.end(), [](std::int64_t p) { return p >= 0; })) {
    held = d.residents()->pin(c);
    if (held.size() != d.residents()->size()) return;  // refused
  }
  gpu::PassEncoder* e = c.open();
  if (!e) return;
  const auto [width, height] = extent(node);
  const std::uint32_t first = c.chunk.end ? std::uint32_t(c.chunk.begin) : 0, rows = c.chunk.end ? std::uint32_t(c.chunk.end - c.chunk.begin) : height;
  std::array<std::uint32_t, 32> push{};
  std::memcpy(&push[0], node.params[kTurn].f.data(), 16);
  std::memcpy(&push[4], node.params[kFrom].f.data(), 16);
  std::memcpy(&push[8], node.params[kBoxTurn].f.data(), 16);
  push[12] = width, push[13] = rows, push[14] = first | (asked_often(shader) ? 0 : 1u << 31), push[15] = call.of->seed;
  std::size_t at = 16;
  const auto put = [&](std::uint64_t v) {
    if (at + 2 > push.size()) throw std::logic_error("package shaders: a paint's pushed block past its room");
    std::memcpy(&push[at], &v, 8);
    at += 2;
  };
  const TableRow row = c.table(*e);
  if (row.bytes.empty()) return;  // the recording has stopped
  std::memcpy(row.bytes.data(), call.words.data(), call.words.size() * 4);
  std::byte* held_at = row.bytes.data() + call.words.size() * 4;
  const auto beside = [&](std::uint64_t handle) {
    std::memcpy(held_at, &handle, 8);
    held_at += 8;
  };
  put(row.address);
  put_handles(shader, call, held, [&](std::uint32_t made) { return e->handle(c.uses[made][0]); }, put, beside);
  put(e->address(c.uses[c.uses.size() - 2][0]));
  e->dispatch(c.pipelines[std::size_t(pipeline_of(im, shader))], push.data(), std::uint32_t(at * 4), (width + 7) / 8, (rows + 7) / 8);
  e->end();
}

}  // namespace

void ensure_texel_forms(Registry& r) {
  std::string error;
  regions::add_package_picture(r), pictures::ensure_map_form(r);
  for (std::size_t f = 0; f < kTexels; ++f) {
    if (r.form(texel_form(f))) continue;
    Component c;
    c.name = "texels";
    c.format = kFormats[f];
    c.usage = gpu::kTexStorage | gpu::kTexSampled | gpu::kTexCopySrc;
    require(r.add_form({texel_form(f), {c}, f < 3 ? "roundHalf" : "exact"}, &error), error);
  }
}

void register_kinds(Registry& r) {
  std::string error;
  ensure_texel_forms(r);
  {
    regions::add_shader_paint(r);
    NodeKind k;
    k.id = kPackagePaint;
    k.stage = Stage::Data;
    k.inputs = {textures()};
    k.params = {param("call", ParamType::Hash)};
    for (const char* name : {"turn", "from", "box_turn"}) k.params.push_back(param(name, ParamType::F32)), k.params.back().count = 4;
    k.params.push_back(param("width", ParamType::U32)), k.params.push_back(param("height", ParamType::U32));
    k.output = fixed(ProductType{Domain::Data, Structure::Records, Coverage::None, {}});
    k.reuse = Reuse::Shared;
    require(r.add_kind(std::move(k), &error), error);
  }
  for (const char* id : {kPackageEffect, kPackageFilter}) {
    NodeKind k;
    k.id = id;
    k.stage = Stage::Frame;
    PortDecl in;
    in.name = "picture";
    in.domain = Domain::DisplayLinear;
    k.inputs = {in, textures()};
    k.params = {param("call", ParamType::Hash), derived("in_memory"), derived("passes"), derived("sized")};
    k.output = as_port(0);
    if (id == kPackageFilter) {
      // In pixels it follows from the frame's height, which no parameter holds.
      k.reach = [](std::span<const Value>) { return 16384u; };
      k.entity = EntityRule::Keep;
    }
    require(r.add_kind(std::move(k), &error), error);
  }
  for (std::size_t f = 0; f < kTexels; ++f) {
    NodeKind k;
    k.id = package_texel_kind(S::TexelFormat(f));
    k.stage = Stage::Data;
    k.inputs = {textures()};
    k.params = {param("call", ParamType::Hash), derived("in_memory"), derived("passes"), derived("sized"), param("width", ParamType::U32), param("height", ParamType::U32)};
    k.output = [](const TypeArgs& a) {
      ProductType t;
      t.raster.grid = Grid::extent(a.params[kWidth].u, a.params[kHeight].u);
      return t;
    };
    k.reuse = Reuse::Shared;
    require(r.add_kind(std::move(k), &error), error);
  }
  std::vector<std::string> made;  // by TexelFormat: a view's map, which texel_forms has too, is no field's
  for (std::size_t f = 0; f < kTexels; ++f) made.push_back(texel_form(f));
  register_held(r, made);
}

void add_shaders(Registry& r, std::shared_ptr<const Package> package) {
  if (!package) return;
  const auto add = [&](const std::string& kind, const std::string& form, gpu::Format format, bool picture, const auto& of) {
    Impl im;
    im.package = package;
    im.picture = picture;
    im.format = format;
    im.pipeline.assign(package->shaders().size(), -1);
    Implementation i;
    for (std::size_t k = 0; k < package->shaders().size(); ++k) {
      const Shader& s = package->shaders()[k];
      if (!of(s)) continue;
      im.pipeline[k] = std::int64_t(i.exec.pipelines.size());
      i.exec.modules.push_back(s.module);
      i.exec.pipelines.push_back(gpu::ComputePipelineDesc{s.module, s.module->entries[0].name, kind + "." + s.name});
    }
    if (i.exec.pipelines.empty()) return;
    i.kind = i.id = i.group = kind;
    i.classes = {gpu::DeviceClass::AppleTile, gpu::DeviceClass::VulkanCore};
    i.forms = {form, "", {}};
    if (picture) i.forms.inputs.push_back(regions::picture_forms());
    i.forms.inputs.push_back(texel_forms());
    const auto shared = std::make_shared<const Impl>(std::move(im));
    if (kind == kPackagePaint) {
      i.exec.plan = plan_paint;
      i.exec.outputs = [](const SizeContext& c) {
        const auto [w, h] = extent(*c.nodes.front());
        return std::vector<std::vector<std::uint64_t>>{{8 * std::uint64_t(w) * h}};
      };
      i.exec.sizes = [shared](const SizeContext& c) { return sizes_paint(c, *shared); };
      i.exec.fits = fits_paint;
      i.exec.record = [shared](RecordContext& c) { record_paint(c, *shared); };
    } else {
      i.exec.plan = [shared](std::span<const NodeShape> s, const PlanContext& pc) { return plan(s, pc, *shared); };
      i.exec.sizes = [shared](const SizeContext& c) { return sizes(c, *shared); };
      i.exec.fits = fits;
      i.exec.record = [shared](RecordContext& c) { record(c, *shared); };
    }
    std::string error;
    require(r.add_implementation(std::move(i), &error), error);
    for (const gpu::DeviceClass c : {gpu::DeviceClass::AppleTile, gpu::DeviceClass::VulkanCore}) require(r.prefer(kind, c, {kind}, &error), error);
  };
  add(kPackageEffect, regions::kPackagePicture, gpu::Format::RGBA16Float, true, [](const Shader& s) { return s.point == S::ShaderPoint::FrameEffect; });
  add(kPackageFilter, regions::kPackagePicture, gpu::Format::RGBA16Float, true, [](const Shader& s) { return s.point == S::ShaderPoint::FrameFilter; });
  add(kPackagePaint, regions::kShaderPaint, gpu::Format::Undefined, false, [](const Shader& s) { return s.point == S::ShaderPoint::Paint; });
  for (std::size_t f = 0; f < kTexels; ++f) add(package_texel_kind(S::TexelFormat(f)), texel_form(f), kFormats[f], false, [&](const Shader& s) { return s.formats.count(S::TexelFormat(f)) > 0; });
}

namespace {

/// What the formula surfaces of a frame read of fields, those of its views from other times too.
std::vector<scene::FrameTexture> fields_of(const scene::FrameDescription& d) {
  auto all = scene::surface_fields(*d.scene3);
  if (d.around)
    for (const scene::KeyView& k : d.around->keys)
      for (auto& t : scene::surface_fields(*k.seen->scene3)) all.push_back(std::move(t));
  return all;
}

/// Every call of a frame, those of the textures the others read before them.
template <class F>
void each_call(const scene::FrameDescription& d, F&& f) {
  std::set<ir::Hash> had;
  const auto visit = [&](auto&& self, const std::shared_ptr<const scene::ShaderCall>& c) -> void {
    if (!had.insert(c->hash).second) return;
    for (const auto& t : c->textures)
      if (t.maker()) self(self, t.made ? t.made : t.field->maker);
    f(c);
  };
  for (const auto& c : scene::material_calls(*d.scene3)) visit(visit, c);
  if (d.around)  // what fades a thing at another time (scene::KeyView)
    for (const scene::KeyView& k : d.around->keys)
      for (const auto& c : scene::material_calls(*k.seen->scene3)) visit(visit, c);
  for (const auto& c : scene::space_calls(*d.scene3)) visit(visit, c);
  for (const auto& c : scene::paint_calls(d)) visit(visit, c);
  for (const auto& c : d.effects) visit(visit, c);
  for (const auto& t : fields_of(d))
    if (t.maker()) visit(visit, t.field->maker);
}
/// The textures of a call that its fields hold, each with whether its field holds colours.
template <class F>
void each_picture(const scene::ShaderCall& c, const S::BakedShader& row, F&& f) {
  std::size_t t = 0;
  if (!row.fields()) return;
  for (const S::ShaderField* x : *row.fields())
    if (x->type() == S::ShaderFieldType::Texture || x->type() == S::ShaderFieldType::TextureUint) f(c.textures[t++], x->color() && c.point != S::ShaderPoint::Paint);  // a paint works on colours as they are encoded
    else if (eval::grid_axes(x->type()))
      for (std::uint32_t k = 0; k < scene::kFieldTextures; ++k) f(c.textures[t++], false);
}
/// What the package holds of the textures a frame's shaders read, by kind, sorted, so that frames which read the same ones
/// read one set.
struct Held {
  std::vector<ir::Hash> colors, numbers;
  std::vector<std::shared_ptr<const scene::FieldSample>> samples;

  /// Where one is among them all.
  std::size_t place(const scene::ShaderCall::Texture& t, bool color) const {
    if (t.sample) return colors.size() + numbers.size() + std::size_t(std::ranges::lower_bound(samples, t.sample->hash, {}, &scene::FieldSample::hash) - samples.begin());
    const auto& all = color ? colors : numbers;
    return std::size_t(std::ranges::lower_bound(all, t.image) - all.begin()) + (color ? 0 : colors.size());
  }
};
Held held_of(const scene::FrameDescription& d, const Package& package) {
  std::array<std::set<ir::Hash>, 2> all;
  std::map<ir::Hash, std::shared_ptr<const scene::FieldSample>> samples;
  each_call(d, [&](const std::shared_ptr<const scene::ShaderCall>& c) {
    const std::int64_t at = package.find(*c);
    if (at < 0) return;
    each_picture(*c, *package.shaders()[std::size_t(at)].row, [&](const scene::ShaderCall::Texture& t, bool color) {
      if (t.sample) samples.emplace(t.sample->hash, t.sample);
      else if (!t.maker() && !t.view) all[color ? 0 : 1].insert(t.image);
    });
  });
  for (const auto& t : fields_of(d))
    if (t.sample) samples.emplace(t.sample->hash, t.sample);
  Held out{{all[0].begin(), all[0].end()}, {all[1].begin(), all[1].end()}, {}};
  for (auto& [_, s] : samples) out.samples.push_back(std::move(s));
  return out;
}

}  // namespace

std::vector<loop::ResidentRequest> pictures(const scene::FrameDescription& d, const Package& package, const ResourceFn& resources) {
  auto [colors, numbers, samples] = held_of(d, package);
  std::vector<loop::ResidentRequest> all;
  if (!colors.empty()) all.push_back(pictures::request(pictures::Kind::Color, std::move(colors), resources));
  if (!numbers.empty()) all.push_back(pictures::request(pictures::Kind::Numbers, std::move(numbers), resources));
  if (!samples.empty()) all.push_back(field_samples(samples, resources));
  return all;
}

FrameData::FrameData(const scene::FrameDescription& d, std::shared_ptr<const Package> package, std::shared_ptr<const loop::ResidentSet> residents,
                     std::size_t first, const loop::ResidentStore& store, std::array<std::uint32_t, 2> output)
    : package_(std::move(package)), residents_(std::move(residents)), frame_height_(d.view->frame_size[1]) {
  if (!package_) throw std::invalid_argument("a frame of a package's shaders needs the package's");
  const Held held = held_of(d, *package_);
  for (const auto& t : fields_of(d)) {
    if (!t.sample) continue;
    if (!residents_) throw std::invalid_argument("a frame's fields were not asked for");
    samples_.emplace(t.sample->hash, residents_->place(first + held.place(t, false)));
  }
  each_call(d, [&](const std::shared_ptr<const scene::ShaderCall>& c) {
    const std::int64_t at = package_->find(*c);
    if (at < 0) throw std::invalid_argument("the package holds no code of a shader its frame calls (program " + c->program.hex() + ")");
    Call call;
    call.of = c;
    call.shader = std::uint32_t(at);
    const S::BakedShader& row = *package_->shaders()[call.shader].row;
    for (std::size_t k = 0; k < c->moments(); ++k) {
      auto& words = k ? call.later.emplace_back() : call.words;
      words = scene::params_words(row, *c, k);
      words.resize(words.size() + words.size() % 2);
    }
    call.passes = package_->passes(*c, output[0], output[1], frame_height_);
    each_picture(*c, row, [&](const scene::ShaderCall::Texture& t, bool color) {
      if (t.maker() || t.view) return call.images.push_back(-1);
      if (!residents_) throw std::invalid_argument("a frame's pictures were not asked for");
      call.images.push_back(residents_->place(first + held.place(t, color)));
    });
    for (const auto& s : c->samplers) call.samplers.push_back(store.sampler({gpu::Wrap(s.u), gpu::Wrap(s.v), !s.smooth}));
    calls_.emplace(c->hash, std::move(call));
  });
}

const FrameData::Call* FrameData::find(const ir::Hash& h) const {
  const auto at = calls_.find(h);
  return at == calls_.end() ? nullptr : &at->second;
}

}  // namespace palladion::render::package
