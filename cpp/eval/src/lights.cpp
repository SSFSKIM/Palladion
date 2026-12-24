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
  std::int64_t environment = -1, sky = -1, fill = -1, pictured = -1;  // the first of each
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
    if (!l->casts_shadows() && kind == K::Fill) wrong(kLight, "is a Fill that states casts_shadows: what is near darkens every one");
    const S::Vec3* c = l->mean_color();
    const S::Vec3* middle = l->middle();
    if (l->automatic()) {
      const auto share = [](double v) { return v >= 0 && std::isfinite(v); };
      if (kind != K::Fill) wrong(kLight, "is automatic, which only a Fill can be");
      else if (!c || !share(c->x()) || !share(c->y()) || !share(c->z()) || !share(l->area()))
        wrong(kLight, "is an automatic Fill without the surfaces' mean colour and area, or with one that is not finite and at least 0");
      else if (!middle || !std::isfinite(middle->x()) || !std::isfinite(middle->y()) || !std::isfinite(middle->z()) || !share(l->reach()))
        wrong(kLight, "is an automatic Fill without the surfaces' middle and reach, or with one that is not finite, or a reach below 0");
    } else if (!zero(c) || l->area() != 0 || !zero(middle) || l->reach() != 0) {
      wrong(kLight, "holds what an automatic Fill reads of the surfaces, and is none");
    }
    if (l->picture()) {
      if (kind != K::Environment) wrong(kLight, "has a picture, which an Environment can have and " + name + " can not");
      if (pictured >= 0) wrong(kLight, "is a second light with a picture; a scene has one, and node " + std::to_string(pictured) + " is it");
      else pictured = i;
      if (const auto* caps = l->caps()) {
        if (caps->size() > ir::kMostSkyCaps)
          wrong(kLight, "leaves " + std::to_string(caps->size()) + " spots of its picture to lamps, and " + std::to_string(ir::kMostSkyCaps) + " are the most");
        for (const S::SkyCap* c : *caps) {
          const S::Vec3& to = c->direction();
          const double length = std::hypot(to.x(), to.y(), to.z());
          if (!(length > 0) || !std::isfinite(length)) wrong(kLight, "leaves a spot of its picture to a lamp, and the spot's direction is none");
          if (!(c->half_angle() > 0 && c->half_angle() <= std::numbers::pi / 18 * (1 + 1e-12)))
            wrong(kLight, "leaves a spot of its picture to a lamp whose half angle is not above 0 and at most 10 degrees");
          if (!(c->level() >= 0 && std::isfinite(c->level()))) wrong(kLight, "leaves a spot of its picture to a lamp whose level is not finite and at least 0");
        }
      }
    } else if (l->unseen() || (l->caps() && l->caps()->size())) {
      wrong(kLight, "says how its picture is seen, and has none");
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

bool may_misplace_lamps(const S::ScenePackage& pkg) {
  std::vector<std::uint32_t> panels, skies;
  std::uint32_t lamps = 0;
  each_node(pkg, [&](std::uint32_t i, const S::Node& n) {
    const S::Light* l = n.kind_as_Light();
    if (l && l->picture()) skies.push_back(i);
    if (!l || (l->kind() != S::LightKind::Rectangle && l->kind() != S::LightKind::Directional)) return;
    ++lamps;
    if (l->kind() == S::LightKind::Rectangle) panels.push_back(i);
  });
  if (lamps > ir::kMostLamps) return true;
  if (panels.empty() && skies.empty()) return false;
  const auto& nodes = *pkg.composition()->nodes();
  std::vector<char> scaled(nodes.size(), 0), skewed(nodes.size(), 0);
  for (std::uint32_t i = 0; i < nodes.size(); ++i)
    if (const auto* properties = nodes.Get(i)->properties())
      for (const S::Property* p : *properties) scaled[i] |= p->id() == S::PropertyId::Scale, skewed[i] |= p->id() == S::PropertyId::Skew;
  if (const auto* tracks = pkg.composition()->tracks())
    for (const S::Track* t : *tracks)
      if (t->node() < nodes.size()) scaled[t->node()] |= t->property() == S::PropertyId::Scale, skewed[t->node()] |= t->property() == S::PropertyId::Skew;
  const auto may = [&](std::uint32_t i) {
    if (skewed[i]) return true;
    for (std::int32_t p = nodes.Get(i)->parent(); p >= 0; p = nodes.Get(std::uint32_t(p))->parent())
      if (scaled[std::size_t(p)] || skewed[std::size_t(p)]) return true;
    return false;
  };
  return std::ranges::any_of(panels, may) || std::ranges::any_of(skies, [&](std::uint32_t i) { return scaled[i] || may(i); });
}

bool check_lamps(const ir::Container& package, ir::Diagnostics& d) {
  const S::ScenePackage& pkg = *package.package();
  std::vector<std::uint32_t> skies;
  std::vector<std::uint32_t> panels, lamps;  // of all of them, more than may shine at once, or none
  each_node(pkg, [&](std::uint32_t i, const S::Node& n) {
    const S::Light* l = n.kind_as_Light();
    if (l && l->kind() == S::LightKind::Rectangle) panels.push_back(i);
    if (l && l->picture()) skies.push_back(i);
    if (l && (l->kind() == S::LightKind::Rectangle || l->kind() == S::LightKind::Directional)) lamps.push_back(i);
  });
  if (lamps.size() <= ir::kMostLamps) lamps.clear();
  if (panels.empty() && lamps.empty() && skies.empty()) return true;
  const auto evaluator = SceneEvaluator::create(package, d);
  if (!evaluator) return false;
  const SceneEvaluator::Impl& e = impl_of(*evaluator);
  // Only a parent whose scale differs between its axes shears what turns below it, and a skew what has it or lies below it.
  const auto skewed = [&](const NodePrep& n) {
    const auto& skew = n.base[std::size_t(S::PropertyId::Skew)];
    return skew.program || n.track[std::size_t(S::PropertyId::Skew)] >= 0 || skew.values[0] != 0 || skew.values[1] != 0 || skew.values[2] != 0;
  };
  std::erase_if(panels, [&](std::uint32_t i) {
    if (skewed(e.nodes[i])) return false;
    for (std::int32_t p = e.nodes[i].parent; p >= 0; p = e.nodes[std::size_t(p)].parent) {
      const NodePrep& at = e.nodes[std::size_t(p)];
      const auto& scale = at.base[std::size_t(S::PropertyId::Scale)];
      if (skewed(at) || scale.program || at.track[std::size_t(S::PropertyId::Scale)] >= 0 ||
          std::fabs(scale.values[0]) != std::fabs(scale.values[1]) || std::fabs(scale.values[1]) != std::fabs(scale.values[2]))
        return false;
    }
    return true;
  });
  constexpr std::int64_t kInstants = 61;
  const std::int64_t frames = std::max<std::int64_t>(evaluator->duration(), 1), count = std::min(frames, kInstants);
  for (std::int64_t k = 0; k < count && !(panels.empty() && lamps.empty() && skies.empty()); ++k) {
    const std::int64_t frame = count > 1 ? k * (frames - 1) / (count - 1) : 0;
    const EvaluatedScene scene = evaluator->evaluate(evaluator->grid().frame_start(frame));
    for (const std::uint32_t i : panels)
      if (!square_sides(scene.nodes[i].world)) {
        refuse(d, ir::code("LIGHT_INVALID"), pkg, i,
               "is a rectangle that a skew or its parents' scale shears at frame " + std::to_string(frame) +
                   ", so that its sides are no longer at right angles; scale it on its own node, or its parents alike along every axis, and leave the skew out");
        return false;
      }
    for (const std::uint32_t i : skies)
      if (!turn_of(scene.nodes[i].world)) {
        refuse(d, ir::code("LIGHT_INVALID"), pkg, i,
               "is lit by a picture that its transform shears, mirrors or presses flat at frame " + std::to_string(frame) +
                   ", its parents' included; a sky's picture can only be turned");
        return false;
      }
    std::vector<std::uint32_t> shine;
    for (const std::uint32_t i : lamps) {
      const EvaluatedNode& n = scene.nodes[i];
      const auto& color = n[S::PropertyId::LightColor];
      const double much = n[e.nodes[i].light == S::LightKind::Directional ? S::PropertyId::Illuminance : S::PropertyId::Power][0];
      if (n.visible && much != 0 && (color[0] != 0 || color[1] != 0 || color[2] != 0)) shine.push_back(i);
    }
    if (shine.size() > ir::kMostLamps) {
      std::string all;
      for (const std::uint32_t i : shine) {
        const auto* key = pkg.composition()->nodes()->Get(i)->key();
        all += (all.empty() ? "" : ", ") + (key && key->size() ? "\"" + key->str() + "\"" : "node " + std::to_string(i));
      }
      const std::string most = std::to_string(ir::kMostLamps);
      refuse(d, ir::code("LIGHT_INVALID"), pkg, shine[ir::kMostLamps],
             "is one of " + std::to_string(shine.size()) + " suns and rectangles that shine at frame " + std::to_string(frame) + " (" + all +
                 "), and a frame has room for " + most + ", whether they cast shadows or not; make one rectangle, as large and with their power "
                 "together, of those that stand side by side, as the panes of a window do, and leave out those whose light the others give");
      return false;
    }
  }
  return true;
}

}  // namespace palladion::eval
