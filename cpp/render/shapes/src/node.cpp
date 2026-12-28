#include <algorithm>
#include <array>
#include <cstring>
#include <iterator>
#include <numeric>
#include <stdexcept>
#include <utility>

#include "palladion/eval/resources.h"
#include "palladion/eval/skin.h"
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
  Bytes from, to, faces, out;  // of kPoints: plain points, and the shares of them or 0; of kBent: what bends it, and the skin
  float share, seconds;
  U vertices, first, of_point, of_share, starts, corners, value, way;
};
enum : U { kStraight = 0, kCarried = 1, kPoints = 2, kBent = 3, kSlides = 4 };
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
    out.bytes = head->bytes, out.writeNs = 2 * head->bytes;  // its digest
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

// The shares of a skin's last stage.
const schema::SkinShares* shares_of(const schema::SkinData& skin) {
  const auto* stages = skin.stages();
  return stages && stages->size() ? stages->Get(stages->size() - 1)->shares() : nullptr;
}
class SharesLoader final : public loop::ResidentLoader {
 public:
  explicit SharesLoader(regions::ResourceFn resources) : resources_(std::move(resources)) {}
  loop::ResidentLayout measure(const ir::Hash& id) const override {
    const auto& s = shares(id);
    loop::ResidentLayout out;
    out.bytes = 4ull * s.begins()->size() + 8ull * s.of()->size();
    if (out.bytes >> 32) throw std::runtime_error("SURFACE_MESH_INVALID: the skin " + id.hex() + " has shares of " + std::to_string(out.bytes) + " bytes, over 4 GiB");
    return out;
  }
  void write(const ir::Hash& id, const loop::ResidentLayout& layout, std::span<std::byte> to) const override {
    const auto& s = shares(id);
    const U n = s.begins()->size();
    if (to.size() != layout.bytes) throw std::invalid_argument("shapes.shares " + id.hex() + ": invalid destination");
    std::memcpy(to.data(), s.begins()->data(), 4ull * n);
    std::byte* at = to.data() + 4ull * n;
    for (U k = 0; k < s.of()->size(); ++k, at += 8) {
      const U of = s.of()->Get(k);
      const float share = s.share()->Get(k);
      std::memcpy(at, &of, 4), std::memcpy(at + 4, &share, 4);
    }
  }
  std::string name(const ir::Hash& id) const override { return "shapes.shares " + id.hex(); }

 private:
  const schema::SkinShares& shares(const ir::Hash& id) const { return *shares_of(*flatbuffers::GetRoot<schema::SkinData>(resources_(id).data())); }  // Residents::of has looked at it
  const regions::ResourceFn resources_;
};

