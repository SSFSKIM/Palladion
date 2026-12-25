#include <algorithm>
#include <cstring>
#include <stdexcept>
#include <utility>

#include "palladion/graph/graph.h"
#include "palladion/ir/shape_block.h"
#include "palladion/render/shapes/shapes.h"
#include "palladion/shaders/pld_shapes_shaders.h"

namespace palladion::render::shapes {
namespace {

using namespace graph;
using U = std::uint32_t;
using Bytes = std::uint64_t;
constexpr U kFold = 32768, kThreads = 64;  // shapes.slang's

struct Posed {
  Bytes from, to, faces, out;
  float share, seconds;
  U vertices, first, of_point, of_share, starts, corners, value, carried;
};
static_assert(sizeof(Posed) == 72);
struct Push {
  Bytes records;
  U base, end, first, count;
};
static_assert(sizeof(Push) == palladion::render::shapes::shaders::push::shapes::gPass::size);

// What a block's reader has to know of it before it lies on the device.
struct Block {
  U points = 0, values = 0, normals = 0;
};
Block block_of(const loop::ResidentLayout& l) {
  Block b;
  std::memcpy(&b, l.metadata.data(), sizeof b);
  return b;
}

class BlockLoader final : public loop::ResidentLoader {
 public:
  explicit BlockLoader(std::shared_ptr<const ir::Blobs> blobs) : blobs_(std::move(blobs)) {}
  loop::ResidentLayout measure(const ir::Hash& id) const override {
    const auto held = blobs_->open(id, false);
    std::string why;
    const auto head = ir::shape_head(held.bytes, held.bytes.size(), why);
    if (head && head->bytes >> 32) why = "has " + std::to_string(head->bytes) + " bytes, over 4 GiB";
    if (!why.empty()) throw std::runtime_error("SHAPE_INVALID: the sample sha256:" + id.hex() + " " + why);
    loop::ResidentLayout out;
    out.bytes = head->bytes;
    const Block b{head->points, head->values, U(head->normals)};
    std::memcpy(out.metadata.data(), &b, sizeof b);
    return out;
  }
  void write(const ir::Hash& id, const loop::ResidentLayout& layout, std::span<std::byte> to) const override {
    const auto held = blobs_->open(id);
    if (to.size() != layout.bytes || held.bytes.size() != layout.bytes) throw std::runtime_error("SHAPE_INVALID: the sample sha256:" + id.hex() + " has changed its size");
    std::memcpy(to.data(), held.bytes.data(), to.size());
  }
  std::string name(const ir::Hash& id) const override { return "shapes.sample sha256:" + id.hex(); }

