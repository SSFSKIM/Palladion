#include "package.h"

#include <stdexcept>

#include "palladion/eval/lights.h"

namespace palladion::reference::scene {
namespace {

using schema::PropertyId;

Vec held(const Vec& v, double most) { return {std::clamp(v.x, 0.0, most), std::clamp(v.y, 0.0, most), std::clamp(v.z, 0.0, most)}; }
Vec vec(const std::array<double, 4>& p) { return {p[0], p[1], p[2]}; }
Vec vec(const schema::Vec3* v) { return v ? Vec{v->x(), v->y(), v->z()} : Vec{}; }

bool rigid(const Place& p) {
  const auto near = [](double a, double b) { return std::fabs(a - b) < 1e-9; };
  return near(dot(p.x, p.x), 1) && near(dot(p.y, p.y), 1) && near(dot(p.z, p.z), 1) && near(dot(p.x, p.y), 0) &&
         near(dot(p.y, p.z), 0) && near(dot(p.z, p.x), 0) && p.determinant() > 0;
}

std::string name_of(const schema::Node& n, std::size_t index) {
  std::string s = n.key() ? n.key()->str() : n.label() ? n.label()->str() : n.type_name() ? n.type_name()->str() : "";
  return s.empty() ? "node " + std::to_string(index) : s;
}

void take_mesh(const schema::MeshData& mesh, const Place& place, Body& body) {
  const auto& p = *mesh.positions();
  for (std::uint32_t i = 0; i + 2 < p.size(); i += 3) body.points.push_back(place.point({p[i], p[i + 1], p[i + 2]}));
  // Counter-clockwise from the front in the mesh's own space, and kept so where the transform mirrors.
  const bool mirrored = place.determinant() < 0;
  if (const auto* t = mesh.indices())
    for (std::uint32_t i = 0; i + 2 < t->size(); i += 3)
      body.triangles.push_back({(*t)[i], (*t)[i + (mirrored ? 2 : 1)], (*t)[i + (mirrored ? 1 : 2)]});
  if (const auto* n = mesh.normals(); n && n->size())
    for (std::uint32_t i = 0; i + 2 < n->size(); i += 3) body.normals.push_back(place.normal({(*n)[i], (*n)[i + 1], (*n)[i + 2]}));
  if (const auto* c = mesh.colors(); c && c->size())
    for (std::uint32_t i = 0; i + 2 < c->size(); i += 3) body.colors.push_back(held({(*c)[i], (*c)[i + 1], (*c)[i + 2]}, 1));
}

}  // namespace

const std::map<std::string, std::string>& may_leave_out() {
  static const std::map<std::string, std::string> kinds = {
      {"overlay", "2D over the 3D view"},
      {"card", "2D in the world"},
      {"see-through", "surfaces that are not opaque"},
      {"formula-surface", "parametric surfaces"},
      {"color-by", "surfaces coloured by a number"},
      {"surface-lines", "lines on a surface"},
      {"display-referred", "surfaces that show their own colour"},
  };
  return kinds;
}

Reading read(const ir::Container& package, const eval::SceneEvaluator& evaluator, std::int64_t flicks, const Choices& choices) {
  Reading out;
  World& world = out.world;
  const schema::Composition& scene = *package.package()->composition();
  const auto& nodes = *scene.nodes();
  const eval::EvaluatedScene now = evaluator.evaluate(flicks);
  world.background = decode(vec(scene.background()));
  switch (scene.look()) {
    case schema::Look::Film: world.look = "film"; break;
    case schema::Look::Vivid: world.look = "vivid"; break;
    case schema::Look::Soft: world.look = "soft"; break;
    default: throw std::runtime_error("a look this renderer does not know");
  }
  if (scene.generated() && scene.generated()->size()) out.undrawn["generated-video"].push_back("the composition's generated clips");

  const schema::Light* automatic = nullptr;
  std::size_t automatic_node = 0;
  bool has_camera = false;
  std::vector<char> grouped(nodes.size(), 0);  // under a picture of its own: a blend mode, a mask, a clip, a LayerOpacity
  for (std::uint32_t i = 0; i < nodes.size(); ++i) {
    const schema::Node& node = *nodes.Get(i);
    const eval::EvaluatedNode& e = now.nodes[i];
    const std::string name = name_of(node, i);
    const auto refuse = [&](const char* kind) { out.undrawn[kind].push_back(name); };
    grouped[i] = (node.parent() >= 0 && grouped[std::size_t(node.parent())]) || node.blend() != schema::BlendMode::Normal || node.isolate() ||
                 node.part() != schema::Part::Content || e[PropertyId::LayerOpacity][0] != 1;
    const Place place = Place::of(e.world);
    if (node.kind_type() == schema::NodeKind::Camera && !has_camera) {
      has_camera = true;
      if (!rigid(place)) throw std::runtime_error(name + ": a camera whose transform is not rigid");
      Camera& c = world.camera;
      c.place = place;
      c.perspective = node.kind_as_Camera()->projection() == schema::Projection::Perspective;
      c.height = c.perspective ? 2 * std::tan(e[PropertyId::VerticalFov][0] / 2) : e[PropertyId::OrthoHeight][0];
      c.near = e[PropertyId::NearClip][0], c.far = e[PropertyId::FarClip][0], c.ev100 = e[PropertyId::ExposureEv100][0];
    }
    if (!e.visible) continue;
    switch (node.kind_type()) {
      case schema::NodeKind::Group:
      case schema::NodeKind::FlexContainer:
      case schema::NodeKind::GridContainer:
      case schema::NodeKind::Tracker:
      case schema::NodeKind::Camera: break;
      case schema::NodeKind::LinearGradient:
      case schema::NodeKind::RadialGradient:
      case schema::NodeKind::GradientStop:
      case schema::NodeKind::StopList:
      case schema::NodeKind::SoftPicture:
      case schema::NodeKind::ImagePaint: break;  // paints, which draw nothing by themselves
      case schema::NodeKind::Path2D:
      case schema::NodeKind::Text:
      case schema::NodeKind::Equation:
      case schema::NodeKind::Glyph: {
        if (e.geometry.kind == eval::NodeGeometry::Kind::None || !eval::opacity_shows(e.opacity)) break;
        const bool inked = e.paints || eval::fill_shows(e[PropertyId::FillOpacity][0]) ||
                           eval::stroke_shows(eval::stroke_width(e), e[PropertyId::StrokeOpacity][0]);
        if (inked) refuse(e.embedding == schema::Embedding::Screen ? "overlay" : "card");
        break;
      }
      case schema::NodeKind::Light: {
        const schema::Light& light = *node.kind_as_Light();
        const Vec color = vec(e[PropertyId::LightColor]);
        const double strength = e[PropertyId::Illuminance][0];
        Lamp lamp{.name = name, .color = color, .casts_shadows = light.casts_shadows()};
        switch (light.kind()) {
          case schema::LightKind::Directional:
            lamp.to = unit(place.z), lamp.lux = strength, lamp.across = light.angular_size();
            if (lamp.lux > 0) world.lamps.push_back(lamp);
            break;
          case schema::LightKind::Rectangle:
            lamp.kind = Lamp::Kind::Panel;
            lamp.middle = place.at, lamp.right = place.x * light.width(), lamp.up = place.y * light.height();
            lamp.way = -unit(place.z), lamp.lumens = e[PropertyId::Power][0], lamp.two_sided = light.two_sided();
            if (lamp.lumens > 0) world.lamps.push_back(lamp);
            break;
          case schema::LightKind::Environment:
            world.sky.overhead += color * strength, world.sky.horizon += color * strength, world.sky.ground += color * strength;
            break;
          case schema::LightKind::Sky:
            world.sky.overhead += color * strength;
            world.sky.horizon += vec(e[PropertyId::HorizonColor]) * strength;
            world.sky.ground += vec(e[PropertyId::GroundColor]) * strength;
            break;
          case schema::LightKind::Fill:
            if (light.automatic()) automatic = &light, automatic_node = i;
            else world.fill.radiance += color * strength;
            break;
          default: refuse("light of a kind this renderer does not know");
        }
        break;
      }
      case schema::NodeKind::Surface: {
        const schema::Surface& surface = *node.kind_as_Surface();
        if (!eval::opacity_shows(e.opacity)) break;
        bool drawn = true;
        const auto not_drawn = [&](const char* kind) { refuse(kind), drawn = false; };
        if (grouped[i]) not_drawn("surface in a group that shows as one picture");
        if (float(e.opacity) < 1) not_drawn("see-through");
        if (surface.color_by()) not_drawn("color-by");
        if (surface.lines() && (surface.lines()->u() || surface.lines()->v())) not_drawn("surface-lines");
        if (e.domain == schema::RadiometricDomain::DisplayReferred) not_drawn("display-referred");
        if (e.geometry.kind == eval::NodeGeometry::Kind::Kernel) not_drawn("formula-surface");
        else if (e.geometry.kind != eval::NodeGeometry::Kind::Mesh) not_drawn("surface of a kind this renderer does not know");
        if (!drawn) break;
        Body body{.name = name,
                  .color = held(vec(e[PropertyId::BaseColor]), 1),
                  .metalness = std::clamp(e[PropertyId::Metalness][0], 0.0, 1.0),
                  .roughness = std::clamp(e[PropertyId::Roughness][0], 0.0, 1.0),
                  .emission = held(vec(e[PropertyId::Emission]), 1e300),
                  .double_sided = surface.double_sided(),
                  .casts_shadows = surface.casts_shadows()};
        const auto bytes = evaluator.resource(e.geometry.resource);
        if (!bytes) throw std::runtime_error(name + ": a mesh the package does not hold");
        take_mesh(*flatbuffers::GetRoot<schema::MeshData>(bytes->data()), place, body);
        world.bodies.push_back(std::move(body));
        break;
      }
      default: refuse("node of a kind this renderer does not know");
    }
  }
  if (!has_camera && !world.bodies.empty()) throw std::runtime_error("a scene with surfaces and no camera");
  world.fill.reach = choices.fill_reach;
  if (automatic) {
    const double reach = world.fill.reach;
    world.fill = automatic_fill(world.lamps, vec(automatic->mean_color()), automatic->area(), now.nodes[automatic_node][PropertyId::Illuminance][0],
                                choices.fill_lean);
    world.fill.reach = reach;
  }
  return out;
}

}  // namespace palladion::reference::scene
