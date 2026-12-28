// A surface's look written as code of the package's own, by the page that says what it is told and what it answers
// (docs/doperpowers/specs/2026-12-25-materials-exactly.md). The code is the author's Slang and the module that it imports, both as
// the package holds them; slangc makes C++ of them, and a caller of our own asks it at each place a ray sees.
#pragma once
#include <array>
#include <cstdint>
#include <functional>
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
  bool cut = false, inside_given = false;  // a face that a cutter left; and `base` is the colour stated of what it is made of inside
  double depth = 0;  // metres below the skin of the body at rest: of such a face
  Vec below;  // the light that this gives there, which comes on top of what the surface's own code says it sends
  std::array<std::array<double, 2>, 2> uv{}, uv_x{}, uv_y{};  // two sets
  Vec color{1, 1, 1};
  double alpha = 1, value = 0;
  Vec base;
  double frame = 0;  // metres that the picture's height covers there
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

/// What a body is made of below its skin, asked at a place of a surface that lies in it: the cut face that names it, or the skin of what
/// is carved out of it.
struct Matter {
  Place rest;    // from the surface's own space to that of the body at rest, in metres
  Vec light;     // what is stated for the whole body where the code says nothing of it; its colour is Told's `base`
  double metalness = 0, roughness = 0.5;  // the body's own
  double seconds = 0;
  std::uint32_t seed = 0;
};

/// How much light arrives at a painted surface, as the page has it; its colours over sRGB's primaries, in cd/m2.
struct Arriving {
  struct Lamp {
    double arrives = 0, facing = -1;
    Vec light, to;
  };
  static constexpr std::size_t kLamps = 4;
  std::array<Lamp, kLamps> lamps;  // those that it is told of apart
  double together = 0, open = 1, shine = 0;
  Vec around, rest, highlight, unshaded;
};
/// What a painted surface answers: a colour as the picture shows it, or light in cd/m2, over sRGB's primaries.
struct Shown {
  Vec color;
  bool light = false;
  double opacity = 1;  // of its own
};

class Written {
 public:
  virtual ~Written() = default;
  /// Of a material; and of a surface that is painted, which has no matter.
  virtual Answered at(const Told& told) const = 0;
  virtual bool painted() const { return false; }
  virtual Shown shown(const Told&, const Arriving&) const { return {}; }
};

/// A texture of numbers, `channels` to a texel, each the bits of a float or, where they are `whole`, itself. Rows from the top.
/// Whoever reads one that lacks channels gets 0 for blue and green and 1 for alpha.
struct Numbers {
  std::uint32_t width = 0, height = 0;
  unsigned channels = 4;
  bool whole = false;
  std::vector<std::uint32_t> words;
};

/// Numbers on a regular grid at an instant, as the schema (SampledField, ColumnKind) and the page say what lies between them.
struct Grid {
  struct Axis {
    std::int64_t count = 1;
    enum class Past : std::uint8_t { Pad, Reflect, Repeat } past = Past::Pad;
    double first = 0, step = 1;  // the place of sample 0, and from one to the next
  };
  std::vector<Axis> axes;  // 1 to 3
  unsigned width = 1;      // numbers to a place
  /// The i-th number of the moment's sample and of the one after it, the first axis' places the fastest; and of what they
  /// change by in a second, or the flow that carries them.
  using Of = std::function<double(std::size_t)>;
  Of now, next, from, to;
  enum class Between : std::uint8_t { Still, Mixed, Cubic, Followed } between = Between::Still;
  double share = 0, seconds = 0;  // how far from the one to the other, and how long that takes
  bool nearest = false;   // the nearest place's
  bool weighed = false;   // a colour counts by its alpha, the fourth
  bool encoded = false;   // a colour is mixed as it is encoded, and is light after that
  /// What `reading` goes by between the samples of the column, and between those of `from` and `to`: the package's own words (SamplesBetween).
  enum class Way : std::uint8_t { Straight, Curve, Nearest } way = Way::Straight, change_way = Way::Straight;
  /// Keeps what is worked out once of a moment's numbers for whoever reads them again: of `now`, `next`, `from` or `to` (0 to 3), its
  /// component, and after how many places along x they begin again (0 as the axis says). None: worked out for each reader.
  using Made = std::shared_ptr<const std::vector<double>>;
  std::function<Made(unsigned which, unsigned component, int around, const std::function<Made()>& make)> kept;
  /// At a place counted in samples from the first one, mixed straight: what a shader takes of a grid by `at`, `sample` and `mean`.
  std::array<double, 4> at(std::array<double, 3> samples) const;

 private:
  std::array<double, 4> mixed(const Of& of, const std::array<double, 3>& samples, unsigned width, bool value) const;
};

/// A column of one number on one axis or two as a shader's `reading` has it: between its samples by the column's own word at each moment, and
/// then between the moments. With `around` the first place along x comes again after so many, whatever the axis says of its ends.
class GridReading {
 public:
  GridReading(std::shared_ptr<const Grid> grid, int around);
  /// At a place counted in samples: the number, and what it changes by for each step along x and along y. Past an end that is held nothing changes.
  std::array<double, 3> at(std::array<double, 2> samples) const;

