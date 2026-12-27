// What a body sends whose inside a shader says (palladion.shader's IMatter), for the light that surfaces send on (sent_light.cpp): asked
// where light meets it, a cell of the body at rest at a time, so that it holds for every cut and every place that the body is moved to.
// A cell is a 64th of the body's longest side. What is finer than that, a thin vein, is spread over its cell.
#pragma once
#include <array>
#include <cstdint>
#include <memory>
#include <mutex>
#include <unordered_map>

#include "palladion/eval/depth.h"
#include "palladion/eval/shader_says.h"

namespace palladion::eval {

class SentInside {
 public:
  using Place = std::array<float, 3>;
  /// The means over a cell, as light, of what the shader says; and in what share of it that says one, what is stated for the body holding in
  /// the rest: the light sent is `color` + (1 - colors) * the body's.
  struct Sent {
    Place color{}, light{};
    float colors = 0, lights = 0;
  };

  /// `low` and `high`: the box that the body has at rest. `depth`: where the shader looks at that, else null.
  SentInside(std::shared_ptr<const ShaderSays> says, const Place& low, const Place& high, std::shared_ptr<const BodyDepth> depth);

  /// At a place of the body at rest; one outside of the box is taken for the nearest in it. From several threads at once.
  Sent at(const Place& place) const;

 private:
  Sent asked(const std::array<std::uint32_t, 3>& cell) const;

  static constexpr std::uint32_t kLongest = 64;
  const std::shared_ptr<const ShaderSays> says_;
  const std::shared_ptr<const BodyDepth> depth_;
  const Place low_;
  float side_ = 0;  // of a cell; 0: the body is a point
  std::array<std::uint32_t, 3> count_{1, 1, 1};
  struct Part {
    std::mutex lock;
    std::unordered_map<std::uint32_t, Sent> had;
  };
  mutable std::array<Part, 64> parts_;
};

}  // namespace palladion::eval
