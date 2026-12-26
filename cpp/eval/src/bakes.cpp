#include "palladion/eval/bakes.h"

#include <algorithm>
#include <cmath>
#include <set>
#include <string>
#include <vector>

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
    const S::Bake* b = n.kind_as_Bake();
    if (!b) continue;
    if (b->step() <= 0) wrong("has steps of " + std::to_string(b->step()) + " flicks");
    if (std::uint64_t(b->steps()) + b->settle() > 10'000'000) wrong("has " + std::to_string(std::uint64_t(b->steps()) + b->settle()) + " steps");
    if (b->moments() == 0) wrong("reads the scene at no moment");
    if (!(b->carry() >= 0 && b->carry() <= 1)) wrong("feels no such share of its space's motion as it says");
    if (const S::Vec3* g = b->gravity(); g && !(std::isfinite(g->x()) && std::isfinite(g->y()) && std::isfinite(g->z()))) wrong("has a gravity that is no number");
    if (b->space() != kNone && b->space() >= count) wrong("lies in the space of " + called(b->space()));
    if (b->done() > b->steps() + 1u) wrong("has more samples than steps");

    const std::uint32_t gives = b->gives() ? b->gives()->size() : 0;
    if (!gives) wrong("gives nothing");
    std::set<std::uint32_t> own;
    for (std::uint32_t k = 0; k < gives; ++k) {
      const std::uint32_t to = b->gives()->Get(k);
      const S::Surface* f = to < count ? nodes->Get(to)->kind_as_Surface() : nullptr;
      const S::SampledMesh* s = f ? f->source_as_SampledMesh() : nullptr;
      if (!s) {
        wrong("gives " + called(to) + " its samples, which is no mesh whose points are given over time");
        continue;
      }
      if (given_by[to] != kNone) wrong("gives " + called(to) + " its samples, and so does " + called(given_by[to]));
      given_by[to] = i;
      own.insert(to);
      if (s->sample_step() != b->step()) wrong("has steps of " + std::to_string(b->step()) + " flicks, and " + called(to) + " samples " + std::to_string(s->sample_step()) + " flicks apart");
      if (s->between() != S::ShapeBetween::Carried) wrong("gives " + called(to) + " its samples, whose points must be carried from one to the next");
      const std::uint32_t there = s->samples() ? s->samples()->size() : 0;
      if (there != std::max(b->done(), 1u)) wrong("has " + std::to_string(b->done()) + " samples, and " + called(to) + " " + std::to_string(there));
    }

    if (const S::ClothSolver* cloth = b->solver_as_ClothSolver()) {
      if (!cloth->parts() || cloth->parts()->size() != gives) wrong("is of " + std::to_string(cloth->parts() ? cloth->parts()->size() : 0) + " cloths, and gives " + std::to_string(gives) + " things");
      if (!(cloth->calm() >= 0) || !std::isfinite(cloth->calm())) wrong("starts calm for no such time as it says");
      for (std::uint32_t k = 0; cloth->parts() && k < cloth->parts()->size(); ++k) {
        const S::ClothPart& p = *cloth->parts()->Get(k);
        const std::string which = "cloth " + std::to_string(k) + " ";
        if (!p.pattern() || !p.start()) wrong(which + "has no pattern or no start");
        const S::Fabric* f = p.fabric();
        const auto over = [](double v) { return std::isfinite(v) && v > 0; };
        const auto not_below = [](double v) { return std::isfinite(v) && v >= 0; };
        if (!f || !over(f->weight()) || !over(f->stretch_warp()) || !over(f->stretch_weft()) || !over(f->shear()) || !not_below(f->bend_warp()) ||
            !not_below(f->bend_weft()) || !not_below(f->friction()) || !not_below(f->loss()))
          wrong(which + "is of no fabric there is: its weight and what stretches and shears it are above 0, and the rest not below");
      }
    } else {
      wrong("has no solver");
    }

    for (std::uint32_t k = 0; b->reads() && k < b->reads()->size(); ++k) {
      const S::BakeRead& r = *b->reads()->Get(k);
      const std::string which = "reads (" + std::to_string(k) + ") ";
      if (r.to() != kNone && r.to() >= gives) wrong(which + "something for a thing that it doesn't give");
      if (const S::BakeWind* w = r.what_as_BakeWind()) {
        if (w->node() >= count || !nodes->Get(w->node())->kind_as_Wind()) wrong(which + called(w->node()) + " as a wind");
      } else if (const S::BakePin* p = r.what_as_BakePin()) {
        if (p->node() >= count || !nodes->Get(p->node())->kind_as_Pin()) wrong(which + called(p->node()) + " as a pin");
        if (!p->points()) wrong(which + "a pin that holds no points");
        if (r.to() == kNone && gives > 1) wrong(which + "a pin without the thing whose points it holds");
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

}  // namespace palladion::eval
