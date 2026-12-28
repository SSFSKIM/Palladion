// The meshes of a frame whose points are data over time (scene::Shape), shared out among the nodes that pose them
// (engine.shapes, shapes.h), and where each one's points lie in its node's product. The graph's builder, the node and every
// reader of the product take it from here. As with formula surfaces (exprnodes/groups.h): one that is itself a lot of work is
// a node of its own, so that it is not done again for a small neighbour's sake, the others share one, and what is drawn in
// several places is posed once.
#pragma once
#include <algorithm>
#include <cstdint>
#include <cstring>
#include <map>
#include <memory>
#include <vector>

#include "palladion/ir/hash.h"
#include "palladion/render/shapes/layout.h"
#include "palladion/scene/description.h"

namespace palladion::render::shapes {

inline constexpr std::uint32_t kNoValue = 0xFFFFFFFFu;

/// Which of its values a draw's colour follows or its shader reads, or kNoValue.
inline std::uint32_t value_of(const scene::Draw3& d) {
  return d.color_by && d.color_by->value == schema::SurfaceValue::Vertex ? d.color_by->output : d.shader && d.shape ? d.shape->value : kNoValue;
}
inline std::uint32_t steps_of(const scene::Shape& s) { return std::uint32_t(s.at.size()); }
/// Whether the draw is one with something to show.
inline bool posed(const scene::Draw3& d) { return d.kind == scene::Draw3::Kind::Shape && d.shape && d.shape->triangles && d.shape->vertices && !d.shape->at.empty(); }
/// Whether its points are the same at every step.
inline bool holds_still(const scene::Shape& s) { return std::ranges::all_of(s.at, [&](const auto& a) { return a == s.at.front(); }); }
inline PosedLayout layout_of(const scene::Shape& s, std::uint32_t value) { return {steps_of(s), s.vertices, value != kNoValue}; }

struct Member {
  std::uint32_t draw = 0;  // its number in the scene
  PosedLayout layout;
  std::uint64_t offset = 0;  // the bytes before it in the product
  bool again = false;        // an earlier member of the group is the same: these are its points
};
struct Group {
  std::vector<Member> members;  // in the draws' order
  std::uint64_t bytes = 0;
};

inline constexpr std::uint64_t kAloneBytes = std::uint64_t(1) << 20;
inline constexpr std::uint64_t kGroupBytes = std::uint64_t(64) << 20;

/// From how many triangles on one is a node of its own for what rays meet of it, and its shape at rest too (at_rest, below).
/// Smaller ones share both.
inline constexpr std::uint32_t kRestFrom = 8192;

/// Whether the posing reads the same of both.
inline bool same_shape(const scene::Shape& a, const scene::Shape& b) {
  if (&a == &b) return true;
  if (a.skinned() || b.skinned()) {
    if (a.mesh != b.mesh || a.skin != b.skin || a.at.size() != b.at.size()) return false;
    const auto same = [](const auto& x, const auto& y) { return x == y || (x->size() == y->size() && std::memcmp(x->data(), y->data(), x->size() * sizeof(float)) == 0); };
    for (std::size_t k = 0; k < a.at.size(); ++k)
      if (!same(a.bent[a.at[k].from], b.bent[b.at[k].from]) || !same(a.bent[a.at[k].to], b.bent[b.at[k].to]) || a.at[k].share != b.at[k].share) return false;
    return true;
  }
  if (a.mesh != b.mesh || a.at.size() != b.at.size() || a.step != b.step || a.carried != b.carried || a.slides != b.slides) return false;
  for (std::size_t k = 0; k < a.at.size(); ++k)
    if (a.samples[a.at[k].from] != b.samples[b.at[k].from] || a.samples[a.at[k].to] != b.samples[b.at[k].to] || a.at[k].share != b.at[k].share) return false;
  return true;
}

/// The nodes of a scene's posed meshes: element k of their products, which follow the formula surfaces', is the k-th one's.
inline std::vector<Group> groups_of(const scene::Scene3& s) {
  std::vector<Group> out;
  std::size_t open = ~std::size_t(0);  // the group that still takes small ones
  // Those so far that no other was the same as, by their mesh: only one of the same can be.
  struct First {
    const scene::Shape* shape;
    std::uint32_t value;
    std::size_t group;
    std::uint64_t offset;
  };
  std::map<ir::Hash, std::vector<First>> known;
  const auto put = [&](std::uint32_t i, const scene::Draw3& d) {
    Member m{i, layout_of(*d.shape, value_of(d)), 0, false};
    std::vector<First>& like = known[d.shape->mesh];
    for (const First& o : like)
      if (o.value == value_of(d) && same_shape(*o.shape, *d.shape)) {
        m.offset = o.offset, m.again = true;
        out[o.group].members.push_back(m);
        return;
      }
    const std::uint64_t bytes = m.layout.bytes();
    if (bytes >= kAloneBytes) {
      like.push_back({d.shape.get(), value_of(d), out.size(), 0});
      out.push_back({{m}, bytes});
      return;
    }
    if (open == ~std::size_t(0) || out[open].bytes + bytes > kGroupBytes) open = out.size(), out.emplace_back();
    m.offset = out[open].bytes;
    like.push_back({d.shape.get(), value_of(d), open, m.offset});
    out[open].members.push_back(m), out[open].bytes += bytes;
  };
  for (const auto& [run, first] : s.runs)
    for (std::uint32_t k = 0; run->sampled && k < run->draws.size(); ++k)
      if (posed(run->draws[k])) put(first + k, run->draws[k]);
  return out;
}

namespace detail {
struct Words {
  std::vector<std::uint8_t> bytes;
  void put(const void* from, std::size_t n) { bytes.insert(bytes.end(), static_cast<const std::uint8_t*>(from), static_cast<const std::uint8_t*>(from) + n); }
  void put(const scene::Shape& s, std::uint32_t value) {
    put(s.mesh.bytes.data(), 32);
    const std::uint32_t counts[] = {s.points, s.vertices, s.triangles, steps_of(s), std::uint32_t(s.carried) | std::uint32_t(s.slides) << 1, value};
    put(counts, sizeof counts), put(&s.step, sizeof s.step);
    if (s.skinned()) {
      put(s.skin.bytes.data(), 32);
      for (const auto& a : s.at) {
        for (const auto& b : {s.bent[a.from], s.bent[a.to]}) put(b->data(), b->size() * sizeof(float));
        put(&a.share, sizeof a.share);
      }
      return;
    }
    for (const auto& a : s.at) put(s.samples[a.from].bytes.data(), 32), put(s.samples[a.to].bytes.data(), 32), put(&a.share, sizeof a.share);
  }
};
}  // namespace detail

/// Everything that a node's work reads, and nothing of where the meshes stand or how they look.
inline ir::Hash shape_hash(const scene::Shape& s, std::uint32_t value = kNoValue) {
  detail::Words w;
  w.put(s, value);
  return ir::blake3(w.bytes);
}
inline ir::Hash group_hash(const scene::Scene3& s, const Group& g) {
  detail::Words w;
  for (const Member& m : g.members)
    if (!m.again) w.put(*s.draw(m.draw).shape, value_of(s.draw(m.draw)));
  return ir::blake3(w.bytes);
}

/// The shape at rest that rays' structure of one is refitted from: its record's first sample, or as its rig has it when it
/// is told nothing. False where it says none.
inline bool rests(const scene::Shape& s) { return s.skinned() ? s.bent_rest != nullptr : s.rest != ir::Hash{}; }
inline scene::Shape at_rest(const scene::Shape& s) {
  scene::Shape out;
  out.mesh = s.mesh, out.at = {{}}, out.step = 1;
  if (s.skinned()) out.skin = s.skin, out.bent = {s.bent_rest};
  else out.samples = {s.rest};
  out.points = s.points, out.vertices = s.vertices, out.triangles = s.triangles;
  return out;
}

/// shape_hash of shapes at rest, worked out once for those of one mesh that rest alike: a crowd has each many times.
class RestNames {
 public:
  /// Of one that rests.
  const ir::Hash& of(const scene::Shape& s) {
    std::vector<Named>& same = named_[s.mesh];
    const ir::Hash& from = s.skinned() ? s.skin : s.rest;
    for (const Named& n : same)
      if (n.from == from && (!s.skinned() || n.bent == s.bent_rest || (n.bent && *n.bent == *s.bent_rest))) return n.name;
    return same.emplace_back(from, s.skinned() ? s.bent_rest : nullptr, shape_hash(at_rest(s))).name;
  }

 private:
  struct Named {
    ir::Hash from;
    std::shared_ptr<const std::vector<float>> bent;
    ir::Hash name;
  };
  std::map<ir::Hash, std::vector<Named>> named_;
};

}  // namespace palladion::render::shapes
