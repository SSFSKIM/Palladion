// The logical product graph (C12 N3, contract NX6; the design's 4.12): nodes of registered kinds wired by typed
// products, built from a frame description alone, with its picture node and its roots. It carries the types, the key
// and what may be reused; bands, splits, collapsed steps and fusion are the execution plan's and are not in it.
//
// Building checks every rule of the type system (T1 to T12, below), leaves out every node at its identity (its
// consumers read its identity input), makes nodes of equal hash one node, and hashes each node:
//   H("palladion.graph.node.v1", text kind, vec(parameter), vec(port))
// with N1's part encoder (palladion/scene/encoder.h): `text` a string behind its length as 8 little-endian bytes; a
// parameter its value's parts (kind.h); a single port opt(hash) of its producer; a list port vec(opt(hash)); and on a
// port that reads other frames each element i32 offset then opt(hash) of that frame's node, absent outside the
// scene's frames. Types and forms are not hashed: a type follows from kinds and parameters, a form from the preset.
//
// The rules, each refused naming the node, the port and the rule (root I4's list):
//   T1  an edge's producer type equals its consumer's port type (domain, structure, coverage; the raster where the
//       port declares one); nothing converts implicitly.
//   T2  a domain changes only across one of the engine's conversion kinds, each in its own direction.
//   T3  structure is reduced only by the 3D view's own resolve and by the composite, which averages in DisplayLinear.
//   T4  coverage travels: it reaches the output unchanged unless a compositing kind consumes it.
//   T5  a kind writes the product types of its stage; a stage 3 kind is spreading, radiance or their sum.
//   T6  all image inputs of a node share its raster; a rendered image reaches another raster only through a
//       render-to-texture kind (whose product is Data), read on a port declared resampled. Other Data (a field, a
//       table) is read by coordinates at any raster.
//   T7  an overlay product's sample pattern is that of the 3D view it is composited with.
//   T8  a root that leaves the engine encoded has exactly one output-encode node, and nothing follows it.
//   T9  no node at its identity is present.
//   T10 no node is reached from itself through its inputs, whatever their offsets; a node of another frame is the
//       same node when it comes from the same place in the scene.
//   T11 a node with non-zero reach declares an entity rule.
//   T12 a parameter is finite, a bool holds 0 or 1, and an enum parameter holds a listed value.
// Once those hold, the roots must hang off the picture ("roots", on the built graph): the picture is display-linear per
// pixel, an output root's encode reads the picture, a cache write is of the picture, and an ids root is on a node with
// an ids port; so the frame key covers every root's bytes.
// A Data-domain port is read as data, by coordinates the kernel chooses: it is outside T2 to T7, except that T6 holds
// a render-to-texture product to the node's raster unless the port is resampled. A graph that is not
// well formed (an unknown kind, parameters or ports that do not match the declaration) is refused under "wiring".
#pragma once
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "palladion/graph/kind.h"
#include "palladion/graph/registry.h"
#include "palladion/ir/hash.h"

namespace palladion::graph {

struct NodeRef {
  std::uint32_t index = 0;
  bool operator==(const NodeRef&) const = default;
};

/// Another frame's product, as its own graph gives it.
struct OtherProduct {
  ir::Hash hash;
  ProductType type;
};

/// The scene's own frames: the package's range, never a job's, so a frame's bytes do not depend on which frames were
/// asked for.
struct SceneFrames {
  std::int64_t first = 0, count = 0;
  bool holds(std::int64_t frame) const { return frame >= first && frame < first + count; }
};

/// One element of a port.
struct Input {
  enum class From : std::uint8_t { Absent, Node, OtherFrame };
  From from = From::Absent;
  NodeRef node;                        // Node
  std::int32_t offset = 0;             // OtherFrame: in frames, never zero
  std::string place;                   // OtherFrame: where in the scene the node comes from (T10)
  std::optional<OtherProduct> product; // OtherFrame: none outside the scene's frames

  static Input absent() { return {}; }
  static Input of(NodeRef n) { return {From::Node, n, 0, {}, std::nullopt}; }
  static Input frame(std::int32_t offset, std::string place, std::optional<OtherProduct> product) {
    return {From::OtherFrame, {}, offset, std::move(place), std::move(product)};
  }
  /// The element reading `place` at `frame + offset`: absent when that frame is outside the scene's, else
  /// `product_of(frame + offset)`.
  static Input frame(const SceneFrames& scene, std::int64_t frame, std::int32_t offset, std::string place,
                     const std::function<OtherProduct(std::int64_t)>& product_of);
};

enum class Port : std::uint8_t { Main = 0, Ids = 1 };

/// What a job asked for. Roots are part of the graph's shape and outside the frame key: one root's bytes never depend
/// on which other roots were asked for.
enum class RootKind : std::uint8_t {
  Output,      // an output-encode node, into a sink
  CacheWrite,  // the picture node's main port, into the frame cache
  Ids,         // a node's ids port: the entity buffer, frame-local, never read from the store
};

struct Root {
  RootKind kind = RootKind::Output;
  std::uint32_t node = 0;
  bool operator==(const Root&) const = default;
};

struct Node {
  const NodeKind* kind = nullptr;
  Params params;
  /// Per port, per element, with every node index into Graph::nodes.
  std::vector<std::vector<Input>> inputs;
  ProductType type;
  std::uint32_t reach = 0;
  std::string place;
  ir::Hash hash;
};

struct GraphError {
  std::string rule;  // "T1" ... "T12", "roots", or "wiring"
  std::optional<std::uint32_t> node;  // as added to the builder
  std::string kind, place, port;
  std::string message;
  std::string to_string() const;
};

class Graph {
 public:
  /// In a topological order: every input precedes its consumer.
  const std::vector<Node>& nodes() const { return nodes_; }
  /// The last node before the output encode (the composite today; a stage 6 node when one is present).
  const Node& picture() const { return nodes_[picture_]; }
  std::uint32_t picture_index() const { return picture_; }
  const std::vector<Root>& roots() const { return roots_; }
  /// The node an added node became: itself, the node it equals, or (at its identity) what its consumers read.
  std::uint32_t resolved(NodeRef added) const { return alias_[added.index]; }
  /// The bytes a node's hash is taken over (the domain's length and text first), for golden tests.
  std::vector<std::uint8_t> preimage(std::uint32_t node) const;

 private:
  friend class GraphBuilder;
  std::vector<Node> nodes_;
  std::uint32_t picture_ = 0;
  std::vector<Root> roots_;
  std::vector<std::uint32_t> alias_;
};

struct BuildResult {
  std::optional<Graph> graph;
  std::vector<GraphError> errors;  // empty when `graph` is set
  /// The rules the errors name, sorted and unique.
  std::vector<std::string> rules() const;
};

class GraphBuilder {
 public:
  explicit GraphBuilder(const Registry& registry) : registry_(&registry) {}
  /// A node of `kind`; nodes may read only nodes added before them. `place` names where in the scene the node comes
  /// from, so another frame's graph can read it (T10); unique in a graph when given.
  NodeRef add(std::string_view kind, Params params, std::vector<std::vector<Input>> inputs = {}, std::string place = {});
  void picture(NodeRef n) { picture_ = n; }
  void root(RootKind kind, NodeRef n) { roots_.push_back({kind, n.index}); }
  BuildResult build() const;

 private:
  struct Added {
    std::string kind;
    Params params;
    std::vector<std::vector<Input>> inputs;
    std::string place;
  };
  const Registry* registry_;
  std::vector<Added> added_;
  std::optional<NodeRef> picture_;
  std::vector<Root> roots_;
};

}  // namespace palladion::graph
