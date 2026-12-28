// The surfaces of a frame that are given as a formula, shared out among the nodes that evaluate them (engine.expr_surface,
// kind.h), and where each one's streams lie in its node's product. The graph's builder, the evaluation and every reader
// of the product take it from here, so nothing of it is stored in the graph but a hash of what a node evaluates.
//
// A node costs the loop and the GPU layer the same whatever it evaluates, and scenes show hundreds of surfaces of four
// points: they share two nodes. Those whose formula reads nothing that changes (no leaf) are one, whose product is kept
// for as long as the same ones are shown; the others are the second, evaluated together whenever one of them changes. One
// that is itself a lot of work is a node of its own, so that it is not done again for a small neighbour's sake. The same
// surface drawn in several places is evaluated once. One that is cut by the picture (scene::Patches) is always a node of its
// own, and of its own kind (kind.h), as its samples have to be placed first.
//
// Header-only, on layout.h and the scene's description: the graph's builder and engine.view3d link no evaluator.
#pragma once
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <functional>
#include <span>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

#include "palladion/ir/hash.h"
#include "palladion/render/exprnodes/layout.h"
#include "palladion/scene/description.h"
#include "palladion/scene/hashes.h"

namespace palladion::render::exprnodes {

struct Member {
  std::uint32_t draw = 0;    // its number in the scene (Scene3::draw)
  StreamsLayout layout;      // of its streams alone
  std::uint64_t offset = 0;  // the bytes before them in the product
  bool again = false;        // an earlier member of the group is the same surface: these are its streams
  // It is no surface itself, but holds of the surface that begins its group, at the same places, the number that its colour
  // follows (SurfaceValue::Formula) as its x, or where its points are at rest (scene::Kernel::rest).
  enum class Of : std::uint8_t { Itself, Number, Rest } of = Of::Itself;
};
struct Group {
  std::vector<Member> members;  // in the draws' order
  std::uint64_t bytes = 0;      // the product's
  bool patches = false;         // its surface is cut by the picture
};

inline constexpr std::uint64_t kAloneBytes = std::uint64_t(1) << 20;   // streams of this size and more have their own node
inline constexpr std::uint64_t kGroupBytes = std::uint64_t(64) << 20;  // the others' product, at most

using scene::leaf_steps;
inline constexpr std::uint32_t kMostPatches = 1u << 16;
/// Whether abi.h can lay the surface out. One it cannot is a node of its own, which refuses it by name.
inline bool fits_layout(const scene::Kernel& k) {
  if (k.patches) return k.patches->count && k.patches->count <= kMostPatches && leaf_steps(k) >= 1 && leaf_steps(k) <= expr::abi::kMaxSteps;
  return k.u_samples >= 2 && k.v_samples >= 2 && std::uint64_t(k.u_samples) * k.v_samples <= expr::abi::kMaxSamplesPerStep &&
         leaf_steps(k) >= 1 && leaf_steps(k) <= expr::abi::kMaxSteps;
}
/// How it does.
inline StreamsLayout layout_of(const scene::Kernel& k) {
  return k.patches ? patches_layout(k.patches->count, k.patches->edges, leaf_steps(k)) : streams_layout(k.u_samples, k.v_samples, leaf_steps(k), false, k.folds);
}
/// Whether the draw is a formula's with a grid: one without shows nothing, and nothing evaluates it.
inline bool evaluated(const scene::Draw3& d) { return d.kind == scene::Draw3::Kind::Kernel && d.kernel.u_samples && d.kernel.v_samples; }

/// Whether its colour follows a number that is one more output of its kernel.
inline bool numbered(const scene::Draw3& d) { return evaluated(d) && d.color_by && d.color_by->value == schema::SurfaceValue::Formula; }
/// What a member of a group evaluates of its draw's kernel.
inline std::vector<std::uint32_t> outputs_of(const scene::Draw3& d, const Member& m) {
  return m.of == Member::Of::Number ? std::vector<std::uint32_t>(3, d.color_by->output) : m.of == Member::Of::Rest ? d.kernel.rest : d.kernel.outputs;
}
/// How many words from its own first the streams that say where its points are at rest begin; 0: they are there. The number
/// that its colour follows, where it has one, lies between.
inline std::uint32_t rest_words(const scene::Draw3& d, const StreamsLayout& own) { return d.kernel.rest.empty() ? 0 : std::uint32_t(own.bytes() / 4 * (numbered(d) ? 2 : 1)); }

/// Whether the evaluation reads the same of both, bit for bit: copies of an object in several places do.
inline bool same_surface(const scene::Kernel& a, const scene::Kernel& b) {
  return a.kernel == b.kernel && a.outputs == b.outputs && a.u_samples == b.u_samples && a.v_samples == b.v_samples &&
         a.leaf_count == b.leaf_count && a.texture_count == b.texture_count && (a.patches ? a.patches->hash : ir::Hash{}) == (b.patches ? b.patches->hash : ir::Hash{}) &&
         std::ranges::equal(a.textures, b.textures, {}, scene::texture_hash, scene::texture_hash) && a.params.size() == b.params.size() && !std::memcmp(&a.domain, &b.domain, sizeof a.domain) &&
         (a.params.empty() || !std::memcmp(a.params.data(), b.params.data(), a.params.size() * 4));
}

/// The nodes of a scene's surfaces, each by what it evaluates; element k of a reader's list of products is the k-th one's.
inline std::vector<Group> groups_of(const scene::Scene3& s) {
  constexpr std::size_t kNone = ~std::size_t(0);
  std::vector<Group> out;
  std::size_t open[2][2] = {{kNone, kNone}, {kNone, kNone}};  // the group that still takes surfaces, cut by the picture or not, with leaves, and without
  std::unordered_multimap<std::size_t, std::pair<std::size_t, Member>> placed;  // the small ones, by what tells most apart
  const auto put = [&](std::uint32_t i, const scene::Kernel& k) {
    Member m;
    m.draw = i;
    std::uint64_t bytes = 4;
    if (fits_layout(k)) m.layout = layout_of(k), bytes = m.layout.bytes();
    if (m.layout.count && (numbered(s.draw(i)) || !k.rest.empty())) {
      Group g{{m}, bytes, k.patches != nullptr};
      const auto beside = [&](Member::Of of) {
        Member more = m;
        more.offset = g.bytes, more.of = of;
        g.members.push_back(more), g.bytes += bytes;
      };
      if (numbered(s.draw(i))) beside(Member::Of::Number);
      if (!k.rest.empty()) beside(Member::Of::Rest);
      out.push_back(std::move(g));
      return;
    }
    if (!m.layout.count || bytes >= kAloneBytes) {
      out.push_back({{m}, bytes, k.patches != nullptr});
      return;
    }
    std::size_t key = 0;
    std::memcpy(&key, k.kernel.bytes.data(), sizeof key);
    const auto mix = [&](const void* at, std::size_t bytes) {
      key = key * 31 + std::hash<std::string_view>()({static_cast<const char*>(at), bytes});
    };
    const std::uint32_t grid[] = {k.u_samples, k.v_samples};
    mix(k.params.data(), k.params.size() * 4), mix(&k.domain, sizeof k.domain), mix(grid, sizeof grid);
    const auto [first, last] = placed.equal_range(key);
    const auto same = std::find_if(first, last, [&](const auto& p) { return same_surface(s.draw(p.second.second.draw).kernel, k); });
    if (same != last) {
      const auto& [group, member] = same->second;
      out[group].members.push_back({i, member.layout, member.offset, true});
      return;
    }
    const bool changes = k.leaf_count || std::ranges::any_of(k.textures, [](const scene::FrameTexture& t) { return t.maker() != nullptr; });
    std::size_t& at = open[k.patches != nullptr][!changes];
    if (at == kNone || out[at].bytes + bytes > kGroupBytes) at = out.size(), out.push_back({{}, 0, k.patches != nullptr});
    m.offset = out[at].bytes;
    out[at].members.push_back(m);
    out[at].bytes += bytes;
    placed.emplace(key, std::pair(at, m));
  };
  for (const auto& [run, first] : s.runs)
    for (std::uint32_t k = 0; run->formula && k < run->draws.size(); ++k)
      if (evaluated(run->draws[k])) put(first + k, run->draws[k].kernel);
  return out;
}

/// The textures that the frame makes for a group's surfaces, each once, in the order of the first that reads it.
inline std::vector<scene::FrameTexture> made_of(const scene::Scene3& s, const Group& g) {
  std::vector<scene::FrameTexture> out;
  for (const Member& m : g.members) {
    if (m.again) continue;
    for (const scene::FrameTexture& t : s.draw(m.draw).kernel.textures)
      if (t.maker() && std::ranges::none_of(out, [&](const auto& x) { return scene::texture_hash(x) == scene::texture_hash(t); })) out.push_back(t);
  }
  return out;
}
/// Whether a surface of it reads a field, made or stored.
inline bool textured(const scene::Scene3& s, const Group& g) {
  return std::ranges::any_of(g.members, [&](const Member& m) { return s.draw(m.draw).kernel.texture_count > 0; });
}

/// Everything that a group's evaluation reads, bit for bit (no -0.0 or NaN payload is made another), and nothing of where
/// its surfaces stand or how they look: one that only moves keeps its product.
inline ir::Hash group_hash(const scene::Scene3& s, const Group& g) {
  std::vector<std::uint32_t> words;
  const auto put = [&](const auto& from) {
    const auto bytes = std::as_bytes(std::span(from));
    static_assert(sizeof(from[0]) == 4 || sizeof(from[0]) == 1);
    const std::size_t at = words.size();
    words.resize(at + bytes.size() / 4);
    if (!bytes.empty()) std::memcpy(words.data() + at, bytes.data(), bytes.size());
  };
  for (const Member& m : g.members) {
    if (m.again) continue;
    const scene::Kernel& k = s.draw(m.draw).kernel;
    put(k.kernel.bytes);
    const std::uint32_t counts[] = {std::uint32_t(k.outputs.size()), k.u_samples, k.v_samples, k.leaf_count, std::uint32_t(k.params.size())};
    put(counts);
    put(outputs_of(s.draw(m.draw), m));
    put(k.domain);
    put(k.params);
    if (k.patches) put(k.patches->hash.bytes);
    for (const scene::FrameTexture& t : k.textures) put(scene::texture_hash(t).bytes);
    if (k.folds) put(std::array{~0u, k.folds});
  }
  const auto bytes = std::as_bytes(std::span(words));
  return ir::blake3({reinterpret_cast<const std::uint8_t*>(bytes.data()), bytes.size()});
}

}  // namespace palladion::render::exprnodes
