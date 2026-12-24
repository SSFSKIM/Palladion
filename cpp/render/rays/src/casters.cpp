#include <algorithm>
#include <cmath>
#include <cstring>
#include <span>
#include <stdexcept>
#include <unordered_map>
#include <utility>

#include "palladion/graph/preset.h"
#include "palladion/graph/today.h"
#include "palladion/render/exprnodes/groups.h"
#include "palladion/render/rays/rays.h"
#include "palladion/scene/encoder.h"

namespace palladion::render::rays {

using namespace graph;

namespace {

using Vec = std::array<float, 3>;
Vec cross(const Vec& a, const Vec& b) {
  return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
}
float dot(const Vec& a, const Vec& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }

// Whether the matrix is finite and has a volume no thinner than instance_transform would leave it, told without a
// division: nearly every caster's is, in frames of a hundred thousand of them. False decides nothing.
bool plainly_solid(const scene::Mat4& m) {
  const Vec a{m[0], m[1], m[2]}, b{m[4], m[5], m[6]}, c{m[8], m[9], m[10]};
  const float volume = dot(cross(a, b), c), longest = std::max({dot(a, a), dot(b, b), dot(c, c)});
  const float moved = (m[12] + m[13] + m[14]) * 0.f;  // not a number where one is without end
  return volume * volume > 1e-12f * longest * longest * longest && moved == 0;
}

// The matrix as an instance takes it, which has to have an inverse. One that flattens a thing still casts: it keeps a
// millionth of a thickness. One that leaves a line or a point does not: false.
bool instance_transform(const scene::Mat4& m, float (&out)[12]) {
  if (plainly_solid(m)) {
    for (int r = 0; r < 3; ++r)
      for (int k = 0; k < 4; ++k) out[4 * r + k] = m[4 * k + r];
    return true;
  }
  std::array<Vec, 3> c;
  float most = 0, sum = 0;
  for (int k = 0; k < 4; ++k)
    for (int r = 0; r < 3; ++r) {
      const float x = m[4 * k + r];
      sum += x * 0.f;  // not a number, of one that is none or without end
      if (k < 3) c[k][r] = x, most = std::max(most, std::abs(x));
    }
  if (sum != 0 || !(most > 0)) return false;
  std::array<Vec, 3> u = c;  // of a largest component of about 1, so that no product below leaves a float's range
  const float less = 1 / most;
  if (!std::isfinite(less)) return false;  // smaller than anything a frame shows
  for (Vec& v : u)
    for (float& x : v) x *= less;
  constexpr float kThin = 1e-6f;
  if (const float volume = dot(cross(u[0], u[1]), u[2]); std::abs(volume) < kThin) {
    int flat = 0;  // the column that the other two are widest apart without
    float widest = -1;
    Vec normal{};
    for (int k = 0; k < 3; ++k) {
      const Vec n = cross(u[(k + 1) % 3], u[(k + 2) % 3]);
      if (const float w = dot(n, n); w > widest) widest = w, normal = n, flat = k;
    }
    if (!(widest > kThin * kThin * kThin * kThin)) return false;
    const float step = std::copysign(most * kThin / std::sqrt(widest), volume);  // away from none at all
    for (int r = 0; r < 3; ++r) c[flat][r] += normal[r] * step;
  }
  for (int r = 0; r < 3; ++r) {
    for (int k = 0; k < 3; ++k) out[4 * r + k] = c[k][r];
    out[4 * r + 3] = m[12 + r];
  }
  return true;
}

struct HashOfHash {
  std::size_t operator()(const ir::Hash& h) const {
    std::size_t out;
    std::memcpy(&out, h.bytes.data(), sizeof out);
    return out;
  }
};

std::uint32_t leaf_steps(const scene::Kernel& k) {
  return k.leaf_count ? std::uint32_t(k.params.size() / k.leaf_count) : 1;
}

ParamDecl param(const char* name, ParamType type, bool shape = false) {
  ParamDecl p;
  p.name = name;
  p.type = type;
  p.shape = shape;
  return p;
}

}  // namespace

std::vector<std::uint32_t> moment_steps(std::uint32_t steps, std::uint32_t moments) {
  std::vector<std::uint32_t> out;
  for (std::uint32_t m = 0; m < kMoments; ++m)
    if (const std::uint32_t s = moment_step(m, steps, moments); out.empty() || out.back() != s) out.push_back(s);
  return out;
}

std::shared_ptr<const Casters> Casters::of(std::shared_ptr<const scene::FrameDescription> d, std::uint32_t steps,
                                           std::uint32_t moments) {
  if (!d || !d->scene3) throw std::invalid_argument("rays: a frame without a 3D section");
  if (!steps || (moments != 1 && moments != 2 && moments != 4 && moments != kMoments))
    throw std::invalid_argument("rays: a shutter of no steps, or moments that are not 1, 2, 4 or 8");
  std::vector<const scene::Draw3*> draws;
  draws.reserve(d->scene3->draw_count);
  d->scene3->each_draw([&](std::uint32_t, const scene::Draw3& draw) { draws.push_back(&draw); });
  const scene::Vec3d& origin = d->scene3->origin;
  if (draws.size() > (1u << 24)) throw std::length_error("rays: more draws than an instance's 24 bits name");
  auto out = std::make_shared<Casters>();
  out->moments = moments;
  std::array<std::unordered_map<ir::Hash, std::uint32_t, HashOfHash>, 2> meshes;  // of what is opaque or not: a mesh's structure
  std::size_t moving = 0;
  for (const scene::Draw3* draw : draws) moving += draw->casts_shadows && draw->model.size() > 1;
  out->placed.reserve(draws.size() + moving * (moment_steps(steps, moments).size() - 1));
  for (std::uint32_t i = 0; i < draws.size(); ++i) {
    const scene::Draw3& draw = *draws[i];
    // A description of many draws lies all over memory.
    if (i + 8 < draws.size()) {
      if (const scene::Draw3& soon = *draws[i + 4]; !soon.model.empty())
        for (std::size_t k = 0; k < soon.model.size(); ++k) __builtin_prefetch(&soon.model[k]);
      for (std::size_t at = 0; at < sizeof draw; at += 64) __builtin_prefetch(reinterpret_cast<const char*>(draws[i + 8]) + at);
    }
    if (!draw.casts_shadows || draw.domain != schema::RadiometricDomain::SceneReferred || draw.model.empty()) continue;
    const bool mesh = draw.kind == scene::Draw3::Kind::Mesh, opaque = !draw.translucent;
    if (!mesh && (draw.kernel.u_samples < 2 || draw.kernel.v_samples < 2)) continue;  // no triangle
    const std::uint32_t of_leaves = mesh ? 1 : std::max(1u, leaf_steps(draw.kernel));
    std::vector<std::uint32_t> at;  // a surface's steps, in the order of its structures
    std::uint32_t first = ~0u;      // its first structure, named once an instance is
    const auto name = [&] {
      if (first != ~0u) return;
      if (mesh) {
        const auto [it, fresh] = meshes[opaque].emplace(draw.mesh, std::uint32_t(out->structures.size()));
        first = it->second;
        if (!fresh) return;
      } else {
        first = std::uint32_t(out->structures.size());
      }
      const std::uint32_t count = mesh ? 1 : std::uint32_t(at.size());
      for (std::uint32_t k = 0; k < count; ++k) out->structures.push_back({std::uint32_t(out->parts.size()), k});
      out->parts.push_back({i, mesh, opaque, count});
    };
    if (!mesh) at = moment_steps(of_leaves, moments);
    const std::size_t from = out->placed.size();
    for (std::uint32_t m = 0; m < kMoments;) {
      const auto shows = [&](std::uint32_t at_moment) {
        return std::pair{draw.model.size() == 1 ? 0 : moment_step(at_moment, steps, moments), moment_step(at_moment, of_leaves, moments)};
      };
      const auto now = shows(m);
      std::uint32_t mask = 0;
      for (; m < kMoments && shows(m) == now; ++m) mask |= 1u << m;
      Placed p;
      if (!instance_transform(seen_from(draw.model.at(now.first), origin), p.transform)) continue;
      name();
      std::uint32_t ordinal = 0;
      if (of_leaves > 1) ordinal = std::uint32_t(std::ranges::find(at, now.second) - at.begin());
      p.index = i | mask << 24;
      p.what = (first + ordinal) | gpu::instanceFlags(gpu::Instance::Opacity::AsBuilt) << 24;
      // At rest from one step to the next, it is one instance.
      if (Placed* last = out->placed.size() > from ? &out->placed.back() : nullptr;
          last && last->what == p.what && std::memcmp(last->transform, p.transform, sizeof p.transform) == 0)
        last->index |= p.index;
      else out->placed.push_back(p);
    }
  }
  if (out->placed.empty()) return nullptr;
  if (out->structures.size() > (1u << 24)) throw std::length_error("rays: more structures than an instance's 24 bits name");
  out->description = std::move(d);
  return out;
}

void register_kinds(Registry& r) {
  const auto add = [&](NodeKind k) {
    k.stage = Stage::Data;
    k.output = fixed(ProductType{Domain::Data, Structure::Records, Coverage::None, {}});
    k.reuse = Reuse::Shared;
    std::string error;
    if (!r.add_kind(std::move(k), &error)) throw std::logic_error("rays: " + error);
  };
  PortDecl data;
  data.domain = Domain::Data;
  data.structure = Structure::Records;
  NodeKind mesh;
  mesh.id = kMeshRays;
  mesh.params = {param("mesh", ParamType::Hash), param("opaque", ParamType::Bool)};
  add(std::move(mesh));
  NodeKind surface;
  surface.id = kSurfaceRays;
  data.name = "surface";
  surface.inputs = {data};
  surface.params = {param("u_samples", ParamType::U32), param("v_samples", ParamType::U32), param("leaf_steps", ParamType::U32, true),
                    param("moments", ParamType::U32, true), param("opaque", ParamType::Bool), param("offset", ParamType::U32)};
  add(std::move(surface));
  NodeKind scene;
  scene.id = kSceneRays;
  data.name = "parts";
  data.list = true;
  scene.inputs = {data};
  scene.params = {param("placed", ParamType::Hash), param("instances", ParamType::U32)};
  add(std::move(scene));
}

NodeRef add_scene(GraphBuilder& b, const Casters& c) {
  // Which of the nodes that evaluate the frame's formula surfaces each one's streams are in, and where.
  struct Streams {
    std::uint32_t node = 0;
    std::uint64_t offset = 0;
  };
  std::unordered_map<std::uint32_t, Streams> streams;
  std::vector<Input> evaluated;
  if (std::ranges::any_of(c.parts, [](const Casters::Part& p) { return !p.mesh; })) {
    evaluated = formula_surfaces(b, *c.description->scene3);
    std::uint32_t node = 0;
    for (const exprnodes::Group& g : exprnodes::groups_of(*c.description->scene3)) {
      for (const exprnodes::Member& m : g.members) streams.emplace(m.draw, Streams{node, m.offset});
      ++node;
    }
  }
  std::vector<Input> parts;
  parts.reserve(c.parts.size());
  for (const Casters::Part& p : c.parts) {
    const scene::Draw3& draw = c.description->scene3->draw(p.draw);
    if (p.mesh) {
      parts.push_back(Input::of(b.add(kMeshRays, {Value::of(draw.mesh), Value::boolean(p.opaque)})));
    } else {
      const scene::Kernel& k = draw.kernel;
      const Streams& at = streams.at(p.draw);
      parts.push_back(Input::of(b.add(kSurfaceRays,
                                      {Value::u32(k.u_samples), Value::u32(k.v_samples), Value::u32(std::max(1u, leaf_steps(k))),
                                       Value::u32(c.moments), Value::boolean(p.opaque), Value::u32(std::uint32_t(at.offset))},
                                      {{evaluated.at(at.node)}})));
    }
  }
  // Which structure of which part each place in `structures` is, and then every instance.
  scene::Encoder e("palladion.rays.placed.v1");
  e.u64(c.structures.size());
  for (const Casters::Structure& s : c.structures) e.u32(s.part).u32(s.ordinal);
  e.u64(c.placed.size()).raw(c.placed.data(), c.placed.size() * sizeof(Placed));
  return b.add(kSceneRays, {Value::of(e.done()), Value::u32(std::uint32_t(c.placed.size()))}, {std::move(parts)});
}

FrameData::FrameData(std::shared_ptr<const Casters> c, std::shared_ptr<const loop::ResidentSet> set,
                     const std::function<Mesh(std::uint32_t)>& mesh)
    : casters(std::move(c)), residents(std::move(set)) {
  if (!casters) throw std::invalid_argument("rays: a frame's data without its casters");
  for (const Casters::Part& p : casters->parts)
    if (p.mesh) meshes_.emplace(casters->description->scene3->draw(p.draw).mesh, mesh(p.draw));
}

const FrameData::Mesh& FrameData::mesh(const ir::Hash& h) const {
  const auto it = meshes_.find(h);
  if (it == meshes_.end()) throw std::invalid_argument("rays: mesh " + h.hex() + " is none of the frame's casters");
  return it->second;
}

}  // namespace palladion::render::rays
