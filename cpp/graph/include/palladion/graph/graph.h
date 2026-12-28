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
// Another frame's product is read through that frame's node, which the reading frame's graph holds: built at that
// frame's values, with its own inputs, and marked with its frame as an offset from the host frame (Node::frame). So a
// frame's graph is the closure of what it needs, a read of another frame is reuse by hash like any other, and no
// instance depends on another frame's. T10 is what bounds the closure. Nodes of equal hash are one node, the host's and
// a neighbour's alike, so a still scene collapses its window; the node then holds the frame nearest the host.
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
//       same node when it comes from the same place in the scene (so the check runs over places, every node of one
//       place being one, and an element outside the scene's frames still names its place).
//   T11 a node with non-zero reach declares an entity rule.
//   T12 a parameter is finite, a bool holds 0 or 1, and an enum parameter holds a listed value.
// Once those hold, the roots must hang off the picture ("roots", on the built graph): the picture is display-linear per
// pixel; an output root is on a node of an output kind (stage 7, an output encode) whose only input is the picture; a
// cache write is on such a node whose kind declares the frame cache's layout (NodeKind::frame_cache); and an ids root
// is on a node with an ids port. So the frame key covers every root's bytes, and which outputs are asked for is outside
// it.
// A Data-domain port is read as data, by coordinates the kernel chooses: it is outside T2 to T7, except that T6 holds
// a render-to-texture product to the node's raster unless the port is resampled. A graph that is not
// well formed (an unknown kind, parameters or ports that do not match the declaration) is refused under "wiring".
#pragma once
#include <array>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "palladion/graph/kind.h"
#include "palladion/graph/registry.h"
#include "palladion/ir/hash.h"

namespace palladion::scene {
struct ShaderCall;
struct FrameTexture;
}

namespace palladion::graph {

struct NodeRef {
  std::uint32_t index = 0;
  bool operator==(const NodeRef&) const = default;
};

/// A frame may show pictures of several contexts: two shots of a film at a dissolve, or an inset. Each is a set of frame
/// data of its own (instance.h, InstanceContext::contexts). Context 0 is the frame's own: its picture and its roots are
/// nodes of it, and a graph that uses no other is what it was before there were any, its hashes and keys included. A node
/// reads nodes of its own context, and through a port that reads whole pictures (PortDecl::other_contexts) of any.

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
  NodeRef node;             // Node; OtherFrame when present: the other frame's node, added to this graph
  std::int32_t offset = 0;  // OtherFrame: in frames from the reader's frame, never zero
  std::string place;        // OtherFrame: where in the scene the node comes from (T10)
  bool present = false;     // OtherFrame: that frame is inside the scene's frames, so `node` names its node

  static Input absent() { return {}; }
  static Input of(NodeRef n) { return {From::Node, n, 0, {}, false}; }
  /// `place` read at `offset`: `node` is that frame's node at `place`, added to this builder at frame (the reader's
  /// frame + offset) with that frame's values and inputs; none outside the scene's frames.
  static Input frame(std::int32_t offset, std::string place, std::optional<NodeRef> node) {
    return {From::OtherFrame, node.value_or(NodeRef{}), offset, std::move(place), node.has_value()};
  }
  /// The element reading `place` at `frame + offset` of the scene: absent when that frame is outside the scene's, else
  /// `node_of(frame + offset)`, the node the caller added for it.
  static Input frame(const SceneFrames& scene, std::int64_t frame, std::int32_t offset, std::string place,
                     const std::function<NodeRef(std::int64_t)>& node_of);
};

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
  /// The frame whose values it holds, as an offset from the host frame (0: the host's own node), and the context they
  /// are of. Of nodes of equal hash, both are of the one nearest the host (then the earlier frame, then the lowest
  /// context).
  std::int32_t frame = 0;
  std::uint32_t context = 0;
  /// The pixels of the frame that it is a node of, where that isn't of the size of this graph's own; else zeros. In its hash.
  std::array<std::uint32_t, 2> extent{};
  /// Its place (or the place of a node of equal hash) is read at an offset by an element of its context: other frames'
  /// graphs then likely read it too.
  bool place_read = false;
  ir::Hash hash;
  /// Of a grafted node its hash in the graph that it was grafted from, which is another where that is of another size; else
  /// zeros. With `context` it finds what was kept for it by that hash.
  ir::Hash was;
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
  /// The graph's shape in the order it was built: H("palladion.graph.order.v1", ...) over what the canonical shape is
  /// made from (plan.h), in this graph's node order: each node's kind, shape parameters, type, inputs (a producer by
  /// index; another frame's node by offset, presence, index and place), place, frame and whether its place is read,
  /// then the roots and the picture, then the nodes of another context than 0, where there are any. Taken once the builder has hashed and merged the nodes. Equal keys give equal canonical shapes and the same mapping to nodes, so
  /// the plan's memo looks it up first and walks the shape only on a miss; graphs that are canonically equal but were
  /// built in other orders have other keys, and meet at the shape's hash.
  const ir::Hash& order_key() const { return order_key_; }

 private:
  friend class GraphBuilder;
  std::vector<Node> nodes_;
  std::uint32_t picture_ = 0;
  std::vector<Root> roots_;
  std::vector<std::uint32_t> alias_;
  ir::Hash order_key_;
};