 private:
  const std::shared_ptr<const ir::Blobs> blobs_;
};

const FrameData& frame_data(const void* frame) {
  const auto& data = regions::FrameContext::from(frame).producers.shapes;
  if (!data) throw std::invalid_argument("the frame context holds no shapes (shapes::FrameData)");
  return *data;
}
const FrameData::Prepared& prepared(const void* frame, const Node& node) {
  const FrameData::Prepared* p = frame_data(frame).find(node.params[0].hash);
  if (!p) throw std::invalid_argument("engine.shapes: the frame has no shapes of hash " + node.params[0].hash.hex());
  return *p;
}

Fragment plan() {
  using enum gpu::Access;
  constexpr U cs = gpu::kStageCompute;
  using Fs = Cost::Fs;
  Fragment f;
  f.slots = {{"records", gpu::SlotKind::Bytes, gpu::Memory::Stream}};
  // A pass's fixed term is engine.rows'; a unit is 64 vertices: on an L4 20 and 27 ns, and room for a slower device, of which
  // none is measured yet.
  const auto pass = [&](const char* name, gpu::Access to, Bytes unit) {
    PassTemplate p;
    p.name = name;
    p.uses = {{SlotRef::own(0), Read, cs}, {SlotRef::output(Port::Main), to, cs}};
    p.cost = Cost{Fs::fs(25'000'000'000), Fs::fs(unit), {}};
    p.cut = CutAxis{"vertices", 1, std::nullopt};
    p.table = 0;
    f.passes.push_back(std::move(p));
  };
  pass("shapes.places", Write, 40'000'000);
  pass("shapes.normals", ReadWrite, 100'000'000);
  return f;
}

Sizes sizes(const SizeContext& c) {
  Sizes s;
  try {
    const auto& p = prepared(c.frame, *c.nodes.front());
    if (c.slot_bytes_limit && p.bytes > c.slot_bytes_limit)
      s.error = "engine.shapes: the posed points need " + std::to_string(p.bytes) + " bytes as one buffer; the device binds at most " + std::to_string(c.slot_bytes_limit);
    if (p.units > UINT32_MAX) s.error = "engine.shapes: more vertices than are numbered";
    std::size_t records = 0;
    for (const auto& e : p.entries) records += e.layout.steps;
    s.counts = {{"vertices", std::max<Bytes>(1, p.units), std::nullopt}};
    s.slots = {std::max<std::size_t>(1, records) * sizeof(Posed)};
  } catch (const std::exception& e) {
    s.error = e.what();
  }
  return s;
}

void record(RecordContext& c) {
  const auto& p = prepared(c.frame, *c.nodes.front());
  const Residents& r = frame_data(c.frame).residents();
  auto* e = c.open();
  if (!e) return;
  const auto pins = r.set()->pin(c);
  const TableRow row = c.table(*e);
  if (pins.empty() || row.bytes.empty()) return;  // the recording is refused
  const Bytes out = e->address(c.uses[1][0]);
  U records = 0, units = 0;
  for (const auto& of : p.entries) {
    const U place = r.faces(of.shape.mesh);
    const Faces f = faces_of(r.set()->layout(place));
    for (U k = 0; k < of.layout.steps; ++k) {
      const auto& at = of.shape.at[k];
      const Posed to{pins[r.block(of.shape.samples[at.from])], pins[r.block(of.shape.samples[at.to])], pins[place], out + of.offset + of.layout.vertices_at(k),
                     at.share, of.shape.step, f.vertices, units, f.of_point, f.share, f.starts, f.corners, of.value, of.shape.carried};
      std::memcpy(row.bytes.data() + records++ * sizeof to, &to, sizeof to);
      units += (f.vertices + kThreads - 1) / kThreads;
    }
  }
  const Bytes begin = c.chunk.end ? c.chunk.begin : 0, end = std::min<Bytes>(units, c.chunk.end ? c.chunk.end : units);
  if (begin < end) {
    const Push push{row.address, U(begin), U(end), 0, records};
    const U n = U(end - begin);
    e->dispatch(c.pipelines[c.template_index], &push, sizeof push, std::min(n, kFold), (n + kFold - 1) / kFold);
  }
  e->end();
}

}  // namespace

std::string refusal(const scene::FrameDescription& d, bool blobs, bool lit) {
  if (!d.scene3) return {};
  for (const auto& placed : d.scene3->runs)
    for (std::size_t i = 0; placed.run->sampled && i < placed.run->draws.size(); ++i) {
      const scene::Draw3& w = placed.run->draws[i];
      if (w.kind != scene::Draw3::Kind::Shape) continue;
      const auto refuse = [&](const std::string& what) { return "a mesh whose points are given at moments of time (entity " + std::to_string(w.entity) + ") " + what; };
      if (!blobs) return refuse("is drawn from its samples in the blob store, and who draws this frame was given none");
      if (w.copied) return refuse("is copied for the rows of a table, which is not drawn yet; a mesh that keeps its points is");
      for (const scene::SurfaceMap& m : w.maps) {
        if (m.kind == schema::SurfaceMapKind::Normal) return refuse("has an image that leans its normals, which needs tangents at every moment and is not drawn yet");
        if (m.uv_set) return refuse("has an image that lies by a second set of coordinates, which such a mesh does not bring");
        if (lit && (m.kind == schema::SurfaceMapKind::Cut || (m.kind == schema::SurfaceMapKind::Color && m.alpha)))
          return refuse("has an image that lets light through, which shadows do not follow yet; without shadows it is drawn");
      }
    }
  return {};
}

std::shared_ptr<const Residents> Residents::of(loop::ResidentStore& store, std::span<const scene::Scene3* const> scenes, const regions::ResourceFn& resources,
                                               std::shared_ptr<const ir::Blobs> blobs, bool rest) {
  std::vector<ir::Hash> meshes, samples;
  for (const scene::Scene3* s : scenes) {
    const auto named = faces_named(*s);
    meshes.insert(meshes.end(), named.begin(), named.end());
    for (const auto& placed : s->runs)
      for (std::size_t i = 0; placed.run->sampled && i < placed.run->draws.size(); ++i)
        if (const auto& d = placed.run->draws[i]; d.shape) {
          samples.insert(samples.end(), d.shape->samples.begin(), d.shape->samples.end());
          if (rest && d.shape->triangles >= kRestFrom && rests(*d.shape)) samples.push_back(d.shape->rest);
        }
  }
  if (meshes.empty()) return nullptr;
  if (!blobs) throw std::invalid_argument("shapes: the samples of a mesh lie in the blob store, and none was given");
  for (auto* all : {&meshes, &samples}) std::ranges::sort(*all), all->erase(std::ranges::unique(*all).begin(), all->end());
  loop::ResidentRequest blocks;
  blocks.layout = kBlockLayout, blocks.version = 1;
  blocks.contents = samples;
  blocks.loader = std::make_shared<BlockLoader>(std::move(blobs));
  const loop::ResidentRequest asked[] = {faces_request(meshes, resources), std::move(blocks)};
  auto out = std::make_shared<Residents>();
  out->set_ = store.request(asked);
  for (std::size_t i = 0; i < meshes.size(); ++i) out->faces_.emplace(meshes[i], out->set_->place(i));
  for (std::size_t i = 0; i < samples.size(); ++i) out->blocks_.emplace(samples[i], out->set_->place(meshes.size() + i));
  return out;
}

std::shared_ptr<const FrameData> FrameData::make(const scene::Scene3& s, std::shared_ptr<const Residents> residents) {
  auto out = std::make_shared<FrameData>();
  if (!residents) throw std::invalid_argument("shapes: a frame's shapes without what they are read from");
  const auto add = [&](Prepared& p, const scene::Shape& shape, std::uint32_t value, const PosedLayout& layout, std::uint64_t offset) {
    const Faces f = faces_of(residents->set()->layout(residents->faces(shape.mesh)));
    if (f.vertices != shape.vertices || f.index_count != 3ull * shape.triangles || f.points != shape.points)
      throw std::invalid_argument("shapes: mesh " + shape.mesh.hex() + " has other counts than the frame says");
    for (const auto& at : shape.at) {
      const bool normals = block_of(residents->set()->layout(residents->block(shape.samples.at(at.from)))).normals;
      for (const std::uint32_t i : {at.from, at.to}) {
        const Block b = block_of(residents->set()->layout(residents->block(shape.samples.at(i))));
        const std::string name = "SHAPE_INVALID: the sample sha256:" + shape.samples[i].hex();
        if (b.points != shape.points) throw std::runtime_error(name + " has " + std::to_string(b.points) + " points, and its mesh " + std::to_string(shape.points));
        if (value != kNoValue && value >= b.values) throw std::runtime_error(name + " has no value " + std::to_string(value) + ", which the colour follows");
        if (normals != (b.normals != 0)) throw std::runtime_error(name + " has normals and the one beside it has none, or the other way round");
      }
    }
    p.entries.push_back({shape, layout, offset, value});
    p.units += std::uint64_t(layout.steps) * ((layout.vertices + kThreads - 1) / kThreads);
  };
  for (const Group& g : groups_of(s)) {
    Prepared p;
    p.hash = group_hash(s, g), p.bytes = g.bytes;
    for (const Member& m : g.members)
      if (!m.again) add(p, *s.draw(m.draw).shape, value_of(s.draw(m.draw)), m.layout, m.offset);
    out->prepared_.push_back(std::move(p));
    for (const Member& m : g.members) {
      const scene::Shape& shape = *s.draw(m.draw).shape;
      if (m.again || shape.triangles < kRestFrom || !rests(shape) || !residents->has(shape.rest)) continue;
      const scene::Shape still = at_rest(shape);
      Prepared rest;
      rest.hash = shape_hash(still);
      if (out->find(rest.hash)) continue;
      const PosedLayout l = layout_of(still, kNoValue);
      rest.bytes = l.bytes();
      add(rest, still, kNoValue, l, 0);
      out->prepared_.push_back(std::move(rest));
    }
  }
  out->residents_ = std::move(residents);
  return out;
}

const FrameData::Prepared* FrameData::find(const ir::Hash& hash) const {
  const auto it = std::ranges::find(prepared_, hash, &Prepared::hash);
  return it == prepared_.end() ? nullptr : &*it;
}

void register_kind(Registry& r) {
  NodeKind k;
  k.id = kKind;
  k.stage = Stage::Data;
  k.conversion = Conversion::None;
  k.scene_form = SceneForm::None;
  ParamDecl shapes;
  shapes.name = "shapes", shapes.type = ParamType::Hash;
  k.params = {shapes};
  k.output = fixed(ProductType{Domain::Data, Structure::Records, Coverage::None, {}});
  k.ids = false;
  k.reuse = Reuse::Shared;
  k.stochastic = false;
  k.frame_cache = false;
  ensure_form(r);
  std::string error;
  if (!r.add_kind(std::move(k), &error)) throw std::logic_error("shapes: " + error);
}

void register_shapes(Registry& r) {
  const auto module = palladion::render::shapes::shaders::shapes();
  Implementation i;
  i.kind = kKind, i.id = kImplementation, i.group = kGroup;
  i.classes = {gpu::DeviceClass::AppleTile, gpu::DeviceClass::VulkanCore};
  i.forms = {kForm, "", {}};
  i.exec.modules = {module};
  i.exec.pipelines = {gpu::ComputePipelineDesc{module, "shapesPlaces", "shapes.places"}, gpu::ComputePipelineDesc{module, "shapesNormals", "shapes.normals"}};
  i.exec.plan = [](std::span<const NodeShape>, const PlanContext&) { return plan(); };
  i.exec.sizes = sizes;
  i.exec.outputs = [](const SizeContext& c) {
    // What `sizes` refuses is laid out at one record, so that its refusal is the one it names.
    const auto& data = regions::FrameContext::from(c.frame).producers.shapes;
    const auto* p = data ? data->find(c.nodes.front()->params[0].hash) : nullptr;
    return std::vector<std::vector<Bytes>>{{p ? p->bytes : 4}};
  };
  i.exec.record = record;
  std::string error;
  if (!r.add_implementation(std::move(i), &error)) throw std::logic_error("shapes: " + error);
  for (const auto cls : {gpu::DeviceClass::AppleTile, gpu::DeviceClass::VulkanCore})
    if (!r.prefer(kKind, cls, {kGroup}, &error)) throw std::logic_error("shapes: " + error);
}

}  // namespace palladion::render::shapes
