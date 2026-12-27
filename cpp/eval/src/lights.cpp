#include "palladion/eval/lights.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <map>
#include <numbers>
#include <numeric>
#include <span>
#include <string>
#include <utility>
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

constexpr std::uint32_t kNobody = 0xFFFFFFFFu;

bool zero(const S::Vec3* v) { return !v || (v->x() == 0 && v->y() == 0 && v->z() == 0); }

}  // namespace

std::vector<NodePrep::SkyImage::Part> sky_parts(const S::ImageData& image, std::span<const std::array<double, 5>> caps) {
  // Of a large picture not every pixel is asked: a part has a thousand of them and more all the same.
  const std::uint32_t w = image.width(), h = image.height(), across = std::min(w, 32u), down = std::min(h, 16u), step = (w + 2047) / 2048;
  std::vector<NodePrep::SkyImage::Part> parts(std::size_t(across) * down);
  std::vector<double> all(parts.size());
  std::vector<std::array<double, 2>> round(w);
  for (std::uint32_t x = 0; x < w; ++x) {
    const double a = 2 * std::numbers::pi * ((x + .5) / w - .5);
    round[x] = {std::sin(a), std::cos(a)};
  }
  for (std::uint32_t y = 0; y < h; y += step) {
    const std::uint32_t row = std::uint32_t(std::uint64_t(y) * down / h);
    const double upper = std::cos(std::numbers::pi * y / h), lower = std::cos(std::numbers::pi * std::min(y + step, h) / h);
    const double z = (upper + lower) / 2, flat = std::sqrt(std::max(1 - z * z, 0.0)), share = upper - lower;
    for (std::uint32_t x = 0; x < w; x += step) {
      _Float16 v[3];
      std::memcpy(v, image.halves()->data() + (std::size_t(y) * w + x) * 3, sizeof v);
      std::array<double, 3> c{double(v[0]), double(v[1]), double(v[2])};
      const std::array<double, 3> to{flat * round[x][0], flat * round[x][1], z};
      for (const auto& cap : caps)
        if (to[0] * cap[0] + to[1] * cap[1] + to[2] * cap[2] > std::cos(cap[3]))
          if (const double bright = ir::light_luminance(ir::to_light(c)); bright > cap[4])
            for (double& k : c) k *= cap[4] / bright;
      const std::size_t at = std::size_t(row) * across + std::uint32_t(std::uint64_t(x) * across / w);
      all[at] += share;
      for (std::size_t k = 0; k < 3; ++k) parts[at].light[k] += c[k] * share, parts[at].to[k] += to[k] * share;
    }
  }
  const double sum = std::accumulate(all.begin(), all.end(), 0.0);
  for (std::size_t at = 0; at < parts.size(); ++at)
    for (std::size_t k = 0; k < 3; ++k) parts[at].to[k] /= all[at], parts[at].light[k] /= sum;
  return parts;
}

std::array<std::array<double, 3>, 3> as_sky(std::span<const NodePrep::SkyImage::Part> parts, const std::array<double, 9>& turn) {
  // The upper half as horizon + (overhead - horizon) * z, by its mean and by the mean of it times z.
  std::array<double, 3> mean{}, up{}, below{};
  for (const auto& p : parts) {
    const double z = turn[2] * p.to[0] + turn[5] * p.to[1] + turn[8] * p.to[2];
    for (std::size_t k = 0; k < 3; ++k)
      if (z > 0) mean[k] += 2 * p.light[k], up[k] += 2 * p.light[k] * z;
      else below[k] += 2 * p.light[k];
  }
  std::array<std::array<double, 3>, 3> out{};
  out[2] = below;
  for (std::size_t k = 0; k < 3; ++k) {
    // Overhead may come out below 0, where the horizon is more than twice as bright as the mean (a low sun's red): held at 0, an
    // open floor would get up to 39 % more of that colour than it does. What reads the three together holds their sum at 0.
    const double horizon = 4 * mean[k] - 6 * up[k];
    out[1][k] = horizon, out[0][k] = 2 * mean[k] - horizon;
  }
  return out;
}

