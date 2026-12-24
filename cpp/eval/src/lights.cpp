#include "palladion/eval/lights.h"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <string>
#include <vector>

#include "frame_light.h"
#include "palladion/eval/scene.h"
#include "scene_impl.h"

namespace palladion::eval {
namespace {

namespace S = schema;

void refuse(ir::Diagnostics& d, const ir::DiagnosticCode& code, const S::ScenePackage& pkg, std::uint32_t node,
            const std::string& what) {
  const S::Node& n = *pkg.composition()->nodes()->Get(node);
  std::string name = "node " + std::to_string(node) + " (" + S::EnumNameNodeKind(n.kind_type());
  if (n.key() && n.key()->size()) name += " \"" + n.key()->str() + "\"";
  ir::Diagnostic& diag = d.add(code, name + ") " + what);
  diag.node_id = n.id();
  if (const auto* p = n.provenance()) {
    if (p->file()) diag.file = p->file()->str();
    diag.line = p->line();
  }
}

template <class Each>
void each_node(const S::ScenePackage& pkg, Each&& each) {
  const auto* nodes = pkg.composition() ? pkg.composition()->nodes() : nullptr;
  for (std::uint32_t i = 0; nodes && i < nodes->size(); ++i) each(i, *nodes->Get(i));
}

bool zero(const S::Vec3* v) { return !v || (v->x() == 0 && v->y() == 0 && v->z() == 0); }

}  // namespace

bool check_lights(const S::ScenePackage& pkg, ir::Diagnostics& d) {
  using K = S::LightKind;
  constexpr const ir::DiagnosticCode &kLines = ir::code("SURFACE_LINES_INVALID"), &kLight = ir::code("LIGHT_INVALID");
  bool ok = true;
  std::int64_t environment = -1, sky = -1, fill = -1;  // the first of each
  each_node(pkg, [&](std::uint32_t i, const S::Node& n) {
    const auto wrong = [&](const ir::DiagnosticCode& code, const std::string& what) {
      refuse(d, code, pkg, i, what);
      ok = false;
    };
    if (const S::Surface* s = n.kind_as_Surface(); s && s->lines()) {
      const S::SurfaceLines& l = *s->lines();
      const auto unit = [](double v) { return v >= 0 && v <= 1; };
      if (!s->source_as_ParametricSurface()) wrong(kLines, "has lines, and a mesh has no u and v to draw them by");
      if (!l.u() && !l.v()) wrong(kLines, "has lines, of which there are none along u or v");
      if (!l.color() || !unit(l.color()->x()) || !unit(l.color()->y()) || !unit(l.color()->z()) || !unit(l.opacity()))
        wrong(kLines, "has lines whose colour or opacity is outside [0, 1]");
      if (!(l.width() > 0) || !std::isfinite(l.width())) wrong(kLines, "has lines whose width is not a finite number above 0");
    }
    if (const S::Density* a = n.kind_as_Density()) {
      const ir::DiagnosticCode& kDensity = ir::code("DENSITY_INVALID");
      const bool halo = a->kind() == S::DensityKind::Halo, haze = a->kind() == S::DensityKind::Haze, ball = a->kind() == S::DensityKind::Ball;
      const bool one_way = a->kind() == S::DensityKind::Cone || a->kind() == S::DensityKind::Shaft;
      if (a->kind() > S::DensityKind::MAX) wrong(kDensity, "is a Density of no kind");
      if (halo && (!(a->core() > 0) || !std::isfinite(a->core()))) wrong(kDensity, "is a Halo whose core is not a finite number above 0");
      if (one_way && !(a->core() > 0 && a->core() <= 1)) wrong(kDensity, "is a Cone or a Shaft whose core is not over 0 and up to 1");
      if (one_way && a->covers()) wrong(kDensity, "is a Cone or a Shaft that covers: those are light");
      if ((ball || haze) && a->core() != S::DensityT().core) wrong(kDensity, "states a core, which a Ball and a Haze do not have");
      if (!(a->height() >= 0) || !std::isfinite(a->height())) wrong(kDensity, "has a height that is not a finite number of at least 0");
      if (!haze && a->height() != 0) wrong(kDensity, "states a height, which only a Haze has");
      if (haze && !a->covers()) wrong(kDensity, "is a Haze that covers nothing");
      return;
    }
    const S::Light* l = n.kind_as_Light();
    if (!l) return;
    const K kind = l->kind();
    const std::string name = S::EnumNameLightKind(kind);
    if (kind == K::Directional) {
      if (!(l->angular_size() >= 0 && l->angular_size() <= std::numbers::pi)) wrong(kLight, "is a sun whose angular_size is not from 0 to pi radians");
    } else if (l->angular_size() != ir::kSunAngularSize) {
      wrong(kLight, "states an angular_size, which a Directional light has and " + name + " has not");
    }
    if (kind == K::Rectangle) {
      if (!(l->width() > 0 && l->height() > 0) || !std::isfinite(l->width()) || !std::isfinite(l->height()))
        wrong(kLight, "is a rectangle whose width and height are not both finite and above 0");
    } else if (l->width() != 0 || l->height() != 0 || l->two_sided()) {
      wrong(kLight, "states a size or a second side, which a Rectangle has and " + name + " has not");
    }
    if (!l->casts_shadows() && kind != K::Directional && kind != K::Rectangle)
      wrong(kLight, "states casts_shadows, which a Directional light and a Rectangle have and " + name + " has not");
    const S::Vec3* c = l->mean_color();
    if (l->automatic()) {
      const auto share = [](double v) { return v >= 0 && std::isfinite(v); };
      if (kind != K::Fill) wrong(kLight, "is automatic, which only a Fill can be");
      else if (!c || !share(c->x()) || !share(c->y()) || !share(c->z()) || !share(l->area()))
        wrong(kLight, "is an automatic Fill without the surfaces' mean colour and area, or with one that is not finite and at least 0");
    } else if (!zero(c) || l->area() != 0) {
      wrong(kLight, "holds what an automatic Fill reads of the surfaces, and is none");
    }
    const auto second = [&](std::int64_t& first, const char* what) {
      if (first < 0) first = i;
      else wrong(kLight, std::string("is a second ") + what + "; a scene has one, and node " + std::to_string(first) + " is it");
    };
    if (kind == K::Sky) second(sky, "Sky");
    if (kind == K::Fill) second(fill, "Fill");
    if (kind == K::Environment && environment < 0) environment = i;
    if ((kind == K::Sky && environment >= 0) || (kind == K::Environment && sky >= 0))
      wrong(kLight, "stands beside node " + std::to_string(kind == K::Sky ? environment : sky) +
                                 ": a Sky and an Environment both say what comes from all round; state one of them");
  });
  return ok;
}

bool check_drawn(const S::ScenePackage& pkg, ir::Diagnostics& d) {
  using K = S::LightKind;
  bool ok = true;
  each_node(pkg, [&](std::uint32_t i, const S::Node& n) {
    const auto undrawn = [&](const std::string& what) {
      refuse(d, ir::code("NOT_DRAWN_YET"), pkg, i, what);
      ok = false;
    };
    if (const S::Surface* s = n.kind_as_Surface(); s && s->lines()) undrawn("has lines, which are not drawn yet");
    if (const S::Light* l = n.kind_as_Light()) {
      if (l->kind() == K::Rectangle || l->kind() == K::Sky || l->kind() == K::Fill)
        undrawn(std::string("is a ") + S::EnumNameLightKind(l->kind()) + " light, which is not drawn yet; a Directional and an Environment are");
      else if (l->angular_size() != ir::kSunAngularSize && l->angular_size() != 0)
        undrawn("is a sun of a stated width, which is not drawn yet: every sun's shadows and highlights are those of angle 0");
    }
  });
  return ok;
}

bool check_rectangles(const ir::Container& package, ir::Diagnostics& d) {
  const S::ScenePackage& pkg = *package.package();
  std::vector<std::uint32_t> panels;
  each_node(pkg, [&](std::uint32_t i, const S::Node& n) {
    if (const S::Light* l = n.kind_as_Light(); l && l->kind() == S::LightKind::Rectangle) panels.push_back(i);
  });
  if (panels.empty()) return true;
  const auto evaluator = SceneEvaluator::create(package, d);
  if (!evaluator) return false;
  const SceneEvaluator::Impl& e = impl_of(*evaluator);
  // Only a parent whose scale differs between its axes shears what turns below it.
  std::erase_if(panels, [&](std::uint32_t i) {
    for (std::int32_t p = e.nodes[i].parent; p >= 0; p = e.nodes[std::size_t(p)].parent) {
      const NodePrep& at = e.nodes[std::size_t(p)];
      const auto& scale = at.base[std::size_t(S::PropertyId::Scale)];
      if (scale.program || at.track[std::size_t(S::PropertyId::Scale)] >= 0 ||
          std::fabs(scale.values[0]) != std::fabs(scale.values[1]) || std::fabs(scale.values[1]) != std::fabs(scale.values[2]))
        return false;
    }
    return true;
  });
  constexpr std::int64_t kInstants = 61;
  const std::int64_t frames = std::max<std::int64_t>(evaluator->duration(), 1), count = std::min(frames, kInstants);
  for (std::int64_t k = 0; k < count && !panels.empty(); ++k) {
    const std::int64_t frame = count > 1 ? k * (frames - 1) / (count - 1) : 0;
    const EvaluatedScene scene = evaluator->evaluate(evaluator->grid().frame_start(frame));
    for (const std::uint32_t i : panels)
      if (!square_sides(scene.nodes[i].world)) {
        refuse(d, ir::code("LIGHT_INVALID"), pkg, i,
               "is a rectangle that its parents' scale shears at frame " + std::to_string(frame) +
                   ", so that its sides are no longer at right angles; scale it on its own node, or its parents alike along every axis");
        return false;
      }
  }
  return true;
}

}  // namespace palladion::eval
