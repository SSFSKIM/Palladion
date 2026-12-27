#include "paints.h"

#include <algorithm>
#include <map>
#include <mutex>
#include <string>

#include "palladion/reference/scene_picture.h"
#include "shaders.h"

namespace palladion::reference::scene {
namespace {

struct Asked : PaintCode {
  std::shared_ptr<const Code> code;  // whose painter it is
  std::unique_ptr<const Painter> painter;
  Rgba at(P2 place, P2 right, P2 down, const std::array<double, 4>& box) const override {
    constexpr double part = 1 / PaintedPlace::kFiner;
    const double w = box[2] - box[0], h = box[3] - box[1];
    PaintedPlace p;
    p.at = {place.x, place.y}, p.at_x = {part * right.x, part * right.y}, p.at_y = {part * down.x, part * down.y};
    p.box = {(place.x - box[0]) / w, (place.y - box[1]) / h};
    p.box_x = {p.at_x[0] / w, p.at_x[1] / h}, p.box_y = {p.at_y[0] / w, p.at_y[1] / h};
    const auto v = painter->at(p);
    return {v[0], v[1], v[2], v[3]};
  }
};

// What is kept of one package.
struct Of {
  Shaders::Kept kept;
  std::map<ir::Hash, std::shared_ptr<const Image>> images;
  std::map<std::string, std::shared_ptr<const Asked>> paints;  // by shader and all that it is given, so instants alike have one
};

// The nodes whose values shader `node`, and those that make its textures, are given, in the order of NodePaints::shader.
std::vector<std::uint32_t> given_to(const schema::Composition& comp, std::uint32_t node) {
  const auto& all = *comp.nodes();
  std::vector<std::uint32_t> shaders{node}, out;
  for (std::size_t k = 0; k < shaders.size(); ++k) {
    for (std::uint32_t i = 0; i < all.size(); ++i)
      if (all.Get(i)->kind_as_ShaderValue() && all.Get(i)->parent() == std::int64_t(shaders[k])) out.push_back(i);
    if (const auto* textures = all.Get(shaders[k])->kind_as_Shader()->textures())
      for (const schema::ShaderTexture* t : *textures) {
        if (t->node() >= all.size()) continue;
        if (all.Get(t->node())->kind_as_SampledField()) out.push_back(t->node());
        if (all.Get(t->node())->kind_as_Shader() && std::find(shaders.begin(), shaders.end(), t->node()) == shaders.end()) shaders.push_back(t->node());
      }
  }
  std::sort(out.begin(), out.end());
  out.erase(std::unique(out.begin(), out.end()), out.end());
  return out;
}

}  // namespace

ShaderPaints::ShaderPaints(int threads) {
  auto mutex = std::make_shared<std::mutex>();
  auto all = std::make_shared<std::map<const ir::Container*, Of>>();
  code_of_paints([=](const ir::Container& package, const eval::SceneEvaluator&, const eval::EvaluatedScene& scene, std::uint32_t shader,
                     std::uint32_t user) -> std::shared_ptr<const PaintCode> {
    std::scoped_lock lock(*mutex);
    Of& of = (*all)[&package];
    const std::vector<std::uint32_t> from = given_to(*package.package()->composition(), shader);
    std::string key = std::to_string(shader);
    // One that stands in a time of its own is given what holds then, which is not looked into here.
    const auto& paints = scene.nodes[user].paints;
    bool same = scene.domains.empty() || (paints && from.size() == paints->shader.size());  // it isn't where the shape has another shader beside this one
    for (std::size_t k = 0; same && k < from.size(); ++k) {
      const auto& value = scene.nodes[from[k]][package.package()->composition()->nodes()->Get(from[k])->kind_as_ShaderValue() ? PropertyId::ShaderElement : PropertyId::SampleTime];
      same = scene.domains.empty() || value == paints->shader[k];
      key.append(reinterpret_cast<const char*>(value.data()), sizeof value);
    }
    if (!same) throw Refused("a paint by a shader whose values are, or may be, those of another time than the scene's");
    if (of.paints.size() > 512) of.paints.clear();
    std::shared_ptr<const Asked>& at = of.paints[key];
    if (!at) {
      Reading::Shaders told;
      Shaders shaders{*package.package(), scene.nodes, scene.nodes, package, of.kept, of.images, told, threads};
      const schema::Shader& s = shaders.shader(shader);
      if (s.point() != schema::ShaderPoint::Paint) throw Refused("a shape painted by a shader of another kind");
      const Code& code = shaders.code(shader);
      auto made = std::make_shared<Asked>();
      made->code = of.kept.codes.at({s.source()->index(), s.type_name()->str()});
      made->painter = code.painter(shaders.values(shader), shaders.seed(s));
      at = std::move(made);
    }
    return at;
  });
}
ShaderPaints::~ShaderPaints() { code_of_paints({}); }

}  // namespace palladion::reference::scene
