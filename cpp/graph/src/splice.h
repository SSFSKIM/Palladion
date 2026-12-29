// A graph made of nodes of graphs that are built already: of one, node by node in its order, with parts of others beside it
// (neighbours.cpp). What GraphBuilder checks of a node holds of these by themselves, and is not asked again; a node is hashed only
// where it, or what it reads, is another than in the graph it comes from. A part of another graph that this one has already, by
// its hash, is found and not copied: beside a frame stand four that share nearly all with it.
//
// The nodes, their order and all that is said of them are what GraphBuilder gives for the same calls. What it checks of the
// whole that its parts don't show by themselves is asked here too (done()): that the places of all frames together have no cycle,
// and that what a node reads of another frame is like what it reads of its own.
#pragma once
#include <cstring>
#include <map>
#include <optional>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include "palladion/graph/graph.h"

namespace palladion::graph {

class Splice {
 public:
  /// Of the nodes of `g`, which outlives it.
  explicit Splice(const Graph& g);
  /// As GraphBuilder's: `n` is a node of `g`; `inputs`, by the nodes here.
  NodeRef again(const Node& n, Params params, std::vector<std::vector<Input>> inputs, std::string place);
  /// As GraphBuilder's. `params`: in place of the node's own.
  std::optional<NodeRef> graft(const Graph& from, const std::string& place, std::int32_t frame, std::uint32_t context, Params params);
  void picture(NodeRef n) { out_.picture_ = index_[n.index]; }
  void root(RootKind kind, NodeRef n);
  /// The graph; none where a builder has to say whether there is one, and which.
  std::optional<Graph> done();

 private:
  std::optional<std::uint32_t> found(const ir::Hash& h) const {
    const auto it = by_hash_.find(h);
    return it == by_hash_.end() ? std::nullopt : std::optional(it->second);
  }
  /// `n` with its hash and its inputs by the nodes of `out_`: the node that it is there.
  std::uint32_t put(Node n);
  /// The node `at` of `out_` is one of this place, frame and context too.
  void met(std::uint32_t at, const std::string& place, std::int32_t frame, std::uint32_t context, const ir::Hash& was);
  /// Says of one more node where it stands and what it reads, `here` being its inputs' numbers among those: its own number.
  template <class Here>
  std::uint32_t added(const Node& n, const std::string& place, std::uint32_t context, Here here);
  std::uint32_t vertex_of(const std::string& place, std::uint32_t context);
  /// Whether a node is reached from itself, where those at one place of one context are one, whatever their frame.
  bool cycle() const;

  struct Bytes {
    std::size_t operator()(const ir::Hash& h) const {
      std::size_t out;
      std::memcpy(&out, h.bytes.data(), sizeof out);
      return out;
    }
  };
  const Graph& g_;
  Graph out_;
  std::unordered_map<ir::Hash, std::uint32_t, Bytes> by_hash_;
  std::vector<std::pair<std::uint32_t, std::pair<std::string, std::uint32_t>>> also_;  // another place, and its context, of a node that has one
  std::vector<std::pair<std::string, std::uint32_t>> read_;                             // the places that are read of other frames
  // The nodes as they were added, which NodeRef counts: what each is in `out_`, and its vertex, one for all at its place.
  std::vector<std::uint32_t> index_, vertex_;
  std::map<std::pair<std::string, std::uint32_t>, std::uint32_t> places_;
  std::vector<std::pair<std::uint32_t, std::uint32_t>> edges_;  // a vertex, and one that it reads
  std::uint32_t vertices_ = 0;
  bool sure_ = true;  // nothing was met that only a builder can judge
};

}  // namespace palladion::graph
