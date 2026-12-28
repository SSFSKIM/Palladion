#include "palladion/eval/finish.h"

#include <algorithm>
#include <cmath>
#include <string_view>
#include <vector>

#include "palladion/eval/properties.h"

namespace palladion::eval {
namespace {

namespace S = schema;
using P = S::PropertyId;

bool of_finish(P p) { return (p >= P::Bloom && p <= P::Exposure) || p == P::Glare || p == P::Vignette || p == P::ContrastColor; }

/// The FrameFinish node that the composition names, or none.
const S::Node* named(const S::Composition& comp) {
  const auto* nodes = comp.nodes();
  return nodes && comp.finish() < nodes->size() && nodes->Get(comp.finish())->kind_as_FrameFinish() ? nodes->Get(comp.finish()) : nullptr;
}

/// Whether property `p` of the finish is the constant `v` in each component, for good: what the node states, or its base.
bool always(const S::Composition& comp, P p, double v) {
  const S::Node* n = named(comp);
  if (!n) return true;
  if (const auto* tracks = comp.tracks())
    for (const S::Track* t : *tracks)
      if (t->node() == comp.finish() && t->property() == p && t->clips() && t->clips()->size()) return false;
  if (const auto* props = n->properties())
    for (const S::Property* x : *props)
      if (x->id() == p) {
        const S::Constant* c = x->value_as_Constant();
        if (!c || !c->values()) return false;
        return std::ranges::all_of(*c->values(), [&](double got) { return got == v; });
      }
  const PropertyInfo& info = *property_info(p);
  for (std::size_t k = 0; k < info.components; ++k)
    if (info.unset[k] != v) return false;
  return true;
}

}  // namespace

bool check_finish(const S::ScenePackage& pkg, ir::Diagnostics& d) {
  const S::Composition* comp = pkg.composition();
  const auto* nodes = comp ? comp->nodes() : nullptr;
  if (!nodes) return true;
  constexpr std::uint32_t kNone = 0xFFFFFFFFu;
  bool ok = true;
  const auto refuse = [&](const ir::DiagnosticCode& code, std::uint32_t i, const std::string& what) {
    ok = false;
    const bool known = i < nodes->size();
    ir::Diagnostic& x = d.add(code, (known ? "node " + std::to_string(i) + " (" + S::EnumNameNodeKind(nodes->Get(i)->kind_type()) + ")" : "node " + std::to_string(i) + ", which the composition does not have,") + what);
    if (!known) return;
    x.node_id = nodes->Get(i)->id();
    if (const auto* p = nodes->Get(i)->provenance()) {
      if (p->file()) x.file = p->file()->str();
      x.line = p->line();
    }
  };
  if (comp->finish() != kNone && !named(*comp)) refuse(ir::code("FINISH_INVALID"), comp->finish(), " is named as the scene's finish, and is none");
  const auto parent = [&](std::uint32_t i) { return nodes->Get(i)->parent() < std::int32_t(i) ? nodes->Get(i)->parent() : -1; };
  std::uint32_t roots = 0;
  for (std::uint32_t i = 0; i < nodes->size(); ++i) roots += parent(i) < 0;
  for (std::uint32_t i = 0; i < nodes->size(); ++i) {
    const S::Node& n = *nodes->Get(i);
    const std::int32_t up = parent(i);
    if (up >= 0 && nodes->Get(std::uint32_t(up))->kind_as_FrameFinish()) refuse(ir::code("FINISH_INVALID"), i, " lies under a finish, which holds nothing");
    if (!n.kind_as_FrameFinish() || comp->laid_for()) continue;  // that of a view's scene is the frame's which shows it, and was checked there
    if (i != comp->finish())
      refuse(ir::code("FINISH_INVALID"), i, comp->finish() == kNone ? " is not named as the scene's finish, so it would do nothing"
                                                          : " is a second finish: the scene's is node " + std::to_string(comp->finish()) + ", and it has one");
    if (up >= 0 && (roots > 1 || parent(std::uint32_t(up)) >= 0 || nodes->Get(std::uint32_t(up))->kind_type() != S::NodeKind::Group))
      refuse(ir::code("FINISH_INVALID"), i, " lies in node " + std::to_string(up) + " (" + S::EnumNameNodeKind(nodes->Get(std::uint32_t(up))->kind_type()) +
                                      "): a finish is the whole picture's, and stands at the root of the scene");
    const auto wrong = [&](P p) { refuse(ir::code("FINISH_INVALID"), i, " states " + std::string(property_info(p)->name) + ", which a finish does not have"); };
    if (const auto* props = n.properties())
      for (const S::Property* p : *props)
        if (property_info(p->id()) && !of_finish(p->id())) wrong(p->id());
        else if (const S::Constant* c = p->value_as_Constant(); c && c->values() && !std::ranges::all_of(*c->values(), [](double v) { return std::isfinite(v); }))
          refuse(ir::code("FINISH_INVALID"), i, " states " + std::string(property_info(p->id())->name) + ", which is no finite number");
    if (const auto* tracks = comp->tracks())
      for (const S::Track* t : *tracks)
        if (t->node() == i && property_info(t->property()) && !of_finish(t->property())) wrong(t->property());
  }
  // What is fixed to the frame.
  if (!ok || !named(*comp)) return ok;
  std::vector<char> over(nodes->size(), 0), alone(nodes->size(), 0);  // and under a group that blends by itself
  if (const auto* list = named(*comp)->kind_as_FrameFinish()->over())
    for (flatbuffers::uoffset_t k = 0; k < list->size(); ++k) {
      const std::uint32_t i = list->Get(k);
      if (i >= nodes->size()) refuse(ir::code("FINISH_INVALID"), i, " is said to lie over the finish");
      else if (k && i <= list->Get(k - 1)) refuse(ir::code("FINISH_INVALID"), i, " is out of order among what lies over the finish");
      else over[i] = 1;
    }
  for (std::uint32_t i = 0; i < nodes->size(); ++i) {
    const S::Node& n = *nodes->Get(i);
    const std::int32_t up = parent(i);
    if (i == comp->view_group() && over[i]) refuse(ir::code("FINISH_INVALID"), i, " is the camera's group, and is said to be fixed to the frame");
    if (over[i])
      for (std::int32_t a = up; a >= 0; a = parent(std::uint32_t(a)))
        if (over[std::size_t(a)] || std::uint32_t(a) == comp->view_group()) {
          refuse(ir::code("FINISH_INVALID"), i, " is said to lie over the finish, and lies in node " + std::to_string(a) + (over[std::size_t(a)] ? ", which is said to already" : ", the camera's group"));
          break;
        }
  }
  if (!ok) return ok;
  for (std::uint32_t i = 0; i < nodes->size(); ++i) {
    const S::Node& n = *nodes->Get(i);
    const std::int32_t up = parent(i);
    over[i] = over[i] || (up >= 0 && over[std::size_t(up)]);
    if (const auto* entries = n.world())  // fixed to the frame from some moment on
      for (const S::WorldLayer* e : *entries) over[i] = over[i] || e->stands() == S::Stands::Fixed;
    const bool in = up >= 0 && alone[std::size_t(up)];
    alone[i] = in || n.isolate() || n.blend() != S::BlendMode::Normal;
    if (over[i] && !in && n.blend() != S::BlendMode::Normal && n.blend() != S::BlendMode::Plus)
      refuse(ir::code("FINISH_UNSUPPORTED"), i, std::string(" is fixed to the frame, and so lies over the finished picture, and blends with it by ") +
                                          S::EnumNameBlendMode(n.blend()) + ", which is not built: normally, or by Plus");
  }
  return ok;
}

static bool may_change(const S::Composition& comp) {
  using enum P;
  for (const auto& [p, v] : {std::pair{Bloom, 0.0}, {Halation, 0.0}, {Contrast, 1.0}, {Saturation, 1.0}, {TintDarks, 0.0}, {TintLights, 0.0}, {Grain, 0.0}, {Exposure, 0.0}, {Glare, 0.0}, {Vignette, 0.0}})
    if (!always(comp, p, v)) return true;
  return false;
}

bool may_pass_white(const S::Composition& comp) { return named(comp) && comp.effects() && comp.effects()->size() && may_change(comp); }

bool shines(const S::Node& n) {
  if (n.blend() == S::BlendMode::Plus) return true;
  if (const auto* props = n.properties())
    for (const S::Property* x : *props)
      if (x->id() == P::Brightness) {
        const S::Constant* c = x->value_as_Constant();
        if (!c || !c->values() || std::ranges::any_of(*c->values(), [](double v) { return v > 1; })) return true;
      }
  return false;
}

bool may_shine(const S::Composition& comp) {
  if (!named(comp) || !may_change(comp)) return false;
  if (const auto* nodes = comp.nodes(); nodes && std::ranges::any_of(*nodes, [](const S::Node* n) { return shines(*n); })) return true;
  const auto* tracks = comp.tracks();
  return tracks && std::ranges::any_of(*tracks, [](const S::Track* t) { return t->property() == P::Brightness; });
}

bool may_have_grain(const S::Composition& comp) { return !always(comp, P::FilmGrain, 0); }

std::optional<FinishNumbers> finish_at(const FinishValue& value, std::int64_t time, std::string* fault) {
  const auto number = [&](P p, double low, double high = 1e30, std::size_t k = 0) {
    const double v = value(p, k);
    if (!std::isfinite(v)) {
      if (fault && fault->empty()) *fault = property_info(p)->name;
      return 0.0f;
    }
    return float(std::clamp(v, low, high)) + 0.0f;  // one zero
  };
  FinishNumbers n;
  n.bloom = number(P::Bloom, 0, 1), n.halation = number(P::Halation, 0), n.glare = number(P::Glare, 0), n.vignette = number(P::Vignette, 0);
  n.bloom_from = number(P::BloomFrom, 0);
  if (!(n.bloom > 0 || n.halation > 0)) n.bloom_from = FinishNumbers{}.bloom_from;
  n.contrast = number(P::Contrast, 0), n.contrast_around = number(P::ContrastAround, 1e-3);
  if (n.contrast == 1) n.contrast_around = FinishNumbers{}.contrast_around;
  n.saturation = number(P::Saturation, 0), n.contrast_color = number(P::ContrastColor, 0, 1);
  if (!(n.contrast > 1 || n.saturation > 1)) n.contrast_color = FinishNumbers{}.contrast_color;
  for (std::size_t k = 0; k < 3; ++k) n.tint_darks[k] = number(P::TintDarks, -1, 1, k), n.tint_lights[k] = number(P::TintLights, -1, 1, k);
  n.grain = number(P::FilmGrain, 0);
  n.exposure = float(std::exp2(double(number(P::Exposure, -60, 60))));
  if (n == FinishNumbers{}) return std::nullopt;
  if (n.grain > 0) n.time = time;
  return n;
}

void finish_fault(std::int64_t frame, const std::string& what, ir::Diagnostics& d) {
  d.add(ir::code("FINISH_INVALID"), "frame " + std::to_string(frame) + ": the finish's " + what + " is no finite number there");
}

}  // namespace palladion::eval
