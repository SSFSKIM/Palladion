#include "palladion/graph/neighbours.h"

#include <algorithm>
#include <map>
#include <optional>
#include <set>
#include <stdexcept>
#include <utility>
#include <vector>

#include "palladion/eval/watch.h"

namespace palladion::graph {

namespace {
std::optional<std::uint32_t> record_of(const Graph& g) {
  for (std::uint32_t i = 0; i < g.nodes().size(); ++i)
    if (g.nodes()[i].frame == 0 && g.nodes()[i].context == 0 && g.nodes()[i].place == kRecordPlace) return i;
  return std::nullopt;
}
Params with_set(const Node& record, std::uint32_t set) {
  Params out = record.params;
  const auto& declared = record.kind->params;
  const auto at = std::ranges::find(declared, "set", &ParamDecl::name);
  if (at == declared.end()) throw std::invalid_argument("a record with no parameter 'set'");
  out[std::size_t(at - declared.begin())] = Value::u32(set);
  return out;
}
}  // namespace

std::array<std::int64_t, kRecordOffsets.size()> frames_beside(std::int64_t frame, std::int64_t duration, std::span<const std::int64_t> jumps) {
  std::array<std::int64_t, kRecordOffsets.size()> out;
  for (std::size_t k = 0; k < out.size(); ++k) {
    const std::int64_t at = frame + kRecordOffsets[k];
    out[k] = at >= 0 && at < duration && !eval::jumps_between(jumps, frame, at) ? at : kNoFrame;
  }
  return out;
}

bool has_record(const Graph& g) { return record_of(g).has_value(); }

BuildResult beside(const Graph& g, const RegistrySnapshot& registry, std::span<const Neighbour> beside, std::uint32_t set) {
  const std::optional<std::uint32_t> at = record_of(g);
  if (!at) throw std::invalid_argument("a frame that has no record reads none of the frames beside it");
  const Node& record = g.nodes()[*at];
  GraphBuilder b(registry);
  std::vector<NodeRef> added;
  bool read = false;
  std::vector<Input> same, other;  // of this frame's content; of others'
  std::optional<NodeRef> alone;    // the record as `g` has it, for a view of the same content, which reads none beside it
  const auto recorded = [&](std::uint32_t under) {
    std::vector<std::vector<Input>> reads = record.inputs;
    for (auto& port : reads)
      for (Input& in : port)
        if (in.from == Input::From::Node) in.node = added[in.node.index];
    return b.again(record, with_set(record, under), std::move(reads), {});
  };
  for (const Node& n : g.nodes()) {
    if (n.frame) throw std::invalid_argument("a frame's own graph holds a node of another");
    std::vector<std::vector<Input>> inputs = n.inputs;
    std::optional<std::pair<std::size_t, std::size_t>> own;  // the port, and the element, that reads the record
    std::optional<std::size_t> others;
    for (std::size_t p = 0; p < inputs.size(); ++p) {
      if (n.kind->inputs[p].other_frames) others = p;
      for (std::size_t e = 0; e < inputs[p].size(); ++e) {
        Input& in = inputs[p][e];
        if (in.from != Input::From::Node) continue;
        if (in.node.index == *at && n.context) {
          if (!alone) alone = recorded(0);
          in.node = *alone;
          continue;
        }
        if (in.node.index == *at && n.kind->inputs[p].list) own = {p, e};
        in.node = added[in.node.index];
      }
    }
    if (own && others) {
      if (!read) {  // for the first of them: all read the same
        read = true;
        std::map<std::uint32_t, Input> sets{{set, Input::of(added[*at])}};
        const auto again = [&](std::uint32_t under) {  // this frame's content
          if (sets.contains(under)) return false;
          sets.emplace(under, Input::of(recorded(under)));
          return true;
        };
        std::set<std::pair<ir::Hash, std::uint32_t>> others_read;
        std::size_t without = 0;  // a set of their own that is free
        for (const Neighbour& f : beside) {
          const std::optional<std::uint32_t> theirs = f.graph ? record_of(*f.graph) : std::nullopt;
          if (!theirs) {
            ++without;
          } else if (const Node& content = f.graph->nodes()[*theirs]; content.hash == record.hash) {
            without += !again(f.set);
          } else if (others_read.emplace(content.hash, f.set).second) {
            other.push_back(Input::frame(f.offset, kRecordPlace, b.graft(*f.graph, kRecordPlace, f.offset, 0, with_set(content, f.set))));
          }
        }
        for (std::uint32_t free = 0; without; ++free) without -= again(free);
        for (const auto& [set, in] : sets) same.push_back(in);
      }
      auto& port = inputs[own->first];
      port.insert(port.erase(port.begin() + std::ptrdiff_t(own->second)), same.begin(), same.end());
      inputs[*others] = other;
    }
    added.push_back(b.again(n, &n == &record ? with_set(n, set) : n.params, std::move(inputs), n.place));
  }
  if (!read) throw std::invalid_argument("nothing that reads a frame's record reads other frames");
  b.picture(added[g.picture_index()]);
  for (const Root& r : g.roots()) b.root(r.kind, added[r.node]);
  return b.build();
}

}  // namespace palladion::graph
