#include "palladion/eval/bakes.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <deque>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "own_time.h"
#include "palladion/eval/reads.h"

namespace palladion::eval {

namespace S = schema;

bool check_bakes(const S::ScenePackage& pkg, ir::Diagnostics& d) {
  const S::Composition* comp = pkg.composition();
  const auto* nodes = comp ? comp->nodes() : nullptr;
  constexpr std::uint32_t kNone = 0xFFFFFFFFu;
  bool ok = true;
  const std::uint32_t count = nodes ? nodes->size() : 0;
  const auto called = [&](std::uint32_t i) {
    if (i >= count) return "node " + std::to_string(i) + ", which there is not";
    const S::Node& n = *nodes->Get(i);
    return (n.type_name() ? n.type_name()->str() : std::string(S::EnumNameNodeKind(n.kind_type()))) + (n.key() ? "[" + n.key()->str() + "]" : "") + " (node " + std::to_string(i) + ")";
  };
  std::vector<std::uint32_t> given_by(count, kNone);
  for (std::uint32_t i = 0; i < count; ++i) {
    const S::Node& n = *nodes->Get(i);
    const auto wrong = [&](const std::string& what) {
      ir::Diagnostic& x = d.add(ir::code("BAKE_INVALID"), called(i) + " " + what);
      x.node_id = n.id();
      if (const auto* p = n.provenance()) {
        if (p->file()) x.file = p->file()->str();
        x.line = p->line();
      }
      ok = false;
    };
    if (n.parent() >= 0 && n.parent() < std::int32_t(i) && is_bake(nodes->Get(std::uint32_t(n.parent()))->kind_type()))
      wrong("lies under " + called(std::uint32_t(n.parent())) + ", which holds nothing");
    if (const S::Wind* w = n.kind_as_Wind(); w && !(std::isfinite(w->lumps()) && w->lumps() > 0)) wrong("has lumps of no size");
    const auto number = [](const S::Vec3* v) { return v && std::isfinite(v->x()) && std::isfinite(v->y()) && std::isfinite(v->z()); };
    const auto over = [](double v) { return std::isfinite(v) && v > 0; };
    const auto not_below = [](double v) { return std::isfinite(v) && v >= 0; };
    if (const S::Vent* v = n.kind_as_Vent()) {
      const S::Vec3* s = v->size();
      if (v->form() > S::VentForm::MAX) wrong("has no form that there is");
      if (!number(s) || !(s->x() > 0) || (v->form() != S::VentForm::Ball && !(s->y() > 0)) || (v->form() == S::VentForm::Box && !(s->z() > 0))) wrong("has no size");
      if (!not_below(v->unrest())) wrong("has an unrest that is not a finite number of at least 0");
    }
    const S::Bake* b = n.kind_as_Bake();
    if (!b) continue;
    if (!over(b->metres())) wrong("is in a scene whose units have no length");
    if (b->step() <= 0) wrong("has steps of " + std::to_string(b->step()) + " flicks");
    if (std::uint64_t(b->steps()) + b->settle() > 10'000'000) wrong("has " + std::to_string(std::uint64_t(b->steps()) + b->settle()) + " steps");
    if (b->moments() == 0) wrong("reads the scene at no moment");
    if (!(b->carry() >= 0 && b->carry() <= 1)) wrong("feels no such share of its space's motion as it says");
    if (b->gravity() && !number(b->gravity())) wrong("has a gravity that is no number");
    if (b->space() != kNone && b->space() >= count) wrong("lies in the space of " + called(b->space()));
    if (b->done() > b->steps() + 1u) wrong("has more samples than steps");

    const std::uint32_t gives = b->gives() ? b->gives()->size() : 0;
    if (!gives) wrong("gives nothing");
    std::set<std::uint32_t> own;
    for (std::uint32_t k = 0; k < gives; ++k) {
      const std::uint32_t to = b->gives()->Get(k);
      const auto alike = [&](std::int64_t step, std::uint32_t there) {
        if (given_by[to] != kNone) wrong("gives " + called(to) + " its samples, and so does " + called(given_by[to]));
        given_by[to] = i;
        own.insert(to);
        if (step != b->step()) wrong("has steps of " + std::to_string(b->step()) + " flicks, and " + called(to) + " samples " + std::to_string(step) + " flicks apart");
        if (there != std::max(b->done(), 1u)) wrong("has " + std::to_string(b->done()) + " samples, and " + called(to) + " " + std::to_string(there));
      };
      if (b->solver_as_GasSolver()) {
        const S::Density* a = to < count ? nodes->Get(to)->kind_as_Density() : nullptr;
        if (!a || !a->gas()) wrong("gives " + called(to) + " its samples, which is no Gas");
        else alike(a->gas()->sample_step(), a->gas()->samples() ? a->gas()->samples()->size() : 0);
        continue;
      }
      if (b->solver_as_StiffSolver()) {
        const S::Table* t = to < count ? nodes->Get(to)->kind_as_Table() : nullptr;
        if (!t) {
          wrong("gives " + called(to) + " its samples, which is no Table");
          continue;
        }
        std::uint32_t there = 0, sampled = 0;
        bool all = true, four = true;
        for (std::uint32_t j = 0; t->samples() && j < t->samples()->size(); ++j) there += t->samples()->Get(j)->count(), all = all && !t->samples()->Get(j)->rows();
        constexpr std::pair<S::ColumnKind, std::uint8_t> kFour[4]{{S::ColumnKind::Place, 3}, {S::ColumnKind::Turn, 4}, {S::ColumnKind::Number, 3}, {S::ColumnKind::Number, 3}};
        std::uint32_t at[4]{};
        for (std::uint32_t j = 0; t->columns() && j < t->columns()->size(); ++j) {
          const S::Column& c = *t->columns()->Get(j);
          if (c.source() != S::ColumnSource::Sampled) continue;
          four = four && sampled < 4 && c.kind() == kFour[sampled].first && c.width() == kFour[sampled].second;
          if (sampled < 4) at[sampled] = j;
          ++sampled;
        }
        if (sampled != 4 || !four || t->columns()->Get(at[0])->rate() != at[2] || t->columns()->Get(at[1])->rate() != at[3])
          wrong("gives " + called(to) + " its samples, whose Sampled columns are not a place, a turn, a speed and a spin, the last two the rates of the first");
        if (!all) wrong("gives " + called(to) + " its samples, some of which are not of all rows");
        alike(t->sample_step(), there);
        continue;
      }
      const S::Surface* f = to < count ? nodes->Get(to)->kind_as_Surface() : nullptr;
      const S::SampledMesh* s = f ? f->source_as_SampledMesh() : nullptr;
      if (!s) {
        wrong("gives " + called(to) + " its samples, which is no mesh whose points are given over time");
        continue;
      }
      alike(s->sample_step(), s->samples() ? s->samples()->size() : 0);
      if (s->between() != S::ShapeBetween::Carried) wrong("gives " + called(to) + " its samples, whose points must be carried from one to the next");
    }

    if (const S::StiffSolver* stiff = b->solver_as_StiffSolver(); stiff && stiff->things())  // what goes with the rows
      for (const S::StiffThing* t : *stiff->things()) own.insert(t->within());
    if (const S::ClothSolver* cloth = b->solver_as_ClothSolver()) {
      if (!cloth->parts() || cloth->parts()->size() != gives) wrong("is of " + std::to_string(cloth->parts() ? cloth->parts()->size() : 0) + " cloths, and gives " + std::to_string(gives) + " things");
      if (!(cloth->calm() >= 0) || !std::isfinite(cloth->calm())) wrong("starts calm for no such time as it says");
      for (std::uint32_t k = 0; cloth->parts() && k < cloth->parts()->size(); ++k) {
        const S::ClothPart& p = *cloth->parts()->Get(k);
        const std::string which = "cloth " + std::to_string(k) + " ";
        if (!p.pattern() || !p.start()) wrong(which + "has no pattern or no start");
        if ((p.faces() == nullptr) != (p.among() == nullptr) || (p.faces() == nullptr) != (p.shares() == nullptr) || (p.faces() && !p.of_corners()))
          wrong(which + "is another mesh than what is drawn of it, and doesn't say how the two lie together");
        const S::Fabric* f = p.fabric();
        if (!f || !over(f->weight()) || !over(f->stretch_warp()) || !over(f->stretch_weft()) || !over(f->shear()) || !not_below(f->bend_warp()) ||
            !not_below(f->bend_weft()) || !not_below(f->friction()) || !not_below(f->loss()))
          wrong(which + "is of no fabric there is: its weight and what stretches and shears it are above 0, and the rest not below");
      }
    } else if (const S::GasSolver* gas = b->solver_as_GasSolver()) {
      if (b->space() != kNone) wrong("is of a smoke in the space of " + called(b->space()) + ", and smoke lies in the scene");
      if (gives > 1) wrong("is of one smoke, and gives " + std::to_string(gives) + " things");
      if (!over(gas->cell()) || !over(gas->dark()) || !not_below(gas->heavy()) || !not_below(gas->lasts()) || !not_below(gas->dries()) || !(gas->cools() > 0 && gas->cools() <= 1) || !over(gas->rough()) || !over(gas->warm()) ||
          !not_below(gas->viscosity()) || gas->bricks() < 1000)
        wrong("is of no smoke there is: its cells, how dark and rough it is and the air's warmth are above 0, what it keeps of its heat is over 0 and up to 1, and the rest not below 0");
      if (!b->reads() || std::ranges::none_of(*b->reads(), [](const S::BakeRead* r) { return r->what_as_BakeVent() != nullptr; })) wrong("is of a smoke that comes out of nothing");
    } else if (const S::StiffSolver* stiff = b->solver_as_StiffSolver()) {
      std::vector<std::vector<char>> had(gives);
      for (std::uint32_t k = 0; k < gives; ++k)
        if (const S::Table* t = b->gives()->Get(k) < count ? nodes->Get(b->gives()->Get(k))->kind_as_Table() : nullptr; t && t->rows() <= 10'000'000) had[k].resize(t->rows());
      if (!stiff->things() || !stiff->things()->size()) wrong("is of no things");
      for (std::uint32_t k = 0; stiff->things() && k < stiff->things()->size(); ++k) {
        const S::StiffThing& t = *stiff->things()->Get(k);
        const std::string which = "thing " + std::to_string(k) + " ";
        const std::uint32_t rows = t.rows() ? t.rows()->size() : 0;
        if (!t.of() || !t.of()->size()) wrong(which + "is made of nothing");
        for (std::uint32_t j = 0; t.of() && j < t.of()->size(); ++j) {
          std::int64_t a = t.of()->Get(j);
          if (a >= count || !nodes->Get(std::uint32_t(a))->kind_as_Surface()) {
            wrong(which + "is made of " + called(std::uint32_t(a)) + ", which is no surface");
            continue;
          }
          while (a >= 0 && a != t.within()) a = nodes->Get(std::uint32_t(a))->parent() < a ? nodes->Get(std::uint32_t(a))->parent() : -1;
          if (a < 0) wrong(which + "is made of " + called(t.of()->Get(j)) + ", which doesn't go where " + called(t.within()) + " goes");
        }
        if (t.within() >= count || (nodes->Get(t.within())->parent() < 0 ? kNone : std::uint32_t(nodes->Get(t.within())->parent())) != b->space())
          wrong(which + "is " + called(t.within()) + ", which does not lie in the run's space itself");
        if (t.to() >= gives) wrong(which + "has rows of a table that the run doesn't give");
        else
          for (std::uint32_t j = 0; j < rows; ++j) {
            if (t.rows()->Get(j) >= had[t.to()].size()) wrong(which + "has row " + std::to_string(t.rows()->Get(j)) + ", which its table hasn't");
            else if (had[t.to()][t.rows()->Get(j)]++) wrong(which + "has row " + std::to_string(t.rows()->Get(j)) + ", which another has too");
            else continue;
            break;
          }
        if (!rows) wrong(which + "has no row");
        if (t.lead() != kNone && (t.lead() >= count || rows != 1 || nodes->Get(t.lead())->parent() != nodes->Get(std::min(t.within(), count - 1))->parent())) wrong(which + "is led by " + called(t.lead()) + ", which leads one thing beside which it lies");
        if ((t.lead() == kNone) != (t.starts() != nullptr)) wrong(which + "has no place where it begins, or two");
        if (!over(t.density()) || !not_below(t.friction()) || !(t.bounce() >= 0 && t.bounce() <= 1) || !not_below(t.roll()))
          wrong(which + "is of no stuff there is: its density is above 0, its bounce from 0 to 1, and the rest not below 0");
      }
      for (std::uint32_t k = 0; k < gives; ++k)
        if (std::ranges::count(had[k], 0)) wrong("gives " + called(b->gives()->Get(k)) + " samples of rows that are none of its things");
    } else {
      wrong("has no solver");
    }

    for (std::uint32_t k = 0; b->reads() && k < b->reads()->size(); ++k) {
      const S::BakeRead& r = *b->reads()->Get(k);
      const std::string which = "reads (" + std::to_string(k) + ") ";
      if (r.to() != kNone && r.to() >= gives) wrong(which + "something for a thing that it doesn't give");
      if (const S::BakeWind* w = r.what_as_BakeWind()) {
        if (w->node() >= count || !nodes->Get(w->node())->kind_as_Wind()) wrong(which + called(w->node()) + " as a wind");
      } else if (const S::BakeVent* v = r.what_as_BakeVent()) {
        if (v->node() >= count || !nodes->Get(v->node())->kind_as_Vent()) wrong(which + called(v->node()) + " as a vent");
        if (!not_below(v->ahead())) wrong(which + "a vent that begins no such time ahead as it says");
        if (!b->solver_as_GasSolver()) wrong(which + "a vent, out of which only smoke comes");
        for (std::uint32_t j = 0; v->of() && j < v->of()->size(); ++j)
          if (v->of()->Get(j) >= count || !nodes->Get(v->of()->Get(j))->kind_as_Surface()) wrong(which + called(v->of()->Get(j)) + " as what smoke comes out of, which is no surface");
      } else if (const S::BakePin* p = r.what_as_BakePin()) {
        if (p->node() >= count || !nodes->Get(p->node())->kind_as_Pin()) wrong(which + called(p->node()) + " as a pin");
        if (!p->points()) wrong(which + "a pin that holds no points");
        if (b->solver_as_StiffSolver() && (p->with() != kNone || p->among() || p->far())) wrong(which + "a pin that holds a stiff thing to something: it goes with its lead");
        if (r.to() == kNone && gives > 1) wrong(which + "a pin without the thing whose points it holds");
        if (bool(p->among()) != bool(p->shares())) wrong(which + "a pin whose places lie among some points by no shares, or by shares of none");
        if (p->among() && (p->with() >= count || !nodes->Get(p->with())->kind_as_Surface())) wrong(which + "a pin whose places lie on " + called(p->with()) + ", which is no surface");
        if (p->with() != kNone) {
          if (p->with() >= count) wrong(which + "a pin to " + called(p->with()));
          for (std::int64_t a = p->with(); a >= 0 && a < std::int64_t(count); a = nodes->Get(std::uint32_t(a))->parent() < a ? nodes->Get(std::uint32_t(a))->parent() : -1)
            if (own.count(std::uint32_t(a)) && std::uint32_t(a) != b->space()) {
              wrong(which + "a pin to " + called(p->with()) + ", which goes where the run itself goes");
              break;
            }
        }
      } else if (const S::BakeBody* q = r.what_as_BakeBody()) {
        if (q->node() >= count || !nodes->Get(q->node())->kind_as_Surface()) wrong(which + called(q->node()) + " as a body, which is no surface");
        if (!not_below(q->friction()) || !(q->bounce() >= 0 && q->bounce() <= 1)) wrong(which + "a body of no stuff there is");
        for (std::int64_t a = q->node(); a >= 0 && a < std::int64_t(count); a = nodes->Get(std::uint32_t(a))->parent() < a ? nodes->Get(std::uint32_t(a))->parent() : -1)
          if (own.count(std::uint32_t(a))) {
            wrong(which + called(q->node()) + " as a body, which goes where the run itself goes");
            break;
          }
      } else {
        wrong(which + "something that it doesn't know");
      }
    }
  }
  return ok;
}

bool check_bake_reads(const S::ScenePackage& pkg, const Graph& graph, const ReadGraph& order, ir::Diagnostics& d) {
  using K = EvalStep::Kind;
  using P = S::PropertyId;
  const S::Composition& comp = *pkg.composition();
  const auto& nodes = *comp.nodes();
  if (order.waits.empty()) return true;  // nothing reads anything
  std::map<std::uint32_t, std::uint32_t> given;  // what is worked out, and by which run: a shape, or where a thing is
  for (std::uint32_t i = 0; i < nodes.size(); ++i)
    if (const S::Bake* b = nodes.Get(i)->kind_as_Bake()) {
      if (const S::StiffSolver* stiff = b->solver_as_StiffSolver())
        for (const S::StiffThing* t : *stiff->things()) given[t->within()] = i;
      else
        for (const std::uint32_t g : *b->gives()) given[g] = i;
    }
  if (given.empty()) return true;
  const ValueRoots roots(comp);
  const std::vector<char> reading = reading_nodes(graph);
  const TimeDomains times = TimeDomains::of_composition(comp);
  const auto called = [&](std::uint32_t i) {
    const S::Node& n = *nodes.Get(i);
    return (n.type_name() ? n.type_name()->str() : std::string(S::EnumNameNodeKind(n.kind_type()))) + (n.key() ? "[" + n.key()->str() + "]" : "") + " (node " + std::to_string(i) + ")";
  };
  bool ok = true;
  for (std::uint32_t i = 0; i < nodes.size(); ++i) {
    const S::Bake* b = nodes.Get(i)->kind_as_Bake();
    if (!b) continue;
    std::map<std::uint32_t, std::int64_t> from;  // of each step that is needed, what needs it; -1 - k: the run itself, as `asked[k]` says
    std::deque<std::uint32_t> next;
    std::vector<std::string> asked;
    const auto need = [&](std::uint32_t step, std::int64_t by) {
      if (from.try_emplace(step, by).second) next.push_back(step);
    };
    const auto need_reads = [&](std::span<const std::uint32_t> of, std::int64_t by) {  // those that a clip takes once, too
      for (const std::uint32_t r : reads_of(graph, of, reading))
        for (const std::uint32_t step : order.read_steps[r]) need(step, by);
    };
    const auto ask = [&](std::uint32_t node, K kind, P id = {}) {
      asked.push_back(kind == K::Property ? std::string("the ") + S::EnumNamePropertyId(id) + " of " + called(node)
                      : kind == K::Transform ? "where " + called(node) + " is"
                      : kind == K::Geometry  ? "the shape of " + called(node)
                                             : "whether " + called(node) + " is there");
      need(order.position[step_index(node, kind, id)], -std::int64_t(asked.size()));
      std::vector<std::uint32_t> time;
      times.add_times(comp, node, time);
      asked.push_back("the time of " + called(node));
      need_reads(time, -std::int64_t(asked.size()));
    };
    const auto surface = [&](std::uint32_t node) {
      ask(node, K::Transform);
      const S::Surface& s = *nodes.Get(node)->kind_as_Surface();
      if (s.source_as_ParametricSurface() || s.source_as_SkinnedMesh()) ask(node, K::Geometry);  // its points go by what its formula, or its rig, reads
      else ask(node, K::Property, P::SampleTime);
    };
    ask(b->space() < nodes.size() ? b->space() : b->gives()->Get(0), K::Transform);
    if (const S::StiffSolver* stiff = b->solver_as_StiffSolver())
      for (const S::StiffThing* t : *stiff->things())
        if (t->lead() < nodes.size()) ask(t->lead(), K::Transform);
    for (std::uint32_t k = 0; b->reads() && k < b->reads()->size(); ++k) {
      const S::BakeRead& r = *b->reads()->Get(k);
      if (const S::BakeWind* w = r.what_as_BakeWind()) {
        ask(w->node(), K::Property, P::Velocity), ask(w->node(), K::Property, P::Gusts), ask(w->node(), K::Paint);
      } else if (const S::BakePin* p = r.what_as_BakePin()) {
        ask(p->node(), K::Property, P::Strength);
        if (!b->solver_as_StiffSolver()) ask(p->node(), K::Property, P::Slack);
        if (p->with() < nodes.size()) p->among() ? surface(p->with()) : ask(p->with(), K::Transform);
      } else if (const S::BakeBody* q = r.what_as_BakeBody()) {
        surface(q->node());
      } else if (const S::BakeVent* v = r.what_as_BakeVent()) {
        for (const P id : {P::Velocity, P::Outward, P::Strength, P::Heat}) ask(v->node(), K::Property, id);
        ask(v->node(), K::Transform), ask(v->node(), K::Paint);
        for (std::uint32_t j = 0; v->of() && j < v->of()->size(); ++j) surface(v->of()->Get(j));
      }
    }
    while (!next.empty()) {
      const std::uint32_t at = next.front();
      next.pop_front();
      const EvalStep& step = order.order[at];
      const bool stands = step.kind == K::Transform || (step.kind == K::Property && (step.property == P::Translation || step.property == P::Rotation));
      auto of = step.kind == K::Geometry || stands ? given.find(step.node) : given.end();
      if (of != given.end() && stands != (nodes.Get(of->second)->kind_as_Bake()->solver_as_StiffSolver() != nullptr)) of = given.end();
      if (of == given.end()) {
        for (const std::uint32_t w : order.waits[at]) need(w, at);
        if (step.kind == K::Property) need_reads(roots.property(step.node, step.property), at);
        if (step.kind == K::Geometry) need_reads(roots.geometry(step.node), at);
        continue;
      }
      std::string way;
      std::set<std::uint32_t> named{step.node};
      std::int64_t by = from.at(at);
      for (; by >= 0; by = from.at(std::uint32_t(by)))
        if (const std::uint32_t n = order.order[std::size_t(by)].node; named.insert(n).second) way = called(n) + (way.empty() ? "" : ", " + way);
      const bool own = of->second == i;
      ir::Diagnostic& x = d.add(own ? ir::code("BAKE_INVALID") : ir::code("BAKE_NOT_DONE_YET"),
                                called(b->gives()->Get(0)) + " is worked out from " + asked[std::size_t(-1 - by)] + ", which goes by how large " + called(step.node) + " is and where" +
                                    (way.empty() ? "" : " (by way of " + way + ")") +
                                    (own ? ": the two would wait for each other. Say it by something that the simulation doesn't move"
                                         : ", and that is worked out itself: one simulation that goes by another's is not done yet"));
      const S::Node& n = *nodes.Get(i);
      x.node_id = n.id();
      if (const auto* p = n.provenance()) {
        if (p->file()) x.file = p->file()->str();
        x.line = p->line();
      }
      ok = false;
      break;
    }
  }
  return ok;
}

}  // namespace palladion::eval
