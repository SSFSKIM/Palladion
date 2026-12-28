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
#include "palladion/eval/tables.h"
#include "step_stage_impl.h"

namespace palladion::eval {

namespace S = schema;

namespace {
/// Whether a node goes with one of a stiff run's things.
bool goes_with(const S::Composition& comp, const S::Bake* run, std::uint32_t node) {
  const S::StiffSolver* stiff = run ? run->solver_as_StiffSolver() : nullptr;
  for (std::int64_t a = stiff && stiff->things() && node < comp.nodes()->size() ? std::int64_t(node) : -1; a >= 0; a = comp.nodes()->Get(std::uint32_t(a))->parent())
    if (std::ranges::any_of(*stiff->things(), [&](const S::StiffThing* t) { return t->within() == a; })) return true;
  return false;
}
/// Whether a surface is one of a stiff run's things.
bool has(const S::Bake* run, std::uint32_t surface) {
  const S::StiffSolver* stiff = run ? run->solver_as_StiffSolver() : nullptr;
  return stiff && stiff->things() && std::ranges::any_of(*stiff->things(), [&](const S::StiffThing* t) { return t->of() && std::ranges::find(*t->of(), surface) != t->of()->end(); });
}
}  // namespace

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
      if (!not_below(v->patches()) || v->patches() > 1) wrong("has patches that are not a number from 0 to 1");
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

