#include "palladion/eval/paint_order.h"

#include <map>
#include <set>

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

std::vector<std::uint32_t> may_hold(std::uint32_t source, std::span<const std::vector<std::uint32_t>> below,
                                    std::span<const Ordered> ordered) {
  std::multimap<std::uint32_t, std::uint32_t> lists;  // a node, and one that may stand beside it
  for (const Ordered& o : ordered)
    for (const Ordered::Entry& e : o.by) lists.emplace(e.node, o.node);
  std::vector<std::uint32_t> out, stack{source};
  std::set<std::uint32_t> seen;  // where a node may be led to twice
  while (!stack.empty()) {
    const std::uint32_t i = stack.back();
    stack.pop_back();
    if (!lists.empty() && !seen.insert(i).second) continue;
    out.push_back(i);
    stack.insert(stack.end(), below[i].begin(), below[i].end());
    for (auto [x, end] = lists.equal_range(i); x != end; ++x) stack.push_back(x->second);
  }
  return out;
}

}  // namespace palladion::eval
