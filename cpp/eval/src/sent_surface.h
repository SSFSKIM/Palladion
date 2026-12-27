// What a surface sends whose material a shader draws (palladion.shader's ISurfaceMaterial), for the light that surfaces send on
// (sent_light.cpp): asked where light meets it, a patch of the surface at a time, whichever ray comes first, so that the numbers don't
// depend on who asks. A patch is about a 64th of the surface's longest side. What is finer than that is spread over its patch.
#pragma once
#include <array>
#include <cstdint>
#include <memory>
#include <mutex>
#include <optional>
#include <unordered_map>
#include <vector>

#include "palladion/eval/shader_says.h"
#include "rays.h"

namespace palladion::eval {

class SentSurface {
 public:
  using Look = ShaderSays::Look;
  /// What of a surface its shader is told that is the same everywhere on it.
  struct Of {
    const rays::Shape* shape = nullptr;  // outlives it
    rays::Move to_world;
    std::array<double, 3> origin{};  // what `to_world` leaves out of a place in the scene
    std::array<float, 3> base{1, 1, 1};
    bool colors = false;   // the shape's colours are the mesh's own
    bool inwards = false;  // its triangles are written the other way round
    float frame = 1;       // ShaderSays::Point
    bool alone = true;     // else one of many copies, of which each is asked little
  };
  /// `says` opens.
  SentSurface(std::shared_ptr<const ShaderSays> says, const Of& of);

  /// At a point of a triangle, by the shares of its second and third corner. Nothing where the shader makes what is no number. From several
  /// threads at once.
  const std::optional<Look>& at(std::uint32_t triangle, float b, float c) const;

 private:
  std::optional<Look> asked(std::uint32_t triangle, std::uint32_t parts, std::uint32_t i, std::uint32_t j, bool upper) const;
  std::optional<Look> asked(std::uint32_t patch) const;
  std::optional<Look> point(std::uint32_t triangle, float b, float c, float wide) const;
  std::uint32_t parts(std::uint32_t triangle) const;

  static constexpr float kLongest = 64;
  static constexpr std::uint32_t kPoints = 4;
  const std::shared_ptr<const ShaderSays> says_;
  const Of of_;
  float side_ = 0;  // of a patch, in metres
  // Of a mesh finer than that: which patch each triangle is part of, and where in `members_` the triangles of each patch begin.
  std::vector<std::uint32_t> patch_, first_, members_;
  struct Part {
    std::mutex lock;
    std::unordered_map<std::uint64_t, std::optional<Look>> had;
  };
  mutable std::vector<Part> parts_;
};

}  // namespace palladion::eval