// Whether the card bends it: keys, then joints, and nothing else. Lattices and smoothing are a few figures' own.
bool bends_here(const schema::SkinData& skin) {
  bool joints = false;
  for (U k = 0; skin.stages() && k < skin.stages()->size(); ++k) {
    const schema::SkinStage& s = *skin.stages()->Get(k);
    if (!(s.keys() && !joints) && !(s.joints() && !joints)) return false;
    joints = joints || s.joints();
  }
  return true;
}
// Such a skin in words, as shapes.slang's bentAt reads it: eight that say where the parts lie, the points at rest, each point's keys (in
// the file each key has its points), its pulls, and the bones that bend.
class SkinLoader final : public loop::ResidentLoader {
 public:
  explicit SkinLoader(regions::ResourceFn resources) : resources_(std::move(resources)) {}
  loop::ResidentLayout measure(const ir::Hash& id) const override {
    const Parts p = parts(skin(id));
    loop::ResidentLayout out;
    out.bytes = 4 * p.words;
    if (out.bytes >> 32) throw std::runtime_error("SURFACE_MESH_INVALID: the skin " + id.hex() + " takes " + std::to_string(out.bytes) + " bytes, over 4 GiB");
    return out;
  }
  void write(const ir::Hash& id, const loop::ResidentLayout& layout, std::span<std::byte> to) const override {
    const schema::SkinData& s = skin(id);
    const Parts p = parts(s);
    if (to.size() != layout.bytes || layout.bytes != 4 * p.words) throw std::invalid_argument("shapes.skin " + id.hex() + ": invalid destination");
    std::vector<U> out(p.words);
    std::ranges::copy(p.head, out.begin());
    std::memcpy(out.data() + p.head[1], s.rest()->data(), 4ull * s.rest()->size());
    if (p.head[2]) {
      U* const begins = out.data() + p.head[2];
      const auto each = [&](auto f) {
        for (const schema::SkinStage* stage : *s.stages())
          if (const auto* q = stage->keys())
            for (U k = 0; k + 1 < q->begins()->size(); ++k)
              for (U i = q->begins()->Get(k); i < q->begins()->Get(k + 1); ++i) f(q->points()->Get(i), q->first() + k, q->moves()->data() + 3 * i);
      };
      each([&](U point, U, const float*) { ++begins[point + 1]; });
      for (U i = 0; i < p.points; ++i) begins[i + 1] += begins[i];
      std::vector<U> next(begins, begins + p.points);
      each([&](U point, U number, const float* move) {
        U* const at = out.data() + p.head[3] + 4ull * next[point]++;
        at[0] = number, std::memcpy(at + 1, move, 12);
      });
    }
    if (p.joints) {
      static_assert(sizeof(schema::SkinPull) == 8 && sizeof(schema::SkinBend) == 24);
      std::memcpy(out.data() + p.head[4], p.joints->begins()->data(), 4ull * p.joints->begins()->size());
      std::memcpy(out.data() + p.head[5], p.joints->pulls()->Data(), 8ull * p.joints->pulls()->size());
      if (p.joints->bends()) std::memcpy(out.data() + p.head[6], p.joints->bends()->Data(), 24ull * p.joints->bends()->size());
    }
    std::memcpy(to.data(), out.data(), to.size());
  }
  std::string name(const ir::Hash& id) const override { return "shapes.skin " + id.hex(); }

