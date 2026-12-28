#include "palladion/graph/probe.h"
#include "palladion/graph/graph.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <numeric>
#include <set>
#include <string_view>
#include <tuple>

#include "palladion/graph/key.h"
#include "palladion/scene/encoder.h"
#include "splice.h"

namespace palladion::graph {

// ---- Inputs and errors --------------------------------------------------------------------------------------------

Input Input::frame(const SceneFrames& scene, std::int64_t frame, std::int32_t offset, std::string place,
                   const std::function<NodeRef(std::int64_t)>& node_of) {
  const std::int64_t at = frame + offset;
  return Input::frame(offset, std::move(place), scene.holds(at) ? std::optional(node_of(at)) : std::nullopt);
}

std::string GraphError::to_string() const {
  std::string s = rule + ": ";
  if (node) s += "node " + std::to_string(*node) + " (" + kind + (place.empty() ? "" : " at " + place) + ")";
  if (!port.empty()) s += ", port '" + port + "'";
  return s + ": " + message;
}

std::vector<std::string> BuildResult::rules() const {
  std::set<std::string> s;
  for (const GraphError& e : errors) s.insert(e.rule);
  return {s.begin(), s.end()};
}

// ---- Hashing ------------------------------------------------------------------------------------------------------

namespace {

void encode_value(scene::Encoder& e, const ParamDecl& d, const Value& v) {
  switch (d.type) {
    case ParamType::F32:
      for (std::size_t k = 0; k < d.count; ++k) e.f32(v.f[k]);
      break;
    case ParamType::U32:
    case ParamType::Enum:
      e.u32(v.u);
      break;
    case ParamType::I32:
      e.u32(std::uint32_t(v.i));
      break;
    case ParamType::Bool:
      e.u8(std::uint8_t(v.u));
      break;
    case ParamType::Hash:
      e.hash(v.hash);
      break;
  }
}

void encode_element(scene::Encoder& e, const PortDecl& port, const Input& in, const std::vector<Node>& nodes) {
  if (port.other_frames) e.u32(std::uint32_t(in.offset));
  std::optional<ir::Hash> h;
  if (in.from == Input::From::Node) h = nodes[in.node.index].hash;
  if (in.from == Input::From::OtherFrame && in.present) h = nodes[in.node.index].hash;
  e.present(h.has_value());
  if (h) e.hash(*h);
}

ir::Hash hash_node(const Node& n, const std::vector<Node>& nodes, std::vector<std::uint8_t>* tap) {
  scene::Encoder e(kNodeDomain, tap);
  e.u64(n.kind->id.size()).raw(n.kind->id.data(), n.kind->id.size());
  const auto& declared = n.kind->params;
  e.u64(std::uint64_t(std::count_if(declared.begin(), declared.end(), [](const ParamDecl& d) { return !d.derived; })));
  for (std::size_t k = 0; k < n.params.size(); ++k)
    if (!declared[k].derived) encode_value(e, declared[k], n.params[k]);
  e.u64(std::uint64_t(std::ranges::count_if(n.kind->inputs, [](const PortDecl& p) { return !p.derived; })));
  for (std::size_t p = 0; p < n.inputs.size(); ++p) {
    const PortDecl& port = n.kind->inputs[p];
    if (port.derived) continue;
    if (port.list) e.u64(n.inputs[p].size());
    for (const Input& in : n.inputs[p]) encode_element(e, port, in, nodes);
  }
  // Another size is another picture; a frame's own size is the preset's.
  if (n.extent[0]) e.u32(n.extent[0]).u32(n.extent[1]);
  return e.done();
}

/// A built node's part of Graph::order_key: what the canonical shape reads of it (its kind, shape parameters, type,
/// inputs, place, frame and whether its place is read), its producers by their index in the graph.
void encode_order(scene::Encoder& e, const Node& n) {
  const auto text = [&](const std::string& s) { e.u64(s.size()).raw(s.data(), s.size()); };
  const auto type = [&](const ProductType& t) {
    e.u8(std::uint8_t(t.domain)).u8(std::uint8_t(t.structure)).u8(std::uint8_t(t.coverage));
    e.u32(t.raster.view).u8(std::uint8_t(t.raster.grid.kind)).u32(t.raster.grid.num).u32(t.raster.grid.den);
    e.u32(t.raster.grid.width).u32(t.raster.grid.height).present(t.raster.pattern.has_value());
    if (t.raster.pattern) e.u32(*t.raster.pattern);
  };
  text(n.kind->id);
  for (std::size_t k = 0; k < n.params.size(); ++k)
    if (n.kind->params[k].shape) encode_value(e, n.kind->params[k], n.params[k]);
  type(n.type);
  e.u64(n.inputs.size());
  for (const auto& port : n.inputs) {
    e.u64(port.size());
    for (const Input& in : port) {
      e.u8(std::uint8_t(in.from));
      if (in.from == Input::From::Node) e.u32(in.node.index);
      if (in.from != Input::From::OtherFrame) continue;
      e.u32(std::uint32_t(in.offset)).present(in.present);
      if (in.present) e.u32(in.node.index);
      text(in.place);
    }
  }
  text(n.place);
  e.u32(std::uint32_t(n.frame)).u8(n.place_read);
}

/// Graph::order_key, of the graph's nodes, its roots and its picture.
ir::Hash order_of(const std::vector<Node>& nodes, const std::vector<Root>& roots, std::uint32_t picture) {
  scene::Encoder order("palladion.graph.order.v1");
  for (const Node& n : nodes) encode_order(order, n);
  order.u64(roots.size());
  for (const Root& r : roots) order.u8(std::uint8_t(r.kind)).u32(r.node);
  order.u32(picture);
  // Only where there are any, so that every other graph has the key it had.
  if (const auto others = std::ranges::count_if(nodes, [](const Node& n) { return n.context != 0; })) {
    order.u64(std::uint64_t(others));
    for (std::uint32_t i = 0; i < nodes.size(); ++i)
      if (nodes[i].context) order.u32(i).u32(nodes[i].context);
  }
  return order.done();
}

/// Of nodes of equal hash the one that stands for them is the nearest the host, then the earlier, then of the lowest context.
std::tuple<std::int64_t, std::int32_t, std::uint32_t> far(std::int32_t frame, std::uint32_t context) {
  return {frame < 0 ? -std::int64_t(frame) : frame, frame, context};
}

/// The node an element reads, as added: a producer of this frame or another frame's node; none when absent.
std::optional<std::uint32_t> producer(const Input& in) {
  if (in.from == Input::From::Node || (in.from == Input::From::OtherFrame && in.present)) return in.node.index;
  return std::nullopt;
}

// ---- The rules ------------------------------------------------------------------------------------------------

std::string in_context(std::uint32_t c) { return c ? " of context " + std::to_string(c) : std::string(); }

int coarseness(Structure s) { return int(s); }  // PerSample 0 < PerPixelPerStep 1 < PerPixel 2

bool stage_holds(Stage s, const ProductType& t) {
  switch (s) {
    case Stage::Data: return t.domain == Domain::Data;
    case Stage::Sample: return t.domain == Domain::SceneLinear && t.structure == Structure::PerSample;
    case Stage::Scene: return t.domain == Domain::BackdropTriple;
    case Stage::Layer: return t.domain == Domain::SrgbEncoded;
    case Stage::Frame: return t.domain == Domain::DisplayLinear && t.structure == Structure::PerPixel;
    case Stage::Output: return t.domain == Domain::SrgbEncoded && t.structure == Structure::PerPixel;
  }
  return false;
}

/// Whether a conversion turns `in` into `out` (T2's directions).
bool converts(Conversion c, Domain in, Domain out) {
  switch (c) {
    case Conversion::None: return in == out;
    case Conversion::Ingest: return false;  // reads data only
    case Conversion::View3d: return in == Domain::SceneLinear && out == Domain::BackdropTriple;
    case Conversion::Composite:
      return (in == Domain::BackdropTriple || in == Domain::SrgbEncoded || in == Domain::DisplayLinear) && out == Domain::DisplayLinear;
    case Conversion::OutputEncode: return in == Domain::DisplayLinear && out == Domain::SrgbEncoded;
    case Conversion::RenderToTexture:
      return (in == Domain::SrgbEncoded || in == Domain::DisplayLinear || in == Domain::BackdropTriple) && out == Domain::Data;
    case Conversion::Finish:
      return (in == Domain::DisplayLinear || in == Domain::SrgbEncoded) && out == Domain::DisplayLinear;
  }
  return false;
}

/// The output domains a conversion writes, whatever it reads.
bool writes(Conversion c, Domain out) {
  switch (c) {
    case Conversion::None: return true;
    case Conversion::Ingest: return out == Domain::SceneLinear || out == Domain::DisplayLinear;
    case Conversion::View3d: return out == Domain::BackdropTriple;
    case Conversion::Composite: return out == Domain::DisplayLinear;
    case Conversion::OutputEncode: return out == Domain::SrgbEncoded;
    case Conversion::RenderToTexture: return out == Domain::Data;
    case Conversion::Finish: return out == Domain::DisplayLinear;
  }
  return false;
}

/// The stage a conversion writes.
bool conversion_stage(Conversion c, Stage s) {
  switch (c) {
    case Conversion::None: return true;
    case Conversion::Ingest: return s == Stage::Sample || s == Stage::Frame;
    case Conversion::View3d: return s == Stage::Scene;
    case Conversion::Composite: return s == Stage::Frame;
    case Conversion::OutputEncode: return s == Stage::Output;
    case Conversion::RenderToTexture: return s == Stage::Data;
    case Conversion::Finish: return s == Stage::Frame;
  }
  return false;
}

bool type_matches_port(const ProductType& t, const PortDecl& p) {
  if (p.tables && t.domain == Domain::Data && t.structure == Structure::Records) return true;
  return t.domain == p.domain && t.structure == p.structure && t.coverage == p.coverage &&
         (!p.raster || t.raster == *p.raster);
}

ProductType port_type(const PortDecl& p) {
  ProductType t;
  t.domain = p.domain;
  t.structure = p.structure;
  t.coverage = p.coverage;
  if (p.raster) t.raster = *p.raster;
  return t;
}

class Checker {
 public:
  Checker(std::vector<GraphError>& out, std::uint32_t index, const NodeKind& k, std::string place)
      : out_(out), index_(index), kind_(k), place_(std::move(place)) {}
  void error(std::string rule, std::string port, std::string message) {
    out_.push_back({std::move(rule), index_, kind_.id, place_, std::move(port), std::move(message)});
  }

