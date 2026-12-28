// The meshes of a frame whose points are data over time (scene::Shape), shared out among the nodes that pose them
// (engine.shapes, shapes.h), and where each one's points lie in its node's product. The graph's builder, the node and every
// reader of the product take it from here. As with formula surfaces (exprnodes/groups.h): one that is itself a lot of work is
// a node of its own, so that it is not done again for a small neighbour's sake, the others share one, and what is drawn in
// several places is posed once.
//
// One whose points go on from there (scene::Shape::bend) is worked out in two: engine.shapes poses it at rest, and engine.bend
// (exprnodes/node.h) says where each of those points goes. A reader sees the second one's product alone, which is laid out as the
// other's. What is at rest at every moment is posed once, however long it bends.
//
// One that is copied and bends by its copy's row (scene::Shape::forms) has a node of its own, engine.forms (exprnodes/node.h), which
// poses all its forms from the one at rest, by what engine.rows works out of the rows.
#pragma once
#include <algorithm>
#include <cstdint>
#include <cstring>
#include <functional>
#include <map>
#include <memory>
#include <span>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

#include "palladion/eval/tables.h"
#include "palladion/ir/hash.h"
#include "palladion/render/shapes/layout.h"
#include "palladion/scene/description.h"

namespace palladion::render::shapes {

inline constexpr std::uint32_t kNoValue = 0xFFFFFFFFu;

/// Which of its values a draw's colour follows or its shader reads, or kNoValue.
inline std::uint32_t value_of(const scene::Draw3& d) {
  return d.color_by && d.color_by->value == schema::SurfaceValue::Vertex ? d.color_by->output : d.shader && d.shape ? d.shape->value : kNoValue;
}
/// Whether that is a number of its samples, and not where the point is at rest.
inline bool sampled_value(std::uint32_t value) { return value < scene::kRestPlace; }
inline std::uint32_t steps_of(const scene::Shape& s) { return scene::shape_steps(s); }
/// Whether the draw is one with something to show.
inline bool posed(const scene::Draw3& d) { return d.kind == scene::Draw3::Kind::Shape && d.shape && d.shape->triangles && d.shape->vertices && !d.shape->at.empty(); }
/// Whether its points are the same at every step.
inline bool holds_still(const scene::Shape& s) {
  if (scene::told_steps(s) > 1) return false;
  const std::size_t n = s.bend.leaf_count;
  for (std::size_t i = n; i < s.bend.params.size(); ++i)
    if (std::memcmp(&s.bend.params[i], &s.bend.params[i - n], sizeof(float))) return false;
  return std::ranges::all_of(s.at, [&](const auto& a) { return a == s.at.front(); });
}
/// Whether its shader may ask where a point is at rest, which is elsewhere.
inline bool rested(const scene::Draw3& d) { return d.shader && d.shape && scene::bent(*d.shape); }
inline PosedLayout layout_of(const scene::Shape& s, std::uint32_t value, bool rested = false) { return {steps_of(s), s.vertices, value != kNoValue, rested}; }
inline PosedLayout layout_of(const scene::Draw3& d) { return layout_of(*d.shape, value_of(d), rested(d)); }
/// Of a bent one at rest.
inline PosedLayout rest_layout_of(const scene::Shape& s, std::uint32_t value) { return {std::uint32_t(s.at.size()), s.vertices, sampled_value(value)}; }

struct Member {
  std::uint32_t draw = 0;  // its number in the scene
  PosedLayout layout;
  std::uint64_t offset = 0;  // the bytes before it in the product
  bool again = false;        // an earlier member of the group is the same: these are its points
  std::uint32_t rest = 0;    // of a bent one, which of `Group::rest` it goes on from
  std::uint32_t forms = 1;   // each of them of `layout`, one after another
  std::uint32_t box = 0;     // which box of the group's is its first form's (form.h)
  std::uint64_t bytes() const { return forms * layout.bytes(); }
};
struct Group {
  std::vector<Member> members;  // in the draws' order
  std::uint64_t bytes = 0;
  /// All of them bend, and these are the meshes at rest that they go on from, in the product of a node of their own.
  std::vector<Member> rest;
  std::uint64_t rest_bytes = 0;
  bool bent() const { return !rest.empty(); }
  bool formed = false;    // each copy, or each of some, has a form of its own: there is one member then
  bool copied = false;    // some of its members are copied, and whoever draws those asks for the forms' boxes
  std::uint32_t boxes = 0;  // of all members' forms
};

inline constexpr std::uint64_t kAloneBytes = std::uint64_t(1) << 20;
inline constexpr std::uint64_t kGroupBytes = std::uint64_t(64) << 20;

/// From how many triangles on one is a node of its own for what rays meet of it, and its shape at rest too (at_rest, below).
/// Smaller ones share both.
inline constexpr std::uint32_t kRestFrom = scene::kKeyAlone;

inline bool same_bend(const scene::Kernel& a, const scene::Kernel& b) {
  return a.kernel == b.kernel && a.outputs == b.outputs && a.params.size() == b.params.size() &&
         (a.params.empty() || !std::memcmp(a.params.data(), b.params.data(), a.params.size() * sizeof(float)));
}
/// Whether the posing reads the same of both, where they are at rest.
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

/// Told apart by most of what same_shape and same_bend compare.
inline std::size_t shape_key(const scene::Shape& s, std::uint32_t value) {
  std::size_t key = value;
  const auto mix = [&](const void* at, std::size_t bytes) { key = key * 31 + std::hash<std::string_view>()({static_cast<const char*>(at), bytes}); };
  mix(s.mesh.bytes.data(), 32);
  if (s.skinned()) {
    mix(s.skin.bytes.data(), 32);
    for (const auto& a : s.at) mix(s.bent[a.from]->data(), s.bent[a.from]->size() * sizeof(float)), mix(&a.share, sizeof a.share);
    return key;
  }
  for (const auto& a : s.at) mix(s.samples[a.from].bytes.data(), 32), mix(&a.share, sizeof a.share);
  return key;
}
inline std::size_t bend_key(const scene::Kernel& k, std::size_t key) {
  key = key * 31 + std::hash<std::string_view>()({reinterpret_cast<const char*>(k.kernel.bytes.data()), 32});
  return key * 31 + std::hash<std::string_view>()({reinterpret_cast<const char*>(k.params.data()), k.params.size() * 4});
}

/// The nodes of a scene's posed meshes: element k of their products, which follow the formula surfaces', is the k-th one's. Those
/// that bend come last.
inline std::vector<Group> groups_of(const scene::Scene3& s) {
  std::vector<Group> out;
  std::size_t open = ~std::size_t(0);  // the group that still takes small ones
  std::vector<Group> bends;
  std::unordered_multimap<std::size_t, std::pair<std::size_t, std::size_t>> placed, bending, resting;  // the group and its member, by key
  std::size_t takes[2] = {open, open};  // and of those that bend, of what holds still at rest and what doesn't
  const auto put_bent = [&](std::uint32_t i, const scene::Draw3& d) {
    const std::uint32_t value = value_of(d);
    Member m{i, layout_of(d), 0, false};
    if (d.shape->forms) {
      const PosedLayout rest = rest_layout_of(*d.shape, value);
      m.forms = scene::forms_of(*d.shape);
      bends.push_back({{m}, m.bytes(), {{i, rest, 0, false}}, rest.bytes(), true});
      return;
    }
    const std::size_t rest_key = shape_key(*d.shape, value), key = bend_key(d.shape->bend, rest_key);
    for (auto [it, last] = bending.equal_range(key); it != last; ++it) {
      const Member o = bends[it->second.first].members[it->second.second];
      const scene::Draw3& other = s.draw(o.draw);
      if (value_of(other) != value || !(o.layout == m.layout) || !same_bend(other.shape->bend, d.shape->bend) || !same_shape(*other.shape, *d.shape)) continue;
      m.offset = o.offset, m.again = true, m.rest = o.rest;
      bends[it->second.first].members.push_back(m);
      return;
    }
    const std::uint64_t bytes = m.layout.bytes();
    std::size_t& at = takes[d.shape->at.size() > 1];
    std::size_t to = at;
    if (bytes >= kAloneBytes) to = bends.size(), bends.emplace_back();
    else if (to == ~std::size_t(0) || bends[to].bytes + bytes > kGroupBytes) to = at = bends.size(), bends.emplace_back();
    Group& g = bends[to];
    const PosedLayout rest = rest_layout_of(*d.shape, value);
    m.rest = std::uint32_t(g.rest.size()), m.offset = g.bytes;
    for (auto [it, last] = resting.equal_range(rest_key); it != last; ++it) {
      if (it->second.first != to) continue;
      const Member& o = g.rest[it->second.second];
      if (o.layout == rest && (!rest.valued || value_of(s.draw(o.draw)) == value) && same_shape(*s.draw(o.draw).shape, *d.shape)) m.rest = std::uint32_t(it->second.second);
    }
    if (m.rest == g.rest.size()) resting.emplace(rest_key, std::pair(to, g.rest.size())), g.rest.push_back({i, rest, g.rest_bytes, false}), g.rest_bytes += rest.bytes();
    bending.emplace(key, std::pair(to, g.members.size()));
    g.members.push_back(m), g.bytes += bytes;
  };
  const auto put = [&](std::uint32_t i, const scene::Draw3& d) {
    if (scene::bent(*d.shape)) return put_bent(i, d);
    Member m{i, layout_of(*d.shape, value_of(d)), 0, false};
    const std::size_t key = shape_key(*d.shape, value_of(d));
    for (auto [it, last] = placed.equal_range(key); it != last; ++it) {
      const Member o = out[it->second.first].members[it->second.second];
      const scene::Draw3& other = s.draw(o.draw);
      if (value_of(other) != value_of(d) || !same_shape(*other.shape, *d.shape)) continue;
      m.offset = o.offset, m.again = true;
      out[it->second.first].members.push_back(m);
      return;
    }
    const std::uint64_t bytes = m.layout.bytes();
    if (bytes >= kAloneBytes) {
      placed.emplace(key, std::pair(out.size(), std::size_t(0)));
      out.push_back({{m}, bytes});
      return;
    }
    if (open == ~std::size_t(0) || out[open].bytes + bytes > kGroupBytes) open = out.size(), out.emplace_back();
    m.offset = out[open].bytes;
    placed.emplace(key, std::pair(open, out[open].members.size()));
    out[open].members.push_back(m), out[open].bytes += bytes;
  };
  for (const auto& [run, first] : s.runs)
    for (std::uint32_t k = 0; run->sampled && k < run->draws.size(); ++k)
      if (posed(run->draws[k])) put(first + k, run->draws[k]);
  for (Group& g : bends) out.push_back(std::move(g));
  for (Group& g : out) {
    std::unordered_map<std::uint64_t, std::uint32_t> first;  // of those that are worked out, by where they lie
    for (Member& m : g.members) {
      g.copied = g.copied || s.draw(m.draw).copied;
      const auto [at, fresh] = first.try_emplace(m.offset, g.boxes);
      m.box = at->second;
      if (fresh) g.boxes += m.forms;
    }
  }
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
/// Of the node that poses a bent group at rest.
inline ir::Hash rest_hash(const scene::Scene3& s, const Group& g) {
  detail::Words w;
  for (const Member& m : g.rest) {
    const std::uint32_t value = value_of(s.draw(m.draw));
    w.put(*s.draw(m.draw).shape, sampled_value(value) ? value : kNoValue);
  }
  return ir::blake3(w.bytes);
}
inline ir::Hash group_hash(const scene::Scene3& s, const Group& g) {
  detail::Words w;
  if (g.bent()) {
    const ir::Hash rest = rest_hash(s, g);
    w.put(rest.bytes.data(), 32);
    for (const Member& m : g.members) {
      if (m.again) continue;
      const scene::Draw3& d = s.draw(m.draw);
      const scene::Kernel& k = d.shape->bend;
      const std::uint32_t counts[] = {m.rest, m.layout.steps, m.layout.vertices, value_of(d), m.layout.rested, std::uint32_t(k.outputs.size()), k.leaf_count, std::uint32_t(k.params.size())};
      w.put(k.kernel.bytes.data(), 32), w.put(counts, sizeof counts), w.put(k.outputs.data(), 4 * k.outputs.size()), w.put(k.params.data(), 4 * k.params.size());
      if (!g.formed) continue;
      w.put(d.shape->forms->hash.bytes.data(), 32), w.put(d.shape->told->hash.bytes.data(), 32), w.put(d.shape->uses.data(), sizeof(d.shape->uses[0]) * d.shape->uses.size());
    }
    return ir::blake3(w.bytes);
  }
  for (const Member& m : g.members)
    if (!m.again) w.put(*s.draw(m.draw).shape, value_of(s.draw(m.draw)));
  return ir::blake3(w.bytes);
}

/// Of the node that says the boxes of a group's forms from its product (engine.form_boxes, shapes.h).
inline ir::Hash boxes_hash(const scene::Scene3& s, const Group& g) {
  detail::Words w;
  const ir::Hash of = group_hash(s, g);
  w.put("boxes", 5), w.put(of.bytes.data(), 32);
  return ir::blake3(w.bytes);
}

/// A copied draw's words in the frame's table of forms (form.h, kTableForm): one for each row, from `first` on. A draw whose copies are
/// all of one form has none.
struct FormWords {
  std::uint32_t draw = 0, rows = 0;
  std::uint64_t first = 0;
  std::shared_ptr<const eval::RowForms> forms;
};
/// In the draws' order. Not shared by draws whose rows have the same forms: who says how fine a copy is drawn says it of each thing.
inline std::vector<FormWords> forms_table(const scene::Scene3& s) {
  std::vector<FormWords> out;
  std::uint64_t words = 0;
  for (const auto& [run, first] : s.runs)
    for (std::uint32_t k = 0; run->sampled && k < run->draws.size(); ++k) {
      const scene::Draw3& d = run->draws[k];
      if (!d.copied || !posed(d) || scene::forms_of(*d.shape) < 2) continue;
      const auto& f = d.shape->forms;
      out.push_back({first + k, f->of_row.empty() ? f->count : std::uint32_t(f->of_row.size()), words, f});
      words += out.back().rows;
    }
  return out;
}
inline ir::Hash table_hash(std::span<const FormWords> table) {
  detail::Words w;
  w.put("forms", 5);
  for (const FormWords& f : table) w.put(f.forms->hash.bytes.data(), 32), w.put(&f.rows, sizeof f.rows);
  return ir::blake3(w.bytes);
}
/// Null where every copy of the draw has the one form.
inline const FormWords* words_of(std::span<const FormWords> table, std::uint32_t draw) {
  const auto at = std::ranges::lower_bound(table, draw, {}, &FormWords::draw);
  return at != table.end() && at->draw == draw ? &*at : nullptr;
}

/// The frame's words of its copies (form.h): of each draw whose copies have several forms, or may be drawn coarser than its mesh
/// (scene::coarsens), one for each row. Where none may (scene::has_coarser), forms_table. `forms` is null where there is one form.
inline std::vector<FormWords> copy_words(const scene::FrameDescription& d) {
  std::vector<FormWords> out;
  if (!d.scene3) return out;
  out = forms_table(*d.scene3);
  if (!scene::has_coarser(d)) return out;
  for (const auto& [run, first] : d.scene3->runs)
    for (std::uint32_t k = 0; run->copied && k < run->draws.size(); ++k)
      if (const scene::Draw3& w = run->draws[k]; scene::coarsens(w)) {
        const auto& t = *w.copied->places;
        out.push_back({first + k, t.tables->table(t.ask->table)->rows(), 0, nullptr});
      }
  std::ranges::sort(out, {}, &FormWords::draw);
  std::uint64_t words = 0;
  for (FormWords& f : out) f.first = words, words += f.rows;
  return out;
}
/// Whose rows say where the ones stand that may be coarser: each once, in the order of their draws.
inline std::vector<std::shared_ptr<const eval::RowWork>> coarser_works(const scene::Scene3& s) {
  std::vector<std::shared_ptr<const eval::RowWork>> out;
  for (const auto& placed : s.runs)
    for (std::size_t k = 0; placed.run->copied && k < placed.run->draws.size(); ++k)
      if (const scene::Draw3& w = placed.run->draws[k]; scene::coarsens(w) && std::ranges::none_of(out, [&](const auto& x) { return x->hash == w.copied->places->hash; }))
        out.push_back(w.copied->places);
  return out;
}

/// The shape at rest that rays' structure of one is refitted from: a sample of its record, or how its rig has it, near the
/// frame's instant. False where it says none.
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