 private:
  struct Parts {
    std::array<U, 8> head{};
    const schema::SkinJoints* joints = nullptr;
    U points = 0;
    Bytes words = 0;
  };
  static Parts parts(const schema::SkinData& s) {
    Parts p;
    p.points = s.rest()->size() / 3, p.words = p.head.size();
    const auto take = [&](U part, Bytes words) { p.head[part] = U(p.words), p.words += words; };
    Bytes moves = 0;
    for (U k = 0; s.stages() && k < s.stages()->size(); ++k) {
      if (const auto* q = s.stages()->Get(k)->keys(); q && q->points()) moves += q->points()->size();  // none: its keys move no point of this mesh
      if (const auto* j = s.stages()->Get(k)->joints()) p.joints = j;
    }
    p.head[0] = p.joints && p.joints->turns() ? sizeof(eval::JointTurn) / 4 : 12;
    p.head[7] = p.head[0] * (s.boxes() ? s.boxes()->size() / 6 : 0);
    take(1, s.rest()->size());
    if (moves) take(2, p.points + 1), take(3, 4 * moves);
    if (p.joints && p.joints->pulls() && p.joints->pulls()->size()) {
      take(4, p.joints->begins()->size()), take(5, 2ull * p.joints->pulls()->size());
      if (p.joints->bends()) take(6, 6ull * p.joints->bends()->size());
    } else {
      p.joints = nullptr;
    }
    return p;
  }
  const schema::SkinData& skin(const ir::Hash& id) const { return *flatbuffers::GetRoot<schema::SkinData>(resources_(id).data()); }  // Residents::of has looked at it
  const regions::ResourceFn resources_;
};
// What the card bends such a skin by: `bent` (NodeGeometry::bent), with each joint as the skin blends it.
std::vector<float> told_of(const schema::SkinData& skin, std::vector<float> bent) {
  bool turns = false;
  for (U k = 0; skin.stages() && k < skin.stages()->size(); ++k)
    if (const auto* j = skin.stages()->Get(k)->joints()) turns = j->turns();
  if (!turns) return bent;
  constexpr std::size_t kTurn = sizeof(eval::JointTurn) / sizeof(float);
  static_assert(kTurn == 17);
  const std::size_t joints = skin.boxes() ? skin.boxes()->size() / 6 : 0;
  std::vector<float> out(joints * kTurn + bent.size() - 12 * joints);
  for (std::size_t j = 0; j < joints; ++j) {
    const eval::JointTurn t = eval::joint_turn(bent.data() + 12 * j);
    std::memcpy(out.data() + kTurn * j, &t, sizeof t);
  }
  std::copy(bent.begin() + std::ptrdiff_t(12 * joints), bent.end(), out.begin() + std::ptrdiff_t(kTurn * joints));
  return out;
}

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
  // The second has behind its records what each skin is bent by, or its points.
  f.slots = {{"records", gpu::SlotKind::Bytes, gpu::Memory::Stream}, {"points", gpu::SlotKind::Bytes, gpu::Memory::Stream}};
  // A pass's fixed term is engine.rows'; a unit is 64 vertices: on an L4 20 and 27 ns, and room for a slower device, of which
  // none is measured yet.
  const auto pass = [&](const char* name, U table, gpu::Access to, Bytes unit) {
    PassTemplate p;
    p.name = name;
    p.uses = {{SlotRef::own(table), Read, cs}, {SlotRef::output(Port::Main), to, cs}};
    p.cost = Cost{Fs::fs(25'000'000'000), Fs::fs(unit), {}};
    p.cut = CutAxis{"vertices", 1, std::nullopt};
    p.table = table;
    f.passes.push_back(std::move(p));
  };
  pass("shapes.places", 1, Write, 40'000'000);
  pass("shapes.normals", 0, ReadWrite, 100'000'000);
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
    const Bytes table = std::max<std::size_t>(1, records) * sizeof(Posed);
    s.slots = {table, table + p.floats * sizeof(float)};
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
  const bool places = c.template_index == 0;
  Bytes floats = 0;
  for (const auto& of : p.entries) floats += of.layout.steps * sizeof(Posed);  // these begin behind the records
  for (const auto& of : p.entries) {
    const U place = r.faces(of.shape.mesh);
    const Faces f = faces_of(r.set()->layout(place));
    for (U k = 0; k < of.layout.steps; ++k) {
      const auto& at = of.shape.at[k];
      if (of.shape.skinned()) {
        const auto shares = r.shares(of.shape.skin), bends = r.bends(of.shape.skin);
        const Posed to{places ? row.address + floats : 0, bends ? pins[*bends] : shares ? pins[*shares] : 0, pins[place], out + of.offset + of.layout.vertices_at(k),
                       0, 0, f.vertices, units, f.of_point, f.share, f.starts, f.corners, f.points, bends ? kBent : kPoints};
        std::memcpy(row.bytes.data() + records++ * sizeof to, &to, sizeof to);
        if (places) std::memcpy(row.bytes.data() + floats, of.points[k]->data(), of.points[k]->size() * sizeof(float)), floats += of.points[k]->size() * sizeof(float);
        units += (f.vertices + kThreads - 1) / kThreads;
        continue;
      }
      const Posed to{pins[r.block(of.shape.samples[at.from])], pins[r.block(of.shape.samples[at.to])], pins[place], out + of.offset + of.layout.vertices_at(k),
                     at.share, of.shape.step, f.vertices, units, f.of_point, f.share, f.starts, f.corners, of.value, of.shape.slides ? kSlides : of.shape.carried ? kCarried : kStraight};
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

std::string refusal(const scene::FrameDescription& d, bool blobs) {
  if (!d.scene3) return {};
  for (const auto& placed : d.scene3->runs)
    for (std::size_t i = 0; placed.run->sampled && i < placed.run->draws.size(); ++i) {
      const scene::Draw3& w = placed.run->draws[i];
      if (w.kind != scene::Draw3::Kind::Shape) continue;
      const auto refuse = [&](const std::string& what) { return "a mesh whose points are given at moments of time (entity " + std::to_string(w.entity) + ") " + what; };
      if (!blobs && !w.shape->skinned()) return refuse("is drawn from its samples in the blob store, and who draws this frame was given none");
      for (const scene::SurfaceMap& m : w.maps)
        if (m.uv_set) return refuse("has an image that lies by a second set of coordinates, which such a mesh does not bring");
    }
  return {};
}

std::optional<std::uint32_t> Residents::shares(const ir::Hash& skin) const {
  const auto at = shares_.find(skin);
  return at == shares_.end() ? std::nullopt : std::optional(at->second);
}

std::optional<std::uint32_t> Residents::bends(const ir::Hash& skin) const {
  const auto at = bends_.find(skin);
  return at == bends_.end() ? std::nullopt : std::optional(at->second);
}

std::shared_ptr<const Residents> Residents::of(loop::ResidentStore& store, std::span<const scene::Scene3* const> scenes, const regions::ResourceFn& resources,
                                               std::shared_ptr<const ir::Blobs> blobs, bool rest) {
  std::vector<ir::Hash> meshes, samples, shares, bends;
  auto out = std::make_shared<Residents>();
  for (const scene::Scene3* s : scenes) {
    const auto named = faces_named(*s);
    meshes.insert(meshes.end(), named.begin(), named.end());
    for (const auto& placed : s->runs)
      for (std::size_t i = 0; placed.run->sampled && i < placed.run->draws.size(); ++i)
        if (const auto& d = placed.run->draws[i]; d.shape) {
          if (d.shape->skinned()) {
            if (const auto [at, fresh] = out->skins_.emplace(d.shape->skin, nullptr); fresh) {
              const auto bytes = resources ? resources(d.shape->skin) : std::span<const std::uint8_t>{};
              if (bytes.empty()) throw std::runtime_error("SURFACE_MESH_INVALID: the skin " + d.shape->skin.hex() + " is missing");
              at->second = flatbuffers::GetRoot<schema::SkinData>(bytes.data());  // the evaluator has looked at it, or made it
              if (bends_here(*at->second)) bends.push_back(d.shape->skin);
              else if (shares_of(*at->second)) shares.push_back(d.shape->skin);
            }
            continue;
          }
          samples.insert(samples.end(), d.shape->samples.begin(), d.shape->samples.end());
          if (rest && rests(*d.shape)) samples.push_back(d.shape->rest);
        }
  }
  if (meshes.empty()) return nullptr;
  if (!blobs && !samples.empty()) throw std::invalid_argument("shapes: the samples of a mesh lie in the blob store, and none was given");
  for (auto* all : {&meshes, &samples, &shares, &bends}) std::ranges::sort(*all), all->erase(std::ranges::unique(*all).begin(), all->end());
  loop::ResidentRequest blocks;
  blocks.layout = kBlockLayout, blocks.version = 1;
  blocks.contents = samples;
  if (!samples.empty()) blocks.loader = std::make_shared<BlockLoader>(blobs);
  std::vector<loop::ResidentRequest> asked;
  asked.push_back(faces_request(meshes, resources, blobs));
  if (!samples.empty()) asked.push_back(std::move(blocks));
  if (!shares.empty()) {
    loop::ResidentRequest r;
    r.layout = kSharesLayout, r.version = 1, r.contents = shares, r.loader = std::make_shared<SharesLoader>(resources);
    asked.push_back(std::move(r));
  }
  if (!bends.empty()) {
    loop::ResidentRequest r;
    r.layout = kSkinLayout, r.version = 1, r.contents = bends, r.loader = std::make_shared<SkinLoader>(resources);
    asked.push_back(std::move(r));
  }
  out->set_ = store.request(asked);
  for (std::size_t i = 0; i < meshes.size(); ++i) out->faces_.emplace(meshes[i], out->set_->place(i));
  for (std::size_t i = 0; i < samples.size(); ++i) out->blocks_.emplace(samples[i], out->set_->place(meshes.size() + i));
  for (std::size_t i = 0; i < shares.size(); ++i) out->shares_.emplace(shares[i], out->set_->place(meshes.size() + samples.size() + i));
  for (std::size_t i = 0; i < bends.size(); ++i) out->bends_.emplace(bends[i], out->set_->place(meshes.size() + samples.size() + shares.size() + i));
  return out;
}

namespace {
/// Works out what the nodes' entries hold.
struct Preparing {
  const Residents& residents;
  // What several draws of one skin have at a moment is worked out once.
  struct Pose {
    ir::Hash skin;
    std::vector<float> bent;
    std::shared_ptr<const std::vector<float>> points;
  };
  std::vector<Pose> poses;
  std::shared_ptr<const std::vector<float>> points_at(const scene::Shape& s, const scene::Shape::At& at) {
    std::vector<float> bent = *s.bent.at(at.from);
    if (at.share > 0)
      for (std::size_t k = 0; k < bent.size(); ++k) bent[k] += ((*s.bent.at(at.to))[k] - bent[k]) * at.share;
    if (residents.bends(s.skin)) return std::make_shared<const std::vector<float>>(told_of(residents.skin(s.skin), std::move(bent)));
    for (const Pose& p : poses)
      if (p.skin == s.skin && p.bent.size() == bent.size() && std::memcmp(p.bent.data(), bent.data(), bent.size() * sizeof(float)) == 0) return p.points;
    const schema::SkinData& skin = residents.skin(s.skin);
    auto points = std::make_shared<std::vector<float>>();
    eval::pose_skin(skin, bent, *points, residents.shares(s.skin) ? skin.stages()->size() - 1 : ~std::size_t(0));
    poses.push_back({s.skin, std::move(bent), points});
    return points;
  }
  void add(FrameData::Prepared& p, const scene::Shape& shape, std::uint32_t value, const PosedLayout& layout, std::uint64_t offset) {
    const Faces f = faces_of(residents.set()->layout(residents.faces(shape.mesh)));
    if (f.vertices != shape.vertices || f.index_count != 3ull * shape.triangles || f.points != shape.points)
      throw std::invalid_argument("shapes: mesh " + shape.mesh.hex() + " has other counts than the frame says");
    const std::string bare = "SHAPE_INVALID: mesh " + shape.mesh.hex() + " says not which triangles meet at a point, and its points bring no normals";
    if (!f.corners && shape.skinned()) throw std::runtime_error(bare);
    std::vector<std::shared_ptr<const std::vector<float>>> points;
    if (shape.skinned())
      for (const auto& at : shape.at) points.push_back(points_at(shape, at)), p.floats += points.back()->size();
    for (const auto& at : shape.at) {
      if (shape.skinned()) break;
      const bool normals = block_of(residents.set()->layout(residents.block(shape.samples.at(at.from)))).normals;
      if (!f.corners && !normals) throw std::runtime_error(bare);
      for (const std::uint32_t i : {at.from, at.to}) {
        const Block b = block_of(residents.set()->layout(residents.block(shape.samples.at(i))));
        const std::string name = "SHAPE_INVALID: the sample sha256:" + shape.samples[i].hex();
        if (b.points != shape.points) throw std::runtime_error(name + " has " + std::to_string(b.points) + " points, and its mesh " + std::to_string(shape.points));
        if (value != kNoValue && value >= b.values) throw std::runtime_error(name + " has no value " + std::to_string(value) + ", which the colour follows");
        if (normals != (b.normals != 0)) throw std::runtime_error(name + " has normals and the one beside it has none, or the other way round");
      }
    }
    p.entries.push_back({shape, layout, offset, value, std::move(points)});
    p.units += std::uint64_t(layout.steps) * ((layout.vertices + kThreads - 1) / kThreads);
  }
};
}  // namespace

std::shared_ptr<const FrameData> FrameData::make(const scene::Scene3& s, std::shared_ptr<const Residents> residents) {
  auto out = std::make_shared<FrameData>();
  if (!residents) throw std::invalid_argument("shapes: a frame's shapes without what they are read from");
  Preparing by{*residents};
  RestNames names;
  out->table_ = forms_table(s), out->table_hash_ = table_hash(out->table_);
  for (const Group& g : groups_of(s)) {
    Prepared p;
    if (g.bent()) {
      p.hash = rest_hash(s, g), p.bytes = g.rest_bytes;
      for (const Member& m : g.rest) by.add(p, *s.draw(m.draw).shape, m.layout.valued ? value_of(s.draw(m.draw)) : kNoValue, m.layout, m.offset);
    } else {
      p.hash = group_hash(s, g), p.bytes = g.bytes;
      for (const Member& m : g.members)
        if (!m.again) by.add(p, *s.draw(m.draw).shape, value_of(s.draw(m.draw)), m.layout, m.offset);
    }
    if (!out->find(p.hash)) out->prepared_.push_back(std::move(p));
    if (g.copied) {
      Boxed b{boxes_hash(s, g), {}, g.boxes};
      for (const Member& m : g.members)
        if (const scene::Shape& of = *s.draw(m.draw).shape; !m.again) b.members.push_back({m, of.mesh, of.triangles, g.bent() ? std::optional(g.rest[m.rest]) : std::nullopt});
      if (!out->boxed(b.hash)) out->boxed_.push_back(std::move(b));
    }
    for (const Member& m : g.members) {
      const scene::Shape& shape = *s.draw(m.draw).shape;
      // One that is the same as an earlier now may have another rest, being told other things: who draws it takes either's.
      if (!rests(shape) || (!shape.skinned() && !residents->has(shape.rest))) continue;
      if (const auto [at, fresh] = out->at_rest_.try_emplace(names.of(shape)); fresh) at->second = std::make_unique<AtRest>(), at->second->shape = at_rest(shape);
    }
  }
  out->residents_ = std::move(residents);
  return out;
}

const FrameData::Prepared* FrameData::find(const ir::Hash& hash) const {
  if (const auto it = std::ranges::find(prepared_, hash, &Prepared::hash); it != prepared_.end()) return &*it;
  const auto at = at_rest_.find(hash);
  if (at == at_rest_.end()) return nullptr;
  AtRest& rest = *at->second;
  std::call_once(rest.once, [&] {
    Prepared p;
    const PosedLayout l = layout_of(rest.shape, kNoValue);
    p.hash = hash, p.bytes = l.bytes();
    Preparing{*residents_}.add(p, rest.shape, kNoValue, l, 0);
    rest.prepared = std::move(p);
  });
  return &rest.prepared;
}

const FrameData::Boxed* FrameData::boxed(const ir::Hash& hash) const {
  const auto it = std::ranges::find(boxed_, hash, &Boxed::hash);
  return it == boxed_.end() ? nullptr : &*it;
}

std::span<const FormWords> FrameData::table(const ir::Hash& hash) const {
  if (table_.empty() || !(hash == table_hash_)) throw std::invalid_argument("engine.copy_forms: the frame has no table of forms of hash " + hash.hex());
  return table_;
}

// ---- engine.form_boxes ------------------------------------------------------------------------------------------------

namespace {
struct Forms {
  Bytes points, boxes, rest, indices;
  U vertices, steps, step, form, first, triangles, rest_steps, rest_step;
};
static_assert(sizeof(Forms) == 64);
static_assert(sizeof(Push) == palladion::render::shapes::shaders::push::boxes::gPass::size);
constexpr char kFormsAxis[] = "forms", kFormPoints[] = "form points";  // the points, and the triangles that are measured

const FrameData::Boxed& boxed_of(const void* frame, const Node& node) {
  const FrameData::Boxed* b = frame_data(frame).boxed(node.params[0].hash);
  if (!b) throw std::invalid_argument("engine.form_boxes: the frame has no forms of hash " + node.params[0].hash.hex());
  return *b;
}

Fragment plan_boxes(const NodeShape& n) {
  using enum gpu::Access;
  using Fs = Cost::Fs;
  Fragment f;
  f.slots = {{"records", gpu::SlotKind::Bytes, gpu::Memory::Stream}};
  PassTemplate p;
  p.name = "shapes.boxes";
  p.uses = {{SlotRef::own(0), Read, gpu::kStageCompute}, {SlotRef::input(0), Read, gpu::kStageCompute}, {SlotRef::output(Port::Main), Write, gpu::kStageCompute}};
  if (!n.inputs[1].empty()) p.uses.push_back({SlotRef::input(1, 0), Read, gpu::kStageCompute});
  // Provisional: as shapes.places, of which a point is a 64th of a unit.
  p.cost = Cost{Fs::fs(25'000'000'000), Fs::fs(40'000'000), {{kFormPoints, Fs::fs(625'000)}}};
  p.cut = CutAxis{kFormsAxis, 1, std::nullopt};
  p.table = 0;
  f.passes.push_back(std::move(p));
  return f;
}

Sizes size_boxes(const SizeContext& c) {
  Sizes s;
  try {
    const auto& b = boxed_of(c.frame, *c.nodes.front());
    Bytes all = 0, most = 0;
    for (const auto& [m, mesh, triangles, rest] : b.members) {
      const Bytes points = (Bytes(m.layout.vertices) + (rest ? triangles : 0)) * m.layout.steps;
      all += m.forms * points, most = std::max(most, points);
    }
    s.counts = {{kFormsAxis, std::max<Bytes>(1, b.boxes), std::nullopt}, {kFormPoints, all, most}};
    s.slots = {std::max<std::size_t>(1, b.members.size()) * sizeof(Forms)};
  } catch (const std::exception& e) {
    s.error = e.what();
  }
  return s;
}

void record_boxes(RecordContext& c) {
  const auto& b = boxed_of(c.frame, *c.nodes.front());
  auto* e = c.open();
  if (!e) return;
  const TableRow row = c.table(*e);
  if (row.bytes.empty()) return;  // the recording is refused
  const Residents& r = frame_data(c.frame).residents();
  const auto pins = r.set()->pin(c);
  if (pins.empty()) return;  // likewise
  const Bytes points = e->address(c.uses[1][0]), out = e->address(c.uses[2][0]), rests = c.uses.size() > 3 ? e->address(c.uses[3][0]) : 0;
  for (std::size_t k = 0; k < b.members.size(); ++k) {
    const auto& [m, mesh, triangles, rest] = b.members[k];
    const Forms to{points + m.offset, out + Bytes(m.box) * kBoxBytes, rest ? rests + rest->offset : 0, pins[r.faces(mesh)], m.layout.vertices, m.layout.steps,
                   U(m.layout.step_bytes() / 4), U(m.layout.bytes() / 4), m.box, triangles, rest ? rest->layout.steps : 1, rest ? U(rest->layout.step_bytes() / 4) : 0};
    std::memcpy(row.bytes.data() + k * sizeof to, &to, sizeof to);
  }
  const Bytes begin = c.chunk.end ? c.chunk.begin : 0, end = std::min<Bytes>(b.boxes, c.chunk.end ? c.chunk.end : b.boxes);
  if (begin < end) {
    const Push push{row.address, U(begin), U(end), 0, U(b.members.size())};
    const U n = U(end - begin);
    e->dispatch(c.pipelines[0], &push, sizeof push, std::min(n, kFold), (n + kFold - 1) / kFold);
  }
  e->end();
}

// ---- engine.copy_forms ------------------------------------------------------------------------------------------------

std::span<const FormWords> table_of(const void* frame, const Node& node) { return frame_data(frame).table(node.params[0].hash); }
Bytes table_bytes(std::span<const FormWords> table) {
  Bytes rows = 0;
  for (const FormWords& f : table) rows += f.rows;
  return std::max<Bytes>(rows, 1) * sizeof(U);
}
Fragment plan_table() {
  Fragment f;
  f.cpu = true;
  f.slots = {{"forms", gpu::SlotKind::Bytes, gpu::Memory::Stream}};
  PassTemplate p;
  p.name = "shapes.copy_forms", p.kind = gpu::PassKind::Copy;
  p.uses = {{SlotRef::own(0), gpu::Access::Read, gpu::kStageCopy}, {SlotRef::output(Port::Main), gpu::Access::Write, gpu::kStageCopy}};
  f.passes.push_back(std::move(p));
  return f;
}
Sizes size_table(const SizeContext& c) {
  Sizes s;
  try {
    const auto table = table_of(c.frame, *c.nodes.front());
    for (const FormWords& f : table)
      if (f.forms->count > kFormMask) s.error = "engine.copy_forms: a thing has " + std::to_string(f.forms->count) + " forms, over the " + std::to_string(kFormMask) + " that are told apart";
    s.slots = {table_bytes(table)};
  } catch (const std::exception& e) {
    s.error = e.what();
  }
  return s;
}
void fill_table(const CpuContext& c) {
  std::byte* to = c.stream[0].data();
  std::vector<U> own;  // of rows that each have their own
  for (const FormWords& f : table_of(c.frame, *c.nodes.front())) {
    const std::vector<U>* of = &f.forms->of_row;
    if (of->empty()) own.resize(f.rows), std::iota(own.begin(), own.end(), 0u), of = &own;
    std::memcpy(to, of->data(), f.rows * sizeof(U)), to += f.rows * sizeof(U);
  }
}
}  // namespace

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
  ensure_form(r), ensure_boxes_form(r), ensure_table_form(r);
  NodeKind table = k;
  table.id = kTableKind, table.params[0].name = "table";
  NodeKind boxes = k;
  boxes.id = kBoxesKind;
  boxes.params[0].name = "forms";
  PortDecl points;
  points.name = "points", points.domain = Domain::Data, points.structure = Structure::Records;
  boxes.inputs = {points, points};
  boxes.inputs[1].name = "rest", boxes.inputs[1].list = true;  // or none
  std::string error;
  if (!r.add_kind(std::move(k), &error) || !r.add_kind(std::move(boxes), &error) || !r.add_kind(std::move(table), &error)) throw std::logic_error("shapes: " + error);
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
    Bytes bytes = 4;
    try {
      bytes = prepared(c.frame, *c.nodes.front()).bytes;
    } catch (const std::exception&) {
    }
    return std::vector<std::vector<Bytes>>{{bytes}};
  };
  i.exec.record = record;
  std::string error;
  if (!r.add_implementation(std::move(i), &error)) throw std::logic_error("shapes: " + error);
  const auto of_boxes = palladion::render::shapes::shaders::boxes();
  Implementation b;
  b.kind = kBoxesKind, b.id = kBoxesImplementation, b.group = kGroup;
  b.classes = {gpu::DeviceClass::AppleTile, gpu::DeviceClass::VulkanCore};
  b.forms = {kBoxesForm, "", {{kForm}, {kForm}}};
  b.exec.modules = {of_boxes};
  b.exec.pipelines = {gpu::ComputePipelineDesc{of_boxes, "shapesBoxes", "shapes.boxes"}};
  b.exec.plan = [](std::span<const NodeShape> n, const PlanContext&) { return plan_boxes(n.front()); };
  b.exec.sizes = size_boxes;
  b.exec.outputs = [](const SizeContext& c) {
    const auto& data = regions::FrameContext::from(c.frame).producers.shapes;
    const auto* of = data ? data->boxed(c.nodes.front()->params[0].hash) : nullptr;
    return std::vector<std::vector<Bytes>>{{of ? std::max<Bytes>(1, of->boxes) * kBoxBytes : kBoxBytes}};
  };
  b.exec.record = record_boxes;
  if (!r.add_implementation(std::move(b), &error)) throw std::logic_error("shapes: " + error);
  Implementation t;
  t.kind = kTableKind, t.id = kTableImplementation, t.group = kGroup;
  t.classes = {gpu::DeviceClass::AppleTile, gpu::DeviceClass::VulkanCore};
  t.forms = {kTableForm, "", {}};
  t.exec.plan = [](std::span<const NodeShape>, const PlanContext&) { return plan_table(); };
  t.exec.sizes = size_table;
  t.exec.outputs = [](const SizeContext& c) {
    try {
      return std::vector<std::vector<Bytes>>{{table_bytes(table_of(c.frame, *c.nodes.front()))}};
    } catch (const std::exception&) {  // `size_table`'s to say
      return std::vector<std::vector<Bytes>>{{sizeof(U)}};
    }
  };
  t.exec.cpu = fill_table;
  t.exec.record = [](RecordContext& c) { c.list.copy(c.pass, 0, 0, c.sizes.slots.at(0)); };
  if (!r.add_implementation(std::move(t), &error)) throw std::logic_error("shapes: " + error);
  for (const auto cls : {gpu::DeviceClass::AppleTile, gpu::DeviceClass::VulkanCore})
    for (const char* kind : {kKind, kBoxesKind, kTableKind})
      if (!r.prefer(kind, cls, {kGroup}, &error)) throw std::logic_error("shapes: " + error);
}

}  // namespace palladion::render::shapes
