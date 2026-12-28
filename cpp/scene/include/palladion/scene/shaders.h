// What a scene asks of the shaders its package brings, without drawing a frame (C12 N6): for the build, which tries each
// shader on it.
#pragma once
#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <utility>
#include <vector>

#include "palladion/eval/scene.h"
#include "palladion/eval/fields.h"
#include "palladion/ir/diagnostics.h"
#include "palladion/scene/description.h"

namespace palladion::scene {

/// Calls the scene's effects and its surfaces' materials make over its frames, each once, of themselves and of the shaders
/// whose textures they read (which a call also holds). Every clip that a number of theirs follows is looked at as it begins and
/// ends and between, and of what is met those that differ most are given, the most different first: so few of them tell
/// already what the scene does with a shader. SHADER_FIELD, and nothing, where one of those frames gives a shader what is no
/// finite number.
inline constexpr std::size_t kMostMoments = 48;  // of one shader; more where more than 16 nodes share its code
struct MetCall {
  std::shared_ptr<const ShaderCall> call;
  /// Of a Matter's: what is asked with it, and in which of the frames that were looked at, ascending.
  struct Body {
    std::uint32_t node;  // a Surface: its skin, or with `inside` what it bounds, itself or as the first of several
    bool inside;
  };
  struct From {
    std::shared_ptr<const std::vector<Body>> bodies;
    std::vector<std::int64_t> frames;
  };
  std::vector<From> from;
};
std::optional<std::vector<MetCall>> shader_calls(const eval::SceneEvaluator& scene, ir::Diagnostics& diagnostics);

/// The calls that surfaces' materials make, for who evaluates the scene by itself and asks no more of it.
class MaterialCalls {
 public:
  /// By ShaderValue node, numbers in place of the scene's.
  using Own = std::pair<std::uint32_t, std::array<double, 4>>;
  /// Null with the diagnostics where the build has not compiled a shader of the scene. It keeps `scene` in view, which outlives it.
  static std::unique_ptr<MaterialCalls> of(const eval::SceneEvaluator& scene, ir::Diagnostics& diagnostics);
  ~MaterialCalls();
  /// Of Surface node `surface`, whose shader has these numbers (EvaluatedNode's paints).
  std::shared_ptr<const ShaderCall> at(std::uint32_t surface, std::span<const std::array<double, 4>> numbers, std::span<const Own> own = {}) const;

 private:
  struct Held;
  explicit MaterialCalls(std::unique_ptr<Held> held);
  std::unique_ptr<Held> held_;
};

/// How far a filter may read in a frame of `height` pixels, in pixels: its reach there, a part of one counted whole.
std::uint32_t reach_pixels(const ShaderCall& call, std::uint32_t height, double frame_height);

/// The four numbers at one place of a curve texture, in row order. Hold the planes for one upload or read.
struct CurveTexels {
  explicit CurveTexels(const FieldSample& s)
      : data(s.curve->curve(s.column, s.moment)), width(s.curve->width(s.column)), masks(1u << s.curve->axes()), pair(s.plane == FieldSample::kPair),
        first(pair ? 0 : (s.plane * 4) % masks), component(pair ? 0 : (s.plane * 4) / masks) {}
  std::array<double, 4> operator()(std::size_t row) const {
    const auto at = pair ? row : row * width + component;
    return {data->at(first, at), data->at(first + 1, at), masks > 2 ? data->at(first + 2, at) : 0, masks > 2 ? data->at(first + 3, at) : 0};
  }
  std::shared_ptr<const eval::GridField::Curve> data;
  std::uint32_t width, masks;
  bool pair;
  std::uint32_t first, component;
};

/// The least and the greatest value of each component of a field's sample; `resource` gives a resource's bytes by its hash.
std::vector<std::array<double, 2>> bounds(const FieldSample& sample, const std::function<std::span<const std::uint8_t>(const Hash&)>& resource);

/// `count` of its numbers from the `from`th, place after place and in one component after component, as floats of 32 bits.
std::vector<float> numbers(const FieldSample& sample, const std::function<std::span<const std::uint8_t>(const Hash&)>& resource, std::size_t from, std::size_t count);

/// The words a kernel is given for a call's `values`: those of a [Color] field made linear light, as the frame's colours
/// are; the rest as they are.
std::vector<std::uint32_t> params_words(const schema::BakedShader& shader, const ShaderCall& call, std::size_t moment = 0);

}  // namespace palladion::scene
