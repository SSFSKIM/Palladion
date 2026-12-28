// What a surface's shader answers at points of it, with the numbers and the textures that a scene gives it (C12 N6): the examined code run
// here (spirv.h Runner), for who wants its colours without a GPU. There is no compiler in it.
#pragma once
#include <array>
#include <cstdint>
#include <map>
#include <memory>
#include <span>

#include "palladion/shaderc/spirv.h"
#include "palladion/shaderc/wire/shaderc_generated.h"

namespace palladion::shaderc {

/// A point of a surface, as palladion.shader's MaterialPoint has it: seen from square on, its normal the triangle's. `x` and `y` are
/// ways along the surface, as long as what the point stands for is wide.
struct SurfaceAt {
  std::array<float, 3> position{}, x{}, y{};  // in the scene
  std::array<float, 3> own{}, own_x{}, own_y{};
  std::array<float, 3> normal{0, 0, 1};
  bool front = true;
  std::array<float, 2> uv{}, uv_x{}, uv_y{}, uv2{}, uv2_x{}, uv2_y{};
  std::array<float, 4> color{}, color_x{}, color_y{};
  float value = 0, value_x = 0, value_y = 0;
  std::array<float, 3> base{};
  float frame = 1;
};

/// What it sends of the light that comes to it, matte and as a mirror, and what it gives of its own, in cd/m2.
struct SurfaceSaid {
  bool known = false;   // it ended, and with numbers
  bool screens = false;  // the three are in sRGB's primaries, as a drawing's colours are; else in the light's (ir/light_colour.h)
  std::array<float, 3> matte{}, mirror{}, glow{};
  float rough = 1, opacity = 1;
  std::uint64_t steps = 0;  // of the runner
  float metal = 0;          // of its colour, how much is in `mirror`
};

/// What a scene gives the shaders of a question, by the question's own parts: each one's code, taken apart, and the textures that no shader
/// makes. What is read from many threads at once.
struct SceneGives {
  std::map<const wire::CheckT*, std::shared_ptr<const Module>> modules;
  std::map<const wire::CheckTextureT*, RunTexture> textures;
};

/// Of a question of one moment of a SurfaceMaterial or a PaintedSurface. Each call starts anew, so what it says hangs on nothing that was
/// asked before, and any thread may.
void surface_answers(const wire::CheckT& question, const SceneGives& scene, std::span<const SurfaceAt> at, std::span<SurfaceSaid> said);

}  // namespace palladion::shaderc
