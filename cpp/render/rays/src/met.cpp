#include "palladion/render/rays/met.h"

#include <algorithm>
#include <cstring>
#include <iterator>
#include <stdexcept>

#include "palladion/graph/today.h"
#include "palladion/render/regions/context.h"
#include "palladion/render/rows/rows.h"
#include "palladion/render/shapes/coarser.h"
#include "palladion/render/view3d/copies.h"

namespace palladion::render::rays::met {
namespace {

using U = std::uint32_t;

// met.slang's, after a copied draw's Chunk.
struct OwnLook {
  U first = 0, rows = 1, work = ~0u, own[4] = {~0u, ~0u, ~0u, ~0u};
  U form_words = 0, forms = 0, table = 0;
  U lists[shapes::kRungs] = {};  // where among its mesh's indices each coarser list begins; 0: its copies all have all of its triangles
};

std::vector<std::shared_ptr<const eval::RowWork>> looks_of(const scene::Scene3& s) {
  std::vector<std::shared_ptr<const eval::RowWork>> out;
  for (const auto& placed : s.runs)
    if (placed.run->copied)
      for (const scene::Draw3& draw : placed.run->draws)
        if (draw.copied && draw.copied->looks && std::ranges::find(out, draw.copied->looks->hash, [](const auto& w) { return w->hash; }) == out.end()) out.push_back(draw.copied->looks);
  return out;
}

// A layout's node is named both by the layout and by the rows it reads. Several draws can share both.
struct Fields {
  std::vector<const Field*> layouts;
  std::map<U, U> which;
  explicit Fields(const Casters& scene) {
    std::map<std::pair<ir::Hash, ir::Hash>, U> seen;
    for (const auto& p : scene.parts)
      if (const auto& f = p.field) {
        const auto [at, fresh] = seen.try_emplace(std::pair{f->layout, f->rows->hash}, U(layouts.size()));
        if (fresh) layouts.push_back(f.get());
        which.emplace(p.draw, at->second);
      }
  }
};

}  // namespace

std::size_t bytes(const view3d::FrameData& view) {  // no draw is after two others
  return 4 * sizeof(U) * view.source->scene3->draw_count + (sizeof(view3d::abi::Chunk) + sizeof(OwnLook)) * view.view3d.list->copied.size();
}

std::vector<U> things(const void* frame, const view3d::FrameData& view, const Casters& scene) {
  const scene::Scene3& s = *view.source->scene3;
  const auto& first = view.triangle_ids().first;
  std::vector<U> out(3 * std::size_t(s.draw_count));
  std::vector<std::uint8_t> follows(s.draw_count);
  for (const U k : scene.next)
    if (k < s.draw_count) follows[k] = 1;
  for (U i = 0; i < s.draw_count; ++i) {
    out[3 * i] = i < first.size() ? first[i] : 0, out[3 * i + 2] = U(out.size());
    if (!follows[i])
      for (U k = scene.next.at(i); k < s.draw_count; k = scene.next[k]) out.push_back(k);
  }
  if (!view.view3d.list->copied.empty()) {
    const auto put = [&](const auto& of) {
      const std::size_t from = out.size();
      out.resize(from + sizeof of / sizeof(U));
      std::memcpy(out.data() + from, &of, sizeof of);
    };
    const auto works = looks_of(s);
    const Fields fields(scene);
    const U layouts = U(works.size()) + U(!shapes::copy_words(*scene.description).empty());
    for (const auto& copied : view3d::Copies::of_frame(frame, view).draws) {
      auto chunk = copied.draw.chunk;
      const auto& list = *view.view3d.list;
      chunk.looks = (U(std::ranges::upper_bound(list.runs, chunk.draw) - list.runs.begin()) - 1) << view3d::abi::kRunFrom | list.flags[chunk.draw];
      out.at(3 * std::size_t(chunk.draw) + 1) = U(out.size());
      OwnLook own;
      const scene::Copied& as = *s.draw(chunk.draw).copied;
      const auto at = std::ranges::find(scene.copies, chunk.draw, [](const CopiesOf& c) { return c.index & 0xffffff; });
      if (at != scene.copies.end()) own.first = at->first, own.rows = at->rows;
      const auto field = fields.which.find(chunk.draw);
      // No raster place for a ray's chunk: use that word for the field's layout, counted from one.
      if (field != fields.which.end()) {
        chunk.place = layouts + field->second + 1;
        own.first = fields.layouts[field->second]->row_numbers();
        own.rows = fields.layouts[field->second]->count;
      }
      put(chunk);
      if (as.looks && (at != scene.copies.end() || field != fields.which.end())) {
        own.work = U(std::ranges::find(works, as.looks->hash, [](const auto& w) { return w->hash; }) - works.begin());
        const rows::Layout of = rows::layout_of(*as.looks);
        for (std::size_t k = 0; k < std::size(own.own); ++k)  // a ray asks no row for its opacity, the fifth
          if (as.own[k] != eval::kNone) own.own[k] = U(of.kept.at(as.own[k]));
      }
      own.form_words = copied.draw.form_words;
      own.forms = U(copied.forms_from), own.table = U(works.size());
      for (std::size_t k = 0; copied.worded && k < shapes::kRungs; ++k) own.lists[k] = copied.draw.rungs[k][0];
      put(own);
    }
  }
  if (out.size() * sizeof(U) > bytes(view)) throw std::logic_error("rays: more draws than there is room for");
  return out;
}

std::vector<graph::Input> add_looks(graph::GraphBuilder& b, const Casters& scene) {
  const auto& d = *scene.description;
  std::vector<graph::Input> out;
  for (const auto& w : looks_of(*d.scene3)) out.push_back(graph::Input::of(rows::add(b, *w)));
  for (const graph::Input& i : graph::copy_words(b, d)) out.push_back(i);
  const Fields fields(scene);
  for (const Field* f : fields.layouts) out.push_back(graph::Input::of(add_layout(b, *f)));
  return out;
}

}  // namespace palladion::render::rays::met
