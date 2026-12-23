#include "layout_state.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "palladion/eval/expr_program.h"
#include "palladion/eval/reads.h"

namespace palladion::daemon::jobs::layout {

namespace S = palladion::schema;
namespace lp = layout_poses;

namespace {

ir::Diagnostic& areas_invalid(ir::Diagnostics& d, const S::ScenePackage& pkg, std::uint32_t node,
                              const std::string& message) {
  ir::Diagnostic& x = at_node(d, pkg, node, message);
  x.code = &ir::code("LAYOUT_AREAS_INVALID");
  return x;
}

}  // namespace

std::optional<Index> make_index(const S::ScenePackage& pkg, bool* avoids) {
  Index index;
  if (avoids) *avoids = false;
  const auto* nodes = pkg.composition() ? pkg.composition()->nodes() : nullptr;
  if (!nodes) return std::nullopt;
  const std::uint32_t count = nodes->size();
  index.nodes = nodes;

  std::vector<int>& container_of = index.container_of;
  container_of.assign(count, -1);
  std::vector<std::uint32_t>& container_nodes = index.container_nodes;
  bool any_avoid = false;
  for (std::uint32_t i = 0; i < count; ++i) {
    const S::Node& n = *nodes->Get(i);
    any_avoid = any_avoid || n.avoid();
    if (n.kind_as_FlexContainer() || n.kind_as_GridContainer()) {
      container_of[i] = int(container_nodes.size());
      container_nodes.push_back(i);
    }
  }
  if (avoids) *avoids = any_avoid;
  if (container_nodes.empty()) return std::nullopt;
  const auto parent_of = [&](std::uint32_t i) { return nodes->Get(i)->parent(); };
  std::vector<std::vector<std::uint32_t>>& children = index.children;
  children.resize(count);
  std::vector<int>& item_of = index.item_of;
  item_of.assign(count, -1);
  std::vector<std::uint32_t>& item_nodes = index.item_nodes;
  for (std::uint32_t i = 1; i < count; ++i) {
    const int p = parent_of(i);
    if (p < 0) continue;
    children[std::uint32_t(p)].push_back(i);
    if (container_of[std::uint32_t(p)] >= 0) {
      item_of[i] = int(item_nodes.size());
      item_nodes.push_back(i);
    }
  }
  return index;
}

Poses read_poses(const S::ScenePackage& pkg) {
  Poses out;
  out.pkg = &pkg;
  std::vector<Pose>& poses = out.poses;
  std::vector<std::int64_t>& ends = out.ends;               // the poses' distinct solved ends, ascending
  std::vector<std::vector<std::uint32_t>>& by_end = out.by_end;  // the poses of each end, in the vector's order
  if (const auto* declared = pkg.composition()->layout_poses(); declared && declared->size()) {
    const auto* solved = pkg.baked() ? pkg.baked()->solved() : nullptr;
    const auto* nodes = pkg.composition()->nodes();
    for (std::uint32_t k = 0; k < declared->size(); ++k) {
      const S::LayoutPose& t = *declared->Get(k);
      // A pose with no sets on a node that is no container is a re-choice (layout_avoid.h); on a
      // container it is read as any pose, and changes nothing.
      if ((!t.sets() || t.sets()->size() == 0) &&
          !(nodes && t.node() < nodes->size() &&
            (nodes->Get(t.node())->kind_as_FlexContainer() || nodes->Get(t.node())->kind_as_GridContainer())))
        continue;
      Pose x;
      x.index = k;
      x.node = lp::pose_node(t);
      x.rate = t.rate();
      x.table = &t;
      if (solved && t.interval() < solved->size()) {  // the validator and the solve stage give one per interval
        x.start = solved->Get(t.interval())->start();
        x.end = solved->Get(t.interval())->end();
      }
      poses.push_back(x);
      ends.push_back(x.end);
    }
    std::sort(ends.begin(), ends.end());
    ends.erase(std::unique(ends.begin(), ends.end()), ends.end());
    by_end.resize(ends.size());
    for (std::uint32_t k = 0; k < poses.size(); ++k)
      by_end[std::size_t(std::lower_bound(ends.begin(), ends.end(), poses[k].end) - ends.begin())].push_back(k);
  }
  return out;
}

std::string Poses::name(std::uint32_t k) const {
  std::string s = "the layout pose Composition.layout_poses[" + std::to_string(poses[k].index) + "]";
  if (const S::Provenance* p = poses[k].table->provenance(); p && p->file())
    s += " (" + p->file()->str() + ":" + std::to_string(p->line()) + ")";
  return s;
}

ir::Diagnostic& Poses::at(ir::Diagnostics& d, std::uint32_t k, const ir::DiagnosticCode& code, std::uint32_t node,
                          std::string message) const {
  ir::Diagnostic& x = d.add(code, std::move(message));
  x.node_id = pkg->composition()->nodes()->Get(node)->id();
  if (const S::Provenance* p = poses[k].table->provenance()) {
    if (p->file()) x.file = p->file()->str();
    x.line = p->line();
  }
  return x;
}

bool refuse_ties(const S::ScenePackage& pkg, const Poses& declared, ir::Diagnostics& d) {
  const auto& ends = declared.ends;
  const auto& by_end = declared.by_end;
  const auto pose_name = [&](std::uint32_t k) { return declared.name(k); };
  const auto at_pose = [&](std::uint32_t k, const ir::DiagnosticCode& code, std::uint32_t node,
                           std::string message) -> ir::Diagnostic& {
    return declared.at(d, k, code, node, std::move(message));
  };
  bool ok = true;
  // The tie rule: at one end a member of a node is assigned by at most one pose.
  std::map<std::uint32_t, std::uint32_t> of_index;  // a pose's index here from its index in the package
  for (std::uint32_t k = 0; k < declared.poses.size(); ++k) of_index[declared.poses[k].index] = k;
  for (std::size_t j = 0; j < ends.size(); ++j) {
    std::vector<std::uint32_t> in_package;
    for (const std::uint32_t k : by_end[j]) in_package.push_back(declared.poses[k].index);
    for (lp::Tie t : lp::ties(pkg, in_package)) {
      t.first = of_index[t.first];
      t.second = of_index[t.second];
      const std::string both = pose_name(t.first) + " and " + pose_name(t.second) + " both end at frame " +
                               std::to_string(ends[j]) + " and assign the " + t.member + " of node " +
                               std::to_string(t.node);
      at_pose(t.second, ir::code("LAYOUT_POSE_CONFLICT"), t.node,
              t.equal ? both + " the same value: the change is stated twice, and with either pose left out the other "
                               "still makes it, so neither one's span could move anything: state it once, in one of "
                               "the two poses"
                      : both + " different values, so the first of the two could never be seen: keep the "
                               "assignment in one of the two poses, or end them at different times");
      ok = false;
    }
  }
  return ok;
}

bool plan_states(const S::ScenePackage& pkg, const Index& index, const Poses& declared, Said& said,
                 ir::Diagnostics& d, States& out) {
  const auto* nodes = index.nodes;
  const std::uint32_t count = index.count();
  const auto& container_of = index.container_of;
  const auto& container_nodes = index.container_nodes;
  const auto& children = index.children;
  const auto& item_of = index.item_of;
  const auto& item_nodes = index.item_nodes;
  const auto& poses = declared.poses;
  const auto& ends = declared.ends;
  const auto& by_end = declared.by_end;
  const auto pose_name = [&](std::uint32_t k) { return declared.name(k); };
  const auto once = [&](std::uint32_t node, std::string what) { return said.once(node, std::move(what)); };
  bool ok = true;
  std::vector<std::uint32_t>& outputs = out.outputs;
  std::vector<std::pair<std::uint32_t, const char*>>& owner = out.owner;
  std::map<const void*, int> slot_of;
  auto input = [&](S::Value type, const void* value, std::uint32_t node, const char* member, int pose) -> Input {
    Input in;
    if (type == S::Value::Constant) {
      in.present = true;
      const auto* v = static_cast<const S::Constant*>(value)->values();
      if (v && v->size()) in.constant = v->Get(0);
    } else if (type == S::Value::ExprRef) {
      in.present = true;
      const auto* o = static_cast<const S::ExprRef*>(value)->outputs();
      if (o && o->size()) {
        const auto [at, fresh] = slot_of.try_emplace(value, int(outputs.size()));
        if (fresh) {
          outputs.push_back(o->Get(0));
          owner.emplace_back(node, member);
          out.owner_pose.push_back(pose);
        }
        in.slot = at->second;
      }
    } else if (type != S::Value::NONE) {
      if (once(node, member))
        at_node(d, pkg, node, std::string(member) + " is a length: a constant or an expression of time");
      ok = false;
    }
    return in;
  };
  std::map<const void*, std::optional<layout::Areas>> areas_of;  // a grid's areas, checked once

  // A state's members from the sources of its members (layout_poses.h).
  auto derive = [&](const lp::Sources& src, bool real) -> Layout {
    Layout L;
    L.real = real;
    const std::size_t nc = container_nodes.size(), ni = item_nodes.size();
    L.containers.resize(nc);
    L.flow.resize(nc);
    L.nested.assign(nc, false);
    L.departed.assign(nc, false);
    L.product.assign(nc, 1);
    L.member.resize(ni);
    L.width_pose.assign(ni, -1);
    L.flow_pose.assign(ni, -1);
    auto size = [&](S::Value type, const void* value, std::uint32_t node, const char* member, int pose) -> Input {
      const Input in = input(type, value, node, member, pose);
      if (in.present) L.sizes.push_back({in, node, member});
      return in;
    };
    std::vector<bool> areas_refused(nc, false);
    for (std::size_t ci = 0; ci < nc; ++ci) {
      const std::uint32_t i = container_nodes[ci];
      const auto& k = src[i].kind;
      Container& c = L.containers[ci];
      c.node = i;
      if (nodes->Get(i)->kind_as_FlexContainer()) {
        const auto F = [&](flatbuffers::voffset_t vt) -> const S::FlexContainer& { return lp::flex(k[lp::field(vt)]); };
        const auto by = [&](flatbuffers::voffset_t vt) { return k[lp::field(vt)].pose; };
        c.direction = F(S::FlexContainer::VT_DIRECTION).direction();
        c.wrap = F(S::FlexContainer::VT_WRAP).wrap();
        c.align = F(S::FlexContainer::VT_ALIGN).align();
        c.justify = F(S::FlexContainer::VT_JUSTIFY).justify();
        const S::FlexContainer &gap = F(S::FlexContainer::VT_GAP), &padding = F(S::FlexContainer::VT_PADDING),
                               &width = F(S::FlexContainer::VT_WIDTH), &height = F(S::FlexContainer::VT_HEIGHT);
        c.a = input(gap.gap_type(), gap.gap(), i, "FlexContainer.gap", by(S::FlexContainer::VT_GAP));
        c.b = input(padding.padding_type(), padding.padding(), i, "FlexContainer.padding",
                    by(S::FlexContainer::VT_PADDING));
        c.width = size(width.width_type(), width.width(), i, "FlexContainer.width", by(S::FlexContainer::VT_WIDTH));
        c.height = size(height.height_type(), height.height(), i, "FlexContainer.height",
                        by(S::FlexContainer::VT_HEIGHT));
      } else {
        const auto G = [&](flatbuffers::voffset_t vt) -> const S::GridContainer& { return lp::grid(k[lp::field(vt)]); };
        const auto by = [&](flatbuffers::voffset_t vt) { return k[lp::field(vt)].pose; };
        c.grid = true;
        c.columns = std::max<std::uint32_t>(1, G(S::GridContainer::VT_COLUMNS).columns());
        c.rows = G(S::GridContainer::VT_ROWS).rows();
        const S::GridContainer &cg = G(S::GridContainer::VT_COLUMN_GAP), &rg = G(S::GridContainer::VT_ROW_GAP),
                               &width = G(S::GridContainer::VT_WIDTH), &height = G(S::GridContainer::VT_HEIGHT),
                               &padding = G(S::GridContainer::VT_PADDING);
        c.a = input(cg.column_gap_type(), cg.column_gap(), i, "GridContainer.column_gap",
                    by(S::GridContainer::VT_COLUMN_GAP));
        c.b = input(rg.row_gap_type(), rg.row_gap(), i, "GridContainer.row_gap", by(S::GridContainer::VT_ROW_GAP));
        c.width = size(width.width_type(), width.width(), i, "GridContainer.width", by(S::GridContainer::VT_WIDTH));
        c.height = size(height.height_type(), height.height(), i, "GridContainer.height",
                        by(S::GridContainer::VT_HEIGHT));
        c.padding = size(padding.padding_type(), padding.padding(), i, "GridContainer.padding",
                         by(S::GridContainer::VT_PADDING));
        c.column_tracks = G(S::GridContainer::VT_COLUMN_TRACKS).column_tracks();
        c.row_tracks = G(S::GridContainer::VT_ROW_TRACKS).row_tracks();
        c.align = G(S::GridContainer::VT_ALIGN).align();
        c.justify_items = G(S::GridContainer::VT_JUSTIFY_ITEMS).justify_items();
        const lp::Source& as = k[lp::field(S::GridContainer::VT_AREAS)];
        if (const auto* areas = lp::grid(as).areas(); areas && areas->size()) {
          auto [at, fresh] = areas_of.try_emplace(areas);
          if (fresh) {
            std::vector<std::string> rows;
            for (const auto* row : *areas) rows.push_back(row->str());
            layout::Areas checked;
            if (const std::optional<std::string> wrong = layout::check_areas(rows, checked)) {
              const std::string by = as.pose >= 0 ? " (as " + pose_name(std::uint32_t(as.pose)) + " sets them)" : "";
              areas_invalid(d, pkg, i, "its areas" + by + " are not CSS grid-template-areas: " + *wrong);
              ok = false;
            } else {
              at->second = std::move(checked);
            }
          }
          if (at->second)
            c.areas = *at->second;
          else
            areas_refused[ci] = true;
        }
      }
    }
    // Each item's members, read only under a container.
    for (std::size_t ii = 0; ii < ni; ++ii) {
      const std::uint32_t i = item_nodes[ii];
      const auto I = [&](flatbuffers::voffset_t vt) -> const S::LayoutItem& {
        return lp::item(src[i].item[lp::field(vt)]);
      };
      Member& m = L.member[ii];
      // A path without a source is a whole picture, which has no box (package.fbs, SoftPicture).
      const S::Path2D* path = nodes->Get(i)->kind_as_Path2D();
      m.in_flow = I(S::LayoutItem::VT_IN_FLOW).in_flow() && !eval::is_definition(nodes->Get(i)->kind_type()) &&
                  eval::takes_room(nodes->Get(i)->part()) && !(path && path->source_type() == S::PathSource::NONE);
      m.order = I(S::LayoutItem::VT_ORDER).order();
      m.grow = I(S::LayoutItem::VT_GROW).grow();
      m.shrink = I(S::LayoutItem::VT_SHRINK).shrink();
      m.align_self = I(S::LayoutItem::VT_ALIGN_SELF).align_self();
      m.justify_self = I(S::LayoutItem::VT_JUSTIFY_SELF).justify_self();
      m.column = I(S::LayoutItem::VT_COLUMN).column();
      m.row = I(S::LayoutItem::VT_ROW).row();
      m.column_span = I(S::LayoutItem::VT_COLUMN_SPAN).column_span();
      m.row_span = I(S::LayoutItem::VT_ROW_SPAN).row_span();
      L.width_pose[ii] = src[i].item[lp::field(S::LayoutItem::VT_WIDTH)].pose;
      L.flow_pose[ii] = src[i].item[lp::field(S::LayoutItem::VT_IN_FLOW)].pose;
    }
    // A container's items in the flow, in the flow's order: by `order`, then node order.
    for (std::size_t ci = 0; ci < nc; ++ci) {
      const std::uint32_t c = container_nodes[ci];
      for (const std::uint32_t i : children[c])
        if (L.member[std::size_t(item_of[i])].in_flow) L.flow[ci].push_back(i);
      std::stable_sort(L.flow[ci].begin(), L.flow[ci].end(), [&](std::uint32_t x, std::uint32_t y) {
        return L.member[std::size_t(item_of[x])].order < L.member[std::size_t(item_of[y])].order;
      });
      for (const std::uint32_t i : L.flow[ci])
        if (container_of[i] >= 0) L.nested[std::size_t(container_of[i])] = true;
    }
    // An item's lengths and its area, only where a declaration reads them (an item in the flow:
    // basis in a flex container, width and height on a leaf, the area in a grid), so an unread
    // member is not swept, checked or counted in a key pose.
    for (std::size_t ci = 0; ci < nc; ++ci) {
      const Container& c = L.containers[ci];
      for (const std::uint32_t i : L.flow[ci]) {
        const auto I = [&](flatbuffers::voffset_t vt) -> const S::LayoutItem& {
          return lp::item(src[i].item[lp::field(vt)]);
        };
        const auto by = [&](flatbuffers::voffset_t vt) { return src[i].item[lp::field(vt)].pose; };
        Member& m = L.member[std::size_t(item_of[i])];
        if (!c.grid) {
          const S::LayoutItem& b = I(S::LayoutItem::VT_BASIS);
          m.basis = size(b.basis_type(), b.basis(), i, "LayoutItem.basis", by(S::LayoutItem::VT_BASIS));
        }
        if (container_of[i] < 0) {
          const S::LayoutItem &w = I(S::LayoutItem::VT_WIDTH), &h = I(S::LayoutItem::VT_HEIGHT);
          m.width = size(w.width_type(), w.width(), i, "LayoutItem.width", by(S::LayoutItem::VT_WIDTH));
          m.height = size(h.height_type(), h.height(), i, "LayoutItem.height", by(S::LayoutItem::VT_HEIGHT));
        }
        const auto* area = I(S::LayoutItem::VT_AREA).area();
        if (c.grid && area && !areas_refused[ci]) {
          if (const auto named = c.areas.named.find(area->string_view()); named != c.areas.named.end())
            m.area = named->second;
          if (!m.area) {
            if (once(i, "area " + area->str() + " " + std::to_string(c.node)))
              areas_invalid(d, pkg, i,
                            "its LayoutItem.area \"" + area->str() + "\" is not a name of its grid's areas (node " +
                                std::to_string(c.node) + "): name one of them, or place it by column and row");
            ok = false;
          }
        }
      }
    }
    return L;
  };

  // The states, in the order of time: the state before any pose, then at each end the
  // counterfactual of each pose of that end with a span, then the state that end makes real.
  std::vector<Layout>& states = out.states;
  std::vector<std::size_t>& real = out.real;
  std::vector<int>& counterfactual = out.counterfactual;
  counterfactual.assign(poses.size(), -1);
  {
    lp::Sources sources = lp::base_sources(pkg);
    states.push_back(derive(sources, true));
    real.push_back(0);
    for (std::size_t j = 0; j < ends.size(); ++j) {
      for (const std::uint32_t k : by_end[j]) {
        if (!poses[k].spanned()) continue;
        std::vector<std::pair<std::uint32_t, lp::NodeSources>> kept;  // what the others change, restored after
        for (const std::uint32_t other : by_end[j])
          if (other != k && poses[other].table->sets())
            for (const S::LayoutSet* set : *poses[other].table->sets()) {
              if (set->node() < count) kept.emplace_back(set->node(), sources[set->node()]);
              lp::apply(sources, *set, other);
            }
        counterfactual[k] = int(states.size());
        states.push_back(derive(sources, false));
        for (auto it = kept.rbegin(); it != kept.rend(); ++it) sources[it->first] = it->second;
      }
      for (const std::uint32_t k : by_end[j])
        if (poses[k].table->sets())
          for (const S::LayoutSet* set : *poses[k].table->sets()) lp::apply(sources, *set, k);
      real.push_back(states.size());
      states.push_back(derive(sources, true));
    }
  }
  std::vector<std::vector<std::uint32_t>>& touched = out.touched;
  touched.assign(poses.size(), {});
  for (std::uint32_t k = 0; k < poses.size(); ++k) {
    touched[k].push_back(poses[k].node);
    if (const auto* sets = poses[k].table->sets())
      for (const S::LayoutSet* set : *sets)
        if (set->node() < count && container_of[set->node()] >= 0) touched[k].push_back(set->node());
  }
  out.first_shown = ends.empty() || ends[0] > 0;
  return ok;
}

std::size_t States::real_at(const Poses& poses, std::int64_t f) const {
  return real[std::size_t(std::upper_bound(poses.ends.begin(), poses.ends.end(), f) - poses.ends.begin())];
}

bool place_roots(const S::ScenePackage& pkg, const Index& index, const Poses& declared, std::span<const double> scale,
                 Said& said, ir::Diagnostics& d, States& out) {
  const auto& container_of = index.container_of;
  const auto& container_nodes = index.container_nodes;
  const auto parent_of = [&](std::uint32_t i) { return index.parent_of(i); };
  const auto& ends = declared.ends;
  const auto& by_end = declared.by_end;
  const auto& counterfactual = out.counterfactual;
  const auto& real = out.real;
  std::vector<Layout>& states = out.states;
  const auto shown = [&](const Layout& L) { return out.shown(L); };
  const auto once = [&](std::uint32_t node, std::string what) { return said.once(node, std::move(what)); };
  bool ok = true;
  // Each state's trees: its roots (a container that leaves its parent's flow after it was in it
  // keeps the scale it had there), and the product of the scales from a root down to each nested
  // container (what every length of the request is multiplied by in its coordinates), which stays
  // in the typesetting interface's range for a scale: beyond it a request's lengths round to
  // nothing (or overflow) and the boxes divided back lose their offsets in the library's single
  // precision. In the order of time, so a container knows whether it was in a flow before.
  {
    const std::size_t nc = container_nodes.size();
    std::vector<bool> was_nested(nc, false);
    std::vector<double> last_product(nc, 1);
    std::vector<std::size_t> chrono{0};
    for (std::size_t j = 0; j < ends.size(); ++j) {
      for (const std::uint32_t k : by_end[j])
        if (counterfactual[k] >= 0) chrono.push_back(std::size_t(counterfactual[k]));
      chrono.push_back(real[j + 1]);
    }
    for (const std::size_t st : chrono) {
      Layout& L = states[st];
      for (std::size_t ci = 0; ci < nc; ++ci) {
        if (L.nested[ci]) continue;
        const std::uint32_t c = container_nodes[ci];
        const int p = parent_of(c);
        L.departed[ci] = p >= 0 && container_of[std::uint32_t(p)] >= 0 && was_nested[ci];
        L.roots.push_back(c);
        L.product[ci] = L.departed[ci] ? last_product[ci] : 1.0;
        if (L.departed[ci]) {
          // Sized by its last box: its own width and height are not read in this state, so neither
          // checked, compared nor sent.
          Container& dc = L.containers[ci];
          dc.width = {};
          dc.height = {};
          std::erase_if(L.sizes, [&](const Size& s) {
            return s.node == c && (std::string_view(s.member).ends_with(".width") ||
                                   std::string_view(s.member).ends_with(".height"));
          });
        }
      }
      for (const std::uint32_t root : L.roots) {
        auto walk = [&](std::uint32_t node, double k, auto& self) -> void {
          for (const std::uint32_t i : L.flow[std::size_t(container_of[node])]) {
            if (container_of[i] < 0) continue;
            const double ki = k * scale[i];
            if (!(ki >= kMinScale && ki <= kMaxScale)) {
              if (once(i, "scale product")) {
                char product[32];
                std::snprintf(product, sizeof product, "%g", ki);
                at_node(d, pkg, i,
                        std::string("the scales of this container and of the nested containers above it multiply to ") +
                            product +
                            ", outside the range the layout takes for a container's scale, 2^-16 to 2^16 (the "
                            "typesetting interface's range for a scale): scale its items instead, or place it outside "
                            "the layout");
              }
              ok = false;
              continue;
            }
            L.product[std::size_t(container_of[i])] = ki;
            self(i, ki, self);
          }
        };
        walk(root, L.product[std::size_t(container_of[root])], walk);
      }
      if (shown(L))
        for (std::size_t ci = 0; ci < nc; ++ci)
          if (L.nested[ci]) {
            was_nested[ci] = true;
            last_product[ci] = L.product[ci];
          }
    }
  }
  return ok;
}

std::uint32_t root_in(const Index& index, const Layout& L, std::uint32_t node) {
  while (index.container_of[node] >= 0 && L.nested[std::size_t(index.container_of[node])]) node = std::uint32_t(index.parent_of(node));
  return node;
}

bool bake_travels(const Poses& declared, std::uint32_t count,
                  std::span<const std::unique_ptr<S::LayoutBoxT>> boxes, const WithoutOf& without,
                  const eval::FrameGrid& grid, const std::function<const eval::Graph&()>& graph, Said& said,
                  ir::Diagnostics& d, std::vector<std::unique_ptr<S::LayoutTravelT>>& out) {
  const auto& poses = declared.poses;
  const auto pose_name = [&](std::uint32_t k) { return declared.name(k); };
  const auto at_pose = [&](std::uint32_t k, const ir::DiagnosticCode& code, std::uint32_t node,
                           std::string message) -> ir::Diagnostic& {
    return declared.at(d, k, code, node, std::move(message));
  };
  const auto once = [&](std::uint32_t node, std::string what) { return said.once(node, std::move(what)); };
  bool ok = true;
  if (std::any_of(poses.begin(), poses.end(), [](const Pose& x) { return x.spanned(); })) {
    // Each node's slots, from its boxes.
    std::vector<std::vector<lp::Slot>> slots(count);
    for (const auto& b : boxes) slots[b->node].push_back({b->frame, b->origin->x(), b->origin->y()});
    // The origin in force at a frame (the first before the first), or none; with `before`, only a
    // slot it held before that frame.
    const auto origin_at = [&](std::uint32_t node, std::int64_t frame,
                               bool before) -> std::optional<std::array<double, 2>> {
      const auto& s = slots[node];
      auto next = std::upper_bound(s.begin(), s.end(), before ? frame - 1 : frame,
                                   [](std::int64_t f, const lp::Slot& x) { return f < x.frame; });
      if (next == s.begin()) {
        if (before || s.empty()) return std::nullopt;
        return std::array<double, 2>{next->x, next->y};
      }
      return std::array<double, 2>{std::prev(next)->x, std::prev(next)->y};
    };
    // The nodes each spanned pose moves: a box at its end whose origin there differs from the one
    // its counterfactual gives (its box there, else the slot it held before the end).
    std::vector<std::vector<lp::Span>> spans(count);
    std::vector<std::size_t> moves(poses.size(), 0);
    for (std::uint32_t k = 0; k < poses.size(); ++k) {
      const Without w = without(k);
      const std::map<std::uint32_t, std::array<double, 2>>& there = w.origin;
      std::set<std::uint32_t> seen;
      for (const std::uint32_t n : w.present) {
        if (!seen.insert(n).second) continue;
        const std::optional<std::array<double, 2>> at_end = origin_at(n, poses[k].end, false);
        const auto it = there.find(n);
        const std::optional<std::array<double, 2>> without =
            it != there.end() ? std::optional<std::array<double, 2>>(it->second) : origin_at(n, poses[k].end, true);
        if (!at_end || !without || *at_end == *without) continue;
        spans[n].push_back({poses[k].start, poses[k].end, poses[k].rate, k});
        ++moves[k];
      }
    }
    // How far a span has carried a node at a frame: its rate, through the stage's one expression
    // graph, at the progress p of the frame's start over the span's.
    std::map<std::uint32_t, std::optional<eval::Program>> rates;
    const lp::Reached reached = [&](const lp::Span& s, std::int64_t at) -> double {
      const std::int64_t t0 = grid.frame_start(s.start), t1 = grid.frame_start(s.end), t = grid.frame_start(at);
      const double progress = at >= s.end ? 1.0 : double(t - t0) / double(t1 - t0);
      if (s.rate == lp::kLinear) return progress;
      auto [it, fresh] = rates.try_emplace(s.rate);
      if (fresh) {
        const std::uint32_t out[1] = {s.rate};
        if (const std::optional<std::string> read = read_reached(*declared.pkg, graph(), out)) {
          // Evaluated here with no scene to read: refused before it is.
          at_pose(s.pose, ir::code("LAYOUT_UNSUPPORTED"), poses[s.pose].node,
                  pose_name(s.pose) + ": its rate reads " + *read +
                      ", and the layout does not evaluate a read of another node yet: write its rate "
                      "without reading another node");
          ok = false;
        } else {
          std::string error;
          it->second = eval::Program::compile(graph(), out, 1, error);
          if (!it->second) {
            at_pose(s.pose, ir::code("LAYOUT_UNSUPPORTED"), poses[s.pose].node,
                    pose_name(s.pose) + ": its rate does not compile: " + error);
            ok = false;
          }
        }
      }
      if (!it->second) return progress;
      double r = 0;
      const double param[1] = {progress};
      it->second->evaluate(eval::Point{eval::FrameGrid::seconds(t), param, {}}, std::span<double>(&r, 1));
      return r;
    };
    std::vector<std::size_t> absorbed_count(poses.size(), 0);
    std::vector<std::set<std::uint32_t>> absorbed_by(poses.size());  // the poses whose spans govern its frames
    for (std::uint32_t n = 0; n < count; ++n) {
      if (spans[n].empty()) continue;
      std::vector<lp::Absorbed> absorbed;
      const std::vector<lp::Governing> gov = lp::governing(spans[n], absorbed);
      // An absorbed span's frames are governed by the stretches that meet them (one span that takes
      // over from another inside them governs there too).
      for (const lp::Absorbed& a : absorbed) {
        const lp::Span& x = spans[n][a.span];
        ++absorbed_count[x.pose];
        for (const lp::Governing& g : gov)
          if (g.start < x.end && g.until > x.start) absorbed_by[x.pose].insert(spans[n][g.span].pose);
      }
      for (const lp::Travel& x : lp::travels(slots[n], spans[n], gov, reached)) {
        // A take-over's point is where the span cut short had carried the node, from its rate.
        if (x.carried >= 0 && !(std::isfinite(x.from[0]) && std::isfinite(x.from[1]))) {
          const std::uint32_t k = spans[n][std::size_t(x.carried)].pose;
          if (once(poses[k].node, "take-over " + std::to_string(k) + " " + std::to_string(x.start)))
            at_pose(k, ir::code("LAYOUT_UNSUPPORTED"), n,
                    pose_name(k) + ": its rate is not a finite number at frame " + std::to_string(x.start) +
                        ", where another span takes over the nodes it moves, so the point it has carried them to "
                        "there is not a point: give it a rate that is finite over its span");
          ok = false;
          continue;
        }
        auto row = std::make_unique<S::LayoutTravelT>();
        row->node = n;
        row->start = x.start;
        row->end = x.end;
        row->until = x.until;
        row->from = std::make_unique<S::Vec2>(x.from[0], x.from[1]);
        row->to = std::make_unique<S::Vec2>(x.to[0], x.to[1]);
        row->rate = x.rate;
        out.push_back(std::move(row));
      }
    }
    if (!ok) return false;
    // A span that moves no node, or that governs none of the nodes its pose moves, shows nothing of
    // its own.
    const auto span_of = [&](std::uint32_t k) {
      return "frames " + std::to_string(poses[k].start) + " to " + std::to_string(poses[k].end);
    };
    for (std::uint32_t k = 0; k < poses.size(); ++k) {
      if (!poses[k].spanned()) continue;
      if (moves[k] == 0) {
        at_pose(k, ir::code("LAYOUT_SPAN_MOVES_NOTHING"), poses[k].node,
                pose_name(k) + ": it declares a span, " + span_of(k) +
                    ", and moves no node: with it left out of frame " + std::to_string(poses[k].end) +
                    " (every other pose that ends there applied) every node sits where it sits with it, so "
                    "nothing travels over the span and what changes there steps at its end. Give it no span, or "
                    "check which pose of that end makes the change");
      } else if (absorbed_count[k] == moves[k]) {
        // "of A, frames a to b", "of A, ..., and of B, ...", "of A, ..., of B, ..., and of C, ...".
        const std::vector<std::uint32_t> governs(absorbed_by[k].begin(), absorbed_by[k].end());
        const bool one = governs.size() == 1;
        std::string by;
        for (std::size_t m = 0; m < governs.size(); ++m)
          by += std::string(m == 0 ? "of " : m + 1 == governs.size() ? ", and of " : ", of ") + pose_name(governs[m]) +
                ", " + span_of(governs[m]);
        at_pose(k, ir::code("LAYOUT_SPAN_ABSORBED"), poses[k].node,
                pose_name(k) + ": its span, " + span_of(k) + ", governs none of the nodes this pose moves: over its "
                    "frames they are governed by the span" + (one ? " " : "s ") + by +
                    " (at a frame inside several spans the one that ends last governs, then the one that starts "
                    "first, then the first declared), and travel over " + (one ? "it" : "them") +
                    " to slots that include this pose, so this span shows nothing of its own. End it after " +
                    (one ? "the other one" : "the others") + ", or give it no span");
      }
    }
  }
  return ok;
}

}  // namespace palladion::daemon::jobs::layout
