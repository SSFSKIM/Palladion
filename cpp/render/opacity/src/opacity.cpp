#include "palladion/render/opacity/opacity.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <map>
#include <optional>
#include <stdexcept>
#include <utility>

#include "palladion/eval/shaders.h"
#include "palladion/eval/tables.h"
#include "palladion/graph/today.h"
#include "palladion/render/exprnodes/layout.h"
#include "palladion/render/package/node.h"
#include "palladion/render/regions/context.h"
#include "palladion/render/rows/rows.h"
#include "palladion/render/shapes/faces.h"
#include "palladion/render/view3d/view.h"
#include "palladion/scene/cutting.h"
#include "palladion/shaders/pld_opacity_shaders.h"

namespace palladion::render::opacity {
namespace {
using namespace graph;
namespace S = schema;
using U = std::uint32_t;
using Bytes = std::uint64_t;
using enum gpu::Access;

// ---- What the kernels read: opacity_asks.slang's, view3d/opacity_alone.slang's and opacity/groups.slang's -----------------------
constexpr U kMostCodes = 64, kAskWords = 6, kMostLooks = 65535, kThreads = 64, kMostGroups = 32768;
struct Head {
  U draws = 0, codes = 0, frame = 0, pad = 0;
  U list[kMostCodes][2] = {};
  U count[kMostCodes] = {};
  U most[kMostCodes] = {};
};
static_assert(sizeof(Head) == 16 + 16 * kMostCodes);
struct Frame {
  float scene[3], picture, eye[3], perspective, ahead[3];
  U looks = 0, places = 0, placed = 0, pad[2] = {}, step[rays::kMoments] = {};
};
static_assert(sizeof(Frame) == 96);
struct Shape {
  Bytes vertices = 0, indices = 0;
  U vertices_of = 0, indices_of = 0;
};
static_assert(sizeof(Shape) == 24);
struct Copies {
  float space[12], below[12];
  U source = 0, matrices = 0, first = 0, rows = 0;
};
static_assert(sizeof(Copies) == 112);
struct Look {
  view3d::abi::ImageHead head{};
  U shapes = 0, shape_count = 0, values = 0, value_steps = 1, value_words = 0, value_rows = 1, copies = 0, copy_count = 0;
  float base[3] = {}, opacity = 1;
  U own = 0, own_base = UINT32_MAX, own_opacity = UINT32_MAX, cut = 0;
  float inside[12] = {};
};
static_assert(sizeof(view3d::abi::ImageHead) == 48 && sizeof(Look) == 160);
struct OwnNumber {  // copy_values.slang's Field, and where the rows' numbers are
  U word = 0, how = 0;
  float low = 0, high = 0;
  U at = 0, apart = 0;
};
struct Slab {
  U x, y, z, entries;
};
struct HandlesPush {
  Bytes handles, asks;
  U count, pad = 0;
};
struct RowsPush {
  Bytes asks, own;
  U fields, count, from, to, words, steps, rows, pad = 0;
};
struct GroupsPush {
  Bytes asks, slabs, cuts;
};
static_assert(sizeof(HandlesPush) == shaders::push::groups::gHandles::size && sizeof(RowsPush) == shaders::push::groups::gRows::size && sizeof(GroupsPush) == shaders::push::groups::gGroups::size);
struct AlonePush {  // cpp/shaderc/src/wrapper.cpp's kOpacityPush
  Bytes asks, sources, words, slab;
  U first, code;
};

constexpr U words(Bytes b) { return U(b / sizeof(U)); }
constexpr Bytes even(Bytes b) { return (b + 15) & ~Bytes(15); }
constexpr U kMostSlabs = 128;
static_assert(kMostSlabs >= kMostCodes);
// What finding a place takes, beside the author's code: a quarter of what a view's point does, which is worked out for light too.
constexpr Bytes kPlaceOperations = 200;

bool sees_through(const scene::Draw3& d) { return d.shader && d.translucent; }

/// The shaders' calls of a frame that something see-through wears, each once, in the order of the draws: what `textures` has the textures of.
std::vector<std::shared_ptr<const scene::ShaderCall>> calls_of(const scene::Scene3& s) {
  std::vector<std::shared_ptr<const scene::ShaderCall>> out;
  std::map<ir::Hash, U> had;
  s.each_draw([&](U, const scene::Draw3& d) {
    if (sees_through(d) && had.emplace(d.shader->hash, U(out.size())).second) out.push_back(d.shader);
  });
  return out;
}

const view3d::FrameData& view_of(const void* frame) {
  const auto& p = regions::FrameContext::from(frame).producers;
  if (!p.view || !p.shaders) throw std::invalid_argument("the opacity of surfaces that wear shaders needs the frame's view and its shaders");
  return *p.view;
}
const package::FrameData& shaders_of(const void* frame) { return *regions::FrameContext::from(frame).producers.shaders; }

/// How a frame's part of the work lies. Made anew for each callback: a walk over the draws.
struct Lie {
  struct Call {
    const package::FrameData::Call* of;
    U code = 0;        // of this node's lists
    U values = 0;      // words, of the first step
    U words = 0;       // of a step's, handles and all
    std::vector<std::array<U, 2>> made;  // of the textures that shaders make: the word among them, and which input
  };
  struct Worn {
    U draw = 0, call = 0;
    U shapes = 0;                  // the first of them
    U copies = 0, copy_count = 0;  // of `copies`
    U fields = 0, field_count = 0, rows = 0, own = 0;  // of copies with numbers of their own: words, and which of the tables has them; `own`: where their blocks begin
  };
  std::vector<Call> calls;
  std::vector<Worn> looks;
  std::vector<U> codes;  // of each shader its place in the frame's package
  U inputs = 0;          // textures that shaders make
  U shapes = 0;
  std::vector<std::pair<std::size_t, U>> copies;  // each a scene of the asker's, and which of its rays::Casters::copies
  std::vector<std::shared_ptr<const eval::RowWork>> tables;
  std::vector<OwnNumber> numbers;
  std::vector<std::array<U, 2>> cuts;  // GroupsPush::cuts'
  U placed = 0;                        // OpacityFrame's
  Bytes draws = 0, frame = 0, looks_at = 0, shapes_at = 0, copies_at = 0, places_at = 0, transforms_at = 0, numbers_at = 0, cuts_at = 0, values_at = 0;
  Bytes given = 0, rows_at = 0, lists = 0, bytes = 0;
  U slabs() const { return cuts.back()[1]; }
  U made() const {
    U n = 0;
    for (const Call& c : calls) n += U(c.made.size() * c.of->of->moments());
    return n;
  }
};

const S::BakedShader& row_of(const package::FrameData& shaders, const Lie& l, U code) { return *shaders.package().shaders()[l.codes[code]].row; }
Bytes place_ps(const S::BakedShader& row, gpu::DeviceClass cls) {
  const long double fs = (long double)(row.operations() + kPlaceOperations) * package::operation_price(cls).value() + (long double)row.texture_reads() * package::read_price().value();
  return Bytes(std::min<long double>(fs / 1000 + 1, 1e18L));
}

Lie lie(const void* frame, Asked::Room room, Bytes bound_ps, gpu::DeviceClass cls) {
  const view3d::FrameData& view = view_of(frame);
  const package::FrameData& shaders = shaders_of(frame);
  const scene::Scene3& s = *view.source->scene3;
  if (room.scenes.empty()) throw std::invalid_argument("the opacity along rays needs the structures that they are asked of");
  Lie l;
  l.tables = rows::copies_works_of(s);
  std::map<ir::Hash, U> call_of;
  U value_words = 0;
  for (const auto& c : calls_of(s)) {
    const auto* call = shaders.find(c->hash);
    if (!call) throw std::invalid_argument("the frame's data holds no call " + c->hash.hex() + " of a surface's shader");
    const package::Shader& shader = shaders.package().shaders()[call->shader];
    // Its textures are among the node's inputs whether or not the kernels ask it.
    Lie::Call out{call, 0, 0, U(call->words.size()), {}};
    std::size_t texture = 0;
    if (const auto* fields = shader.row->fields())
      for (const S::ShaderField* f : *fields) {
        if (f->type() <= S::ShaderFieldType::Bool) continue;
        if (eval::grid_axes(f->type())) {
          for (U k = 0; k < scene::kFieldTextures; ++k, ++texture, out.words += 2) {
            if (call->images[texture] >= 0) continue;
            if (!c->again(texture)) ++l.inputs;
            out.made.push_back({out.words, l.inputs - 1});
          }
          continue;
        }
        if (f->type() != S::ShaderFieldType::Sampler && call->images[texture++] < 0) out.made.push_back({out.words, l.inputs++});
        out.words += 2;
      }
    if (!shader.opacity) continue;
    out.code = U(std::ranges::find(l.codes, call->shader) - l.codes.begin());
    if (out.code == l.codes.size()) l.codes.push_back(call->shader);
    out.values = value_words, value_words += out.words * U(c->moments());
    call_of.emplace(c->hash, U(l.calls.size()));
    l.calls.push_back(std::move(out));
  }
  if (l.codes.size() > kMostCodes) throw std::invalid_argument("the frame's see-through surfaces wear " + std::to_string(l.codes.size()) + " different shaders; rays ask at most " + std::to_string(kMostCodes));
  U row_words = 0;
  s.each_draw([&](U i, const scene::Draw3& d) {
    if (!sees_through(d)) return;
    const auto call = call_of.find(d.shader->hash);
    if (call == call_of.end()) return;
    const auto* surface = view.view3d.list->surface(i);
    if (d.kind != scene::Draw3::Kind::Mesh && !surface) return;  // without a triangle
    Lie::Worn w;
    w.draw = i, w.call = call->second;
    if (d.copied) {
      w.copies = U(l.copies.size());
      for (std::size_t k = 0; k < room.scenes.size(); ++k)
        for (U c = 0; c < room.scenes[k]->copies.size(); ++c)
          if ((room.scenes[k]->copies[c].index & 0xffffffu) == i) l.copies.push_back({k, c}), ++w.copy_count;
      if (!w.copy_count) return;  // no ray meets it
      if (!d.copied->params.empty()) {
        const rows::Layout lies = rows::layout_of(*d.copied->looks);
        const eval::RowPlan& plan = d.copied->looks->ask->plan;
        w.fields = U(l.numbers.size()), w.rows = lies.rows;
        U word = 0;
        auto at = d.copied->params.begin();
        const auto end = d.copied->params.end();
        if (const auto* fields = row_of(shaders, l, l.calls[w.call].code).fields())
          for (const S::ShaderField* f : *fields) {
            if (!eval::holds_numbers(f->type())) continue;
            for (U k = 0; k < U(f->size()) * f->elements(); ++k, ++word) {
              if (at == end || at->word != word) continue;
              const S::Vec2* range = f->range();
              l.numbers.push_back({word, U(f->type()) | (range ? 4u : 0u) | (f->color() && k % f->size() != 3 ? 8u : 0u) | at->bare << 4, range ? float(range->x()) : 0, range ? float(range->y()) : 0,
                                   U(lies.kept.at(at->value) + at->component), plan.values.at(plan.wanted.at(at->value)).width});
              ++at;
            }
          }
        w.field_count = U(l.numbers.size()) - w.fields;
        if (at != end) throw std::invalid_argument("the copies of draw " + std::to_string(i) + " have numbers of their own that their shader has no field for");
        w.own = row_words;
        const Bytes need = Bytes(l.calls[w.call].words) * w.rows * l.calls[w.call].of->of->moments();
        if (need + row_words > UINT32_MAX / 2) throw std::invalid_argument("the numbers that a frame's copies give their shaders take more than is numbered");
        row_words += U(need);
      }
    }
    w.shapes = l.shapes, l.shapes += surface ? surface->steps() : 1;
    l.looks.push_back(w);
  });
  if (l.looks.size() > kMostLooks) throw std::invalid_argument("rays go through " + std::to_string(l.looks.size()) + " things that say an opacity by a shader; one frame has at most " + std::to_string(kMostLooks) + "; many alike are copies of one (Copies)");
  U transforms = 0;
  for (std::size_t k = 0; k < room.scenes.size(); ++k)
    if (!room.scenes[k]->placed.empty()) l.placed = Asked::first_instance(room.scenes, k) + U(room.scenes[k]->placed.size()), transforms += U(room.scenes[k]->placed.size());
  // As few dispatches as the bound on one allows.
  const Bytes entries = std::max<Bytes>(room.entries, 1);
  U slabs = 0;
  const U codes = U(l.codes.size());
  for (U k = 0; k < codes; ++k) {
    Bytes most = Bytes(kThreads) * kThreads;
    while (most < entries && most < Bytes(kThreads) * 65535 && ((entries - 1) / most + 1 > kMostSlabs / codes || !bound_ps || 2 * most * place_ps(row_of(shaders, l, k), cls) <= bound_ps)) most *= 2;
    l.cuts.push_back({U(most), slabs});
    slabs += U((entries - 1) / most + 1);
  }
  l.cuts.push_back({0, slabs});
  Bytes at = sizeof(Head);
  const auto part = [&](Bytes bytes) { return std::exchange(at, even(at + bytes)); };
  l.draws = part(s.draw_count * sizeof(U)), l.frame = part(sizeof(Frame)), l.looks_at = part(l.looks.size() * sizeof(Look)), l.shapes_at = part(l.shapes * sizeof(Shape));
  l.copies_at = part(l.copies.size() * sizeof(Copies)), l.places_at = part(Bytes(l.placed) * sizeof(U)), l.transforms_at = part(Bytes(transforms) * sizeof(rays::Placed::transform));
  l.numbers_at = part(l.numbers.size() * sizeof(OwnNumber)), l.cuts_at = part(l.cuts.size() * sizeof l.cuts[0]), l.values_at = part(Bytes(value_words) * sizeof(U));
  l.given = at, l.rows_at = part(Bytes(row_words) * sizeof(U)), l.lists = at, l.bytes = at + std::max<Bytes>(codes, 1) * entries * kAskWords * sizeof(U);
  return l;
}
Bytes bound_of(const Sizes& s) { return std::ranges::find(s.counts, "opacity bound", &Count::name)->total; }

void rows_of(const scene::Mat4& m, float (&out)[12]) {
  for (int r = 0; r < 3; ++r)
    for (int k = 0; k < 4; ++k) out[4 * r + k] = m[4 * k + r];
}
/// From the space of a cut face's corners to its body's own: both stand still beside each other, so any step says it.
void inside_of(const scene::Pose& face, const scene::Pose& body, float (&out)[12]) {
  const auto a = [&](int r, int c) { return double(body.turn[std::size_t(4 * c + r)]); };
  const auto minor = [&](int r, int c) {
    const int p = (r + 1) % 3, q = (r + 2) % 3, x = (c + 1) % 3, y = (c + 2) % 3;
    return a(p, x) * a(q, y) - a(p, y) * a(q, x);
  };
  const double det = a(0, 0) * minor(0, 0) + a(0, 1) * minor(0, 1) + a(0, 2) * minor(0, 2);
  if (!(std::abs(det) > 0) || !std::isfinite(1 / det)) return;
  for (int r = 0; r < 3; ++r)
    for (int c = 0; c < 4; ++c) {
      double sum = 0;
      for (int k = 0; k < 3; ++k) sum += minor(k, r) / det * (c < 3 ? double(face.turn[std::size_t(4 * c + k)]) : face.at[std::size_t(k)] - body.at[std::size_t(k)]);
      out[4 * r + c] = float(sum);
    }
}
std::string too_dear(const package::FrameData& shaders, const Lie& l, U code) {
  const package::Shader& s = shaders.package().shaders()[l.codes[code]];
  return "the shader \"" + s.name + "\" may take " + std::to_string(s.row->operations()) + " operations and " + std::to_string(s.row->texture_reads()) + " texel reads at one place, more than this machine's GPU is given time for; lower the limits of its loops";
}

/// Which use of a run that begins at `at` each element of an input port is: an element that comes again has the first's.
std::vector<U> uses_of(const Node& node, U port, U& at) {
  const auto& list = node.inputs.at(port);
  std::vector<U> use(list.size());
  for (std::size_t i = 0; i < list.size(); ++i) {
    std::size_t same = 0;
    while (list[same].node != list[i].node) ++same;
    use[i] = same == i ? at++ : use[same];
  }
  return use;
}
}  // namespace

bool worn(const scene::Scene3& s) {
  bool any = false;
  s.each_draw([&](U, const scene::Draw3& d) { any = any || sees_through(d); });
  return any;
}
bool says(const scene::Draw3& d, const package::Package& package) {
  if (!sees_through(d)) return false;
  const std::int64_t at = package.find(*d.shader);
  return at >= 0 && package.shaders()[std::size_t(at)].opacity;
}

Inputs add_inputs(GraphBuilder& b, const scene::FrameDescription& d) {
  Inputs out;
  out.surfaces = formula_surfaces(b, *d.scene3);
  for (const auto& w : rows::copies_works_of(*d.scene3)) out.rows.push_back(Input::of(b.add(rows::kKind, {Value::of(w->hash)})));
  for (const auto& c : calls_of(*d.scene3))
    for (Input& i : made_textures(b, *c)) out.textures.push_back(std::move(i));
  return out;
}

U Asked::first_instance(std::span<const rays::Casters* const> scenes, std::size_t scene) {
  U n = 0;
  for (std::size_t k = 0; k < scene; ++k) n += scenes[k]->instances;
  return n;
}

Asked::Asked(std::shared_ptr<const package::Package> package, Executable& x, gpu::DeviceClass cls, U first, Ports ports) : package_(std::move(package)), cls_(cls), first_(first), ports_(ports) {
  const auto groups = shaders::groups();
  const auto add = [&](std::shared_ptr<const gpu::ShaderModule> m, const std::string& entry, std::string name) {
    x.pipelines.push_back(gpu::ComputePipelineDesc{std::move(m), entry, std::move(name)});
    return U(x.pipelines.size() - 1);
  };
  x.modules.push_back(groups);
  handles_ = add(groups, "csHandles", "opacity.textures"), rows_ = add(groups, "csRows", "opacity.rows"), groups_ = add(groups, "csGroups", "opacity.groups");
  for (const package::Shader& s : package_->shaders()) {
    if (s.opacity) x.modules.push_back(s.opacity);
    pipeline_.push_back(s.opacity ? std::int64_t(add(s.opacity, s.opacity->entries[0].name, "opacity." + s.name)) : -1);
  }
}

std::vector<SlotTemplate> Asked::slots() {
  return {{"opacity initial", gpu::SlotKind::Bytes, gpu::Memory::Stream}, {"opacity"}, {"opacity addresses", gpu::SlotKind::Bytes, gpu::Memory::Stream}, {"opacity groups"},
          {"opacity reported", gpu::SlotKind::Bytes, gpu::Memory::Readback}};
}

void Asked::sizes(const SizeContext& c, Room room, Sizes& s) const {
  const Node& node = *c.nodes.front();
  std::optional<Lie> made;
  try {
    made = lie(c.frame, room, c.dispatch_bound_ps, cls_);
  } catch (const std::invalid_argument& e) {
    s.error = e.what();
    return;
  }
  const Lie& l = *made;
  const view3d::FrameData& view = view_of(c.frame);
  const package::FrameData& shaders = shaders_of(c.frame);
  if (node.inputs[ports_.textures].size() != l.inputs || node.inputs[ports_.rows].size() != l.tables.size() || node.inputs[ports_.surfaces].size() != view.view3d.list->surface_groups)
    s.error = "the graph's inputs for the opacity along rays are of another frame (opacity::add_inputs)";
  else if (l.bytes / sizeof(U) > UINT32_MAX || (c.slot_bytes_limit && l.bytes > c.slot_bytes_limit))
    s.error = "the places where rays go through surfaces that shaders make see-through need more than a buffer of this machine holds";
  if (!s.error.empty()) return;
  const Bytes sources = (node.inputs[ports_.surfaces].size() + node.inputs[ports_.rows].size()) * sizeof(Bytes);
  s.slots.insert(s.slots.end(), {l.given, l.bytes, std::max<Bytes>(even(sources) + l.made() * 4 * sizeof(U), 16), std::max<Bytes>(l.slabs(), 1) * sizeof(Slab), sizeof(Head)});
  Bytes operations = 0, reads = 0, most_operations = 0, most_reads = 0;
  for (U k = 0; k < l.codes.size(); ++k) {
    const Bytes slab = std::min<Bytes>(std::max<Bytes>(room.entries, 1), l.cuts[k][0]), slabs = l.cuts[k + 1][1] - l.cuts[k][1], most = (Bytes(1) << 56) / slab / slabs;
    const S::BakedShader& row = row_of(shaders, l, k);
    const Bytes o = std::min<Bytes>(row.operations() + kPlaceOperations, most) * slab, t = std::min<Bytes>(row.texture_reads(), most) * slab;
    operations += o * slabs, reads += t * slabs, most_operations = std::max(most_operations, o), most_reads = std::max(most_reads, t);
  }
  Bytes blocks = 0, most_blocks = 0;
  for (const Lie::Worn& w : l.looks)
    if (w.field_count) blocks += Bytes(w.rows) * l.calls[w.call].words, most_blocks = std::max(most_blocks, Bytes(w.rows) * l.calls[w.call].words);
  s.counts.insert(s.counts.end(), {{"opacity slabs", std::max(l.slabs(), 1u), 1}, {"opacity operations", operations, most_operations}, {"opacity reads", reads, most_reads}, {"opacity words", blocks, most_blocks}, {"opacity bound", c.dispatch_bound_ps, std::nullopt}});
}

void Asked::put(const CpuContext& c, Room room, U step) const {
  const view3d::FrameData& view = view_of(c.frame);
  const package::FrameData& shaders = shaders_of(c.frame);
  const scene::Scene3& s = *view.source->scene3;
  const Lie l = lie(c.frame, room, bound_of(c.sizes), cls_);
  const std::span<std::byte> to = c.stream[first_ + Initial];
  if (to.size() < l.given) throw std::logic_error("opacity: a frame's part is laid out in two ways");
  std::memset(to.data(), 0, to.size());
  const auto put = [&](Bytes at, const auto& v) { std::memcpy(to.data() + at, &v, sizeof v); };
  const Bytes entries = std::max<Bytes>(room.entries, 1);
  Head h;
  h.draws = words(l.draws), h.codes = U(l.codes.size()), h.frame = words(l.frame);
  for (U k = 0; k < h.codes; ++k) h.list[k][0] = words(l.lists + k * entries * kAskWords * sizeof(U)), h.list[k][1] = U(entries);
  put(0, h);

  const auto& steps = view.source->view->steps;
  const view3d::SurfaceCamera camera = view3d::surface_camera(steps[std::min<std::size_t>(step, steps.size() - 1)], view.width, view.height, 0);
  Frame f{};
  for (std::size_t k = 0; k < 3; ++k) f.scene[k] = float(s.origin[k]), f.eye[k] = camera.origin[k];
  // What a pixel's step across is as long as at one metre, and the way straight ahead: the one that both of a pixel's steps are square to.
  const auto& x = camera.across;
  const auto& y = camera.down;
  float axis[3] = {y[1] * x[2] - y[2] * x[1], y[2] * x[0] - y[0] * x[2], y[0] * x[1] - y[1] * x[0]};
  const float size = std::sqrt(axis[0] * axis[0] + axis[1] * axis[1] + axis[2] * axis[2]), side = axis[0] * camera.ahead[0] + axis[1] * camera.ahead[1] + axis[2] * camera.ahead[2] < 0 ? -1.f : 1.f;
  for (int k = 0; k < 3; ++k) f.ahead[k] = size > 0 ? side * axis[k] / size : camera.ahead[k];
  f.picture = std::sqrt(x[0] * x[0] + x[1] * x[1] + x[2] * x[2]) * float(view.height), f.perspective = camera.perspective;
  f.looks = words(l.looks_at), f.places = words(l.places_at), f.placed = l.placed;
  for (U m = 0; m < rays::kMoments; ++m) f.step[m] = rays::moment_step(m, view.view3d.steps3d, room.scenes[0]->moments);
  put(l.frame, f);

  U transform = 0;
  for (std::size_t k = 0; k < room.scenes.size(); ++k) {
    const U from = first_instance(room.scenes, k);
    for (U i = 0; i < room.scenes[k]->placed.size(); ++i, ++transform) {
      const Bytes at = l.transforms_at + transform * sizeof(rays::Placed::transform);
      put(at, room.scenes[k]->placed[i].transform), put(l.places_at + (from + i) * sizeof(U), words(at));
    }
  }
  const U surfaces = view.view3d.list->surface_groups;
  const auto table_of = [&](const eval::RowWork& w) { return surfaces + U(std::ranges::find(l.tables, w.hash, [](const auto& t) { return t->hash; }) - l.tables.begin()); };
  for (std::size_t k = 0; k < l.copies.size(); ++k) {
    const rays::Casters& scene = *room.scenes[l.copies[k].first];
    const rays::CopiesOf& of = scene.copies[l.copies[k].second];
    Copies out;
    std::ranges::copy(of.space, out.space), std::ranges::copy(of.below, out.below);
    out.source = table_of(*scene.works[of.work]), out.matrices = of.matrices, out.first = first_instance(room.scenes, l.copies[k].first) + of.first, out.rows = of.rows;
    put(l.copies_at + k * sizeof out, out);
  }
  for (std::size_t i = 0; i < l.looks.size(); ++i) {
    const Lie::Worn& w = l.looks[i];
    const Lie::Call& call = l.calls[w.call];
    const scene::Draw3& draw = s.draw(w.draw);
    put(l.draws + w.draw * sizeof(U), U(i + 1) | call.code << 16);
    Look out;
    out.shapes = words(l.shapes_at + w.shapes * sizeof(Shape)), out.shape_count = 1;
    if (const auto* surface = view.view3d.list->surface(w.draw)) {
      out.shape_count = surface->steps();
      const Bytes faces = surface->is_mesh() ? view.residents()->address(view.residence->faces.at(surface->faces)) : 0;
      for (U k = 0; k < out.shape_count; ++k) {
        const Shape shape{surface->vertices(k), surface->is_mesh() ? faces : surface->triangles(k), surface->group + 1, surface->is_mesh() ? 0 : surface->group + 1};
        put(l.shapes_at + (w.shapes + k) * sizeof shape, shape);
      }
    } else {
      const auto mesh = view.mesh(w.draw);
      const Bytes at = view.residents()->address(mesh.place);
      put(l.shapes_at + w.shapes * sizeof(Shape), Shape{at, at + mesh.index_offset, 0, 0});
    }
    // As engine.materials has it of a view's.
    view3d::abi::ImageHead& head = out.head;
    if (draw.kind == scene::Draw3::Kind::Mesh) {
      const auto mesh = view.mesh(w.draw);
      head.uv[0] = mesh.skin.uv, head.uv[1] = mesh.skin.uv2, head.tangent = mesh.skin.tangent, head.color = mesh.skin.color, head.value = mesh.skin.value;
      head.skin = view.residents()->address(mesh.place);
    } else if (draw.kind == scene::Draw3::Kind::Shape) {
      const auto place = view.residence->faces.at(draw.shape->mesh);
      const shapes::Faces faces = shapes::faces_of(view.residents()->layout(place));
      head.uv[0] = faces.uv, head.color = faces.color, head.skin = view.residents()->address(place);
      if (const auto* posed = view.view3d.list->surface(w.draw)) head.value = posed->posed.values_at();
    } else {
      head.across = draw.kernel.u_samples, head.down = draw.kernel.v_samples;
      const auto streams = exprnodes::layout_of(draw.kernel);
      head.uv[0] = streams.side_corners(), head.uv[1] = streams.folds;
    }
    const scene::Draw3& body = draw.inside_of ? s.draw(*draw.inside_of) : draw;
    const bool given = draw.inside_of && body.cut_color;
    for (std::size_t k = 0; k < 3; ++k) out.base[k] = given ? (*body.cut_color)[k] : body.material.base_color[k];
    out.opacity = draw.material.base_color[3];
    if (draw.inside_of) {
      out.cut = 1 | (given ? 2 : 0);
      inside_of(scene::step_of(draw.model, step), scene::step_of(body.model, step), out.inside);
    }
    out.value_steps = U(call.of->of->moments()), out.value_words = call.words, out.values = words(l.values_at) + call.values;
    if (w.field_count) out.values = words(l.rows_at) + w.own, out.value_rows = w.rows;
    if (draw.copied) {
      out.copies = words(l.copies_at + w.copies * sizeof(Copies)), out.copy_count = w.copy_count;
      const auto& own = draw.copied->own;
      if (draw.copied->looks && (own[0] != eval::kNone || own[4] != eval::kNone)) {
        const rows::Layout lies = rows::layout_of(*draw.copied->looks);
        out.own = table_of(*draw.copied->looks) + 1;
        if (own[0] != eval::kNone) out.own_base = U(lies.kept.at(own[0]));
        if (own[4] != eval::kNone) out.own_opacity = U(lies.kept.at(own[4]));
      }
    }
    put(l.looks_at + i * sizeof out, out);
  }
  if (!l.numbers.empty()) std::memcpy(to.data() + l.numbers_at, l.numbers.data(), std::span(l.numbers).size_bytes());
  std::memcpy(to.data() + l.cuts_at, l.cuts.data(), std::span(l.cuts).size_bytes());
  for (const Lie::Call& call : l.calls)
    for (std::size_t k = 0; k < call.of->of->moments(); ++k) {
      const auto& numbers = call.of->words_at(k);
      std::byte* at = to.data() + l.values_at + (call.values + k * call.words) * sizeof(U);
      std::memcpy(at, numbers.data(), numbers.size() * sizeof(U)), at += numbers.size() * sizeof(U);
      std::size_t texture = 0, sampler = 0;
      const auto handle = [&](Bytes v) { std::memcpy(at, &v, sizeof v), at += sizeof v; };
      const auto image = [&] {  // of one that a shader makes the GPU writes it
        const std::int64_t place = call.of->images[texture++];
        handle(place < 0 ? 0 : shaders.residents()->handle(U(place)));
      };
      if (const auto* fields = row_of(shaders, l, call.code).fields())
        for (const S::ShaderField* field : *fields) {
          if (field->type() <= S::ShaderFieldType::Bool) continue;
          if (field->type() == S::ShaderFieldType::Sampler) handle(call.of->samplers[sampler++]);
          else
            for (U t = 0; t < (eval::grid_axes(field->type()) ? scene::kFieldTextures : 1); ++t) image();
        }
    }
}

std::vector<UseTemplate> Asked::reads(const NodeShape& n) const {
  std::vector<UseTemplate> out;
  for (const U port : {ports_.surfaces, ports_.rows, ports_.textures})
    for (U e = 0; e < n.inputs[port].size(); ++e)
      if (n.inputs[port][e].first_same == e) out.push_back({SlotRef::input(port, std::int32_t(e)), Read, gpu::kStageCompute});
  return out;
}
std::vector<PassTemplate> Asked::begin(const NodeShape& n) const {
  constexpr U cs = gpu::kStageCompute, copy = gpu::kStageCopy;
  std::vector<PassTemplate> out{{"opacity.initialize", gpu::PassKind::Copy, 0, Axis::None, {{SlotRef::own(first_ + Initial), Read, copy}, {SlotRef::own(first_ + Work), Write, copy}}, {}, {}}};
  const auto add = [&](std::string name, Cost cost) {
    PassTemplate p{std::move(name), gpu::PassKind::Compute, 0, Axis::None, {{SlotRef::own(first_ + Work), ReadWrite, cs}, {SlotRef::own(first_ + Tables), Read, cs}}, std::move(cost), {}, first_ + Tables};
    for (UseTemplate& u : reads(n)) p.uses.push_back(std::move(u));
    out.push_back(std::move(p));
  };
  if (!n.inputs[ports_.textures].empty()) add("opacity.textures", Cost{Cost::Fs::fs(5'000'000), {}, {}, 1});
  if (!n.inputs[ports_.rows].empty()) add("opacity.rows", Cost{Cost::Fs::fs(500'000), {}, {{"opacity words", package::operation_price(cls_)}}, kMostSlabs});
  return out;
}
PassTemplate Asked::groups() const {
  constexpr U cs = gpu::kStageCompute;
  return {"opacity.groups", gpu::PassKind::Compute, 0, Axis::None, {{SlotRef::own(first_ + Work), ReadWrite, cs}, {SlotRef::own(first_ + Groups), Write, cs}}, Cost{Cost::Fs::fs(5'000'000), {}, {}, 1}, {}};
}
PassTemplate Asked::answers(const NodeShape& n, SlotRef words) const {
  constexpr U cs = gpu::kStageCompute;
  PassTemplate p{"opacity.answers", gpu::PassKind::Compute, 0, Axis::None, {{SlotRef::own(first_ + Work), ReadWrite, cs}, {SlotRef::own(first_ + Tables), Read, cs}}, {}, {}, first_ + Tables};
  for (UseTemplate& u : reads(n)) p.uses.push_back(std::move(u));
  p.uses.push_back({SlotRef::own(first_ + Groups), Read, cs | gpu::kStageIndirect}), p.uses.push_back({words, ReadWrite, cs});
  p.cut = CutAxis{"opacity slabs", 1, std::nullopt};
  p.cost = Cost{Cost::Fs::fs(500'000), {}, {{"opacity operations", package::operation_price(cls_)}, {"opacity reads", package::read_price()}}, kMostSlabs};
  return p;
}
PassTemplate Asked::report() const {
  constexpr U copy = gpu::kStageCopy;
  return {"opacity.report", gpu::PassKind::Copy, 0, Axis::None, {{SlotRef::own(first_ + Work), Read, copy}, {SlotRef::own(first_ + Reported), Write, copy}}, {}, {}};
}

Bytes Asked::put_sources(RecordContext& c, const gpu::PassEncoder& e, std::size_t first_use) const {
  const TableRow row = c.table(e);
  if (row.bytes.empty()) return 0;
  U use = U(first_use), at = 0;
  for (const U port : {ports_.surfaces, ports_.rows})
    for (const U u : uses_of(*c.nodes.front(), port, use)) {
      const Bytes address = e.address(c.uses[u][0]);
      std::memcpy(row.bytes.data() + at * sizeof address, &address, sizeof address), ++at;
    }
  return row.address;
}
void Asked::record_begin(RecordContext& c, Room room, U which) const {
  const Lie l = lie(c.frame, room, bound_of(c.sizes), cls_);
  if (which == 0) return void(c.list.copy(c.pass, 0, 0, l.given));
  auto* e = c.open();
  if (!e) return;
  const Node& node = *c.nodes.front();
  const Bytes sources = put_sources(c, *e, 2);
  const Bytes work = e->address(c.uses[0][0]);
  const bool textures = which == 1 && !node.inputs[ports_.textures].empty();
  if (sources && textures && l.made()) {
    U use = 2;
    uses_of(node, ports_.surfaces, use), uses_of(node, ports_.rows, use);
    const std::vector<U> made = uses_of(node, ports_.textures, use);
    const Bytes at = even((node.inputs[ports_.surfaces].size() + node.inputs[ports_.rows].size()) * sizeof(Bytes));
    std::byte* to = c.table(*e).bytes.data() + at;
    for (const Lie::Call& call : l.calls)
      for (std::size_t k = 0; k < call.of->of->moments(); ++k)
        for (const auto& [word, input] : call.made) {
          const Bytes handle = e->handle(c.uses[made[input]].at(0));
          const U out[4] = {words(l.values_at) + call.values + U(k) * call.words + word, 0, U(handle), U(handle >> 32)};
          std::memcpy(to, out, sizeof out), to += sizeof out;
        }
    const HandlesPush push{sources + at, work, l.made()};
    e->dispatch(c.pipelines[handles_], &push, sizeof push, (push.count + kThreads - 1) / kThreads);
  }
  if (sources && !textures) {
    const scene::Scene3& s = *view_of(c.frame).source->scene3;
    U use = 2;
    uses_of(node, ports_.surfaces, use);
    const std::vector<U> tables = uses_of(node, ports_.rows, use);
    for (const Lie::Worn& w : l.looks) {
      if (!w.field_count) continue;
      const Lie::Call& call = l.calls[w.call];
      const auto table = std::ranges::find(l.tables, s.draw(w.draw).copied->looks->hash, [](const auto& t) { return t->hash; }) - l.tables.begin();
      const RowsPush push{work, e->address(c.uses[tables.at(std::size_t(table))][0]), words(l.numbers_at + w.fields * sizeof(OwnNumber)), w.field_count, words(l.values_at) + call.values, words(l.rows_at) + w.own, call.words, U(call.of->of->moments()), w.rows};
      const U groups = (push.steps * push.rows + kThreads - 1) / kThreads;
      e->dispatch(c.pipelines[rows_], &push, sizeof push, std::min(groups, kMostGroups), (groups + kMostGroups - 1) / kMostGroups);
    }
  }
  e->end();
}
void Asked::record_groups(RecordContext& c, Room room) const {
  auto* e = c.open();
  if (!e) return;
  const Bytes work = e->address(c.uses[0][0]);
  const GroupsPush push{work, e->address(c.uses[1][0]), work + lie(c.frame, room, bound_of(c.sizes), cls_).cuts_at};
  e->dispatch(c.pipelines[groups_], &push, sizeof push, 1);
  e->end();
}
void Asked::record_answers(RecordContext& c, Room room, Bytes at) const {
  const view3d::FrameData& view = view_of(c.frame);
  const package::FrameData& shaders = shaders_of(c.frame);
  // Whose addresses and handles lie in Work; refused where one can't be kept.
  if (const auto& held = view.residents(); held && held->size() && held->pin(c).size() != held->size()) return;
  if (const auto* held = shaders.residents(); held && held->size() && held->pin(c).size() != held->size()) return;
  auto* e = c.open();
  if (!e) return;
  const Lie l = lie(c.frame, room, bound_of(c.sizes), cls_);
  const std::size_t groups = c.uses.size() - 2;
  AlonePush push{e->address(c.uses[0][0]), put_sources(c, *e, 2), e->address(c.uses[groups + 1][0]) + at, 0, 0, 0};
  const Bytes slabs = e->address(c.uses[groups][0]);
  for (Bytes slab = c.chunk.begin; push.sources && slab < std::min<Bytes>(c.chunk.end, l.slabs()); ++slab) {
    push.code = U(std::ranges::upper_bound(l.cuts, U(slab), {}, [](const auto& k) { return k[1]; }) - l.cuts.begin()) - 1;
    const package::Shader& shader = shaders.package().shaders()[l.codes[push.code]];
    const std::int64_t place = package_->find(shader);
    if (place < 0 || pipeline_[std::size_t(place)] < 0) throw std::logic_error("the shader \"" + shader.name + "\" is not among those its registry was made for");
    push.first = U(slab - l.cuts[push.code][1]) * l.cuts[push.code][0], push.slab = slabs + slab * sizeof(Slab);
    e->dispatchIndirect(c.pipelines[std::size_t(pipeline_[std::size_t(place)])], &push, sizeof push, c.uses[groups][0], slab * sizeof(Slab));
  }
  e->end();
}
void Asked::record_report(RecordContext& c) const { c.list.copy(c.pass, 0, 0, sizeof(Head)); }

void Asked::judge(Judgement& j, U list, std::span<const std::byte> reported) {
  Head h;
  if (reported.size() < sizeof h) return j.exceeded("invalid report of the opacity along rays", 0, 1);
  std::memcpy(static_cast<void*>(&h), reported.data(), sizeof h);
  const U most = *std::ranges::max_element(h.most), room = h.list[0][1];
  if (h.codes && most > room) j.overflowed(list, most);
  else j.needed(list, most);
}

bool Asked::fits(const FitContext& c, Room room) const {
  if (!c.frame || !c.hard_ceiling_ps || !regions::FrameContext::from(c.frame).producers.shaders) return true;  // sizes() says so
  try {
    const Lie l = lie(c.frame, room, 1, cls_);
    const package::FrameData& shaders = shaders_of(c.frame);
    for (U k = 0; k < l.codes.size(); ++k)
      if (const Bytes ps = Bytes(std::min<long double>((long double)l.cuts[k][0] * place_ps(row_of(shaders, l, k), cls_), 1e18L)); ps > c.hard_ceiling_ps) {
        c.misfit = {too_dear(shaders, l, k), 0, ps, c.hard_ceiling_ps, false};
        return false;
      }
  } catch (const std::invalid_argument&) {
  }
  return true;
}

}  // namespace palladion::render::opacity
