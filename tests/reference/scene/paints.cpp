#include "paints.h"

#include <algorithm>
#include <map>
#include <mutex>
#include <optional>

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
  std::int64_t opens = 0;  // the frame that `now` is the opening of,
  std::optional<eval::EvaluatedScene> now;
  std::map<std::uint32_t, std::shared_ptr<const Asked>> paints;  // and its paints, by shader
};

}  // namespace

ShaderPaints::ShaderPaints(int threads) {
  auto mutex = std::make_shared<std::mutex>();
  auto all = std::make_shared<std::map<const ir::Container*, Of>>();
  code_of_paints([=](const ir::Container& package, const eval::SceneEvaluator& evaluator, const eval::EvaluatedScene& scene, std::uint32_t shader,
                     std::uint32_t user) -> std::shared_ptr<const PaintCode> {
    std::scoped_lock lock(*mutex);
    Of& of = (*all)[&package];
    // Its values are those at the frame's opening, whatever the shutter.
    const std::int64_t opens = evaluator.grid().frame_start(evaluator.grid().frame_at(scene.time));
    if (!of.now || of.opens != opens) of.now = evaluator.evaluate(opens), of.opens = opens, of.paints.clear();
    // One that stands in a time of its own is given what holds then, which is not looked into here.
    if (const auto& paints = of.now->nodes[user].paints; paints && !of.now->domains.empty())
      for (const auto& given : paints->shader)
        if (std::none_of(of.now->nodes.begin(), of.now->nodes.end(), [&](const eval::EvaluatedNode& n) { return n[PropertyId::ShaderElement] == given || n[PropertyId::SampleTime] == given; }))
          throw Refused("a paint by a shader whose values are those of another time than the scene's");
    std::shared_ptr<const Asked>& at = of.paints[shader];
    if (!at) {
      Reading::Shaders told;
      Shaders shaders{*package.package(), of.now->nodes, of.now->nodes, package, of.kept, of.images, told, threads};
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
