// What a surface answers whose look a package's shader gives, for who needs its colours while the package is built (sent_light.h). This
// library neither compiles nor runs a shader: who built them gives it this (cpp/daemon/jobs/src/shader_answers.cpp).
#pragma once
#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <span>
#include <utility>

#include "palladion/ir/container.h"
#include "palladion/ir/hash.h"

namespace palladion::eval {

class SceneEvaluator;
struct EvaluatedScene;

/// A point of a surface, as a shader is told of one (palladion.shader's MaterialPoint).
struct SurfacePoint {
  std::array<float, 3> position{}, x{}, y{};  // in the scene; two ways along the surface, as long as what the point stands for is wide
  std::array<float, 3> own{}, own_x{}, own_y{};  // the same in the surface's own space
  std::array<float, 3> normal{0, 0, 1};       // unit, in the scene, on the side that is asked about
  bool front = true;                          // which is its front
  std::array<float, 2> uv{}, uv_x{}, uv_y{}, uv2{}, uv2_x{}, uv2_y{};
  std::array<float, 4> color{}, color_x{}, color_y{};  // the mesh's own there
  float value = 0, value_x = 0, value_y = 0;
  std::array<float, 3> base{};                // its BaseColor
  float frame = 1;                            // what the picture's height covers there, in the scene's units
};

/// Colours of light, in the primaries that light is counted in (ir/light_colour.h).
struct SurfaceAnswer {
  bool known = false;  // the rest is nothing where the shader had no answer
  std::array<float, 3> matte{}, mirror{};  // of the light that comes to it, what it sends on every way and what it mirrors
  std::array<float, 3> glow{};             // light of its own, in cd/m2
  float rough = 1, opacity = 1;
  std::uint64_t steps = 0;                 // what finding it took, the same on every machine
  float metal = 0;                         // how much of its colour is a metal's: `mirror` is that, and the .04 that what is none mirrors
};

/// The shaders of one scene, for one thread at a time.
class SurfaceAnswers {
 public:
  /// Numbers of a ShaderValue node in place of the scene's: a copy's own.
  using Own = std::pair<std::uint32_t, std::array<double, 4>>;
  /// One surface's shader with the numbers and the textures that it has at a moment.
  class Call {
   public:
    virtual ~Call() = default;
    /// Of the code, the numbers and the textures, all that the answers at a point follow.
    ir::Hash follows;
    /// The answers at so many points, the same whatever was asked before. From any thread.
    virtual void at(std::span<const SurfacePoint> points, std::span<SurfaceAnswer> answers) const = 0;
    /// The same with a copy's own numbers; null where nothing can be said of it. From the shaders' thread.
    virtual std::shared_ptr<const Call> with(std::span<const Own> own) const = 0;
  };

  virtual ~SurfaceAnswers() = default;
  /// Of Surface node `surface`, which wears a shader and is there, as `now` has it; null where nothing can be said of it.
  virtual std::shared_ptr<const Call> call(std::uint32_t surface, const EvaluatedScene& now) = 0;
};
/// Opens those of a package, whose evaluator outlives them; null where they can't be asked.
using OpenSurfaceAnswers = std::function<std::unique_ptr<SurfaceAnswers>(const ir::Container& package, const SceneEvaluator& scene)>;

}  // namespace palladion::eval