 private:
  std::vector<GraphError>& out_;
  std::uint32_t index_;
  const NodeKind& kind_;
  std::string place_;
};

}  // namespace

std::vector<std::uint8_t> Graph::preimage(std::uint32_t node) const {
  std::vector<std::uint8_t> out;
  hash_node(nodes_[node], nodes_, &out);
  return out;
}

// ---- Building -------------------------------------------------------------------------------------------------

NodeRef GraphBuilder::add(std::string_view kind, Params params, std::vector<std::vector<Input>> inputs,
                          std::string place, std::int32_t frame, std::uint32_t context) {
  if (const NodeKind* k = registry_->kind(kind))
    while (inputs.size() < k->inputs.size() && k->inputs[inputs.size()].list) inputs.emplace_back();
  added_.push_back({std::string(kind), std::move(params), std::move(inputs), std::move(place), frame, context});
  return {std::uint32_t(added_.size() - 1)};
}

NodeRef GraphBuilder::again(const Node& n, Params params, std::vector<std::vector<Input>> inputs, std::string place) {
  const NodeRef out = add(n.kind->id, std::move(params), std::move(inputs), std::move(place), n.frame, n.context);
  added_.back().extent = n.extent, added_.back().graft = kAgain, added_.back().was = n.was;
  return out;
}

NodeRef GraphBuilder::graft(const Graph& g, std::uint32_t context, std::array<std::uint32_t, 2> extent) {
  return graft(g, g.picture_index(), g.nodes()[g.picture_index()].place, 0, context, {}, extent);
}

std::optional<NodeRef> GraphBuilder::graft(const Graph& g, const std::string& place, std::int32_t frame, std::uint32_t context,
                                           std::optional<Params> params) {
  for (std::uint32_t i = 0; i < g.nodes().size(); ++i)
    if (g.nodes()[i].frame == 0 && g.nodes()[i].context == 0 && g.nodes()[i].place == place) return graft(g, i, place, frame, context, std::move(params), {});
  return std::nullopt;
}

NodeRef GraphBuilder::graft(const Graph& g, std::uint32_t node, const std::string& place, std::int32_t frame, std::uint32_t context,
                             std::optional<Params> params, std::array<std::uint32_t, 2> extent) {
  ++grafts_;
  // What it reads, by the node of `g`, its frame here and the place it is read at. Inputs come before their reader, so one
  // walk from the last finds all of it, and one from the first adds it in the order that `g` has it in.
  using At = std::tuple<std::uint32_t, std::int32_t, std::string>;
  std::map<At, NodeRef> read{{{node, frame, place}, {}}};
  const auto of = [&](const Input& in, std::int32_t at) {
    if (in.from != Input::From::Node) return At{in.node.index, at + in.offset, in.place};
    // A node that stands for equal ones of several frames has the place that it had in the one it was kept at.
    const Node& n = g.nodes()[in.node.index];
    return At{in.node.index, at, n.frame == at - frame ? n.place : std::string()};
  };
  for (auto it = read.end(); it != read.begin();) {
    --it;
    const auto& [i, at, _] = it->first;
    for (const auto& port : g.nodes()[i].inputs)
      for (const Input& in : port)
        if (producer(in)) read.emplace(of(in, at), NodeRef{});
  }
  for (auto& [what, added] : read) {
    const auto& [i, at, where] = what;
    const Node& n = g.nodes()[i];
    std::vector<std::vector<Input>> inputs = n.inputs;
    for (auto& port : inputs)
      for (Input& in : port)
        if (producer(in)) in.node = read.at(of(in, at));
    added = add(n.kind->id, i == node && params ? *params : n.params, std::move(inputs), where, at, context + n.context);
    added_.back().extent = n.extent[0] ? n.extent : extent;
    added_.back().graft = grafts_;
    added_.back().was = n.hash;
  }
  return read.rbegin()->second;
}

BuildResult GraphBuilder::build() const {
  BuildResult result;
  std::vector<GraphError>& errors = result.errors;
  std::optional<probe::Span> part;
  part.emplace("g: wiring");
  const auto wiring = [&](std::optional<std::uint32_t> at, const std::string& port, std::string m) {
    GraphError e{"wiring", at, {}, {}, port, std::move(m)};
    if (at) {
      e.kind = added_[*at].kind;
      e.place = added_[*at].place;
    }
    errors.push_back(std::move(e));
  };

  // Wiring: every node names a registered kind and matches its declaration; inputs read earlier nodes.
  std::vector<const NodeKind*> kinds(added_.size(), nullptr);
  std::map<std::tuple<std::string, std::int32_t, std::uint32_t>, std::uint32_t> places;  // (place, frame, context) -> the node
  for (std::uint32_t i = 0; i < added_.size(); ++i) {
    const Added& a = added_[i];
    const NodeKind* k = registry_->kind(a.kind);
    if (!k) {
      wiring(i, {}, "kind '" + a.kind + "' is not registered");
      continue;
    }
    kinds[i] = k;
    if (!a.place.empty() && !places.emplace(std::tuple(a.place, a.frame, a.context), i).second)
      wiring(i, {}, "place '" + a.place + "' at frame " + std::to_string(a.frame) + in_context(a.context) +
                        " is taken by node " + std::to_string(places[{a.place, a.frame, a.context}]));
    if (a.params.size() != k->params.size())
      wiring(i, {}, std::to_string(a.params.size()) + " parameters for " + std::to_string(k->params.size()) + " declared");
    else
      for (std::size_t p = 0; p < a.params.size(); ++p) {
        const ParamDecl& d = k->params[p];
        const Value& v = a.params[p];
        if (v.type != d.type || (d.type == ParamType::F32 && v.count != d.count))
          wiring(i, {}, "parameter '" + d.name + "' does not have its declared type");
      }
    if (a.inputs.size() != k->inputs.size()) {
      wiring(i, {}, std::to_string(a.inputs.size()) + " ports for " + std::to_string(k->inputs.size()) + " declared");
      continue;
    }
    for (std::size_t p = 0; p < a.inputs.size(); ++p) {
      const PortDecl& port = k->inputs[p];
      if (!port.list && a.inputs[p].size() != 1) wiring(i, port.name, "a single port given " + std::to_string(a.inputs[p].size()) + " elements");
      for (const Input& in : a.inputs[p]) {
        if (in.from == Input::From::Absent && !port.optional) wiring(i, port.name, "absent, and the port is not optional");
        const std::optional<std::uint32_t> from = producer(in);
        if (from && *from >= i)
          wiring(i, port.name, "reads node " + std::to_string(*from) + ", which is not added before it");
        if (in.from == Input::From::Node && port.other_frames)
          wiring(i, port.name, "a port that reads other frames given a node of this frame");
        if (in.from == Input::From::Node && in.node.index < i && added_[in.node.index].frame != a.frame)
          wiring(i, port.name, "reads node " + std::to_string(in.node.index) + " of frame " +
                                   std::to_string(added_[in.node.index].frame) + " as a node of its own frame " +
                                   std::to_string(a.frame));
        // (Of a graph that was built already they may be nodes that equal ones of another context were made one with.)
        if (from && *from < i && !port.other_contexts && added_[*from].context != a.context && !(a.graft && added_[*from].graft == a.graft))
          wiring(i, port.name, "reads node " + std::to_string(*from) + " of context " +
                                   std::to_string(added_[*from].context) + " as a node of its own context " +
                                   std::to_string(a.context) + ", and the port does not read whole pictures");
        if (in.from == Input::From::OtherFrame && !port.other_frames)
          wiring(i, port.name, "a port of this frame given another frame's product");
        if (in.from == Input::From::OtherFrame && in.offset == 0)
          wiring(i, port.name, "another frame's product at offset 0, which is this frame");
        if (in.from == Input::From::OtherFrame && in.place.empty())
          wiring(i, port.name, "another frame's product with no place");
        if (in.from == Input::From::OtherFrame && !in.present && !port.optional)
          wiring(i, port.name, "absent outside the scene's frames, and the port is not optional");
        if (in.from == Input::From::OtherFrame && in.present && in.node.index < i) {
          const Added& o = added_[in.node.index];
          if (o.place != in.place || std::int64_t(o.frame) != std::int64_t(a.frame) + in.offset)
            wiring(i, port.name, "reads place '" + in.place + "' at offset " + std::to_string(in.offset) +
                                     " through node " + std::to_string(in.node.index) + ", which is place '" + o.place +
                                     "' at frame " + std::to_string(o.frame) + ", not frame " +
                                     std::to_string(std::int64_t(a.frame) + in.offset));
        }
      }
    }
  }
  if (!picture_ || picture_->index >= added_.size()) wiring(std::nullopt, {}, "no picture node");
  else if (added_[picture_->index].frame != 0) wiring(picture_->index, {}, "the picture is a node of another frame");
  else if (added_[picture_->index].context != 0) wiring(picture_->index, {}, "the picture is a node of another context");
  for (const Root& r : roots_)
    if (r.node >= added_.size()) wiring(std::nullopt, {}, "a root on node " + std::to_string(r.node) + ", which is not added");
    else if (added_[r.node].frame != 0) wiring(r.node, {}, "a root on a node of another frame");
    else if (added_[r.node].context != 0) wiring(r.node, {}, "a root on a node of another context");
  if (!errors.empty()) return result;
  part.reset(), part.emplace("g: cycles");

  // T10, over the places of each context: every node of one place is one vertex (a node of another frame is the same node when it comes
  // from the same place), a node with no place a vertex of its own; an edge for each input of this frame, and for each
  // element of another frame to the vertex of its place, present or not.
  {
    std::map<std::pair<std::string, std::uint32_t>, std::uint32_t> place_vertex;
    std::vector<std::uint32_t> vertex_of(added_.size());
    std::vector<std::uint32_t> named;  // vertex -> an added node that is it (none for a place no node has)
    const auto vertex_of_place = [&](const std::string& place, std::uint32_t context, std::optional<std::uint32_t> node) {
      auto [it, fresh] = place_vertex.emplace(std::pair(place, context), std::uint32_t(named.size()));
      if (fresh) named.push_back(node.value_or(~0u));
      else if (node && named[it->second] == ~0u) named[it->second] = *node;
      return it->second;
    };
    for (std::uint32_t i = 0; i < added_.size(); ++i) {
      if (added_[i].place.empty()) {
        vertex_of[i] = std::uint32_t(named.size());
        named.push_back(i);
      } else {
        vertex_of[i] = vertex_of_place(added_[i].place, added_[i].context, i);
      }
    }
    std::vector<std::vector<std::uint32_t>> edges;
    for (std::uint32_t i = 0; i < added_.size(); ++i)
      for (const auto& port : added_[i].inputs)
        for (const Input& in : port) {
          std::optional<std::uint32_t> to;
          if (in.from == Input::From::Node) to = vertex_of[in.node.index];
          if (in.from == Input::From::OtherFrame) to = vertex_of_place(in.place, added_[i].context, std::nullopt);
          if (!to) continue;
          edges.resize(named.size());
          edges[vertex_of[i]].push_back(*to);
        }
    edges.resize(named.size());
    const auto name_of = [&](std::uint32_t v) {
      const std::uint32_t n = named[v];
      return n == ~0u ? std::string("?") : std::to_string(n) + " (" + added_[n].kind +
                                               (added_[n].place.empty() ? "" : " at " + added_[n].place) + ")";
    };
    std::vector<std::uint8_t> state(named.size(), 0);  // 0 unvisited, 1 on the path, 2 done
    std::set<std::uint32_t> reported;
    std::vector<std::uint32_t> path;
    std::function<void(std::uint32_t)> visit = [&](std::uint32_t v) {
      state[v] = 1;
      path.push_back(v);
      for (std::uint32_t m : edges[v]) {
        if (state[m] == 1) {
          std::string cycle;
          bool in = false;
          for (std::uint32_t x : path) {
            in |= x == m;
            if (in) cycle += name_of(x) + " reads ";
          }
          cycle += name_of(m);
          if (reported.insert(m).second && named[m] != ~0u) {
            const std::uint32_t n = named[m];
            errors.push_back({"T10", n, added_[n].kind, added_[n].place, {}, "reached from itself: " + cycle});
          }
        } else if (state[m] == 0) {
          visit(m);
        }
      }
      path.pop_back();
      state[v] = 2;
    };
    for (std::uint32_t v = 0; v < named.size(); ++v)
      if (state[v] == 0) visit(v);
  }

  part.reset(), part.emplace("g: rules");
  // Per node, in order: the parameters (T12), the type, the rules on its inputs and output, the identity (T9).
  Graph g;
  std::vector<std::uint32_t> alias(added_.size());  // added index -> the added node it became
  std::vector<ProductType> types(added_.size());
  std::vector<bool> present(added_.size(), true);
  for (std::uint32_t i = 0; i < added_.size(); ++i) {
    const Added& a = added_[i];
    const NodeKind& k = *kinds[i];
    Checker c(errors, i, k, a.place);
    alias[i] = i;

    // A kind's functions of its parameters (reach, identity) are not run over a parameter T12 refuses.
    bool params_ok = true;
    for (std::size_t p = 0; p < a.params.size(); ++p) {
      const ParamDecl& d = k.params[p];
      const Value& v = a.params[p];
      bool ok = true;
      if (d.type == ParamType::F32)
        for (std::size_t f = 0; f < d.count; ++f) ok &= std::isfinite(v.f[f]);
      if (!ok) c.error("T12", {}, "parameter '" + d.name + "' is not finite");
      if (d.type == ParamType::Bool && v.u > 1) {
        ok = false;
        c.error("T12", {}, "parameter '" + d.name + "' holds " + std::to_string(v.u) + ", which is no bool");
      }
      if (d.type == ParamType::Enum && std::find(d.values.begin(), d.values.end(), v.u) == d.values.end()) {
        ok = false;
        c.error("T12", {}, "parameter '" + d.name + "' holds " + std::to_string(v.u) + ", which is not a listed value");
      }
      params_ok &= ok;
    }

    // The producers' types, through what each producer became.
    std::vector<std::vector<std::optional<ProductType>>> in_types(a.inputs.size());
    for (std::size_t p = 0; p < a.inputs.size(); ++p)
      for (const Input& in : a.inputs[p]) {
        std::optional<ProductType> t;
        if (const auto from = producer(in)) t = types[alias[*from]];
        in_types[p].push_back(t);
      }
    TypeArgs args{&k, in_types, a.params};
    const ProductType out = k.output(args);
    types[i] = out;

    // T1: each edge's producer type is the port's.
    for (std::size_t p = 0; p < a.inputs.size(); ++p)
      for (const auto& t : in_types[p])
        if (t && !type_matches_port(*t, k.inputs[p]))
          c.error("T1", k.inputs[p].name,
                  "reads " + to_string(*t) + ", and the port is " + to_string(port_type(k.inputs[p])));

    // T2 to T5 compare the declared ports with the output, so a mis-fed edge is T1's alone.
    // A finished picture that a layer shows as a paint is a texture to it, which it encodes as it does any (PortDecl::other_contexts).
    for (const PortDecl& port : k.inputs) {
      if (port.domain == Domain::Data || (port.other_contexts && k.stage == Stage::Layer)) continue;
      if (!converts(k.conversion, port.domain, out.domain))
        c.error("T2", port.name,
                std::string(k.conversion == Conversion::None ? "a kind that converts nothing" : "this conversion") +
                    " turns " + name(port.domain) + " into " + name(out.domain));
      // Records is outside the order of structures: a table is no coarser or finer than a raster.
      if (port.structure != Structure::Records && out.structure != Structure::Records &&
          coarseness(out.structure) > coarseness(port.structure)) {
        const bool own_resolve = k.conversion == Conversion::View3d;
        const bool composite = k.conversion == Conversion::Composite && out.domain == Domain::DisplayLinear;
        if (!own_resolve && !composite)
          c.error("T3", port.name, std::string("reduces ") + name(port.structure) + " to " + name(out.structure));
      }
      if (port.coverage != Coverage::None && out.coverage != port.coverage &&
          k.conversion != Conversion::Composite && k.conversion != Conversion::RenderToTexture &&
          k.conversion != Conversion::Finish)
        c.error("T4", port.name, std::string("coverage ") + name(port.coverage) + " becomes " + name(out.coverage));
      if (k.conversion == Conversion::None && port.domain == out.domain && !stage_holds(k.stage, port_type(port)))
        c.error("T5", port.name, std::string("reads ") + to_string(port_type(port)) + " at stage " + name(k.stage));
    }
    if (!writes(k.conversion, out.domain))
      c.error("T2", {}, std::string("this conversion writes ") + name(out.domain));
    if (!stage_holds(k.stage, out))
      c.error("T5", {}, "writes " + to_string(out) + " at stage " + name(k.stage));
    if (!conversion_stage(k.conversion, k.stage)) c.error("T5", {}, std::string("a conversion at stage ") + name(k.stage));
    if (k.stage == Stage::Scene && k.conversion == Conversion::None && k.scene_form == SceneForm::None)
      c.error("T5", {}, "a stage 3 kind that is neither spreading, radiance nor their sum");

    // T6: every image input shares the node's raster. A rendered image reaches another raster only through a
    // render-to-texture kind, whose product is Data (T2), read on a port declared resampled; on a Data port not so
    // declared, a render-to-texture product is held to the node's raster, and any other Data product is read by
    // coordinates the kernel chooses, at whatever raster it has. A table of records (Records) has no raster: none is
    // compared on a Records edge, nor with the raster of a node that writes Records (a resampled port still wants a
    // render-to-texture kind on its edge, which compares no raster).
    for (std::size_t p = 0; p < a.inputs.size(); ++p) {
      const PortDecl& port = k.inputs[p];
      if (port.other_contexts && k.stage == Stage::Layer) continue;
      for (std::size_t e = 0; e < a.inputs[p].size(); ++e) {
        const Input& in = a.inputs[p][e];
        if (!in_types[p][e]) continue;
        const std::optional<std::uint32_t> from = producer(in);
        if (port.resampled) {
          const bool rtt = from && kinds[alias[*from]]->conversion == Conversion::RenderToTexture;
          if (!rtt) c.error("T6", port.name, "a resampled port with no render-to-texture kind on the edge");
          continue;
        }
        if (in_types[p][e]->structure == Structure::Records || port.structure == Structure::Records ||
            out.structure == Structure::Records)
          continue;
        const Raster& r = in_types[p][e]->raster;
        if (port.domain == Domain::Data) {
          const bool rtt = from && kinds[alias[*from]]->conversion == Conversion::RenderToTexture;
          if (rtt && (r.view != out.raster.view || !(r.grid == out.raster.grid)))
            c.error("T6", port.name, "reads a rendered image at " + to_string(r) +
                                         " on a port not declared resampled; the node's raster is " +
                                         to_string(out.raster));
          continue;
        }
        if (r.view != out.raster.view || !(r.grid == out.raster.grid))
          c.error("T6", port.name, "reads " + to_string(r) + ", and the node's raster is " + to_string(out.raster));
      }
    }

    // T7: an overlay's sample pattern is that of the 3D view it is composited with.
    for (std::size_t p = 0; p < a.inputs.size(); ++p)
      for (const auto& o : in_types[p]) {
        if (!o || o->coverage != Coverage::Overlay) continue;
        for (std::size_t q = 0; q < a.inputs.size(); ++q)
          for (const auto& v : in_types[q])
            if (v && v->coverage == Coverage::TripleW && v->raster.pattern != o->raster.pattern)
              c.error("T7", k.inputs[p].name,
                      "an overlay of " + to_string(o->raster) + " composited with a 3D view of " + to_string(v->raster));
      }

    // T11: a node that moves or spreads pixels says what it does to ids.
    const std::uint32_t reach = k.reach && params_ok ? k.reach(a.params) : 0;
    // Reach is in pixels of the output's raster, and a node that writes Records has none.
    if (reach != 0 && out.structure == Structure::Records)
      c.error("T11", {}, "a reach of " + std::to_string(reach) + " pixels, and the node writes Records, which has no pixels");
    else if (reach != 0 && !k.entity)
      c.error("T11", {}, "a reach of " + std::to_string(reach) + " pixels and no entity rule");

    // T9: at its identity the node is absent and its consumers read its identity input, which must be there to read
    // and of the output's type.
    if (params_ok && k.identity && k.identity->holds(a.params)) {
      const std::size_t p = k.identity->input;
      const Input& in = a.inputs[p][0];
      if (in.from != Input::From::Node)
        c.error("T9", k.inputs[p].name, "at its identity, with no node of this frame on its identity input to read");
      else if (!(types[alias[in.node.index]] == out))
        c.error("T9", k.inputs[p].name,
                "at its identity, and its identity input is " + to_string(types[alias[in.node.index]]) +
                    ", not the output's " + to_string(out));
      else {
        alias[i] = alias[in.node.index];
        present[i] = false;
      }
    }
  }

  part.reset(), part.emplace("g: outputs");
  // T8: an Output root is an output-encode node with no other above it, and nothing reads an encode.
  {
    std::vector<std::vector<std::uint32_t>> consumers(added_.size());
    for (std::uint32_t i = 0; i < added_.size(); ++i)
      if (present[i])
        for (const auto& port : added_[i].inputs)
          for (const Input& in : port)
            if (const auto from = producer(in)) consumers[alias[*from]].push_back(i);
    for (std::uint32_t i = 0; i < added_.size(); ++i)
      if (present[i] && kinds[i]->conversion == Conversion::OutputEncode)
        for (std::uint32_t c : consumers[i])
          errors.push_back({"T8", c, added_[c].kind, added_[c].place, {},
                            "reads node " + std::to_string(i) + " (" + added_[i].kind + "), an output encode"});
    for (const Root& r : roots_) {
      if (r.kind != RootKind::Output) continue;
      const std::uint32_t n = alias[r.node];
      if (kinds[n]->conversion != Conversion::OutputEncode) {
        errors.push_back({"T8", n, added_[n].kind, added_[n].place, {}, "an output root on a node that is no output encode"});
        continue;
      }
      // Output encodes upstream of the root's encode: the walk over inputs from it.
      std::set<std::uint32_t> seen;
      std::vector<std::uint32_t> stack{n};
      std::size_t encodes = 0;
      while (!stack.empty()) {
        const std::uint32_t x = stack.back();
        stack.pop_back();
        if (!seen.insert(x).second) continue;
        if (kinds[x]->conversion == Conversion::OutputEncode) ++encodes;
        for (const auto& port : added_[x].inputs)
          for (const Input& in : port)
            if (in.from == Input::From::Node) stack.push_back(alias[in.node.index]);
      }
      if (encodes != 1)
        errors.push_back({"T8", n, added_[n].kind, added_[n].place, {},
                          "an output root over " + std::to_string(encodes) + " output encodes"});
    }
    const std::uint32_t pic = alias[picture_->index];
    if (kinds[pic]->conversion == Conversion::OutputEncode)
      errors.push_back({"T8", pic, added_[pic].kind, added_[pic].place, {}, "the picture node is an output encode"});
  }
  if (!errors.empty()) return result;

  part.reset(), part.emplace("g: nodes");
  // The graph: present nodes in order, inputs through aliases, each hashed; a node equal to an earlier one is that one.
  std::vector<std::uint32_t> index(added_.size(), 0);  // added node -> graph node, for present nodes
  std::map<ir::Hash, std::uint32_t> by_hash;
  std::vector<std::uint32_t> first_added;  // graph node -> the first added node it is, for errors
  std::set<std::pair<std::string, std::uint32_t>> read_places;  // places an element of another frame reads, by context
  for (const Added& a : added_)
    for (const auto& port : a.inputs)
      for (const Input& in : port)
        if (in.from == Input::From::OtherFrame) read_places.emplace(in.place, a.context);
  for (std::uint32_t i = 0; i < added_.size(); ++i) {
    if (!present[i]) continue;
    const Added& a = added_[i];
    Node n;
    n.kind = kinds[i];
    n.params = a.params;
    n.type = types[i];
    n.reach = n.kind->reach ? n.kind->reach(a.params) : 0;  // every parameter passed T12
    n.place = a.place;
    n.frame = a.frame;
    n.context = a.context;
    n.extent = a.extent;
    n.was = a.was;
    n.place_read = !a.place.empty() && read_places.count({a.place, a.context});
    for (const auto& port : a.inputs) {
      std::vector<Input> resolved;
      for (Input in : port) {
        if (producer(in)) in.node.index = index[alias[in.node.index]];
        resolved.push_back(std::move(in));
      }
      n.inputs.push_back(std::move(resolved));
    }
    { const probe::Span h("g: hash"); n.hash = hash_node(n, g.nodes_, nullptr); }
    if (auto it = by_hash.find(n.hash); it != by_hash.end()) {
      // One node: it holds the frame nearest the host (then the earlier one, then the lowest context), and its place is
      // read if either's is. The two go together: data of another pair might not be there.
      index[i] = it->second;
      Node& kept = g.nodes_[it->second];
      if (far(n.frame, n.context) < far(kept.frame, kept.context)) kept.frame = n.frame, kept.context = n.context, kept.was = n.was;
      kept.place_read |= n.place_read;
      continue;
    }
    index[i] = std::uint32_t(g.nodes_.size());
    first_added.push_back(i);
    by_hash.emplace(n.hash, index[i]);
    g.nodes_.push_back(std::move(n));
  }
  g.alias_.resize(added_.size());
  for (std::uint32_t i = 0; i < added_.size(); ++i) g.alias_[i] = index[alias[i]];
  g.picture_ = g.alias_[picture_->index];
  for (const Root& r : roots_) {
    const Root mapped{r.kind, g.alias_[r.node]};
    if (std::find(g.roots_.begin(), g.roots_.end(), mapped) == g.roots_.end()) g.roots_.push_back(mapped);
  }
  part.reset(), part.emplace("g: order");
  g.order_key_ = order_of(g.nodes_, g.roots_, g.picture_);
  part.reset(), part.emplace("g: roots");
  // The roots hang off the picture, so that the frame key (the picture's hash) covers every byte a root can carry: the
  // picture is display-linear per pixel; an output root is on a node of an output kind (stage 7, an output encode)
  // whose only input is the picture; a cache write is on such a node whose kind declares the frame cache's layout
  // (NodeKind::frame_cache); and an ids root is on a node with an ids port. Which outputs a frame asks for is then
  // outside the frame key and the render key. Checked on the built graph (identities removed, equal nodes merged), once
  // T1 to T12 hold.
  {
    const Node& pic = g.nodes_[g.picture_];
    const auto refuse = [&](const Node& n, std::string m) {
      errors.push_back({"roots", first_added[std::uint32_t(&n - g.nodes_.data())], n.kind->id, n.place, {}, std::move(m)});
    };
    if (pic.type.domain != Domain::DisplayLinear || pic.type.structure != Structure::PerPixel)
      refuse(pic, "the picture node writes " + to_string(pic.type) + ", not a display-linear picture per pixel");
    for (const Root& r : g.roots_) {
      const Node& n = g.nodes_[r.node];
      if (r.kind == RootKind::Ids) {
        if (!n.kind->ids) refuse(n, "an ids root on a node with no ids port");
        continue;
      }
      const char* what = r.kind == RootKind::Output ? "an output root" : "a cache write";
      if (n.kind->stage != Stage::Output || n.kind->conversion != Conversion::OutputEncode) {
        refuse(n, std::string(what) + " on a node that is no output kind (stage 7, an output encode)");
        continue;
      }
      if (r.kind == RootKind::CacheWrite && !n.kind->frame_cache)
        refuse(n, "a cache write on an output kind that does not declare the frame cache's layout");
      std::size_t read = 0;
      for (const auto& port : n.inputs)
        for (const Input& in : port) {
          // Another frame's product, present or not, is outside the picture's hash and so outside the frame key.
          if (in.from == Input::From::OtherFrame) {
            refuse(n, std::string(what) + " on a node that reads another frame's product (at " +
                          std::to_string(in.offset) + "), not the picture alone");
            continue;
          }
          if (in.from != Input::From::Node) continue;
          ++read;
          if (in.node.index != g.picture_)
            refuse(n, std::string(what) + " on a node that reads node " + std::to_string(first_added[in.node.index]) +
                          " (" + g.nodes_[in.node.index].kind->id + "), not the picture (node " +
                          std::to_string(first_added[g.picture_]) + ")");
        }
      if (read == 0) refuse(n, std::string(what) + " on a node that reads no picture");
    }
  }
  if (!errors.empty()) return result;
  result.graph = std::move(g);
  return result;
}

// ---- Of built graphs ------------------------------------------------------------------------------------------

Splice::Splice(const Graph& g) : g_(g) {
  out_.nodes_.reserve(g.nodes_.size() + g.nodes_.size() / 4);
  by_hash_.reserve(2 * g.nodes_.size());
}

void Splice::met(std::uint32_t at, const Node& n, std::int32_t frame, std::uint32_t context, const ir::Hash& was, const std::vector<std::uint32_t>* here) {
  Node& kept = out_.nodes_[at];
  if (!n.place.empty() && (n.place != kept.place || context != kept.context)) also_.push_back({at, {n.place, context}});
  for (std::size_t p = 0; p < n.inputs.size(); ++p)
    if (n.kind->inputs[p].derived)
      for (const Input& in : n.inputs[p])
        if (const auto from = producer(in)) more_.push_back({at, here ? (*here)[*from] : *from});
  if (far(frame, context) < far(kept.frame, kept.context)) {
    if (!kept.place.empty() && context != kept.context) also_.push_back({at, {kept.place, kept.context}});
    kept.frame = frame, kept.context = context, kept.was = was;
  }
}

void Splice::note_reads(const Node& n, std::uint32_t context) {
  for (const auto& port : n.inputs)
    for (const Input& in : port)
      if (in.from == Input::From::OtherFrame)
        if (std::pair of(in.place, context); std::ranges::find(read_, of) == read_.end()) read_.push_back(std::move(of));
}

std::uint32_t Splice::put(Node n) {
  note_reads(n, n.context);
  if (const auto at = found(n.hash)) return met(*at, n, n.frame, n.context, n.was, nullptr), *at;
  const auto at = std::uint32_t(out_.nodes_.size());
  by_hash_.emplace(n.hash, at);
  out_.nodes_.push_back(std::move(n));
  return at;
}

NodeRef Splice::again(const Node& n, Params params, std::vector<std::vector<Input>> inputs, std::string place) {
  // Its hash is over its parameters and the hashes of what it reads.
  const auto hash_of = [](const Input& in, const std::vector<Node>& nodes) { return producer(in) ? nodes[in.node.index].hash : ir::Hash{}; };
  bool same = params == n.params;
  for (std::size_t p = 0; p < inputs.size() && same; ++p) {
    same = inputs[p].size() == n.inputs[p].size();
    for (std::size_t e = 0; e < inputs[p].size() && same; ++e) {
      const Input &a = inputs[p][e], &b = n.inputs[p][e];
      same = a.from == b.from && a.offset == b.offset && a.present == b.present && hash_of(a, out_.nodes_) == hash_of(b, g_.nodes_);
    }
  }
  // What it reads of another frame is judged by what it reads of its own, which its own graph was built with.
  for (std::size_t p = 0; p < inputs.size(); ++p)
    for (const Input& in : inputs[p]) {
      if (in.from != Input::From::OtherFrame || !in.present) continue;
      const PortDecl& to = n.kind->inputs[p];
      bool like = false;
      for (std::size_t q = 0; q < n.inputs.size() && !like; ++q) {
        const PortDecl& port = n.kind->inputs[q];
        if (port.domain != to.domain || port.structure != to.structure || port.coverage != to.coverage || port.resampled != to.resampled || port.tables != to.tables) continue;
        like = std::ranges::any_of(n.inputs[q], [&](const Input& own) { return own.from == Input::From::Node && g_.nodes_[own.node.index].type == out_.nodes_[in.node.index].type; });
      }
      sure_ &= like && n.kind->conversion != Conversion::OutputEncode;
    }
  Node made{n.kind, std::move(params), std::move(inputs), n.type, n.reach, std::move(place), n.frame, n.context, n.extent, false, n.hash, n.was};
  if (!same) { const probe::Span h("g: hash"); made.hash = hash_node(made, out_.nodes_, nullptr); }
  return {put(std::move(made))};
}

std::optional<NodeRef> Splice::graft(const Graph& from, const std::string& place, std::int32_t frame, std::uint32_t context, Params params) {
  const auto root = std::ranges::find_if(from.nodes_, [&](const Node& n) { return n.frame == 0 && n.context == 0 && n.place == place; });
  if (root == from.nodes_.end()) return std::nullopt;
  const auto node = std::uint32_t(root - from.nodes_.begin());
  // All that it reads, from the last to the first: inputs come before their reader. And under what is here already too, since two
  // nodes of one hash may read other nodes on a derived port, and stand at other places.
  constexpr std::uint32_t kNot = ~0u, kRead = ~0u - 1;
  std::vector<std::uint32_t> at(node + 1, kNot);
  at[node] = kRead;
  for (std::uint32_t i = node + 1; i-- > 0;)
    if (at[i] == kRead) {
      sure_ &= from.nodes_[i].frame == 0;  // else what it stands for is of several frames
      for (const auto& port : from.nodes_[i].inputs)
        for (const Input& in : port)
          if (const auto read = producer(in)) at[*read] = kRead, sure_ &= in.from == Input::From::Node;
    }
  for (std::uint32_t i = 0; i <= node; ++i) {
    if (at[i] != kRead) continue;
    const Node& n = from.nodes_[i];
    if (i != node)
      if (const auto here = found(n.hash)) {
        note_reads(n, context + n.context);
        met(*here, n, frame, context + n.context, n.hash, &at);
        at[i] = *here;
        continue;
      }
    Node made{n.kind, i == node ? std::move(params) : n.params, n.inputs, n.type, n.reach, n.place, frame, context + n.context, n.extent, false, n.hash, n.hash};
    for (auto& port : made.inputs)
      for (Input& in : port)
        if (producer(in)) in.node.index = at[in.node.index];
    if (i == node) { const probe::Span h("g: hash"); made.hash = hash_node(made, out_.nodes_, nullptr); }
    at[i] = put(std::move(made));
  }
  return NodeRef{at[node]};
}

void Splice::root(RootKind kind, NodeRef n) {
  if (const Root r{kind, n.index}; std::ranges::find(out_.roots_, r) == out_.roots_.end()) out_.roots_.push_back(r);
}

bool Splice::cycle() const {
  const auto count = std::uint32_t(out_.nodes_.size());
  // One vertex for all at one place of one context: the first node there.
  std::vector<std::uint32_t> of(count);
  std::iota(of.begin(), of.end(), 0u);
  const auto vertex = [&](std::uint32_t v) {
    while (of[v] != v) v = of[v] = of[of[v]];
    return v;
  };
  std::map<std::pair<std::string_view, std::uint32_t>, std::uint32_t> at;
  const auto stands = [&](std::uint32_t i, std::string_view place, std::uint32_t context) {
    if (place.empty()) return;
    if (const auto [it, fresh] = at.emplace(std::pair(place, context), i); !fresh) of[vertex(i)] = vertex(it->second);
  };
  for (std::uint32_t i = 0; i < count; ++i) stands(i, out_.nodes_[i].place, out_.nodes_[i].context);
  for (const auto& [i, where] : also_) stands(i, where.first, where.second);
  std::vector<std::vector<std::uint32_t>> readers(count);
  std::vector<std::uint32_t> reads(count, 0);
  const auto edge = [&](std::uint32_t reader, std::uint32_t read) { readers[vertex(read)].push_back(vertex(reader)), ++reads[vertex(reader)]; };
  for (std::uint32_t i = 0; i < count; ++i)
    for (const auto& port : out_.nodes_[i].inputs)
      for (const Input& in : port) {
        if (const auto from = producer(in)) edge(i, *from);
        else if (in.from == Input::From::OtherFrame)
          if (const auto it = at.find({in.place, out_.nodes_[i].context}); it != at.end()) edge(i, it->second);
      }
  for (const auto& [reader, read] : more_) edge(reader, read);
  std::vector<std::uint32_t> ready;
  std::uint32_t vertices = 0, done = 0;
  for (std::uint32_t i = 0; i < count; ++i)
    if (vertex(i) == i && (++vertices, !reads[i])) ready.push_back(i);
  while (!ready.empty()) {
    const std::uint32_t v = ready.back();
    ready.pop_back(), ++done;
    for (const std::uint32_t r : readers[v])
      if (!--reads[r]) ready.push_back(r);
  }
  return done != vertices;
}

std::optional<Graph> Splice::done() {
  if (!sure_ || cycle()) return std::nullopt;
  const auto is_read = [&](const std::string& place, std::uint32_t context) {
    return !place.empty() && std::ranges::any_of(read_, [&](const auto& r) { return r.first == place && r.second == context; });
  };
  if (!read_.empty()) {
    for (Node& n : out_.nodes_) n.place_read = is_read(n.place, n.context);
    for (const auto& [at, of] : also_) out_.nodes_[at].place_read |= is_read(of.first, of.second);
  }
  out_.order_key_ = order_of(out_.nodes_, out_.roots_, out_.picture_);
  out_.alias_.resize(out_.nodes_.size());
  for (std::uint32_t i = 0; i < out_.alias_.size(); ++i) out_.alias_[i] = i;
  return std::move(out_);
}

}  // namespace palladion::graph