 private:
  struct Moment {
    Grid::Way way = Grid::Way::Straight;
    Grid::Made numbers;  // of a curve four to a place (two on one axis): the number, its slopes along x and y, and the mixed one
  };
  std::array<double, 3> of(const Moment& moment, const std::array<double, 2>& samples) const;
  std::shared_ptr<const Grid> grid_;
  std::array<Grid::Axis, 2> axes_;
  std::array<Moment, 2> values_, changes_, flows_;  // at the sample before and the one after; what carries them along x and along y
};

/// A frame's colours or what a pass makes of them, four numbers to a pixel, rows from the top: light over sRGB's primaries, 1 is white, held to nothing.
struct Pixels {
  std::uint32_t width = 0, height = 0;
  std::vector<float> rgba;
};
/// A place of a shape as its paint is told of it, y up, and of the shape's box, 0 to 1 from its lowest corner. `..._x` and `..._y`: the
/// change to a place a 1024th of a pixel to the right and below, so that nothing in it is too fine to be seen: a pixel has the mean of many places.
struct PaintedPlace {
  static constexpr double kFiner = 1024;
  std::array<double, 2> at{}, at_x{}, at_y{}, box{}, box_x{}, box_y{};
};
/// A shape's paint: sRGB-encoded and premultiplied, 0 to 1.
class Painter {
 public:
  virtual ~Painter() = default;
  virtual std::array<double, 4> at(const PaintedPlace& place) const = 0;
};

/// A shader's code, made to run here.
class Code {
 public:
  /// What calls it: a surface's material, a painted surface, what makes a texture, what makes one in several passes, what a body is made of;
  /// what changes a frame's pixel from its own colour, from those round it too, or in several passes from all; and a shape's paint.
  enum class Kind : std::uint8_t { Material, Painted, Texel, Passes, Matter, Frame, FrameFilter, FramePasses, Paint };
  struct File {
    std::string path, text;  // the path as an import finds it
  };
  struct Field {
    enum class Type : std::uint8_t { Float, Int, Uint, Bool, Texture, Whole, Sampler, Grid } type = Type::Float;  // Whole: a texture of whole numbers
    std::string name;
    unsigned size = 1, elements = 1;
    unsigned axes = 0;  // of a Grid
  };
  struct Sampler {
    bool smooth = true;
    enum class Wrap : std::uint8_t { Clamp, Repeat, Mirror } u = Wrap::Clamp, v = Wrap::Clamp;
  };
  struct Texture {
    std::shared_ptr<const Image> image;
    bool color = false;  // its colours arrive as light
    std::shared_ptr<const Numbers> numbers = {};  // in place of the image
  };
  struct Values {
    std::vector<double> numbers;  // of the fields of numbers, in their order
    std::vector<Texture> textures;
    std::vector<Sampler> samplers;
    std::vector<std::shared_ptr<const Grid>> grids;
  };
  /// What a texture's texel is stored as.
  struct Texel {
    unsigned channels = 4;  // 1, 2 or 4
    bool whole = false, half = false;
  };
  /// `module`: the text of palladion.shader. Of `files` the first holds the type. Throws Refused with what slangc says.
  Code(const std::string& module, const std::vector<File>& files, const std::string& type, std::vector<Field> fields, Kind kind, Texel texel);
  Code(const std::string& module, const std::vector<File>& files, const std::string& type, std::vector<Field> fields, Kind kind = Kind::Material) : Code(module, files, type, std::move(fields), kind, Texel{}) {}
  ~Code();
  Code(const Code&) = delete;
  std::unique_ptr<const Written> with(Values values) const;
  std::unique_ptr<const Written> with(Values values, const Matter& matter) const;  // of a Matter
  /// The texture that it makes, of a Texel or Passes; each texel by itself.
  std::shared_ptr<const Numbers> make(Values values, std::uint32_t seed, std::uint32_t width, std::uint32_t height, int threads) const;
  /// The most that a number may be which an effect hands on: a float of 16 bits holds no more.
  static constexpr float kMostHanded = 65504;
  /// What it makes of a frame, one of the three kinds that change one. `units`: the frame's height in its own units. `reach`, of a FrameFilter:
  /// how many pixels away it reads. An answer that is no number stays none.
  Pixels over(Values values, std::uint32_t seed, const Pixels& frame, double units, int reach, int threads) const;
  std::unique_ptr<const Painter> painter(Values values, std::uint32_t seed) const;  // of a Paint
  /// Whose C++ it is.
  static std::string compiler();

 private:
  struct Library;
  struct Held;
  void hold(Held& to, Values values) const;
  std::vector<Field> fields_;
  Kind kind_;
  Texel texel_;
  bool sizes_ = false;  // its passes have sizes of their own
  std::shared_ptr<const Library> library_;
};

}  // namespace palladion::reference::scene
