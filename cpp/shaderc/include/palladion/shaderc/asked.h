// What a package's shader says at a place, worked out on this processor by the kernel that the checker tries it with (wire.fbs
// Compiled.examined). A build asks it where it needs to know what a thing looks like and no frame is drawn: it needs no GPU, and
// machines are told the same but for how their mathematics libraries round a sine. A place takes some microseconds.
#pragma once
#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <vector>

#include "palladion/shaderc/spirv.h"

namespace palladion::shaderc {

/// A place in a body at rest (palladion.shader's InsidePoint).
struct InsideAsked {
  std::array<float, 3> at{};
  float width = 0, seconds = 0, depth = 0;
};

/// A point of a surface (palladion.shader's MaterialPoint): its parts in the order in which they are pushed.
struct SurfaceAsked {
  std::array<float, 3> position{}, position_x{}, position_y{}, own{}, own_x{}, own_y{}, normal{0, 0, 1}, normal_x{}, normal_y{}, flat{0, 0, 1}, to_eye{0, 0, 1};
  bool front = true;
  std::array<float, 2> uv{}, uv_x{}, uv_y{}, uv2{}, uv2_x{}, uv2_y{};
  std::array<float, 4> color{}, color_x{}, color_y{};
  float value = 0, value_x = 0, value_y = 0;
  std::array<float, 4> tangent{};
  std::array<float, 3> base{};
  float frame = 1;
  bool cut = false, inside_given = false;
};

class Asked {
 public:
  /// What a Matter says there: what a thick piece sends back of even light, and the light it sends itself in cd/m2, as light
  /// (light_colour.slang). Not whichever it leaves unsaid.
  struct Matter {
    std::optional<std::array<float, 3>> color, light;
  };

  /// And a surface's material: its colour, whether it is a metal and how rough, and the light that it sends itself, as light.
  struct Surface {
    std::array<float, 3> color{}, light{};
    float metal = 0, roughness = 0;
    float opacity = 1;  // how much of what lies behind it covers
  };

  /// Of a Matter's kernel, with the words of its numbers (without the engine's own, wrapper.h kInsideFields) and what its handles stand
  /// for, in the order of its fields. Null where it can't be read, which the check tells of.
  static std::shared_ptr<const Asked> matter(std::span<const std::uint8_t> examined, std::vector<std::uint32_t> words, std::vector<RunResource> resources);

  /// Likewise of an ISurfaceMaterial's.
  static std::shared_ptr<const Asked> surface(std::span<const std::uint8_t> examined, std::vector<std::uint32_t> words, std::vector<RunResource> resources);
  /// And of an IDataTexel's that runs once, for a texture of this size.
  static std::shared_ptr<const Asked> texture(std::span<const std::uint8_t> examined, std::vector<std::uint32_t> words, std::vector<RunResource> resources, std::uint32_t width,
                                              std::uint32_t height, std::uint32_t seed);

  /// And what an IDataPasses makes, whole: every texel of every pass, each reading the pass before. `rule`: its own `passes` and `size`
  /// (Compiled.passes); `kept`: what of a texel its format holds. Nothing where it asks for more than kMostMade texels in all, too many for
  /// a build, or ends in a fault.
  static constexpr std::uint64_t kMostMade = std::uint64_t(1) << 22;
  using Texel = std::array<std::uint32_t, 4>;
  static std::optional<RunTexture> in_passes(std::span<const std::uint8_t> examined, std::span<const std::uint8_t> rule, std::vector<std::uint32_t> words, std::vector<RunResource> resources,
                                             std::uint32_t width, std::uint32_t height, std::uint32_t seed, const std::function<Texel(Texel)>& kept);

  /// Nothing where it ends in a fault or makes what is no number, of which the check tells too. From several threads at once.
  std::optional<Matter> inside(const InsideAsked& at) const;
  std::optional<Surface> on(const SurfaceAsked& at) const;
  /// Whether a surface's looks another way from another side (`toEye`).
  bool by_eye() const { return by_eye_; }
  /// The bits of its four parts; what its format lacks is as the shader leaves it.
  std::optional<Texel> texel(std::uint32_t x, std::uint32_t y) const;

 private:
  static std::shared_ptr<Asked> open(std::span<const std::uint8_t> examined, std::size_t before, std::vector<std::uint32_t> words, std::vector<RunResource> resources);
  explicit Asked(Module m) : module_(std::move(m)) {}
  std::optional<Outcome> run(std::span<const std::uint32_t> point, std::array<std::uint32_t, 3> thread = {}) const;

  Module module_;
  Given given_;
  std::vector<std::uint32_t> push_;  // whole, but for the words of the point
  std::vector<RunResource> resources_;
  bool by_eye_ = false;
  mutable std::mutex lock_;
  mutable std::vector<std::unique_ptr<Runner>> idle_;  // one runs for one asker at a time
};

}  // namespace palladion::shaderc
