#include "palladion/render/rays/met.h"

#include <algorithm>
#include <cstring>
#include <iterator>
#include <stdexcept>

#include "palladion/render/regions/context.h"
#include "palladion/render/rows/rows.h"
#include "palladion/render/view3d/copies.h"

namespace palladion::render::rays::met {
namespace {

using U = std::uint32_t;

// met.slang's MetThing, whose words are told there.
struct Thing {
  U first = 0, chunk = 0, parts = 0, stands = 0;
};
static_assert(sizeof(Thing) == 16, "met.slang's MetThing");

// met.slang's, after a copied draw's Chunk.
struct OwnLook {
  U first = 0, rows = 1, work = ~0u, own[4] = {~0u, ~0u, ~0u, ~0u};
};

std::vector<std::shared_ptr<const eval::RowWork>> looks_of(const scene::Scene3& s) {
  std::vector<std::shared_ptr<const eval::RowWork>> out;
  for (const auto& placed : s.runs)
    if (placed.run->copied)
      for (const scene::Draw3& draw : placed.run->draws)
        if (draw.copied && draw.copied->looks && std::ranges::find(out, draw.copied->looks->hash, [](const auto& w) { return w->hash; }) == out.end()) out.push_back(draw.copied->looks);
  return out;
}

}  // namespace

std::size_t bytes(const view3d::FrameData& view) {  // no draw is after two others
  std::size_t stand = 0;
  for (const auto& placed : view.source->scene3->runs)
    if (placed.run->shaded) stand += placed.run->draws.size();
  return (sizeof(Thing) + sizeof(U)) * view.source->scene3->draw_count + sizeof(view3d::abi::Look) * stand + (sizeof(view3d::abi::Chunk) + sizeof(OwnLook)) * view.view3d.list->copied.size();
}

std::vector<U> things(const void* frame, const view3d::FrameData& view, const Casters& scene) {
  const scene::Scene3& s = *view.source->scene3;
  const auto& first = view.triangle_ids().first;
  std::vector<Thing> of(s.draw_count);
  std::vector<U> out(sizeof(Thing) / sizeof(U) * of.size());
  std::vector<std::uint8_t> follows(s.draw_count);
  for (const U k : scene.next)
    if (k < s.draw_count) follows[k] = 1;
  for (U i = 0; i < s.draw_count; ++i) {
    of[i].first = i < first.size() ? first[i] : 0, of[i].parts = U(out.size());
    if (!follows[i])
      for (U k = scene.next.at(i); k < s.draw_count; k = scene.next[k]) out.push_back(k);
  }
  const auto put = [&](const auto& what) {
    const std::size_t from = out.size();
    out.resize(from + sizeof what / sizeof(U));
    std::memcpy(out.data() + from, &what, sizeof what);
  };
  // What stands for a draw that wears a shader, which no ray asks here.
  for (const auto& placed : s.runs)
    for (U k = 0; placed.run->shaded && k < placed.run->draws.size(); ++k)
      if (const scene::Draw3& draw = placed.run->draws[k]; draw.stands) of.at(placed.first + k).stands = U(out.size()), put(view3d::stands_as(draw));
  if (!view.view3d.list->copied.empty()) {
    const auto works = looks_of(s);
    for (const auto& copied : view3d::Copies::of_frame(frame, view).draws) {
      auto chunk = copied.draw.chunk;
      const auto& list = *view.view3d.list;
      chunk.looks = (U(std::ranges::upper_bound(list.runs, chunk.draw) - list.runs.begin()) - 1) << view3d::abi::kRunFrom | list.flags[chunk.draw];
      of.at(chunk.draw).chunk = U(out.size());
      put(chunk);
      OwnLook own;
      const scene::Draw3& draw = s.draw(chunk.draw);
      const scene::Copied& as = *draw.copied;
      // Where something stands for its shader, how that shines is in it; a row's own colour is nearer to that copy's than the mean of some.
      const bool shader = draw.stands && draw.shader && draw.shader->point != schema::ShaderPoint::Matter;
      const auto at = std::ranges::find(scene.copies, chunk.draw, [](const CopiesOf& c) { return c.index & 0xffffff; });
      if (as.looks && at != scene.copies.end()) {
        own.first = at->first, own.rows = at->rows, own.work = U(std::ranges::find(works, as.looks->hash, [](const auto& w) { return w->hash; }) - works.begin());
        const rows::Layout layout = rows::layout_of(*as.looks);
        for (std::size_t k = 0; k < std::size(own.own); ++k)  // a ray asks no row for its opacity, the fifth
          if (as.own[k] != eval::kNone && (!k || !shader)) own.own[k] = U(layout.kept.at(as.own[k]));
      }
      put(own);
    }
  }
  std::memcpy(out.data(), of.data(), sizeof(Thing) * of.size());
  if (out.size() * sizeof(U) > bytes(view)) throw std::logic_error("rays: more draws than there is room for");
  return out;
}

std::vector<graph::Input> add_looks(graph::GraphBuilder& b, const scene::Scene3& s) {
  std::vector<graph::Input> out;
  for (const auto& w : looks_of(s)) out.push_back(graph::Input::of(b.add(rows::kKind, {graph::Value::of(w->hash)})));
  return out;
}
std::size_t looks(const scene::Scene3& s) { return looks_of(s).size(); }

}  // namespace palladion::render::rays::met
