// A sample of a mesh whose points are data over time (package.fbs ShapeSample): a file that the card reads as it lies.
//
// Little-endian. A head of 256 bytes, then the streams that there are, each from a multiple of 256 bytes on; the file ends
// with the last, filled to a multiple of 4. The points are ShapeMesh's, in groups of 64, the last one of what is left.
//
//   groups   ShapeGroup each, where a place or a speed is counted from its group
//   places   Groups: three times 16 bits a point: low + n * step of its group. Floats: three floats
//   speeds   how fast the place changes, a second along the samples. Groups: 32 bits a point, 11 from the lowest up for x,
//            11 for y and 10 for z: middle + (x - 1024, y - 1024, 2 (z - 512)) * step. Floats: three floats
//   normals  Octahedral: x / (|x| + |y| + |z|) and y of the same, folded where z < 0, each as 16 bits signed, 32767 for 1,
//            x in the lower half
//   values   `values` numbers a point, one after another, each of 8 or of 16 bits: low + n / most * (high - low)
//
// What a stream's form is stands in the head, so that a finer or a packed one can come under it.
#pragma once
#include <array>
#include <cstdint>
#include <cstring>
#include <optional>
#include <span>
#include <string>

namespace palladion::ir {

inline constexpr char kShapeMagic[24] = "palladion.shape/1";
inline constexpr std::uint32_t kShapeGroup = 64, kMostShapeValues = 4;

enum class PlaceForm : std::uint32_t { Groups = 1, Floats = 2 };
enum class SpeedForm : std::uint32_t { None = 0, Groups = 1, Floats = 2 };
enum class NormalForm : std::uint32_t { None = 0, Octahedral = 1 };
enum class ValueForm : std::uint32_t { None = 0, Bytes = 1, Words = 2 };

struct ShapeGroup {
  float low[3], step;
  float middle[3], speed_step;
};
static_assert(sizeof(ShapeGroup) == 32);

struct ShapeHead {
  char magic[24];
  std::uint32_t points, values;
  PlaceForm places;
  SpeedForm speeds;
  NormalForm normals;
  ValueForm value_form;
  float low[3], high[3];                      // the box round the places as they are stored
  float value_low[4], value_high[4];          // of each value
  std::uint64_t groups_at, places_at, speeds_at, normals_at, values_at;  // bytes from the file's start; 0: there is none
  std::uint64_t bytes;                        // the file's
  std::uint32_t none[26];                     // zeros
};
static_assert(sizeof(ShapeHead) == 256);

/// The head of a block whose streams all lie inside it where this says; else none, and why.
std::optional<ShapeHead> shape_head(std::span<const std::uint8_t> bytes, std::uint64_t file, std::string& why);

/// A point's place, speed and values, for whoever has no card.
struct ShapePoint {
  std::array<float, 3> place{}, speed{};
  std::array<float, 4> values{};
};
ShapePoint shape_point(const ShapeHead& head, const std::uint8_t* bytes, std::uint32_t point);

}  // namespace palladion::ir
