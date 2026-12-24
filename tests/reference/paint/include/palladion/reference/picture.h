// A 2D picture as the definition page has it (docs/doperpowers/specs/2026-12-24-2d-picture-definition.md),
// for one instant and one size of frame: which regions there are, what paints them, and in which order
// and groups they mix. scene_picture.h makes one from a package; overlay.h draws it by exact area;
// point_picture.h draws a point of it another way, to judge the first.
//
// Coordinates are the frame's pixels: x to the right, y down, pixel (i, j) the square [i, i+1) x [j, j+1).
// Colours are sRGB-encoded.
#pragma once
#include <array>
#include <cstdint>
#include <memory>
#include <stdexcept>
#include <string>
#include <tuple>
#include <vector>

namespace palladion::reference {

struct P2 {
  double x = 0, y = 0;
  bool operator==(const P2&) const = default;
};
inline P2 operator+(P2 a, P2 b) { return {a.x + b.x, a.y + b.y}; }
inline P2 operator-(P2 a, P2 b) { return {a.x - b.x, a.y - b.y}; }
inline P2 operator*(double s, P2 a) { return {s * a.x, s * a.y}; }
inline double dot(P2 a, P2 b) { return a.x * b.x + a.y * b.y; }
inline double cross(P2 a, P2 b) { return a.x * b.y - a.y * b.x; }

/// Premultiplied, encoded.
struct Rgba {
  double r = 0, g = 0, b = 0, a = 0;
  bool operator==(const Rgba&) const = default;
};

/// What the renderer doesn't draw, by name. Never drawn nearly.
struct Refused : std::runtime_error {
  using std::runtime_error::runtime_error;
};

struct Segment {
  int degree = 1;             // 1, 2 or 3
  std::array<P2, 3> p{};      // the control points after the one it starts from; the last used is its end
  P2 end() const { return p[std::size_t(degree - 1)]; }
  bool operator==(const Segment&) const = default;
};
struct Contour {
  P2 start;
  std::vector<Segment> segments;
  bool closed = false;  // of a stroke: a join where it meets itself, no caps. A fill closes each contour
  bool operator==(const Contour&) const = default;
};

enum class Join : std::uint8_t { Miter, Round, Bevel };
enum class Cap : std::uint8_t { Butt, Round, Square };

/// A set of points of the frame: a fill, or a stroke's union of what its normals sweep, joins and caps.
struct Region {
  std::vector<Contour> contours;
  bool stroke = false;
  bool even_odd = false;  // a fill's rule
  double half_width = 0;  // a stroke's, in pixels
  Join join = Join::Miter;
  Cap cap = Cap::Butt;
  double miter_limit = 4;
  bool operator==(const Region&) const = default;
};

struct Picture;

struct Pixels {
  int width = 0, height = 0;
  std::vector<std::uint8_t> rgba;  // encoded, straight alpha; rows from the top
  bool operator==(const Pixels&) const = default;
};

struct Paint {
  enum class Kind : std::uint8_t { Solid, Linear, Radial, Soft, Image };
  enum class Spread : std::uint8_t { Pad, Reflect, Repeat };
  enum class Space : std::uint8_t { Encoded, Linear, OkLab };
  struct Stop {
    double place = 0;                // in [0, 1], never falling
    std::array<double, 4> color{};   // encoded, straight alpha
    bool operator==(const Stop&) const = default;
  };
  Kind kind = Kind::Solid;
  std::array<double, 4> color{};     // a Solid's: encoded, straight alpha
  std::vector<Stop> stops;           // two at least
  Spread spread = Spread::Pad;
  Space space = Space::Encoded;
  bool premultiplied = false;
  std::array<double, 6> to_gradient{1, 0, 0, 1, 0, 0};  // pixels to the gradient's coordinates, SVG order
  std::array<double, 3> from{}, to{};                   // x, y, radius
  // A Soft: the picture `source`, whose coordinates `to_gradient` gives, spread by a Gaussian. `space` says which values
  // are averaged, Encoded or Linear.
  std::shared_ptr<const Picture> source;
  std::array<double, 2> sigma{};  // along x and y of the source's coordinates; both above 0
  double fade = 1;                // multiplies what is painted, after `inverse`
  double bright = 1;              // multiplies its premultiplied colour, whose alpha stays
  bool tinted = false;            // `color` in place of its colours; an Image's too
  bool inverse = false;           // of a tinted one: one less its alpha
  // An Image: `to_gradient` gives its pixels, the first from (0, 0) to (1, 1), the next to the right and the next row
  // below. In a picture's own pixels a smoothed one is read once for each (the definition page), within a Soft at points
  // and where `pointwise` says so.
  std::shared_ptr<const Pixels> image;
  bool pixelated = false, pointwise = false;
  std::array<Spread, 2> wrap{};   // past its ends along a row, and along a column
  bool operator==(const Paint& o) const;
};

enum class Blend : std::uint8_t { Normal, Plus, Screen, Multiply, Darken, Lighten, Overlay, SoftLight, Atop };

/// What is composited alone, on nothing, and then laid down as one picture. Group 0 is the frame.
struct Group {
  std::uint32_t parent = 0;
  std::uint32_t node = 0;       // of the package, for messages
  double opacity = 1;           // its LayerOpacity
  Blend blend = Blend::Normal;
  bool is_mask = false;         // its picture multiplies its parent's, and is not laid down
  bool luminance = false;       // of a mask: its luminance counts, not its alpha
  bool masked = false;          // it has a mask: nothing of it shows where that has nothing
  bool unmasked = false;        // of a masked one: one less the mask counts, and all of it shows where that has nothing
  double bright = 1;            // multiplies its picture's colour, whose alpha stays
  bool tinted = false;          // `tint` in place of its colours
  std::array<double, 3> tint{};
  bool operator==(const Group&) const = default;
};

struct Draw {
  std::uint32_t node = 0;
  std::uint32_t region = 0;
  std::uint32_t group = 0;
  Paint paint;
  double alpha = 1;                  // FillOpacity or StrokeOpacity, times the inherited Opacity
  std::vector<std::uint32_t> clips;  // regions; it shows where all of them cover
  bool operator==(const Draw&) const = default;
};

struct Picture {
  int width = 0, height = 0;
  std::array<double, 3> background{};  // encoded
  bool above_white = false;            // no sum of colours is held at white: of a layer in the world (world.h)
  std::vector<Region> regions;
  std::vector<Group> groups{Group{}};  // a parent before its children
  /// Nodes that the evaluator gives as chords of a traced curve, each within 2^-16 of the frame's height of it. No level
  /// halves that, so no error here holds it.
  std::vector<std::uint32_t> traced;
  double traced_times = 0;  // the farthest, in that distance: 1, or more where a drawing's picture shows it larger
  std::vector<Draw> draws;             // from the lowest up; those of one group stand together, a mask's last in it
  bool operator==(const Picture&) const = default;
};

inline bool Paint::operator==(const Paint& o) const {
  const auto rest = [](const Paint& p) {
    return std::tie(p.kind, p.color, p.stops, p.spread, p.space, p.premultiplied, p.to_gradient, p.from, p.to, p.sigma, p.fade, p.bright,
                    p.tinted, p.inverse, p.pixelated, p.pointwise, p.wrap);
  };
  return rest(*this) == rest(o) && (source == o.source || (source && o.source && *source == *o.source)) &&
         (image == o.image || (image && o.image && *image == *o.image));
}

}  // namespace palladion::reference
