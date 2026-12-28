// What stands for a surface that wears a package's shader wherever that isn't asked by place: in a mirror, in a wide gloss, in the light that
// it sends on, and where a device draws no shaders. It is the mean of what the shader draws over the surface, found when the package is
// built, on this processor. Who can ask the shader by place takes that, and none of this.
#pragma once
#include <array>
#include <cstdint>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

#include "palladion/eval/surface_answers.h"
#include "palladion/eval/time.h"
#include "palladion/ir/blobs.h"
#include "palladion/ir/container.h"
#include "palladion/ir/diagnostics.h"
#include "palladion/ir/hash.h"
#include "palladion/ir/schema.h"

namespace palladion::eval {

class OpensShaderSays;  // shader_says.h

/// A surface on the whole, as an author states one: linear, in sRGB's primaries; `light` in cd/m2.
struct StandLook {
  std::array<double, 3> color{}, light{};
  float metalness = 0, roughness = 1;
  bool operator==(const StandLook&) const = default;
};
struct StandIn {
  std::uint32_t surface = 0;
  std::vector<std::int64_t> frames;  // the moments, ascending
  std::vector<StandLook> looks;      // at each of them: between two it goes over evenly
  bool told = false;                 // its shader has said it; else it is a grey as bright as the surface's BaseColor
  StandLook at(const FrameGrid& grid, std::int64_t time) const;
};

/// What shaders said on the whole at so many points, by all that those answers follow, so that an edit of anything else asks none of them
/// again. For a process that builds one scene after another, by several jobs at once.
class KeptStandIns {
 public:
  /// Sums over the points that it answered at.
  struct Said {
    std::array<double, 3> color{}, light{};  // light's primaries (ir/light_colour.h)
    double bright = 0, metal = 0;            // of the colour its luminance, and how much of that is a metal's
    double metals = 0, rough = 0, of = 0;    // each point counts by its opacity
    std::uint32_t known = 0, asked = 0;
    std::uint64_t steps = 0;
  };
  std::optional<Said> find(const ir::Hash& of) const;
  void keep(const ir::Hash& of, const Said& said);

 private:
  static constexpr std::size_t kMost = 1 << 14;
  mutable std::mutex mutex_;
  std::map<ir::Hash, Said> said_;
};

struct StandInOptions {
  unsigned threads = 0;
  OpenSurfaceAnswers answers = {};        // of the shaders that surfaces wear,
  const OpensShaderSays* says = nullptr;  // and of what bodies are made of
  const ir::Blobs* blobs = nullptr;       // where the points of a SampledMesh are; without them such a surface has a grey
  KeptStandIns* kept = nullptr;           // asked first, and told: the result is the same one
  std::uint32_t places = 64;              // that a shader is asked at, at a moment; fewer of a dear one
  std::uint32_t most_moments = 32;        // of a surface whose shader's numbers change
  struct Times {
    double seconds = 0;
    std::uint32_t surfaces = 0, looked = 0;  // and the instants that were worked out
    std::uint64_t asked = 0, kept = 0;       // points, and those among them that were found
    std::uint64_t steps = 0;                 // of the runner, for the points that weren't
  }* times = nullptr;
};

/// The surfaces of a package that ask for one and have none in it.
std::vector<std::uint32_t> wants_stand_ins(const schema::ScenePackage& package);
/// Of a package with its other bakes and its compiled shaders: of each of those that is ever seen, by surface. Says SHADER_NOT_TOLD of one
/// that could not be asked.
std::vector<StandIn> bake_stand_ins(const ir::Container& package, ir::Diagnostics& diagnostics, const StandInOptions& options = {});

/// Those that a built package holds. An error where they are not as a build writes them.
std::vector<StandIn> held_stand_ins(const schema::ScenePackage& package, std::string& error);

}  // namespace palladion::eval
