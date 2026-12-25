// A surface's look written as code of the package's own, by the page that says what it is told and what it answers
// (docs/doperpowers/specs/2026-12-25-materials-exactly.md). The code is the author's Slang and the module that it imports, both as
// the package holds them; slangc makes C++ of them, and a caller of our own asks it at each place a ray sees.
#pragma once
#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "vec.h"

namespace palladion::reference::scene {

struct Image;

/// A place of a surface as its code is told of it. `...x` and `...y`: the change to a place a 1024th of a pixel to the right and below.
struct Told {
  static constexpr double kFiner = 1024;
  Vec at, at_x, at_y;
  Vec own, own_x, own_y;
  Vec normal, normal_x, normal_y, flat, to_eye;
  bool front = true;
  std::array<std::array<double, 2>, 2> uv{}, uv_x{}, uv_y{};  // two sets
  Vec color{1, 1, 1};
  double alpha = 1, value = 0;
  Vec base;
  double frame = 0;
  Vec tangent;
  double hand = 0;
};

/// What a material answers, before the light page's rules of holding it.
struct Answered {
  Vec base, light;  // over sRGB's primaries; light in cd/m2
  double metalness = 0, roughness = 1;
  double shaded = 1, opacity = 1;  // of the light from all round; and of the surface's own opacity
  std::optional<Vec> normal;       // of any length
  double spread = 0;
  bool alone = false;  // `light` is all it sends
};

class Written {
 public:
  virtual ~Written() = default;
  virtual Answered at(const Told& told) const = 0;
};

/// A shader's code, made to run here.
class Code {
 public:
  struct File {
    std::string path, text;  // the path as an import finds it
  };
  struct Field {
    enum class Type : std::uint8_t { Float, Int, Uint, Bool, Texture, Sampler } type = Type::Float;
    std::string name;
    unsigned size = 1, elements = 1;
  };
  struct Sampler {
    bool smooth = true;
    enum class Wrap : std::uint8_t { Clamp, Repeat, Mirror } u = Wrap::Clamp, v = Wrap::Clamp;
  };
  struct Texture {
    std::shared_ptr<const Image> image;
    bool color = false;  // its colours arrive as light
  };
  struct Values {
    std::vector<double> numbers;  // of the fields of numbers, in their order
    std::vector<Texture> textures;
    std::vector<Sampler> samplers;
  };
  /// `module`: the text of palladion.shader. Of `files` the first holds the type. Throws Refused with what slangc says.
  Code(const std::string& module, const std::vector<File>& files, const std::string& type, std::vector<Field> fields);
  ~Code();
  Code(const Code&) = delete;
  std::unique_ptr<const Written> with(Values values) const;  // it outlives what it gives
  /// Whose C++ it is.
  static std::string compiler();

 private:
  struct Library;
  std::vector<Field> fields_;
  std::unique_ptr<const Library> library_;
};

}  // namespace palladion::reference::scene
