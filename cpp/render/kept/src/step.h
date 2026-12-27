// What the nodes of kept light share: the frame's data, the uses and the addresses of a pass, and the tables by which a kernel finds places
// in the keys (there.slang).
#pragma once
#include <algorithm>
#include <array>
#include <cstring>
#include <iterator>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "palladion/graph/graph.h"
#include "palladion/graph/today.h"
#include "palladion/render/kept/there.h"
#include "palladion/render/regions/context.h"
#include "palladion/render/rows/rows.h"
#include "palladion/render/view3d/copies.h"
#include "palladion/render/view3d/surfaces.h"

namespace palladion::render::kept::step {

using namespace graph;
using U = std::uint32_t;
using A = std::uint64_t;
using enum gpu::Access;
inline constexpr U cs = gpu::kStageCompute, cp = gpu::kStageCopy;

inline const view3d::FrameData& view_of(const void* frame) {
  const auto* view = regions::FrameContext::from(frame).producers.view.get();
  if (!view) throw std::invalid_argument("light from keys: the frame context holds no view");
  return *view;
}
inline const FrameData& keys_of(const void* frame) {
  const auto* kept = regions::FrameContext::from(frame).producers.kept.get();
  if (!kept) throw std::invalid_argument("light from keys: the frame context holds no keys");
  return *kept;
}
inline U step_of(const Node& n, std::size_t param) { return n.params.at(param).u; }
inline view3d::SurfaceCamera camera_of(const view3d::FrameData& view, U step, U width) {
  const auto& steps = view.source->view->steps;
  return view3d::surface_camera(steps[std::min<std::size_t>(step, steps.size() - 1)], view.width, view.height, (width - view.width) / 2);
}
inline U groups(U n) { return (n + 7) / 8; }
inline A cells(U width, U height) { return A((width + 3) / 4) * ((height + 3) / 4) * 16; }  // there.slang, pixelIn: pixels, a cell's whole
inline UseTemplate own(U slot, gpu::Access access, U stages = cs) { return {SlotRef::own(slot), access, stages}; }
inline UseTemplate in(U port, std::int32_t element, U component, gpu::Access access = Read) { return {SlotRef::input(port, element, component), access, cs}; }
inline UseTemplate out(U component, gpu::Access access) { return {SlotRef::output(Port::Main, component), access, cs}; }
inline PassTemplate pass(std::string name, std::vector<UseTemplate> uses, gpu::PassKind kind = gpu::PassKind::Compute) {
  PassTemplate p;
  p.name = std::move(name), p.kind = kind, p.uses = std::move(uses);
  return p;
}
inline SlotTemplate stream(const char* name) { return {name, gpu::SlotKind::Bytes, gpu::Memory::Stream}; }
/// The bytes of the slot that a pass uses, by what it names it as.
inline A bytes_of(const RecordContext& c, const SlotRef& at) {
  const auto it = std::ranges::find(c.tmpl.uses, at, &UseTemplate::slot);
  if (it == c.tmpl.uses.end()) return 0;
  const auto& uses = c.uses[std::size_t(it - c.tmpl.uses.begin())];
  return uses.empty() ? 0 : c.graph.slots[c.graph.uses[c.graph.passes[c.pass].firstUse + uses[0]].slot].bytes;
}
struct Recorder {  // a pass, open: what its kernel reads, by name
  RecordContext& c;
  gpu::PassEncoder* e;
  explicit Recorder(RecordContext& of) : c(of), e(of.open()) {}
  ~Recorder() { if (e) e->end(); }
  const std::vector<U>* uses(const SlotRef& at) const {
    const auto it = std::ranges::find(c.tmpl.uses, at, &UseTemplate::slot);
    return it == c.tmpl.uses.end() ? nullptr : &c.uses[std::size_t(it - c.tmpl.uses.begin())];
  }
  A address(const SlotRef& at) const {
    const auto* u = uses(at);
    return u && !u->empty() ? e->address(u->front()) : 0;
  }
  A handle(const SlotRef& at) const {
    const auto* u = uses(at);
    return u && !u->empty() ? e->handle(u->front()) : 0;
  }
};

/// The ports of a node that finds places: engine.copies, the rows of those that stand elsewhere, and the corners of what has other
/// shapes: the picture's own products (graph::formula_surfaces), and after them those of each key in which there are some.
struct Ports { U copies, rows, made; };
inline void use_places(std::vector<UseTemplate>& uses, const NodeShape& n, const Ports& ports) {
  if (!n.inputs[ports.copies].empty()) uses.push_back({SlotRef::input(ports.copies), Read, cs});
  for (const U port : {ports.rows, ports.made})
    for (U k = 0; k < n.inputs[port].size(); ++k)
      if (n.inputs[port][k].first_same == k) uses.push_back({SlotRef::input(port, std::int32_t(k)), Read, cs});
}
// What the node's table adds to a Tables, and after it the ReshapedThere and CopiedThere. False: what they name isn't there, and the recording is refused.
inline bool put_places(const Recorder& r, const Ports& ports, U step, const FrameData& from, Tables& t, std::byte* after) {
  const std::span<const Seen> keys = from.keys;
  const Node& n = *r.c.nodes[0];
  const auto& view = view_of(r.c.frame);
  if (!n.inputs[ports.copies].empty()) t.copies = r.address(SlotRef::input(ports.copies)), t.places = view3d::Copies::of_frame(r.c.frame, view).seen_at(step, {});
  const auto places = from.places(*view.source, step);
  const std::vector<Elsewhere>& there = places->elsewhere;
  if (there.empty()) return true;
  const auto product = [&](U port, std::size_t element) {  // one that stands twice in the list is used where it first does
    const auto& list = n.inputs[port];
    std::size_t same = 0;
    while (list[same].node != list.at(element).node) ++same;
    return r.address(SlotRef::input(port, std::int32_t(same)));
  };
  const auto works = works_there(there);
  std::array<std::size_t, kMostKeys> made{};  // where a key's products begin
  std::size_t next = view.view3d.list->surface_groups;
  for (const U k : reshaped_in(there)) made.at(k) = next, next += keys[k].view->view3d.list->surface_groups;
  for (const Elsewhere& of : there) {
    if (of.rows) {
      CopiedThere to = of.copied;
      const rows::Layout l = rows::layout_of(*of.rows);
      const A rows = product(ports.rows, std::size_t(std::ranges::find(works, of.rows->hash, [](const auto& w) { return w->hash; }) - works.begin()));
      to.which = rows + 4 * l.which, to.matrices = rows + 4 * l.matrices;
      std::memcpy(after, &to, sizeof to);
    } else {
      ReshapedThere to = of.reshaped;
      const auto *own = view.view3d.list->surface(of.draw), *theirs = keys[of.key].view->view3d.list->surface(of.other);
      if (own && theirs && own->indices() == theirs->indices()) {
        const U at = std::min(step, own->steps() - 1);
        const A streams = product(ports.made, own->group);
        to.now = streams + own->vertices(at), to.then = product(ports.made, made[of.key] + theirs->group) + theirs->vertices(0);
        to.corners = streams + own->triangles(at);
        if (own->is_mesh()) {
          const gpu::Pin faces = view.residents()->pin(r.c, view.residence->faces.at(own->faces));
          if (!faces.ok()) return false;
          to.corners = faces.address;
        }
        const auto& chunks = view.set->chunks;
        to.first = U(std::ranges::find(chunks, of.draw, &view3d::abi::Chunk::draw) - chunks.begin());
      }
      std::memcpy(after, &to, sizeof to);
    }
    after += sizeof(CopiedThere);
  }
  return true;
}
inline A tables_bytes(const view3d::FrameData& view, U step, const FrameData& keys) { return sizeof(Tables) + keys.places(*view.source, step)->elsewhere.size() * sizeof(CopiedThere); }

struct Reads { std::vector<Input> rows, made; };
inline Reads reads_of(GraphBuilder& b, const scene::FrameDescription& d, U step, const FrameData& from) {
  Reads out;
  const auto places = from.places(d, step);
  const std::vector<Elsewhere>& there = places->elsewhere;
  const graph::Sized of_no_picture(b);  // as every reader of a table or of corners has it: those of the instant that they are of
  for (const auto& w : works_there(there)) out.rows.push_back(Input::of(b.add(rows::kKind, {Value::of(w->hash)})));
  if (const auto reshaped = reshaped_in(there); !reshaped.empty()) {
    out.made = graph::formula_surfaces(b, *d.scene3);
    for (const U k : reshaped) std::ranges::copy(graph::formula_surfaces(b, *from.keys[k].seen->scene3), std::back_inserter(out.made));
  }
  return out;
}
inline std::vector<Input> list(const std::optional<NodeRef>& n) { return n ? std::vector{Input::of(*n)} : std::vector<Input>{}; }

}  // namespace palladion::render::kept::step
