// A graph made of nodes of graphs that are built already: of one, node by node in its order, with parts of others beside it
// (neighbours.cpp). What GraphBuilder checks of a node holds of these by themselves, and is not asked again; a node is hashed only
// where it, or what it reads, is another than in the graph it comes from. A part of another graph that this one has already, by
// its hash, is found and not copied: beside a frame stand four that share nearly all with it.
//
// The nodes, their order and all that is said of them are what GraphBuilder gives for the same calls.
#pragma once
#include <cstring>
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
  /// As GraphBuilder's, of a graph whose nodes are all of its own frame. `params`: in place of the node's own.
  std::optional<NodeRef> graft(const Graph& from, const std::string& place, std::int32_t frame, std::uint32_t context, Params params);
  void picture(NodeRef n) { out_.picture_ = n.index; }
  void root(RootKind kind, NodeRef n);
  Graph done();

 private:
  std::optional<std::uint32_t> found(const ir::Hash& h) const {
    const auto it = by_hash_.find(h);
    return it == by_hash_.end() ? std::nullopt : std::optional(it->second);
  }
  /// `n` with its hash: the node that it is here.
  std::uint32_t put(Node n);
  /// `n` is the node `at` too.
  void met(std::uint32_t at, const std::string& place, std::int32_t frame, std::uint32_t context, const ir::Hash& was);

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
};

}  // namespace palladion::graph