struct BuildResult {
  std::optional<Graph> graph;
  std::vector<GraphError> errors;  // empty when `graph` is set
  /// The rules the errors name, sorted and unique.
  std::vector<std::string> rules() const;
};

/// How a call is made at an output's size (package::Package::passes says it): how many passes a shader that has several
/// runs, 0 for one that runs once, and whether each gives its picture a size of its own.
struct ShaderPasses {
  std::uint32_t count = 0;
  bool sized = false;
};
using PassesOf = std::function<ShaderPasses(const scene::ShaderCall&)>;

class GraphBuilder {
 public:
  /// Of the frame's shaders; without it every one runs once.
  PassesOf passes;
  /// What stands for a view of the frame that one of them reads (scene::FrameDescription::maps).
  std::function<NodeRef(const scene::FrameTexture&)> shown;

  /// Graph building is on a frame's path (N4 builds each frame's graph), so it reads a snapshot, never the builder. The
  /// snapshot outlives the builder; the graph's kinds are the snapshot's items, shared with every later snapshot.
  explicit GraphBuilder(const RegistrySnapshot& registry) : registry_(&registry) {}
  /// A node of `kind`; nodes may read only nodes added before them, a node of their own frame through a port of this
  /// frame and another frame's node through a port that reads other frames. `place` names where in the scene the node
  /// comes from, so another frame's graph can read it (T10); unique per frame and context in a graph when given. `frame` is
  /// the frame whose values it holds, as an offset from the host frame: 0 for the host's nodes (the picture and the roots
  /// are), the reader's frame plus the element's offset for another frame's node and its own inputs. `context`: whose
  /// values (above).
  /// List ports after the last one given are empty.
  NodeRef add(std::string_view kind, Params params, std::vector<std::vector<Input>> inputs = {}, std::string place = {},
              std::int32_t frame = 0, std::uint32_t context = 0);
  /// Adds what the picture of `g` reads, and the picture itself, as nodes of `context`, and gives the picture back for any
  /// port that reads whole pictures (or, in the reader's own context, any that reads its type). `g` is a graph of this
  /// builder's registry; its roots, and the outputs under them, are left out. What it reads of other frames comes along, at
  /// the same offsets: a node that stands in `g` for equal ones of several frames is added at each, where it is read. Its own
  /// further contexts follow on `context`. `extent`: the size of its frame's pictures, where that isn't this frame's.
  NodeRef graft(const Graph& g, std::uint32_t context = 0, std::array<std::uint32_t, 2> extent = {});
  /// The same of one node of `g`, the one of its own frame and first context at `place`, as a node of `frame` here: for a port that reads
  /// other frames, whose graphs those are. `params`: in place of its own. None: `g` has none there.
  std::optional<NodeRef> graft(const Graph& g, const std::string& place, std::int32_t frame, std::uint32_t context = 0,
                               std::optional<Params> params = {});
  /// `n`, a node of a built graph that this one is made from node by node, but for what is given: of its frame, its context, and
  /// the size of its pictures. All that is added so is of one graph.
  NodeRef again(const Node& n, Params params, std::vector<std::vector<Input>> inputs, std::string place);
  /// What `add` adds from now on is of a frame whose pictures have this size (Node::extent), until it is told another; zeros:
  /// of this one's own. For nodes made from another description at a size of its own (InstanceContext::node_frame).
  void sized(std::array<std::uint32_t, 2> extent) { sized_ = extent; }
  std::array<std::uint32_t, 2> size() const { return sized_; }
  /// Nodes added so far: what is added next has this index.
  std::uint32_t count() const { return std::uint32_t(added_.size()); }
  void picture(NodeRef n) { picture_ = n; }
  void root(RootKind kind, NodeRef n) { roots_.push_back({kind, n.index}); }
  BuildResult build() const;

 private:
  struct Added {
    std::string kind;
    Params params;
    std::vector<std::vector<Input>> inputs;
    std::string place;
    std::int32_t frame = 0;
    std::uint32_t context = 0;
    std::array<std::uint32_t, 2> extent{};
    std::uint32_t graft = 0;  // which graph it came with, counted from 1; kAgain: the one that this is made from
    ir::Hash was;             // and its hash there
  };
  NodeRef graft(const Graph& g, std::uint32_t node, const std::string& place, std::int32_t frame, std::uint32_t context, std::optional<Params> params,
                std::array<std::uint32_t, 2> extent);
  static constexpr std::uint32_t kAgain = ~0u;
  const RegistrySnapshot* registry_;
  std::vector<Added> added_;
  std::uint32_t grafts_ = 0;
  std::array<std::uint32_t, 2> sized_{};
  std::optional<NodeRef> picture_;
  std::vector<Root> roots_;
};

/// While it lives, `b` adds nodes of `extent` (GraphBuilder::sized). With none, of no other picture's size: what holds no
/// pixels, such as structures for rays or a formula's points, is one node for all of the views that read it.
class Sized {
 public:
  explicit Sized(GraphBuilder& b, std::array<std::uint32_t, 2> extent = {}) : b_(b), was_(b.size()) { b.sized(extent); }
  ~Sized() { b_.sized(was_); }
  Sized(const Sized&) = delete;
  Sized& operator=(const Sized&) = delete;

 private:
  GraphBuilder& b_;
  const std::array<std::uint32_t, 2> was_;
};

}  // namespace palladion::graph