bool check_lights(const S::ScenePackage& pkg, ir::Diagnostics& d) {
  using K = S::LightKind;
  constexpr const ir::DiagnosticCode &kLines = ir::code("SURFACE_LINES_INVALID"), &kLight = ir::code("LIGHT_INVALID");
  bool ok = true;
  struct First {
    std::int64_t environment = -1, sky = -1, fill = -1, automatic = -1, pictured = -1;
  };
  std::map<std::uint32_t, First> firsts;  // of each, by the Space it stands in or the scene itself
  const std::vector<std::uint32_t> space = pkg.composition() ? spaces_of(*pkg.composition()) : std::vector<std::uint32_t>{};
  const bool of_a_view = pkg.composition() && pkg.composition()->laid_for();  // whose own lights stand among those that it leaves out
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
      const bool halo = a->kind() == S::DensityKind::Halo, haze = a->kind() == S::DensityKind::Haze, ball = a->kind() == S::DensityKind::Ball, point = a->kind() == S::DensityKind::Point;
      const bool one_way = a->kind() == S::DensityKind::Cone || a->kind() == S::DensityKind::Shaft;
      const bool cloud_or_shader = a->kind() == S::DensityKind::Cloud || a->kind() == S::DensityKind::Shader;
      if (a->kind() > S::DensityKind::MAX) wrong(kDensity, "is a Density of no kind");
      if (halo && (!(a->core() > 0) || !std::isfinite(a->core()))) wrong(kDensity, "is a Halo whose core is not a finite number above 0");
      if (one_way && !(a->core() > 0 && a->core() <= 1)) wrong(kDensity, "is a Cone or a Shaft whose core is not over 0 and up to 1");
      if (one_way && a->covers()) wrong(kDensity, "is a Cone or a Shaft that covers: those are light");
      if ((ball || haze || point) && a->core() != S::DensityT().core) wrong(kDensity, "states a core, which a Ball, a Haze and a Point do not have");
      if (point && a->covers()) wrong(kDensity, "is a Point that covers: it is light");
      if (!(a->height() >= 0) || !std::isfinite(a->height())) wrong(kDensity, "has a height that is not a finite number of at least 0");
      if (!haze && a->height() != 0) wrong(kDensity, "states a height, which only a Haze has");
      if (haze && !a->covers()) wrong(kDensity, "is a Haze that covers nothing");
      const S::CloudOf* w = a->cloud();
      if (const bool cloud = a->kind() == S::DensityKind::Cloud; cloud != (w != nullptr)) wrong(kDensity, cloud ? "is a Cloud, and nothing says what it is made of" : "states what a Cloud is made of, and is none");
      else if (cloud) {
        const auto length = [](double v) { return v >= 0 && std::isfinite(v); };
        const auto share = [](double v) { return v >= 0 && v <= 1; };
        if (!a->covers()) wrong(kDensity, "is a Cloud that covers nothing");
        if (a->core() != S::DensityT().core) wrong(kDensity, "states a core, which a Cloud does not have");
        if (a->shader() != 0xFFFFFFFFu) wrong(kDensity, "is a Cloud and states a shader");
        if (!length(w->heads_wide()) || !length(w->edge()) || !length(w->thick())) wrong(kDensity, "is a Cloud whose heads, edge or thickness is not a finite number of at least 0");
        if (!share(w->ragged())) wrong(kDensity, "is a Cloud of which not 0 to 1 is ragged");
        if (!std::isfinite(w->wind())) wrong(kDensity, "is a Cloud in a wind whose direction is not finite");
        if (const S::Vec3* v = w->seed(); v && !(share(v->x()) && share(v->y()) && share(v->z()))) wrong(kDensity, "is a Cloud whose seed is not three numbers from 0 to 1");
      }
      const S::GasOf* g = a->gas();
      const bool gas = a->kind() == S::DensityKind::Gas;
      if (gas != (g != nullptr)) {
        wrong(kDensity, gas ? "is a Gas, and nothing says what it is made of" : "states what a Gas is made of, and is none");
      } else if (gas) {
        const std::uint32_t blobs = pkg.blobs() ? pkg.blobs()->size() : 0;
        const auto box = [](const S::Vec3* p, const S::Vec3* q) { return (!p && !q) || (p && q && std::isfinite(p->x() + p->y() + p->z() + q->x() + q->y() + q->z()) && p->x() < q->x() && p->y() < q->y() && p->z() < q->z()); };
        if (!a->covers()) wrong(kDensity, "is a Gas that covers nothing");
        if (a->core() != S::DensityT().core) wrong(kDensity, "states a core, which a Gas does not have");
        if (a->shader() != 0xFFFFFFFFu || a->low() || a->high()) wrong(kDensity, "is a Gas and states a shader or a box of its own");
        if (!g->samples() || !g->samples()->size()) wrong(kDensity, "is a Gas of no moment");
        if (g->sample_step() <= 0) wrong(kDensity, "is a Gas whose moments are " + std::to_string(g->sample_step()) + " flicks apart");
        if (!box(g->low(), g->high())) wrong(kDensity, "is a Gas whose box is not from low to high along each axis");
        for (std::uint32_t k = 0; g->samples() && k < g->samples()->size(); ++k) {
          const S::GasMoment& m = *g->samples()->Get(k);
          if (m.bricks() >= blobs) wrong(kDensity, "is a Gas, moment " + std::to_string(k) + " of which is blob " + std::to_string(m.bricks()) + ", which there is not");
          else if (const auto* role = pkg.blobs()->Get(m.bricks())->role(); !role || role->string_view() != "field") wrong(kDensity, "is a Gas, moment " + std::to_string(k) + " of which is a blob of another role than \"field\"");
          if (!box(m.low(), m.high())) wrong(kDensity, "is a Gas, moment " + std::to_string(k) + " of which has a box that is not from low to high along each axis");
        }
      }
      if ((cloud_or_shader || gas) && a->detail() != 1 && a->detail() != .5 && a->detail() != .25) wrong(kDensity, "has a detail that is not 1, 0.5 or 0.25");
      if (const bool shader = a->kind() == S::DensityKind::Shader; !shader) {
        if (!cloud_or_shader && !gas && (a->shader() != 0xFFFFFFFFu || a->low() || a->high() || a->detail() != 1)) wrong(kDensity, "states a shader, a box or a detail, which it does not have");
      } else {
        if (!a->covers()) wrong(kDensity, "is drawn by a shader and covers nothing: the shader says what it lets through");
        if (a->core() != S::DensityT().core) wrong(kDensity, "states a core, which what a shader draws does not have");
      }
      const S::Vec3 *lo = a->low(), *hi = a->high();
      const auto between = [](double x, double y) { return x < y && std::isfinite(x) && std::isfinite(y); };
      if (cloud_or_shader && (!lo != !hi || (lo && !(between(lo->x(), hi->x()) && between(lo->y(), hi->y()) && between(lo->z(), hi->z()))))) wrong(kDensity, "has a box that is not from low to high along each axis");
      return;
    }
    const S::Light* l = n.kind_as_Light();
    if (!l) return;
    const K kind = l->kind();
    const std::string name = S::EnumNameLightKind(kind);
    First alone;
    auto& [environment, sky, fill, automatic, pictured] = of_a_view ? alone : firsts[space[i]];
    if (kind == K::Directional) {
      if (!(l->angular_size() >= 0 && l->angular_size() <= std::numbers::pi)) wrong(kLight, "is a sun whose angular_size is not from 0 to pi radians");
    } else if (l->angular_size() != ir::kSunAngularSize) {
      wrong(kLight, "states an angular_size, which a Directional light has and " + name + " has not");
    }
    if (kind == K::Fill && l->automatic() && n.properties())
      for (const S::Property* v : *n.properties())
        if (v->id() == S::PropertyId::LightSpecular || v->id() == S::PropertyId::LightDiffuse)
          wrong(kLight, "is an automatic Fill that states a part for matte or for mirrored light: what surfaces send on is light as any, which both get alike");
    if (kind == K::Rectangle) {
      if (!(l->width() > 0 && l->height() > 0) || !std::isfinite(l->width()) || !std::isfinite(l->height()))
        wrong(kLight, "is a rectangle whose width and height are not both finite and above 0");
    } else if (kind == K::Directional && !l->two_sided() && (l->width() != 0 || l->height() != 0)) {
      const auto looks = [](double v) { return v >= ir::kLeastWindow && v <= ir::kMostWindow; };
      if (!looks(l->width()) || !looks(l->height())) wrong(kLight, "is a window far away that doesn't look from 0.0001 to 2.8 radians wide and high");
    } else if (l->width() != 0 || l->height() != 0 || l->two_sided()) {
      wrong(kLight, "states a size or a second side, which a Rectangle has and " + name + " has not");
    }
    if (l->stands_in() != kNobody) {
      const auto& nodes = *pkg.composition()->nodes();
      if (kind != K::Ball) wrong(kLight, "stands in a node, which a Ball can and " + name + " can't");
      else if (l->stands_in() >= nodes.size()) wrong(kLight, "stands in node " + std::to_string(l->stands_in()) + ", which there is not");
    }
    if (!l->casts_shadows() && kind == K::Fill) wrong(kLight, "is a Fill that states casts_shadows: what is near darkens every one");
    for (const auto& [things, what] : {std::pair{l->lights(), "lights"}, std::pair{l->casts(), "casts"}}) {
      if (!things) continue;
      if (!ir::is_lamp(kind)) wrong(kLight, std::string("states what it ") + what + ", which a lamp can and " + name + " can't: it comes from all round");
      for (const auto* ids : {things->only(), things->but()}) {
        if (ids && !ids->size()) wrong(kLight, std::string("states what it ") + what + " by a list of nothing");
        for (flatbuffers::uoffset_t k = 0; ids && k < ids->size(); ++k)
          if (ids->Get(k) >= pkg.composition()->nodes()->size()) wrong(kLight, std::string("states what it ") + what + " by node " + std::to_string(ids->Get(k)) + ", which there is not");
      }
    }
    if (l->casts() && !l->casts_shadows()) wrong(kLight, "states what casts its shadows, and has none");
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
    // What the author gives from all round, and beside it what the surfaces send on of the lamps' light.
    if (kind == K::Fill) l->automatic() ? second(automatic, "automatic Fill") : second(fill, "Fill");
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
    if (!l || !ir::is_lamp(l->kind())) return;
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
    if (l && ir::is_lamp(l->kind())) lamps.push_back(i);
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
      if (e.nodes[i].light == S::LightKind::Ball && !(n[S::PropertyId::ConeAngle][0] > 0)) continue;
      if (n.visible && much != 0 && (color[0] != 0 || color[1] != 0 || color[2] != 0)) shine.push_back(i);
    }
    if (shine.size() > ir::kMostLamps) {
      // Each by its key, else by the line of the script that made it; those of one line, as a loop makes them, as one.
      std::vector<std::pair<std::string, int>> named;
      for (const std::uint32_t i : shine) {
        const S::Node& n = *pkg.composition()->nodes()->Get(i);
        const auto* at = n.provenance();
        std::string name = "node " + std::to_string(i);
        if (n.key() && n.key()->size()) {
          name = "\"" + n.key()->str() + "\"";
        } else if (at && at->file() && at->file()->size() && at->line() > 0) {
          const std::string file = at->file()->str();
          name = file.substr(file.find_last_of('/') + 1) + ":" + std::to_string(at->line());
        }
        const auto same = std::ranges::find(named, name, &std::pair<std::string, int>::first);
        same == named.end() ? void(named.emplace_back(name, 1)) : void(++same->second);
      }
      std::string all;
      constexpr std::size_t kSaid = 8;
      for (const auto& [name, count] : std::span(named).first(std::min(named.size(), kSaid)))
        all += (all.empty() ? "" : ", ") + name + (count > 1 ? " makes " + std::to_string(count) : "");
      if (named.size() > kSaid) all += " and " + std::to_string(named.size() - kSaid) + " more";
      const std::string most = std::to_string(ir::kMostLamps);
      refuse(d, ir::code("LIGHT_INVALID"), pkg, shine[ir::kMostLamps],
             "is one of " + std::to_string(shine.size()) + " lamps that shine at frame " + std::to_string(frame) + " (" + all +
                 "), and a frame has room for " + most + ", whether they cast shadows or not; make one rectangle, as large and with their power "
                 "together, of those that stand side by side, as the panes of a window do, and leave out those whose light the others give");
      return false;
    }
  }
  return true;
}

}  // namespace palladion::eval
