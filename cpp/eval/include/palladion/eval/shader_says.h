// What the shaders that a package brings say of a scene's things, asked on this processor as the scene is built: for what is worked
// out of it then, which has no frame to look at (sent_light.h). Who has the compiled shaders gives it (cpp/scene, shader_says.h).
#pragma once
#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>

#include "palladion/ir/hash.h"

namespace palladion::eval {

class SceneEvaluator;

/// One shader with the numbers it is given at an instant. From several threads at once.
class ShaderSays {
 public:
  virtual ~ShaderSays() = default;
  /// Whether it can be asked at all. Its code and what it reads are made ready at the first call of this, which goes before any
  /// question: who wants to know only whether two are alike looks at `hash`.
  virtual bool opens() const = 0;
  /// What a body that is made of it sends, as light (light_colour.slang): the share of even light that comes back of it, and light of its
  /// own in cd/m2. Not whichever it leaves as the body states it.
  struct Sent {
    std::optional<std::array<float, 3>> color, light;
  };
  /// At a place of the body at rest, in metres (shaders.h RestPlace), with what is finer than `width` faded, `depth` below its skin.
  virtual Sent inside(const std::array<float, 3>& place, float width, float depth) const = 0;

  /// A point of a surface, or a patch of one that is seen whole: palladion.shader's MaterialPoint. What ends in X and Y there is the
  /// way across the patch and up it, so that a pattern finer than that is faded and a picture read as small as it. Left out is as where the
  /// mesh has none. Who looks isn't said: a shader that looks at `toEye` gives the mean over all sides, by how much light goes there.
  struct Point {
    std::array<float, 3> position{}, position_x{}, position_y{};  // in the scene, in metres
    std::array<float, 3> own{}, own_x{}, own_y{};                 // in the surface's own space
    std::array<float, 3> normal{0, 0, 1}, flat{0, 0, 1};          // of unit length, towards who looks
    std::array<float, 2> uv{}, uv_x{}, uv_y{}, uv2{}, uv2_x{}, uv2_y{};
    std::array<float, 4> color{};    // the mesh's, there
    float value = 0;                 // the number that the mesh has there
    std::array<float, 4> tangent{};  // and its hand
    std::array<float, 3> base{};     // the surface's own colour, linear, in sRGB's primaries
    float frame = 1;                 // the metres that the picture's height covers there
  };
  /// Its colour and the light that it sends itself, as light; whether it is a metal, how rough, and how much of what lies behind it covers.
  struct Look {
    std::array<float, 3> color{}, light{};
    float metal = 0, roughness = 0, opacity = 1;
  };
  /// Of a surface's material. Nothing where it makes what is no number.
  virtual std::optional<Look> surface(const Point& at) const = 0;

  ir::Hash hash;             // of its code and of all that it is given: two that are alike say the same
  bool reads_depth = false;  // whether it looks at the depth
  bool uses_base = false;    // whether it can leave its colour as the body states it
};

/// Those of one scene.
class SceneSays {
 public:
  virtual ~SceneSays() = default;
  /// A component of what the ShaderValue node `value` is then.
  using Given = std::function<double(std::uint32_t value, std::uint32_t component)>;
  /// Of the Shader node `shader`, a Matter (then `inside` is asked) or an ISurfaceMaterial (then `surface` is). Null for one
  /// that answers to the light. This outlives it.
  virtual std::shared_ptr<const ShaderSays> says(std::uint32_t shader, const Given& given) const = 0;
};

class OpensShaderSays {
 public:
  virtual ~OpensShaderSays() = default;
  /// `scene` outlives it. Null where the scene has none.
  virtual std::unique_ptr<const SceneSays> of(const SceneEvaluator& scene) const = 0;
};

}  // namespace palladion::eval