    if (b->with() != kNone) {
      const S::Bake* w = b->with() < count ? nodes->Get(b->with())->kind_as_Bake() : nullptr;
      if ((!b->solver_as_ClothSolver() && !b->solver_as_LiquidSolver()) || !w || !w->solver_as_StiffSolver()) wrong("is worked out with " + called(b->with()) + ", and only a cloth or a liquid is, with stiff bodies");
      else if (w->step() != b->step() || w->steps() != b->steps() || w->begin() != b->begin() || w->moments() != b->moments() || w->metres() != b->metres())
        wrong("is worked out with " + called(b->with()) + ", which goes in other steps");
    }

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
      if (const S::LiquidSolver* liquid = b->solver_as_LiquidSolver(); liquid && liquid->sea() && k == 1) {  // how high a part of a sea stands
        const S::SampledField* t = to < count ? nodes->Get(to)->kind_as_SampledField() : nullptr;
        std::uint32_t there = 0, sampled = 0;
        bool three = true;
        for (std::uint32_t j = 0; t && t->samples() && j < t->samples()->size(); ++j) there += t->samples()->Get(j)->count();
        for (std::uint32_t j = 0; t && t->columns() && j < t->columns()->size(); ++j)
          if (const S::Column& c = *t->columns()->Get(j); c.source() == S::ColumnSource::Sampled) ++sampled, three = three && c.kind() == S::ColumnKind::Number && c.width() == 3;
        if (!t || to != liquid->sea()->top() || !t->axes() || t->axes()->size() != 2 || sampled != 1 || !three) {
          wrong("gives " + called(to) + " how high its water stands, which is no field of two axes with one Sampled column of three numbers");
          continue;
        }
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
      if (b->solver_as_LiquidSolver()) {
        if (s->mesh()) wrong("gives " + called(to) + " its samples, and those of a liquid have faces of their own");
        continue;
      }
      if (!s->mesh()) wrong("gives " + called(to) + " its samples, which has no mesh");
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
    } else if (const S::LiquidSolver* liquid = b->solver_as_LiquidSolver()) {
      if (b->space() != kNone) wrong("is of a liquid in the space of " + called(b->space()) + ", and a liquid lies in the scene");
      const S::LiquidSea* sea = liquid->sea();
      if (gives != (sea ? 3u : 1u)) wrong(sea ? "is of a part of a sea, and gives not three things, its surface, how high it stands, and what of it is thin" : "is of one liquid, and gives " + std::to_string(gives) + " things");
      if (!over(liquid->cell()) || !over(liquid->weight()) || !not_below(liquid->tension()) || !not_below(liquid->thick()) || !(std::abs(liquid->wets()) <= 1)) wrong("is of no liquid there is: its cells and its weight are above 0, its tension and its thickness not below 0, and what it wets lies between -1 and 1");
      if (const S::HeapStuff* h = liquid->heap()) {
        for (const double v : {h->friction(), h->cohesion(), h->pull(), h->cap(), h->hard(), h->brittle(), h->lump(), h->rough(), h->clings()})
          if (!not_below(v)) wrong("is of no heap there is: its strengths are not below 0");
        if (sea) wrong("is a part of a sea, and of what keeps its shape");
      }
      if (sea) {
        std::uint32_t lots = sea->lots() ? sea->lots()->size() : 0;
        if (!std::isfinite(sea->level()) || !over(sea->depth()) || !not_below(sea->high()) || !number(sea->wide()) || !(sea->wide()->x() > 0 && sea->wide()->y() > 0 && sea->wide()->z() > 0)) wrong("is a part of no sea there is: its depth and its box are above 0");
        if (liquid->fills() && liquid->fills()->size()) wrong("is a part of a sea, and fills something");
        if (lots > 12) wrong("is a part of a sea of " + std::to_string(lots) + " lots of waves, and there are 12 at most");
        if (lots && !sea->waves()) wrong("is a part of a sea whose waves it doesn't say");
        if (!sea->of() || sea->of()->size() != 4 + 2 * lots) wrong("is a part of a sea, and says not how it goes by a Tracker for each number");
        for (std::uint32_t j = 0; sea->of() && j < sea->of()->size(); ++j)
          if (const std::uint32_t of = sea->of()->Get(j); of >= count || !nodes->Get(of)->kind_as_Tracker()) wrong("goes in a sea by the value of " + called(of) + ", which has none");
      }
      if (!sea && (!liquid->fills() || !liquid->fills()->size()) && (!b->reads() || std::ranges::none_of(*b->reads(), [](const S::BakeRead* r) { return r->what_as_BakeVent() != nullptr; }))) wrong("is of a liquid that is nowhere as it begins");
      for (std::uint32_t k = 0; liquid->fills() && k < liquid->fills()->size(); ++k) {
        const S::LiquidFill& f = *liquid->fills()->Get(k);
        if (!f.of() || !f.of()->size()) wrong("fills nothing");
        for (std::uint32_t i = 0; f.of() && i < f.of()->size(); ++i)
          if (const std::uint32_t of = f.of()->Get(i); of >= count || !nodes->Get(of)->kind_as_Surface() || own.contains(of)) wrong("fills " + called(of) + ", which is no surface that holds something");
        if (!not_below(f.litres()) || !(f.level() >= 0 && f.level() <= 1)) wrong("fills something with no amount there is: litres not below 0, or a level from 0 to 1");
      }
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
      for (std::uint32_t k = 0; stiff->joints() && k < stiff->joints()->size(); ++k) {
        const S::StiffJoint& q = *stiff->joints()->Get(k);
        const std::string which = "joint " + std::to_string(k) + " ";
        const auto has = [&](std::uint32_t within, std::uint32_t row) {
          return stiff->things() && std::ranges::any_of(*stiff->things(), [&](const S::StiffThing* t) {
                   return t->within() == within && (t->lead() != kNone ? row == kNone : row != kNone && t->rows() && std::find(t->rows()->begin(), t->rows()->end(), row) != t->rows()->end());
                 });
        };
        if (!has(q.a(), q.a_row())) wrong(which + "holds " + called(q.a()) + (q.a_row() == kNone ? "" : ", copy " + std::to_string(q.a_row())) + ", which is none of its things");
        if (q.b_row() != kNone && !has(q.b(), q.b_row())) wrong(which + "holds something to copy " + std::to_string(q.b_row()) + " of " + called(q.b()) + ", which is none of its things");
        if (q.b() != kNone && (q.b() >= count || (q.b() == q.a() && q.b_row() == q.a_row()))) wrong(which + "holds " + called(q.a()) + " to " + called(q.b()));
        if (!q.places()) wrong(which + "holds at no place");
        if (q.way() && !number(q.way())) wrong(which + "breaks along no way there is");
        if (!not_below(q.slack()) || !not_below(q.bears()) || !not_below(q.knock()) || !not_below(q.slows()) || !not_below(q.area()) || !(q.eases() >= 0 && q.eases() < 1) || (q.knock() > 0 && !(q.area() > 0))) wrong(which + "has a slack, a strength, an area or a loss that is less than nothing");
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
        if (!b->solver_as_GasSolver() && !b->solver_as_LiquidSolver()) wrong(which + "a vent, out of which only smoke comes, or a liquid");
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

// ---- What goes by what a run gives ---------------------------------------------------------------------------------------

struct RunReach::Impl {
  const S::Composition& comp;
  const Graph& graph;
  const ReadGraph& order;
  const ValueRoots roots;
  std::vector<char> reading;             // of each expression, whether it holds a Read
  std::vector<std::uint32_t> of_rows;    // of each expression, 1 and the run whose rows it holds, or 0; empty: none does
  std::vector<std::uint32_t> told_rows;  // the same of each read of a rig's number, by what the rig is told; empty: none is
  std::map<std::uint32_t, std::uint32_t> tables;  // of each table that a run gives, that run
  std::map<std::uint32_t, std::uint32_t> given;  // what is worked out, and by which run: a shape, or where a thing is
  std::set<std::uint32_t> held;          // of those things, the ones that go as their lead does while something holds them

  Impl(const S::Composition& c, const Graph& g, const ReadGraph& o) : comp(c), graph(g), order(o), roots(c), reading(reading_nodes(g)) {
    const auto& nodes = *comp.nodes();
    for (std::uint32_t i = 0; i < nodes.size(); ++i) {
      const S::Bake* b = nodes.Get(i)->kind_as_Bake();
      if (!b) continue;
      const S::StiffSolver* stiff = b->solver_as_StiffSolver();
      const S::LiquidSolver* liquid = b->solver_as_LiquidSolver();
      for (const std::uint32_t g : *b->gives()) (stiff || (liquid && liquid->sea() && g == liquid->sea()->top()) ? tables : given)[g] = i;
      if (!stiff) continue;
      for (const S::StiffThing* t : *stiff->things()) {
        given[t->within()] = i;
        if (t->lead() < nodes.size())
          for (const std::uint32_t r : reads_of(graph, roots.property(t->within(), S::PropertyId::Translation), reading))
            if (comp.reads()->Get(r)->node() == t->lead()) held.insert(t->within());
      }
    }
    if (tables.empty() || !comp.column_reads() || !comp.column_reads()->size()) return;
    for (bool more = true; more;) {  // a rig may be told where another's bone is
      more = false;
      of_rows.assign(graph.nodes.size(), 0);  // operands precede their users
      for (std::uint32_t i = 0; i < graph.nodes.size(); ++i) {
        const ExprNode& n = graph.nodes[i];
        if ((n.op == ExprOp::Column || n.op == ExprOp::Field) && n.index < comp.column_reads()->size())
          if (const auto t = tables.find(comp.column_reads()->Get(n.index)->table()); t != tables.end()) of_rows[i] = 1 + t->second;
        if (n.op == ExprOp::Read && n.index < told_rows.size()) of_rows[i] = told_rows[n.index];
        for (const std::uint32_t o : n.operands()) of_rows[i] = std::max(of_rows[i], of_rows[o]);
      }
      for (std::uint32_t r = 0; comp.reads() && r < comp.reads()->size(); ++r) {
        const S::Read& read = *comp.reads()->Get(r);
        const S::Rig* rig = read.channel() == S::ReadChannel::RigNumber ? nodes.Get(read.node())->kind_as_Rig() : nullptr;
        const auto inputs = rig && rig->values() && rig->values()->outputs() ? rig_inputs(*rig, read.component()) : std::nullopt;
        for (std::size_t k = 0; inputs && k < inputs->size(); ++k)
          if (const std::uint32_t input = (*inputs)[k]; input < rig->values()->outputs()->size())
            if (const std::uint32_t rows = of_rows[rig->values()->outputs()->Get(input)]; told_rows.empty() ? rows > 0 : rows > told_rows[r]) {
              told_rows.resize(comp.reads()->size());
              told_rows[r] = rows, more = true;
            }
      }
    }
  }
  std::string called(std::uint32_t i) const {
    const S::Node& n = *comp.nodes()->Get(i);
    return (n.type_name() ? n.type_name()->str() : std::string(S::EnumNameNodeKind(n.kind_type()))) + (n.key() ? "[" + n.key()->str() + "]" : "") + " (node " + std::to_string(i) + ")";
  }
  bool stiff(std::uint32_t run) const { return comp.nodes()->Get(run)->kind_as_Bake()->solver_as_StiffSolver() != nullptr; }
};

namespace {
using K = EvalStep::Kind;
using P = S::PropertyId;

/// A walk back from what is asked for, through all that it is made of, to the first thing that a run gives.
struct Walk {
  const RunReach::Impl& e;
  /// The run of a thing: what leads it may go by it if it is held at first, and by others of the run that are (led_by_others).
  std::uint32_t run = 0xFFFFFFFFu;

  std::map<std::uint32_t, std::int64_t> from{};  // of each step that is needed, what needs it; -1 - k: what was asked for k-th
  std::deque<std::uint32_t> next{};
  std::int64_t asked = 0;

  void need(std::uint32_t step, std::int64_t by) {
    if (from.try_emplace(step, by).second) next.push_back(step);
  }
  /// The reads that expressions hold, those that a clip takes once too; the run whose rows they hold, if any, as 1 and its node.
  std::uint32_t expressions(std::span<const std::uint32_t> of, std::int64_t by) {
    std::uint32_t rows = 0;
    bool reads = false;
    for (const std::uint32_t x : of) {
      if (x >= e.reading.size()) continue;
      reads = reads || e.reading[x];
      if (!e.of_rows.empty()) rows = std::max(rows, e.of_rows[x]);
    }
    if (reads)
      for (const std::uint32_t r : reads_of(e.graph, of, e.reading))
        for (const std::uint32_t step : e.order.read_steps[r]) need(step, by);
    return rows;
  }
  /// Of a read that the composition declares; the run whose rows it holds itself, as above.
  std::uint32_t read(std::uint32_t r, std::int64_t by) {
    for (const std::uint32_t step : e.order.read_steps[r]) need(step, by);
    return r < e.told_rows.size() ? e.told_rows[r] : 0;
  }
  /// What it comes to, and by which of what was asked for; the nodes between them, first to last.
  struct Met { std::uint32_t run, node; std::int64_t asked; bool rows; std::vector<std::uint32_t> way; };
  std::optional<Met> go() {
    while (!next.empty()) {
      const std::uint32_t at = next.front();
      next.pop_front();
      const EvalStep& step = e.order.order[at];
      const bool place = step.kind == K::Property && (step.property == P::Translation || step.property == P::Rotation), stands = step.kind == K::Transform || place;
      auto of = step.kind == K::Geometry || stands ? e.given.find(step.node) : e.given.end();
      if (of != e.given.end() && stands != e.stiff(of->second)) of = e.given.end();
      const bool passes = of != e.given.end() && of->second == run && e.held.count(step.node);
      if (of != e.given.end() && !passes) return met(at, of->second, false);
      for (const std::uint32_t w : e.order.waits[at]) need(w, at);
      std::uint32_t rows = 0;
      if (step.kind == K::Property) rows = expressions(e.roots.property(step.node, step.property), at);
      if (step.kind == K::Geometry) rows = expressions(e.roots.geometry(step.node), at);
      if (rows && !passes) return met(at, rows - 1, true);
    }
    return std::nullopt;
  }
  Met met(std::uint32_t at, std::uint32_t of, bool rows) const {
    Met out{of, e.order.order[at].node, 0, rows, {}};
    std::set<std::uint32_t> named{out.node};
    std::int64_t by = from.at(at);
    for (; by >= 0; by = from.at(std::uint32_t(by)))
      if (const std::uint32_t n = e.order.order[std::size_t(by)].node; named.insert(n).second) out.way.insert(out.way.begin(), n);
    out.asked = -1 - by;
    return out;
  }
};
/// "goes by where Ball (node 4) is"
std::string goes_by(const RunReach::Impl& e, const Walk::Met& m) {
  std::string way;
  for (const std::uint32_t n : m.way) way += (way.empty() ? "" : ", ") + e.called(n);
  return "goes by " + (m.rows ? "the rows of " + e.called(m.run) + " in " + e.called(m.node) : (e.stiff(m.run) ? "where " + e.called(m.node) + " is" : "how large " + e.called(m.node) + " is and where")) +
         (way.empty() ? "" : " (by way of " + way + ")");
}
void at_node(const S::Composition& comp, std::uint32_t node, ir::Diagnostic& x) {
  const S::Node& n = *comp.nodes()->Get(node);
  x.node_id = n.id();
  if (const auto* p = n.provenance()) {
    if (p->file()) x.file = p->file()->str();
    x.line = p->line();
  }
}
}  // namespace

RunReach::RunReach(const S::Composition& comp, const Graph& graph, const ReadGraph& order) : impl_(std::make_unique<Impl>(comp, graph, order)) {}
RunReach::~RunReach() = default;
std::optional<std::string> RunReach::from(std::span<const std::uint32_t> positions) const {
  if (impl_->given.empty() || impl_->order.waits.empty()) return std::nullopt;
  Walk walk{*impl_};
  for (const std::uint32_t p : positions) walk.need(p, -1);
  const auto met = walk.go();
  return met ? std::optional(goes_by(*impl_, *met)) : std::nullopt;
}
std::optional<std::string> RunReach::of_read(std::uint32_t read) const {
  if (impl_->given.empty() || impl_->order.waits.empty()) return std::nullopt;
  if (read < impl_->told_rows.size() && impl_->told_rows[read]) return goes_by(*impl_, {impl_->told_rows[read] - 1, impl_->comp.reads()->Get(read)->node(), 0, true, {}});
  return from(impl_->order.read_steps[read]);
}

std::vector<std::vector<LedBy>> led_by_others(const SceneEvaluator& scene, std::uint32_t run) {
  const SceneEvaluator::Impl& of = impl_of(scene);
  const S::Composition& comp = *of.pkg->composition();
  const auto& things = *comp.nodes()->Get(run)->kind_as_Bake()->solver_as_StiffSolver()->things();
  std::vector<std::vector<LedBy>> out(things.size());
  if (!of.clip_graph || of.clip_graph->steps().waits.empty()) return out;
  const ClipGraph& clips = *of.clip_graph;
  const ReadGraph& order = clips.steps();
  const RunReach::Impl e(comp, of.graph, order);
  for (std::uint32_t k = 0; k < things.size(); ++k) {
    if (things.Get(k)->lead() >= comp.nodes()->size()) continue;
    std::map<std::uint32_t, std::int64_t> until;  // of each step that it goes by, up to when: what a clip takes once, as it starts
    std::deque<std::uint32_t> next;
    const auto need = [&](std::uint32_t step, std::int64_t when) {
      const auto [at, fresh] = until.try_emplace(step, when);
      if (!fresh && at->second >= when) return;
      at->second = when, next.push_back(step);
    };
    need(order.position[step_index(things.Get(k)->lead(), K::Transform)], LedBy::kAlways);
    while (!next.empty()) {
      const std::uint32_t at = next.front();
      next.pop_front();
      const EvalStep& step = order.order[at];
      const std::int64_t when = until.at(at);
      for (const std::uint32_t w : order.waits[at]) need(w, when);
      const std::int32_t t = step.kind == K::Property ? clips.track_of(step.node, step.property) : -1;
      if (t < 0) continue;
      for (const ClipGraph::Clip& c : clips.tracks()[std::size_t(t)].clips)
        for (const std::uint32_t r : c.captured)
          for (const std::uint32_t w : order.read_steps[r]) need(w, std::min(when, of.grid.frame_start(c.start)));
    }
    for (const auto& [step, when] : until)
      if (const EvalStep& s = order.order[step]; s.kind == K::Transform && s.node != things.Get(k)->within() && e.held.count(s.node) && e.given.at(s.node) == run) out[k].push_back({s.node, when});
  }
  return out;
}

bool check_bake_reads(const S::ScenePackage& pkg, const Graph& graph, const ReadGraph& order, ir::Diagnostics& d) {
  const S::Composition& comp = *pkg.composition();
  if (order.waits.empty()) return true;  // nothing reads anything, as where there is no node
  const auto& nodes = *comp.nodes();
  if (std::ranges::none_of(nodes, [](const S::Node* n) { return n->kind_as_Bake() != nullptr; })) return true;
  const RunReach::Impl e(comp, graph, order);
  const TimeDomains times = TimeDomains::of_composition(comp);
  bool ok = true;
  struct Asked { std::uint32_t node; K kind; P id; bool time, copies = false; };
  for (std::uint32_t i = 0; i < nodes.size(); ++i) {
    const S::Bake* b = nodes.Get(i)->kind_as_Bake();
    if (!b) continue;
    std::vector<Asked> asked;
    std::optional<Walk::Met> rows;  // what was asked for holds a run's rows itself
    Walk walk{e};
    const auto expressions = [&](std::span<const std::uint32_t> of) {
      if (const std::uint32_t r = walk.expressions(of, -std::int64_t(asked.size())); r && !rows) rows = {r - 1, asked.back().node, std::int64_t(asked.size()) - 1, true, {}};
    };
    const auto ask = [&](std::uint32_t node, K kind, P id = {}) {
      asked.push_back({node, kind, id, false});
      walk.need(order.position[step_index(node, kind, id)], -std::int64_t(asked.size()));
      std::vector<std::uint32_t> time;
      times.add_times(comp, node, time);
      if (time.empty()) return;
      asked.push_back({node, kind, id, true});
      expressions(time);
    };
    const auto formula = [&](const S::Surface& s) { return s.source_as_ParametricSurface() || s.source_as_SkinnedMesh(); };  // its points go by what its formula, or its rig, reads
    std::set<std::uint32_t> copied;  // the Copies that were asked for
    const auto surface = [&](std::uint32_t node) {
      ask(node, K::Transform);
      for (std::int64_t a = node; a >= 0; a = nodes.Get(std::uint32_t(a))->parent()) {
        if (!nodes.Get(std::uint32_t(a))->kind_as_Copies() || !copied.insert(std::uint32_t(a)).second) continue;
        const RowSources from = row_sources(comp, graph, std::uint32_t(a), false);
        asked.push_back({std::uint32_t(a), K::Geometry, {}, false, true});
        expressions(from.outputs);
        for (const std::uint32_t t : from.tables)
          if (const auto of = e.tables.find(t); of != e.tables.end() && !rows) rows = {of->second, std::uint32_t(a), std::int64_t(asked.size()) - 1, true, {}};
        for (const std::uint32_t t : from.tables) ask(t, K::Property, P::SampleTime);
      }
      if (formula(*nodes.Get(node)->kind_as_Surface())) ask(node, K::Geometry);
      else ask(node, K::Property, P::SampleTime);
    };
    const auto refused = [&](const std::optional<Walk::Met>& met) {
      if (!met) return false;
      const Asked& a = asked[std::size_t(met->asked)];
      const std::string what = a.time ? "the time of " + e.called(a.node)
                               : a.copies ? "where the copies of " + e.called(a.node) + " are"
                               : a.kind == K::Property ? std::string("the ") + S::EnumNamePropertyId(a.id) + " of " + e.called(a.node)
                               : a.kind == K::Transform ? "where " + e.called(a.node) + " is"
                               : a.kind == K::Geometry  ? "the shape of " + e.called(a.node)
                                                        : "whether " + e.called(a.node) + " is there";
      const bool own = met->run == i;
      at_node(comp, i, d.add(own ? ir::code("BAKE_INVALID") : ir::code("BAKE_NOT_DONE_YET"),
                             e.called(b->gives()->Get(0)) + " is worked out from " + what + ", which " + goes_by(e, *met) +
                                 (own ? ": the two would wait for each other. Say it by something that the simulation doesn't move"
                                      : ", and that is worked out itself: one simulation that goes by another's is not done yet")));
      ok = false;
      return true;
    };
    ask(b->space() < nodes.size() ? b->space() : b->gives()->Get(0), K::Transform);
    bool one = false;
    if (const S::StiffSolver* stiff = b->solver_as_StiffSolver())
      for (std::uint32_t k = 0; k < stiff->things()->size() && !one; ++k) {
        const S::StiffThing& t = *stiff->things()->Get(k);
        for (const P id : {P::Scale, P::Skew}) ask(t.within(), K::Property, id);
        for (std::int64_t a = t.within(); a >= 0; a = nodes.Get(std::uint32_t(a))->parent()) ask(std::uint32_t(a), K::Property, P::Visible);
        for (const std::uint32_t look : *t.of()) {
          for (std::uint32_t a = look; a != t.within(); a = std::uint32_t(nodes.Get(a)->parent()))
            for (const P id : kTransformProps) ask(a, K::Property, id);
          asked.push_back({look, K::Geometry, {}, false});
          if (formula(*nodes.Get(look)->kind_as_Surface())) expressions(e.roots.geometry(look));  // where it is, is the thing's
          else ask(look, K::Property, P::SampleTime);
        }
        if (t.lead() >= nodes.size()) continue;
        // While it is held it goes with its lead, so that may go by it: a move from where it is.
        Walk lead{e, i};
        asked.push_back({t.lead(), K::Transform, {}, false});
        lead.need(order.position[step_index(t.lead(), K::Transform)], -std::int64_t(asked.size()));
        one = refused(lead.go());
      }
    if (one) continue;
    const S::Bake* const beside = b->with() < nodes.size() ? nodes.Get(b->with())->kind_as_Bake() : nullptr;  // what moves it moves this
    for (std::uint32_t k = 0; b->reads() && k < b->reads()->size(); ++k) {
      const S::BakeRead& r = *b->reads()->Get(k);
      if (const S::BakeWind* w = r.what_as_BakeWind()) {
        ask(w->node(), K::Property, P::Velocity), ask(w->node(), K::Property, P::Gusts), ask(w->node(), K::Paint);
      } else if (const S::BakePin* p = r.what_as_BakePin()) {
        ask(p->node(), K::Property, P::Strength);
        if (!b->solver_as_StiffSolver()) ask(p->node(), K::Property, P::Slack);
        if (p->with() < nodes.size() && !goes_with(comp, beside, p->with())) p->among() ? surface(p->with()) : ask(p->with(), K::Transform);
      } else if (const S::BakeBody* q = r.what_as_BakeBody()) {
        if (!has(beside, q->node())) surface(q->node());
      } else if (const S::BakeVent* v = r.what_as_BakeVent()) {
        for (const P id : {P::Velocity, P::Outward, P::Strength, P::Heat}) ask(v->node(), K::Property, id);
        ask(v->node(), K::Transform), ask(v->node(), K::Paint);
        for (std::uint32_t j = 0; v->of() && j < v->of()->size(); ++j) surface(v->of()->Get(j));
      }
    }
    if (const S::LiquidSolver* liquid = b->solver_as_LiquidSolver())
      for (std::uint32_t k = 0; liquid->fills() && k < liquid->fills()->size(); ++k)
        for (const std::uint32_t of : *liquid->fills()->Get(k)->of())
          if (!has(beside, of)) surface(of);
    if (const S::LiquidSolver* liquid = b->solver_as_LiquidSolver(); liquid && liquid->sea())
      for (const std::uint32_t of : *liquid->sea()->of()) ask(of, K::Property, P::Value);
    if (!refused(rows)) refused(walk.go());
  }
  // What takes steps, or springs, is worked out before any run is.
  for (std::uint32_t t = 0; comp.tracks() && t < comp.tracks()->size(); ++t) {
    const S::Track& track = *comp.tracks()->Get(t);
    const S::Clip* steps = nullptr;
    for (std::uint32_t c = 0; track.clips() && c < track.clips()->size() && !steps; ++c)
      if (track.clips()->Get(c)->content_as_StepClip() || track.clips()->Get(c)->content_as_Spring()) steps = track.clips()->Get(c);
    if (!steps || track.node() >= nodes.size()) continue;
    std::uint32_t run = 0xFFFFFFFFu;  // of what is held at first, the way it is led
    for (const auto& [within, by] : e.given)
      if (e.held.count(within))
        for (const S::StiffThing* thing : *nodes.Get(by)->kind_as_Bake()->solver_as_StiffSolver()->things())
          if (thing->lead() == track.node()) run = by;
    Walk walk{e, run};
    std::optional<Walk::Met> met;
    const auto holds = [&](std::span<const std::uint32_t> of) {
      if (const std::uint32_t r = walk.expressions(of, -1); r && !met) met = {r - 1, track.node(), 0, true, {}};
    };
    holds(e.roots.property(track.node(), track.property()));
    for (const S::Clip* c : *track.clips()) {
      const S::StepClip* s = c->content_as_StepClip();
      if (s && s->step() && s->step()->outputs()) holds({s->step()->outputs()->data(), s->step()->outputs()->size()});
      for (std::uint32_t k = 0; s && s->reads() && k < s->reads()->size(); ++k)
        if (const std::uint32_t r = s->reads()->Get(k)->read(); r < order.read_steps.size())
          if (const std::uint32_t told = walk.read(r, -1); told && !met) met = {told - 1, track.node(), 0, true, {}};
    }
    if (!met) met = walk.go();
    if (!met) continue;
    ir::Diagnostic& x = d.add(ir::code("BAKE_NOT_DONE_YET"), "the " + std::string(S::EnumNamePropertyId(track.property())) + " of " + e.called(track.node()) + " " + goes_by(e, *met) + ", which a simulation works out, and it takes steps, by a spring or an updater, that are worked out before: " + RunReach::kSay);
    at_node(comp, track.node(), x);
    if (const auto* p = steps->provenance()) {
      if (p->file()) x.file = p->file()->str();
      x.line = p->line();
    }
    ok = false;
  }
  return ok;
}

}  // namespace palladion::eval
