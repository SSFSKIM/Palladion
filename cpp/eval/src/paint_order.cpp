#include "palladion/eval/paint_order.h"

#include <map>

namespace palladion::eval {

std::vector<Ordered> ordered_nodes(const schema::Composition& composition) {
  std::vector<Ordered> out;
  const auto* nodes = composition.nodes();
  std::map<std::uint32_t, std::size_t> at;
  for (std::uint32_t i = 0; nodes && i < nodes->size(); ++i) {
    const auto* by = nodes->Get(i)->order_by();
    if (!by || by->size() == 0) continue;
    Ordered o{.node = i, .by = {}, .reach = {}};
    for (const schema::OrderBy* e : *by) o.by.push_back({e->node(), e->side() == schema::OrderSide::Behind});
    at.emplace(i, out.size());
    out.push_back(std::move(o));
  }
  for (Ordered& o : out) {
    std::vector<std::uint32_t>& found = o.reach;
    const auto follow = [&](const Ordered& x) {  // an entry that names no node is validation's to refuse
      for (const Ordered::Entry& e : x.by)
        if (e.node < nodes->size() && std::find(found.begin(), found.end(), e.node) == found.end())
          found.push_back(e.node);
    };
    follow(o);
    for (std::size_t k = 0; k < found.size(); ++k)
      if (const auto it = at.find(found[k]); it != at.end()) follow(out[it->second]);
    std::sort(found.begin(), found.end());
  }
  return out;
}

}  // namespace palladion::eval
