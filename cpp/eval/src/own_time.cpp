#include "own_time.h"

#include <algorithm>
#include <cmath>
#include <functional>
#include <limits>
#include <optional>
#include <queue>
#include <string>
#include <utility>

#include "lease.h"
#include "palladion/eval/expr_program.h"
#include "palladion/eval/properties.h"
#include "palladion/eval/reads.h"
#include "palladion/ir/named.h"

namespace palladion::eval {

namespace {

using P = S::PropertyId;

/// The farthest a time of its own may be from the scene's start: 73 days, within which seconds are exact to the Flick.
constexpr double kFar = double(std::int64_t(1) << 52) / double(kFlicksPerSecond);

/// The nearest Flick to `seconds`, or nothing where that is no time.
std::optional<std::int64_t> flick(double seconds) {
  if (!(std::fabs(seconds) <= kFar)) return std::nullopt;
  return std::int64_t(std::nearbyint(seconds * double(kFlicksPerSecond)));
}

/// The properties a node's points follow, its curves' stretch not among them (reads.cpp each_source).
constexpr P kPointProps[] = {P::TrimStart, P::TrimEnd, P::DashOffset, P::Geometry, P::Choice};
constexpr P kChoice[] = {P::Choice};  // which places a Glyph

/// Whether none of `ids` of node `i` can differ from one time to another.
bool still(const SceneEvaluator::Impl& e, std::uint32_t i, std::span<const P> ids) {
  const NodePrep& p = e.nodes[i];
  return std::none_of(ids.begin(), ids.end(), [&](P id) {
    const std::int32_t t = p.track[std::size_t(id)];
    return p.base[std::size_t(id)].time || (t >= 0 && !e.tracks[std::size_t(t)].clips.empty());
  });
}
bool placed_still(const SceneEvaluator::Impl& e, std::uint32_t i) {
  return e.nodes[i].layout.size() <= 1 && e.nodes[i].travels.empty() && still(e, i, kTransformProps) && still(e, i, kChoice);
}
bool points_still(const SceneEvaluator::Impl& e, std::uint32_t i) {
  const NodePrep& p = e.nodes[i];
  return !p.source_timed() && !(p.surface && p.surface_time) && !p.trail && still(e, i, kPointProps);
}

/// Calls `take(node)` for each node that the value of read `read` is made of and that can differ from one time to another.
template <class F>
void each_moving(const SceneEvaluator::Impl& e, std::uint32_t read, F&& take) {
  const SceneEvaluator::Impl::ReadEntry& r = e.read_entries[read];
  const auto up_from = [&](std::int32_t m, std::uint32_t frame) {
    for (; m >= 0 && std::uint32_t(m) != frame; m = e.nodes[std::size_t(m)].parent)
      if (!placed_still(e, std::uint32_t(m))) take(std::uint32_t(m));
  };
  switch (r.channel) {
    case S::ReadChannel::Property: {
      const P id[] = {r.property};
      if (!still(e, r.node, id)) take(r.node);
      return;
    }
    case S::ReadChannel::World: up_from(std::int32_t(r.node), r.frame); return;
    case S::ReadChannel::RigNumber:
      if (e.nodes[r.node].rig->timed) take(r.node);
      return;
    case S::ReadChannel::Seen:
    case S::ReadChannel::PlaceIn: {
      // How a layer is laid out is the same at all times (captures.h): what differs is what places the eye or the two nodes,
      // and the values, of the steps that the read waits for.
      const S::Composition& comp = *e.pkg->composition();
      if (r.channel == S::ReadChannel::Seen) {
        if (e.camera >= 0) up_from(e.camera, kWorldFrame);
        if (e.view_group != kWorldFrame) up_from(std::int32_t(e.view_group), kWorldFrame);
      } else {
        for (const std::uint32_t n : {r.node, r.frame}) up_from(std::int32_t(n), layout_space(comp, n));
      }
      const ReadGraph& steps = e.clip_graph->steps();
      for (const std::uint32_t q : steps.read_steps[read]) {
        const EvalStep& step = steps.order[q];
        const P id[] = {step.property};
        if (step.kind == EvalStep::Kind::Property && !still(e, step.node, id)) take(step.node);
      }
      return;
    }
    default: {
      bool curve = false;
      std::vector<std::uint32_t> sub{r.node};
      for (std::size_t k = 0; k < sub.size(); ++k) {
        const std::uint32_t m = sub[k];
        curve = curve || e.nodes[m].samples_curve();
        if (!points_still(e, m) || (m != r.frame && !placed_still(e, m))) take(m);
        sub.insert(sub.end(), e.content[m].begin(), e.content[m].end());
      }
      if (r.node != r.frame) up_from(e.nodes[r.node].parent, r.frame);
      // A curve is sampled for the size that it is seen at (scene.cpp run_geometry), whatever the read's frame.
      if (curve && r.frame != kWorldFrame) up_from(std::int32_t(r.frame), kWorldFrame);
    }
  }
}

/// The same of what `use`, a paint of node `user`, takes from elsewhere.
template <class F>
void each_moving(const SceneEvaluator::Impl& e, std::uint32_t user, const PaintPrep& use, F&& take) {
  each_taken(
      e.nodes, user, use,
      [&](std::uint32_t node, std::span<const P> ids) {
        if (!still(e, node, ids)) take(node);
      },
      [&](std::uint32_t node) {
        if (!points_still(e, node)) take(node);
      },
      [&](std::uint32_t node) {
        if (!placed_still(e, node)) take(node);
      });
}
/// And of what the edge of path `node` does.
template <class F>
void each_moving_edge(const SceneEvaluator::Impl& e, std::uint32_t node, F&& take) {
  each_edge_taken(
      e.nodes[node],
      [&](std::uint32_t of, std::span<const P> ids) {
        if (!still(e, of, ids)) take(of);
      },
      [&](std::uint32_t net) {
        if (!points_still(e, net)) take(net);
      });
}

}  // namespace

bool same_at_all_times(const SceneEvaluator::Impl& e, std::uint32_t source, std::int32_t above) {
  std::vector<P> all;
  for (const PropertyInfo& info : properties()) all.push_back(info.id);
  const auto drawn = [&](std::uint32_t m) { return still(e, m, all) && points_still(e, m) && placed_still(e, m); };
  std::vector<std::uint32_t> below{source};
  for (std::size_t k = 0; k < below.size(); ++k) {
    const NodePrep& p = e.nodes[below[k]];
    if (!drawn(below[k])) return false;
    bool paints = true;
    p.each_paint([&](const PaintPrep& use) {
      paints = paints && !use.soft;
      each_moving(e, below[k], use, [&](std::uint32_t) { paints = false; });
    });
    if (p.edge) each_moving_edge(e, below[k], [&](std::uint32_t) { paints = false; });
    if (!paints) return false;
    below.insert(below.end(), p.children.begin(), p.children.end());
  }
  for (std::int32_t m = e.nodes[source].parent; m >= 0 && m != above; m = e.nodes[std::size_t(m)].parent)
    if (!drawn(std::uint32_t(m))) return false;
  return true;
}

TimeDomains TimeDomains::of_composition(const S::Composition& comp) {
  TimeDomains out;
  const auto* nodes = comp.nodes();
  const std::uint32_t count = nodes ? nodes->size() : 0;
  const auto opens = [&](std::uint32_t i) { return nodes->Get(i)->shown_frame() || nodes->Get(i)->own_time() || nodes->Get(i)->at_opening(); };
  std::uint32_t first = 0;
  while (first < count && !opens(first)) ++first;
  if (first == count) return out;
  out.node.push_back(-1), out.parent.push_back(0);
  out.of.assign(count, 0);
  for (std::uint32_t i = 0; i < count; ++i) {
    const std::int32_t up = nodes->Get(i)->parent();
    if (up >= 0 && std::uint32_t(up) < i) out.of[i] = out.of[std::size_t(up)];
    if (!opens(i)) continue;
    out.parent.push_back(out.of[i]);
    out.of[i] = std::uint32_t(out.node.size());
    out.node.push_back(std::int32_t(i));
  }
  return out;
}

void TimeDomains::add_times(const S::Composition& comp, std::uint32_t i, std::vector<std::uint32_t>& outputs) const {
  for (std::uint32_t d = empty() ? 0 : of[i]; d != 0; d = parent[d]) {
    const S::Node& n = *comp.nodes()->Get(std::uint32_t(node[d]));
    for (const S::ExprRef* e : {n.shown_frame(), n.own_time()})
      if (e && e->outputs()) outputs.insert(outputs.end(), e->outputs()->begin(), e->outputs()->end());
  }
}

// ------------------------------------------------------------------ preparation

bool SceneEvaluator::Impl::prepare_domains(
    const std::function<std::shared_ptr<const Program>(std::uint32_t, std::uint32_t, std::uint32_t)>& compile) {
  const S::Composition& comp = *pkg->composition();
  const TimeDomains made = TimeDomains::of_composition(comp);
  if (made.empty()) return true;
  domain_of = made.of;
  domains.resize(made.node.size());
  for (std::uint32_t d = 1; d < domains.size(); ++d) {
    TimeDomain& to = domains[d];
    to.node = made.node[d];
    to.parent = made.parent[d];
    const S::Node& n = *comp.nodes()->Get(std::uint32_t(to.node));
    const auto take = [&](const S::ExprRef* from, std::uint32_t params, std::shared_ptr<const Program>& program,
                          std::vector<std::uint32_t>& reads) {
      if (!from) return true;
      const std::uint32_t output[1] = {from->outputs()->Get(0)};  // one (check_own_times)
      program = compile(output[0], params, std::uint32_t(to.node));
      reads = reads_of(graph, output);
      return program != nullptr;
    };
    if (!take(n.shown_frame(), 1, to.shown, to.shown_reads) || !take(n.own_time(), 0, to.own, to.own_reads)) return false;
    if (to.parent != 0) to.chain = domains[to.parent].chain, to.held = domains[to.parent].held;
    to.chain.push_back(d);
    if (to.shown) to.held = std::int32_t(to.chain.size()) - 1;
    to.at_opening = n.at_opening();
    to.under_opening = to.at_opening || domains[to.parent].under_opening;
    by_openings = by_openings || to.at_opening;
    to.by_reads = to.held >= 0 && !domains[to.chain[std::size_t(to.held)]].shown_reads.empty();
    for (const std::uint32_t x : to.chain) to.by_reads = to.by_reads || !domains[x].own_reads.empty();
  }
  // What is seen from where. Two scenes, domain b's and that of one around it, c, both at b's time, differ in the nodes of
  // the domains between them alone, and of what is in those; and any scene in which b stands at that time holds what is
  // b's own, but that a domain further in, as which the scene is seen, stands in it at the scene's time (further_in).
  const auto held_between = [&](std::uint32_t from, std::uint32_t d) {  // a shown_frame below `from`, down to d
    for (; d != from; d = domains[d].parent)
      if (domains[d].shown) return true;
    return false;
  };
  const auto seen = [&](std::uint32_t b, auto&& each) {
    std::uint32_t c = 0;
    bool here = true;
    each([&](std::uint32_t node) {
      const std::uint32_t d = domain_of[node];
      here = here && made.holds(b, d) && !held_between(b, d);
      std::uint32_t common = b;  // the innermost domain that holds both: the scene of one further out differs in the node
      while (!made.holds(common, d)) common = domains[common].parent;
      c = std::max(c, common);  // both hold b, and of those a later one is further in
    });
    return here ? kHere : c;
  };
  std::vector<char> holds_one(domains.size(), 0);  // whether a domain is further in
  for (std::uint32_t d = 1; d < domains.size(); ++d) holds_one[domains[d].parent] = 1;
  const auto further_in = [&](std::uint32_t b, auto&& each) {
    bool out = false;
    if (holds_one[b]) each([&](std::uint32_t node) { out = out || (domain_of[node] != b && made.holds(b, domain_of[node])); });
    return out;
  };
  for (const EvalStep& step : order) {
    const std::uint32_t b = domain_of[step.node];
    for (const std::uint32_t r : step.reads) {
      if (further_in(b, [&](auto&& take) { each_moving(*this, r, take); })) {
        if (domains[b].further_in.empty()) domains[b].further_in.assign(read_entries.size(), 0);
        domains[b].further_in[r] = 1;
      }
      if (b == 0) continue;
      const std::uint32_t c = seen(b, [&](auto&& take) { each_moving(*this, r, take); });
      if (c == kHere) continue;
      if (domains[b].seen_from.empty()) domains[b].seen_from.assign(read_entries.size(), kHere);
      domains[b].seen_from[r] = c;
    }
  }
  std::vector<char> taken(read_entries.size());
  for (std::uint32_t d = 0; d < domains.size(); ++d) {
    if (domains[d].seen_from.empty() && domains[d].further_in.empty()) continue;
    std::fill(taken.begin(), taken.end(), char(0));
    for (const EvalStep& step : order)
      if (domain_of[step.node] == d)
        for (const std::uint32_t r : step.reads) taken[r] = 1;
    for (std::uint32_t r = 0; r < taken.size(); ++r)
      if (taken[r]) domains[d].takes.push_back(r);
  }
  for (std::uint32_t i = 0; i < nodes.size(); ++i) {
    NodePrep& p = nodes[i];
    const std::uint32_t b = domain_of[i];
    std::vector<std::pair<std::shared_ptr<const PaintPrep>, std::shared_ptr<const PaintPrep>>> made_of;
    const auto set = [&](std::shared_ptr<const PaintPrep>& use) {
      if (!use) return;
      // One that an alternate shares with its path stays one (NodePrep::repaints).
      const auto known = std::find_if(made_of.begin(), made_of.end(), [&](const auto& x) { return x.first == use; });
      if (known != made_of.end()) {
        use = known->second;
        return;
      }
      const auto each = [&](auto&& take) { each_moving(*this, i, *use, take); };
      const std::uint32_t c = b == 0 ? kHere : seen(b, each);
      const bool in = further_in(b, each);
      auto own = use;
      if (c != kHere || in) {
        auto other = std::make_shared<PaintPrep>(*use);
        other->seen_from = c;
        other->further_in = in;
        if (use->base) {  // one with the light that lies on it
          auto under = std::make_shared<PaintPrep>(*use->base);
          under->seen_from = c, under->further_in = in;
          other->base = std::move(under);
        }
        for (PaintPrep::CasterPrep& caster : other->casters)
          if (caster.picture) {
            auto by = std::make_shared<PaintPrep>(*caster.picture);
            by->seen_from = c, by->further_in = in;
            caster.picture = std::move(by);
          }
        own = std::move(other);
      }
      made_of.emplace_back(use, own);
      use = std::move(own);
    };
    set(p.fill_paint);
    set(p.stroke_paint);
    for (SourcePrep& a : p.alternates) set(a.fill_paint), set(a.stroke_paint);
    for (NodePrep::MapPrep& m : p.maps) set(m.paint);
    if (p.edge) {
      const auto each = [&](auto&& take) { each_moving_edge(*this, i, take); };
      const std::uint32_t c = b == 0 ? kHere : seen(b, each);
      if (const bool in = further_in(b, each); c != kHere || in) {
        auto other = std::make_shared<EdgePrep>(*p.edge);
        other->seen_from = c, other->further_in = in;
        p.edge = std::move(other);
      }
    }
    const auto stood = [&](auto& of) {  // where the tables of its rows stand
      if (!of || of->tables.empty()) return;
      const auto each = [&](auto&& take) {
        for (const std::uint32_t t : of->tables)
          if (!still(*this, t, kStandsProps)) take(t);
      };
      const std::uint32_t c = b == 0 ? kHere : seen(b, each);
      const bool in = further_in(b, each);
      if (c == kHere && !in) return;
      auto other = std::make_shared<std::remove_cvref_t<decltype(*of)>>(*of);
      other->seen_from = c, other->further_in = in;
      of = std::move(other);
    };
    stood(p.copies), stood(p.space_lines), stood(p.density.cloud), stood(p.row_numbers);
    if (!p.shader_values.empty()) {
      const auto each = [&](auto&& take) {
        for (const std::uint32_t v : p.shader_values)
          if (!still(*this, v, kShaderProps)) take(v);
      };
      p.shader_from = b == 0 ? kHere : seen(b, each);
      p.shader_further_in = further_in(b, each);
    }
  }
  // What a node's Gradient step waits for and has at its own time alone, in a view (node_paints): the step does not follow
  // it, and a frame need not run it. All that its other paints take and its own geometry is followed as ever.
  for (std::uint32_t i = 0; i < nodes.size(); ++i) {
    NodePrep& p = nodes[i];
    if (!p.takes_outside()) continue;
    const bool soft = p.any_paint([](const PaintPrep& use) { return use.soft; });
    const auto step = [&](std::uint32_t node, EvalStep::Kind kind, P id = {}) {
      return order_of[clip_graph->steps().position[step_index(node, kind, id)]];
    };
    std::vector<std::int32_t> apart, followed{step(i, EvalStep::Kind::Geometry)};
    p.each_paint([&](const PaintPrep& use) {
      std::vector<std::int32_t>& to = use.seen_from != kHere ? apart : followed;
      const auto values = [&](std::uint32_t node, std::span<const P> ids) {
        for (const P id : ids) to.push_back(step(node, EvalStep::Kind::Property, id));
      };
      each_taken(
          nodes, i, use, values, [&](std::uint32_t node) { to.push_back(step(node, EvalStep::Kind::Geometry)); },
          [&](std::uint32_t node) {
            if (soft && &to == &apart) return;  // it may be what places a blurred picture too, which is drawn as it stands
            values(node, kTransformProps), values(node, kChoice);
          });
    });
    if (p.edge) {
      std::vector<std::int32_t>& to = p.edge->seen_from != kHere ? apart : followed;
      each_edge_taken(
          p,
          [&](std::uint32_t node, std::span<const P> ids) {
            for (const P id : ids) to.push_back(step(node, EvalStep::Kind::Property, id));
          },
          [&](std::uint32_t node) { to.push_back(step(node, EvalStep::Kind::Geometry)); });
    }
    for (const std::uint32_t v : p.shader_values)
      (p.shader_from != kHere ? apart : followed).push_back(step(v, EvalStep::Kind::Property, given_by(nodes[v].kind)));
    if (p.row_numbers)
      for (const std::uint32_t t : p.row_numbers->tables)
        (p.row_numbers->seen_from != kHere ? apart : followed).push_back(step(t, EvalStep::Kind::Property, P::SampleTime));
    for (const std::int32_t s : apart)
      if (s >= 0 && std::find(followed.begin(), followed.end(), s) == followed.end()) p.apart.push_back(std::uint32_t(s));
    std::sort(p.apart.begin(), p.apart.end());
    p.apart.erase(std::unique(p.apart.begin(), p.apart.end()), p.apart.end());
    const std::int32_t s = step(i, EvalStep::Kind::Gradient);
    if (picture_waits_at.empty() || s < 0 || picture_waits_at[std::size_t(s)] < 0) continue;
    PictureWaits& w = picture_waits[std::size_t(picture_waits_at[std::size_t(s)])];
    std::erase_if(w.steps, [&](std::uint32_t q) { return p.takes_apart(q); });
    // Which of them a layout pose or a travel places is told by their Translation, of a step or not.
    std::erase_if(w.placed, [&](std::uint32_t m) {
      const auto takes = [&](const PaintPrep& use, bool outside) {
        bool out = false;
        if ((use.seen_from != kHere) == outside)
          each_taken(nodes, i, use, [](std::uint32_t, std::span<const P>) {}, [](std::uint32_t) {}, [&](std::uint32_t node) { out = out || node == m; });
        return out;
      };
      return !soft && p.any_paint([&](const PaintPrep& use) { return takes(use, true); }) &&
             !p.any_paint([&](const PaintPrep& use) { return takes(use, false); });
    });
  }
  // What a step sees outside its domain changes with the domain's time, and where it follows something that goes by the
  // film's frame, from one frame to the next too, though the domain stood at the same time in both.
  if (!by_openings || clip_graph->steps().waits.empty()) return true;
  const ReadGraph& graph = clip_graph->steps();
  std::vector<char> opened(graph.order.size(), 0), timed(domains.size(), 0);  // by position, and by domain what says its time
  std::vector<std::uint32_t> at(order.size(), 0);
  for (std::size_t q = 0; q < opened.size(); ++q)
    if (order_of[q] >= 0) at[std::size_t(order_of[q])] = std::uint32_t(q);
  const auto one_of = [&](std::span<const std::uint32_t> steps) { return std::ranges::any_of(steps, [&](std::uint32_t q) { return opened[q] != 0; }); };
  // A step waits for earlier ones alone; what says its domain's time may stand after it.
  for (bool more = true; std::exchange(more, false);) {
    for (std::uint32_t d = 1; d < domains.size(); ++d)
      for (const auto* reads : {&domains[d].shown_reads, &domains[d].own_reads})
        for (const std::uint32_t r : *reads) timed[d] = timed[d] || one_of(graph.read_steps[r]);
    for (std::uint32_t d = 1; d < domains.size(); ++d) timed[d] = timed[d] || timed[domains[d].parent];
    for (std::size_t q = 0; q < opened.size(); ++q) {
      const std::uint32_t d = domain_of[graph.order[q].node];
      if (!opened[q] && (domains[d].under_opening || timed[d] || one_of(graph.waits[q]))) opened[q] = 1, more = true;
    }
  }
  opened_outside.assign(order.size(), Opened::None);
  for (std::size_t s = 0; s < order.size(); ++s) {
    const EvalStep& step = order[s];
    const std::uint32_t d = domain_of[step.node];
    bool some = step.kind == EvalStep::Kind::Gradient &&
                std::ranges::any_of(nodes[step.node].apart, [&](std::uint32_t q) { return opened[at[q]] != 0; });
    bool all = step.kind != EvalStep::Kind::Gradient && step.kind != EvalStep::Kind::Geometry;  // these see more than reads
    for (const std::uint32_t r : step.reads) {
      if (!seen_outside(d, r)) continue;
      const std::vector<std::uint32_t>& of = graph.read_steps[r];
      some = some || one_of(of);
      // A value alone: where a node is follows what it stands in too.
      all = all && read_entries[r].channel == S::ReadChannel::Property && std::ranges::all_of(of, [&](std::uint32_t q) { return domains[domain_of[graph.order[q].node]].under_opening; });
    }
    if (some) opened_outside[s] = all ? Opened::All : Opened::Some;
  }
  return true;
}

// ------------------------------------------------------------------ where the domains stand

void SceneEvaluator::Impl::stand_at(EvaluatedScene& scene, std::int64_t t, const Activation& activation,
                                    std::uint32_t d) const {
  scene.time = t;
  if (domains.empty()) return;
  scene.domain = d;
  if (scene.domains.size() != domains.size()) {
    scene.domains.assign(domains.size(), {});
    for (std::size_t k = 1; k < domains.size(); ++k)
      if (!domains[k].seen_from.empty()) scene.domains[k].reads.assign(read_entries.size(), 0.0);
  }
  if (d != 0)  // what those around it read of it, or of others in them, is not what it sees
    for (std::uint32_t k = d; k != 0;)
      if (k = domains[k].parent; !domains[k].further_in.empty() && scene.domains[k].reads.empty())
        scene.domains[k].reads.assign(read_entries.size(), 0.0);
  for (std::size_t k = 0; k < domains.size(); ++k) {
    DomainState& s = scene.domains[k];
    s.made = false;
    if (s.has_read.size() != s.reads.size()) s.has_read.assign(s.reads.size(), 0);
    else if (!s.reads.empty())
      for (const std::uint32_t r : domains[k].takes) s.has_read[r] = 0;
  }
  DomainState& own = scene.domains[d];
  own.time = t;
  own.opening = !by_openings ? t : activation.opening ? *activation.opening : d == 0 ? grid.frame_start(grid.frame_at(t)) : t;
  own.before = activation.before, own.self = activation.self, own.steps = activation.steps, own.as_of = activation.as_of;
  own.made = own.known = true;
  if (scene.views && scene.views.use_count() == 1)
    scene.views->clear();
  else
    scene.views = std::make_shared<DomainViews>(*this);
}

namespace {
/// The values that the domains of `from` took, in `to`, each to be taken anew.
void same_reads(const EvaluatedScene& from, EvaluatedScene& to) {
  for (std::size_t d = 0; d < from.domains.size(); ++d) {
    to.domains[d].reads = from.domains[d].reads;
    to.domains[d].has_read.assign(from.domains[d].reads.size(), 0);
  }
}
}  // namespace

void SceneEvaluator::Impl::follow(EvaluatedScene& later, const EvaluatedScene& first, std::int64_t t) const {
  later.reads = first.reads;
  later.has_read.assign(first.has_read.size(), 0);
  later.in_frame.clear();
  stand_at(later, t, {}, first.domain);
  same_reads(first, later);
}

void SceneEvaluator::Impl::shell_of(const EvaluatedScene& from, EvaluatedScene& to) const {
  to.reads = from.reads;
  to.has_read = from.has_read;
  stand_at(to, from.time, {}, from.domain);
  same_reads(from, to);
}

bool SceneEvaluator::Impl::sees_outside(const EvalStep& step) const {
  if (domains.empty() || domain_of[step.node] == 0) return false;
  const TimeDomain& d = domains[domain_of[step.node]];
  if (step.kind == EvalStep::Kind::Gradient && nodes[step.node].takes_outside()) return true;
  if (step.kind == EvalStep::Kind::Geometry) {
    if (const auto& trail = nodes[step.node].trail)
      if (domain_of[tracks[trail->track].node] != domain_of[step.node]) return true;
    if (const NodePrep::RowsUse* rows = nodes[step.node].uses_rows(); rows && rows->seen_from != kHere) return true;
  }
  return !d.seen_from.empty() &&
         std::any_of(step.reads.begin(), step.reads.end(), [&](std::uint32_t r) { return d.seen_from[r] != kHere; });
}

std::uint32_t SceneEvaluator::Impl::taken_from(const StepScene& scene, std::uint32_t seen_from, bool further_in) const {
  EvaluatedScene& state = scene.state;
  const std::uint32_t b = scene.reader;
  if (seen_from == kHere && further_in && TimeDomains::holds(*this, b, state.domain)) return b;
  if (seen_from == state.domain && state.waited && domain(state, b).same_instant(state.domains[seen_from])) return kHere;
  return seen_from;
}

const DomainState& SceneEvaluator::Impl::domain(EvaluatedScene& scene, std::uint32_t d) const {
  DomainState& s = scene.domains[d];
  if (s.made) return s;
  const DomainState now = carried(scene.domains[scene.domain], scene.domain, d, *scene.views);
  s.time = now.time, s.opening = now.opening, s.before = now.before, s.self = now.self, s.steps = now.steps, s.as_of = now.as_of;
  s.known = now.known;
  s.made = true;
  return s;
}

DomainState SceneEvaluator::Impl::shown_in(std::int64_t t, std::uint32_t d, DomainViews& views) const {
  // Where neither it nor what says its time goes by the opening, that isn't worked out.
  const TimeDomain& to = domains[d];
  DomainState at = state_of(t, {});
  if (by_openings && (to.under_opening || to.by_reads)) at.opening = grid.frame_start(grid.frame_at(t));
  return carried(at, 0, d, views);
}

DomainState SceneEvaluator::Impl::carried(const DomainState& at, std::uint32_t from, std::uint32_t d,
                                          DomainViews& views) const {
  const auto instant = [](const DomainState& s) {
    DomainState out = state_of(s.time, activation_of(s));
    out.known = s.known;
    return out;
  };
  // The domains below the innermost one that holds both, down to d. Parents come first, so of two the later is no holder.
  std::vector<std::uint32_t> chain;
  for (std::uint32_t a = d, b = from; a != b;) {
    if (a > b)
      chain.push_back(a), a = domains[a].parent;
    else
      b = domains[b].parent;
  }
  if (chain.empty()) return instant(at);
  std::reverse(chain.begin(), chain.end());

  // An expression of domain x's, a node of the domain around it, at the instant `in` of that one.
  const auto value = [&](const Program& program, const std::vector<std::uint32_t>& taken, std::uint32_t x,
                         const DomainState& in, std::span<const double> params) {
    std::vector<double> reads;
    if (!taken.empty()) {
      reads.assign(read_entries.size(), 0.0);
      for (const std::uint32_t r : taken) {
        if (views.has && !views.has(domains[x].parent, in, r)) return std::numeric_limits<double>::quiet_NaN();
        reads[r] = views.read(domains[x].parent, in, r);
      }
    }
    double out = 0;
    program.evaluate(Point{FrameGrid::seconds(in.time), params, reads}, std::span<double>(&out, 1));
    return out;
  };
  const auto lost = [](DomainState s) {
    s.known = false;
    return s;
  };
  // `own_time`, from the instant around it. What a frame shows is carried to what a frame shows; the state before a clip
  // starts, to the same state where the time is the same, and else to what is shown; and the left limit to the left limit.
  const auto own_time = [&](std::uint32_t x, const DomainState& in) {
    const TimeDomain& dom = domains[x];
    if (!dom.own || !in.known) return in;
    const auto t = flick(value(*dom.own, dom.own_reads, x, in, {}));
    if (!t) return lost(in);
    const bool limited = in.before == in.time;
    if (!limited || !in.steps) return limited && *t == in.time ? in : state_of(*t, {});
    // Its left limit: the time a Flick before, but for how fast it goes. Where it jumps, that is the time it jumps from;
    // where it stands or runs backwards, the time itself was shown until now.
    Activation before;
    if (in.opening != in.time) before.opening = in.opening;
    const auto w = flick(value(*dom.own, dom.own_reads, x, state_of(in.time - 1, before), {}));
    if (!w) return lost(in);
    constexpr std::int64_t kJump = kFlicksPerSecond / 1000;
    if (std::abs(*t - *w) > kJump) return state_of(*w + 1, {*w + 1, nullptr, true});
    if (*t <= *w) return state_of(*t, {});
    return state_of(*t, {*t, *t == in.time ? in.self : nullptr, true});
  };
  // A time at the film frame's opening is what the opening of the one around it is carried to, so that what the next
  // domain's expressions read is of that; and it is the time of a domain that goes by the opening.
  const auto through = [&](std::uint32_t x, const DomainState& in) {
    if (!in.known || in.opening == in.time) return own_time(x, in);
    if (!domains[x].own && !domains[x].at_opening) return in;
    const DomainState open = own_time(x, state_of(in.opening, {}));
    if (domains[x].at_opening) return open;
    DomainState out = own_time(x, in);
    out.opening = open.known ? open.time : out.time;
    return out;
  };

  std::size_t held = chain.size();
  for (std::size_t k = 0; k < chain.size(); ++k)
    if (domains[chain[k]].shown) held = k;
  const auto held_at = [&](const DomainState& in) {
    // The frame: before what starts at a frame's start, the one before it.
    std::int64_t frame = grid.frame_at(in.time);
    if (in.before == in.time && in.steps && grid.frame_start(frame) == in.time) --frame;
    DomainState around = state_of(grid.frame_start(frame), {});  // as if nothing around the node were held
    if (in.opening != in.time) around.opening = grid.frame_start(grid.frame_at(in.opening));
    for (std::size_t k = 0; k < held; ++k) around = through(chain[k], around);
    if (!around.known) return lost(instant(in));
    const std::uint32_t x = chain[held];
    const double param[1] = {double(frame)};
    const double shown = value(*domains[x].shown, domains[x].shown_reads, x, around, param);
    const double seconds = shown * FrameGrid::seconds(grid.frame_start(1));
    if (!flick(seconds)) return lost(instant(in));
    const std::int64_t t = grid.frame_start(std::int64_t(std::nearbyint(shown)));
    return in.before == in.time && !in.steps && t == in.time ? instant(in) : state_of(t, {});
  };
  DomainState now = held < chain.size() ? held_at(at) : instant(at);
  if (held < chain.size() && at.opening != at.time) {
    const DomainState open = held_at(state_of(at.opening, {}));
    now.opening = open.known ? open.time : now.time;
  }
  for (const std::uint32_t x : chain) now = through(x, now);
  return now;
}

namespace {

std::string node_name(const SceneEvaluator::Impl& e, std::uint32_t i) {
  return ir::named(*e.pkg->composition()->nodes()->Get(i), i);
}

ir::Diagnostic& refuse(const SceneEvaluator::Impl& e, ir::Diagnostics& d, const ir::DiagnosticCode& code, std::uint32_t node,
                       std::string what) {
  ir::Diagnostic& out = d.add(code, std::move(what));
  const S::Node& n = *e.pkg->composition()->nodes()->Get(node);
  out.node_id = n.id();
  if (const auto* p = n.provenance()) {
    if (p->file()) out.file = p->file()->str();
    out.line = p->line();
  }
  return out;
}

}  // namespace

bool SceneEvaluator::Impl::times_known(std::span<const std::int64_t> times, std::int64_t frame, ir::Diagnostics& d) const {
  if (domains.empty()) return true;
  EvaluatedScene at;  // its domains alone
  for (const std::int64_t t : times) {
    stand_at(at, t);
    for (std::uint32_t x = 1; x < domains.size(); ++x) {
      if (domain(at, x).known) continue;
      std::uint32_t first = x;  // the outermost that has none, by whose expressions the others have none
      for (std::uint32_t up = domains[x].parent; up != 0; up = domains[up].parent)
        if (!domain(at, up).known) first = up;
      const std::uint32_t node = std::uint32_t(domains[first].node);
      refuse(*this, d, ir::code("OWN_TIME_INVALID"), node,
             "frame " + std::to_string(frame) + ": the time of its own that " + node_name(*this, node) +
                 " keeps is no time there: it is not finite, or more than 73 days from the scene's start")
          .time_start = t;
      return false;
    }
  }
  return true;
}

bool SceneEvaluator::Impl::memos_hold(ir::Diagnostics& d) const {
  if (domains.empty()) return true;
  const std::lock_guard lock(own_memos);
  if (!circular) return true;
  if (circular->of_layer()) {
    const std::uint32_t node = layers[circular->track].node;
    refuse(*this, d, ir::code("EXPR_READ_CYCLE"), node,
           node_name(*this, node) + "'s entry " + std::to_string(circular->clip + 1) +
               " is laid out by a camera or at a distance that depends on that same layout, by way of a node that shows another time")
        .time_start = grid.frame_start(layers[circular->track].entries[circular->clip].moment);
    return false;
  }
  const TrackEval& tr = tracks[circular->track];
  const PropertyInfo* info = property_info(tr.property);
  refuse(*this, d, ir::code("EXPR_READ_CYCLE"), tr.node,
         node_name(*this, tr.node) + "'s " + std::string(info ? info->name : "?") + " clip " + std::to_string(circular->clip) +
             " takes a value at its start or its end that depends on that same clip, by way of a node that shows another time")
      .time_start = tr.clips[circular->clip].start;
  return false;
}

bool SceneEvaluator::stands_still(std::uint32_t node, std::int32_t within) const {
  for (std::int32_t m = std::int32_t(node); m >= 0 && m != within; m = impl_->nodes[std::size_t(m)].parent)
    if (!placed_still(*impl_, std::uint32_t(m))) return false;
  return true;
}

bool SceneEvaluator::own_times_hold(ir::Diagnostics& d) const {
  const Impl& e = *impl_;
  if (e.domains.empty()) return true;
  for (std::int64_t f = 0; f < e.duration; ++f) {
    ir::Diagnostics none;
    if (const std::int64_t at[1] = {e.grid.frame_start(f)}; e.times_known(at, f, none)) continue;
    if (e.memos_hold(d))  // else a clip that needs itself is why
      for (const ir::Diagnostic& x : none.items()) d.add(*x.code, x.message) = x;
    return false;
  }
  // A clip that needs its own memo needs it by a circle of what its value is made of, whatever the instants, that passes
  // from one domain into another. What lies on no circle falls away from both ends; most often that is all.
  if (!e.clip_graph || e.clip_graph->steps().waits.empty()) return true;
  const ClipGraph& graph = *e.clip_graph;
  const ReadGraph& steps = graph.steps();
  const std::size_t count = steps.order.size();
  std::vector<std::vector<std::uint32_t>> to(count), from(count);
  for (std::uint32_t q = 0; q < count; ++q) {
    to[q].assign(steps.waits[q].begin(), steps.waits[q].end());
    const auto laid_out = [&](std::uint32_t r) {
      const std::vector<std::uint32_t> under = graph.layouts_under(r);
      to[q].insert(to[q].end(), under.begin(), under.end());
    };
    const auto take = [&](const std::vector<std::uint32_t>& reads) {
      for (const std::uint32_t r : reads) to[q].insert(to[q].end(), steps.read_steps[r].begin(), steps.read_steps[r].end()), laid_out(r);
    };
    const EvalStep& step = steps.order[q];
    for (const std::uint32_t r : step.reads) laid_out(r);
    if (const std::int32_t t = step.kind == EvalStep::Kind::Property ? graph.track_of(step.node, step.property) : -1; t >= 0)
      for (const ClipGraph::Clip& c : graph.tracks()[std::size_t(t)].clips) take(c.captured);
    for (std::uint32_t x = e.domain_of[step.node]; x != 0; x = e.domains[x].parent)
      take(e.domains[x].shown_reads), take(e.domains[x].own_reads);
    for (const std::uint32_t p : to[q]) from[p].push_back(q);
  }
  std::vector<char> gone(count, 0);
  const auto peel = [&](const std::vector<std::vector<std::uint32_t>>& in, const std::vector<std::vector<std::uint32_t>>& out) {
    std::vector<std::size_t> left(count, 0);
    std::vector<std::uint32_t> next;
    for (std::uint32_t q = 0; q < count; ++q) {
      for (const std::uint32_t p : in[q]) left[q] += !gone[p];
      if (!gone[q] && left[q] == 0) next.push_back(q);
    }
    while (!next.empty()) {
      const std::uint32_t q = next.back();
      next.pop_back();
      gone[q] = 1;
      for (const std::uint32_t p : out[q])
        if (!gone[p] && --left[p] == 0) next.push_back(p);
    }
  };
  peel(to, from);
  peel(from, to);
  std::vector<std::uint32_t> on;  // the tracks on circles, or between two of them
  std::vector<std::uint32_t> where;
  for (std::uint32_t q = 0; q < count; ++q) {
    if (gone[q]) continue;
    where.push_back(e.domain_of[steps.order[q].node]);
    if (steps.order[q].kind != EvalStep::Kind::Property) continue;
    if (const std::int32_t t = graph.track_of(steps.order[q].node, steps.order[q].property); t >= 0) on.push_back(std::uint32_t(t));
  }
  if (std::adjacent_find(where.begin(), where.end(), std::not_equal_to<>{}) == where.end()) return true;
  for (const std::uint32_t t : on)
    for (std::uint32_t c = 0; c < e.tracks[t].clips.size(); ++c)
      for (const Memo::Kind kind : {Memo::Kind::Start, Memo::Kind::Capture, Memo::Kind::End})
        (void)clip_memo({kind, t, c}, d);
  return e.memos_hold(d);
}

std::vector<std::int64_t> SceneEvaluator::Impl::shown_at(std::uint32_t d, std::span<const std::int64_t> times) const {
  std::vector<std::int64_t> out;
  if (domains[d].by_reads) return out;
  DomainViews views(*this);
  for (const std::int64_t t : times) {
    const DomainState now = shown_in(t, d, views);
    if (!now.known) return {};
    if (std::find(out.begin(), out.end(), now.time) == out.end()) out.push_back(now.time);
  }
  return out;
}

std::vector<TimeSpan> SceneEvaluator::Impl::domain_spans(std::int64_t t0, std::int64_t t1) const {
  std::vector<TimeSpan> out(domains.size());
  if (domains.empty()) return out;
  out[0] = {t0, t1};
  if (out[0].all()) return out;
  DomainViews views(*this);
  const auto join = [](TimeSpan& s, bool& any, std::int64_t t) {
    s.first = any ? std::min(s.first, t) : t, s.last = any ? std::max(s.last, t) : t;
    any = true;
  };
  constexpr std::int64_t kFrames = 8;  // of a stretch this long each one's time is worked out; of a longer one, bounds
  const std::int64_t f0 = grid.frame_at(t0), f1 = grid.frame_at(t1);
  for (std::uint32_t d = 1; d < domains.size(); ++d) {
    const std::vector<std::uint32_t>& chain = domains[d].chain;
    const std::size_t held = std::size_t(domains[d].held + 1);  // its place, plus one
    const bool by_frame = held || domains[d].under_opening;  // one time over a whole frame
    if (t0 == t1 || (by_frame && f1 - f0 <= kFrames)) {
      TimeSpan s;
      bool any = false, known = true;
      const auto at = [&](std::int64_t t) {
        const DomainState now = shown_in(t, d, views);
        join(s, any, now.time);
        known = known && now.known;
      };
      if (t0 == t1) at(t0);
      else
        for (std::int64_t f = f0; f <= f1; ++f) at(grid.frame_start(f));
      if (known) out[d] = s;
      continue;
    }
    if (domains[d].by_reads) continue;
    // Bounds, from the expressions over intervals.
    const auto over = [](const Program& program, TimeSpan in, std::span<const Interval> params) -> std::optional<Interval> {
      Interval v;
      program.evaluate(Box{Interval::of(FrameGrid::seconds(in.first), FrameGrid::seconds(in.last)), params, {}},
                       std::span<Interval>(&v, 1));
      if (v.may_be_nan || !std::isfinite(v.lo) || !std::isfinite(v.hi)) return std::nullopt;
      return v;
    };
    const auto through = [&](std::uint32_t x, std::optional<TimeSpan> in) -> std::optional<TimeSpan> {
      if (!in || !domains[x].own) return in;
      const auto v = over(*domains[x].own, *in, {});
      if (!v) return std::nullopt;
      const auto lo = flick(v->lo), hi = flick(v->hi);
      if (!lo || !hi) return std::nullopt;
      return TimeSpan{*lo, *hi};
    };
    std::optional<TimeSpan> now = by_frame ? TimeSpan{grid.frame_start(f0), grid.frame_start(f1)} : TimeSpan{t0, t1};
    if (held) {
      std::optional<TimeSpan> around = TimeSpan{grid.frame_start(f0), grid.frame_start(f1)};
      for (std::size_t k = 0; k + 1 < held; ++k) around = through(chain[k], around);
      const Interval frames[1] = {Interval::of(double(f0), double(f1))};
      const auto v = around ? over(*domains[chain[held - 1]].shown, *around, frames) : std::nullopt;
      const double frame = FrameGrid::seconds(grid.frame_start(1));
      if (!v || !flick(v->lo * frame) || !flick(v->hi * frame)) continue;
      now = TimeSpan{grid.frame_start(std::int64_t(std::nearbyint(v->lo))), grid.frame_start(std::int64_t(std::nearbyint(v->hi)))};
    }
    for (const std::uint32_t x : chain) now = through(x, now);
    if (now) out[d] = *now;
  }
  return out;
}

// ------------------------------------------------------------------ views

EvaluatedScene& DomainViews::scene(std::uint32_t d, const DomainState& at, std::span<const std::uint32_t> positions) {
  View* view = nullptr;
  for (const auto& v : views_)
    if (v->domain == d && v->at.same_instant(at)) view = v.get();
  const ReadGraph& graph = e_.clip_graph->steps();
  if (!view) {
    view = views_.emplace_back(std::make_unique<View>()).get();
    view->domain = d;
    view->at = state_of(at.time, activation_of(at));
    view->scene = Lease::take(e_, at.time, activation_of(at), d);
    view->scene->told = told;
    view->scene->views = std::shared_ptr<DomainViews>(std::shared_ptr<DomainViews>{}, this);  // one set for them all
    view->done.assign(graph.order.size(), 0);
    view->met.assign(graph.order.size(), 0);
  }
  // The order of the steps says nothing of what a domain's time waits for: a step of one may stand before what says when
  // it is. It asks for that as it runs (Impl::domain), here again where that is said at this view's own instant, and what
  // ran for it then is left out below. No step so asked for waits for the one that asks (check_own_times).
  std::vector<std::uint32_t> run, stack(positions.begin(), positions.end());
  const std::uint32_t asked = ++view->asked;
  while (!stack.empty()) {
    const std::uint32_t q = stack.back();
    stack.pop_back();
    if (view->done[q] || std::exchange(view->met[q], asked) == asked) continue;
    run.push_back(q);
    stack.insert(stack.end(), graph.waits[q].begin(), graph.waits[q].end());
  }
  std::sort(run.begin(), run.end());
  const StepScene steps(*view->scene);
  const Activation activation = activation_of(view->at);
  for (const std::uint32_t q : run) {
    if (std::exchange(view->done[q], char(1))) continue;
    const std::int32_t s = e_.order_of[q];
    if (s < 0) continue;  // a property evaluation drops: blank
    view->touched.push_back(e_.order[std::size_t(s)].node);
    e_.run_step(steps, std::size_t(s), at.time, activation);
  }
  return *view->scene;
}

double DomainViews::read(std::uint32_t d, const DomainState& at, std::uint32_t r) {
  EvaluatedScene& s = scene(d, at, e_.clip_graph->steps().read_steps[r]);
  const std::uint32_t one[1] = {r};
  e_.take_reads(one, StepScene(s), activation_of(at));
  return s.reads[r];
}

void DomainViews::clear() {
  for (auto& v : views_) v->scene->told = 1, Lease::give(e_, std::move(v->scene), v->touched);
  views_.clear();
}

// ------------------------------------------------------------------ what cannot be meant

bool check_own_times(const S::ScenePackage& pkg, const Graph& graph, const ReadGraph& order, ir::Diagnostics& d) {
  const S::Composition& comp = *pkg.composition();
  const TimeDomains domains = TimeDomains::of_composition(comp);
  if (domains.empty()) return true;
  bool ok = true;
  const auto name = [&](std::uint32_t i) {
    const S::Node& n = *comp.nodes()->Get(i);
    std::string s = n.type_name() ? n.type_name()->str() : "node";
    if (n.key()) s += "[" + n.key()->str() + "]";
    return s + " (node " + std::to_string(i) + ")";
  };
  const auto refuse = [&](const ir::DiagnosticCode& code, std::uint32_t node, std::string what) {
    ir::Diagnostic& out = d.add(code, std::move(what));
    const S::Node& n = *comp.nodes()->Get(node);
    out.node_id = n.id();
    if (const auto* p = n.provenance()) {
      if (p->file()) out.file = p->file()->str();
      out.line = p->line();
    }
    ok = false;
  };
  std::vector<std::vector<std::uint32_t>> reads(domains.node.size());
  bool any = false;
  for (std::uint32_t x = 1; x < domains.node.size(); ++x) {
    const std::uint32_t i = std::uint32_t(domains.node[x]);
    const S::Node& n = *comp.nodes()->Get(i);
    for (const auto& [ref, field] : {std::pair{n.shown_frame(), "shown_frame"}, std::pair{n.own_time(), "own_time"}}) {
      if (!ref) continue;
      if (!ref->outputs() || ref->outputs()->size() != 1) {
        refuse(ir::code("PACKAGE_INVALID"), i, name(i) + "." + field + " has " +
                   std::to_string(ref->outputs() ? ref->outputs()->size() : 0) + " outputs; a time is one number");
        continue;
      }
      const std::uint32_t root[1] = {ref->outputs()->Get(0)};
      if (root[0] >= graph.nodes.size()) continue;  // the walk's to refuse
      const std::vector<std::uint32_t> taken = reads_of(graph, root);
      reads[x].insert(reads[x].end(), taken.begin(), taken.end());
      any = any || !taken.empty();
    }
  }
  // What goes by the film's frame has no place that anything around it could move within one.
  for (std::uint32_t i = 0; i < comp.nodes()->size(); ++i) {
    const auto kind = comp.nodes()->Get(i)->kind_type();
    if (domains.of[i] == 0 || kind == S::NodeKind::Tracker || kind == S::NodeKind::Group) continue;
    std::uint32_t x = domains.of[i];
    while (x != 0 && !comp.nodes()->Get(std::uint32_t(domains.node[x]))->at_opening()) x = domains.parent[x];
    if (x == 0) continue;
    const std::uint32_t by = std::uint32_t(domains.node[x]);
    refuse(ir::code("PACKAGE_INVALID"), i,
           name(i) + (by == i ? " is" : " stands in " + name(by) + ", which is") +
               " worked out at the opening of the film's frame (at_opening): that is for trackers, and for groups that hold "
               "nothing but trackers");
  }
  // A re-placing by avoidance is proved over ranges of the scene's time.
  for (std::uint32_t i = 0; i < comp.nodes()->size(); ++i) {
    const S::Avoid* avoid = comp.nodes()->Get(i)->avoid();
    if (!avoid) continue;
    std::vector<std::uint32_t> who{i};
    if (avoid->obstacles()) who.insert(who.end(), avoid->obstacles()->begin(), avoid->obstacles()->end());
    for (const std::uint32_t w : who)
      if (w < domains.of.size() && domains.of[w] != 0) {
        refuse(ir::code("OWN_TIME_UNSUPPORTED"), i,
               name(i) + " is placed clear of others" + (w == i ? "" : ", " + name(w) + " among them") + ", and " + name(w) +
                   " keeps time of its own, in " + name(std::uint32_t(domains.node[domains.of[w]])) +
                   ": where it is then isn't worked out for this yet");
        break;
      }
  }
  if (!ok || !any || order.waits.empty()) return ok;
  // A domain's time waits for what its expressions read and for the time around it, and every step of a node in it waits
  // for its time: a circle among those is a time that depends on itself.
  const std::uint32_t steps = std::uint32_t(order.order.size()), all = steps + std::uint32_t(domains.node.size());
  const auto waits_of = [&](std::uint32_t v, auto&& take) {
    if (v >= steps) {
      const std::uint32_t x = v - steps;
      if (x == 0) return;
      take(steps + domains.parent[x]);
      for (const std::uint32_t r : reads[x])
        if (r < order.read_steps.size())
          for (const std::uint32_t q : order.read_steps[r]) take(q);
      return;
    }
    for (const std::uint32_t q : order.waits[v]) take(q);
    if (const std::uint32_t x = domains.of[order.order[v].node]) take(steps + x);
  };
  for (std::uint32_t x = 1; x < domains.node.size() && ok; ++x) {
    if (reads[x].empty()) continue;
    std::vector<std::uint32_t> from(all, all), stack{steps + x};
    bool circle = false;
    std::uint32_t last = all;
    while (!stack.empty() && !circle) {
      const std::uint32_t v = stack.back();
      stack.pop_back();
      waits_of(v, [&](std::uint32_t w) {
        if (w == steps + x) circle = true, last = v;
        if (w == steps + x || from[w] != all) return;
        from[w] = v;
        stack.push_back(w);
      });
    }
    if (!circle) continue;
    // The node it reads that brings it back: the step on the way that its expressions read.
    std::uint32_t first = last;
    while (first < steps && from[first] != steps + x && from[first] != all) first = from[first];
    const std::uint32_t i = std::uint32_t(domains.node[x]);
    refuse(ir::code("EXPR_READ_CYCLE"), i,
           name(i) + " keeps time of its own by a value of " + (first < steps ? name(order.order[first].node) : name(i)) +
               ", which itself depends on that time" +
               (last < steps && order.order[last].node != (first < steps ? order.order[first].node : i)
                    ? ", through " + name(order.order[last].node)
                    : std::string()) +
               ". What says when a thing is shown stands outside the thing");
  }
  return ok;
}

}  // namespace palladion::eval
