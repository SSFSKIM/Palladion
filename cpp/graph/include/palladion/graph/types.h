// Product types (C12 N3, contract NX6; the design's 4.12): what a node's output port holds, in four parts. The graph is
// checked on types alone (check.h), with the frame's raster symbolic, so a graph that fails fails for every preset. How a
// product is stored (its form) is the execution plan's, and no type or key holds it.
#pragma once
#include <compare>
#include <cstdint>
#include <optional>
#include <string>

namespace palladion::graph {

/// What the values mean. `BackdropTriple` is (O, W, S): display-referred colour, weight, weighted scene-linear radiance
/// (root I4: B = O + W·TM(S/W)).
enum class Domain : std::uint8_t { Data, SceneLinear, DisplayLinear, SrgbEncoded, BackdropTriple };

/// Finest first. `PerSample` allows the resolved-plus-sparse layout (one value where a pixel's samples agree, all of
/// them where they differ). `Records` is no raster: a table of records, read whole, outside that order (appended, so
/// no existing value moves). No raster, grid or reach applies to it; a Records port reads only Records, and a Records
/// product is stored, and read, only in a form whose every component is bytes, or a texture with levels, which is read by
/// place and is of the extent that the product's type states (exec.h, Component::levels).
enum class Structure : std::uint8_t { PerSample, PerPixelPerStep, PerPixel, Records };

/// The coverage that travels with the colour: (o, a) per sample, W in the triple, (ô, a, b_s) for an overlay.
enum class Coverage : std::uint8_t { None, SampleOA, TripleW, Overlay };

/// A pixel grid: the frame's grid at a rational scale (the frame's extent is the preset's, so it is named and not
/// sized), or an explicit extent the description gives. A scale is kept in lowest terms, so 2/4 is 1/2.
struct Grid {
  enum class Kind : std::uint8_t { Frame, Extent };
  Kind kind = Kind::Frame;
  std::uint32_t num = 1, den = 1;          // Frame
  std::uint32_t width = 0, height = 0;     // Extent

  static Grid frame(std::uint32_t num = 1, std::uint32_t den = 1);
  static Grid extent(std::uint32_t width, std::uint32_t height);
  bool operator==(const Grid&) const = default;
};

/// Where a product's values sit: a view, a grid, and a sample pattern named by the view it belongs to (none for a
/// product with no samples of its own).
struct Raster {
  std::uint32_t view = 0;
  Grid grid;
  std::optional<std::uint32_t> pattern;
  bool operator==(const Raster&) const = default;
};

struct ProductType {
  Domain domain = Domain::Data;
  Structure structure = Structure::PerPixel;
  Coverage coverage = Coverage::None;
  Raster raster;
  bool operator==(const ProductType&) const = default;
};

/// The insertion stages of 4.12's table (there is no stage 4).
enum class Stage : std::uint8_t { Data = 1, Sample = 2, Scene = 3, Layer = 5, Frame = 6, Output = 7 };

const char* name(Domain);
const char* name(Structure);
const char* name(Coverage);
const char* name(Stage);
std::string to_string(const Grid&);
std::string to_string(const Raster&);
std::string to_string(const ProductType&);

}  // namespace palladion::graph
