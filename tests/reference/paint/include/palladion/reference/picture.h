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

namespace palladion::eval {
class OpenedPackage;
}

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
  /// Of a stroke whose width varies: the share of it at the start and at every control point after it, 0 or more; between
  /// a segment's ends it goes by the segment's own polynomial. Closed: the last is the first. Empty: 1 everywhere.
  std::vector<double> widths{};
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
  int tilt = -1;  // which of the picture's `tilts` lays it down; -1: it lies on the picture as it is
  bool operator==(const Region&) const = default;
};

struct Picture;

struct Pixels {
  int width = 0, height = 0;
  std::vector<std::uint8_t> rgba;  // encoded, straight alpha; rows from the top
  bool operator==(const Pixels&) const = default;
};

/// A picture of numbers, 0 to 65535 standing for 0 to 1: the coefficients of a quadratic B-spline over its cells. It is read
/// at points, no nearer to its edges than one cell: past there it goes on as it is.
struct Numbers {
  int width = 0, height = 0, channels = 1;  // 3 by 3 at least
  std::vector<std::uint16_t> v;             // rows from the top
  bool operator==(const Numbers&) const = default;
};
template <class T>
bool alike(const std::shared_ptr<const T>& a, const std::shared_ptr<const T>& b) { return a == b || (a && b && *a == *b); }

/// Where the points of a drawing that has been bent lay before: triangles of a net, in the drawing's own coordinates. A point
/// is taken from the triangle it lies in, of several the later, by its shares of the three corners; one outside them all as
/// the triangle has it that it is least outside of by its shares.
struct Net {
  struct Triangle {
    std::array<P2, 3> now, rest;  // `now` has an area
    bool operator==(const Triangle&) const = default;
  };
  std::vector<Triangle> triangles;  // one at least
  bool operator==(const Net&) const = default;
};

/// A shape's paint that is code of the package's own (its shader). Whoever can run such code hands it in (scene_picture.h).
class PaintCode {
 public:
  virtual ~PaintCode() = default;
  /// Its colour at a place of the shape: premultiplied and encoded, each number within 0 to 1. `right` and `down`: the change to
  /// the frame's next pixel, of which it is told a small part; `box`: the least x and y of the shape's box and the greatest.
  virtual Rgba at(P2 place, P2 right, P2 down, const std::array<double, 4>& box) const = 0;
};

/// A view: a frame of the scene `scene`, laid down by `laid` from its units, y up from its middle, to this picture's pixels, SVG
/// order; its frame is `size` units.
struct View {
  std::shared_ptr<const eval::OpenedPackage> scene;
  std::uint32_t node = 0;  // the Footage whose view it is
  std::vector<std::uint32_t> through;  // the views, from the outermost, in whose scene it is shown; none: the package's own
  std::int64_t frame = 0;
  std::array<double, 6> laid{1, 0, 0, 1, 0, 0};
  std::array<double, 2> size{};
  bool operator==(const View&) const = default;
};
/// What is seen in a view (flat_frame.h show_views): a colour for each of the picture's pixels that asks for one, encoded, and
/// how far it may be off, in codes.
struct Seen {
  int width = 0, height = 0;
  std::vector<double> rgb;   // three a pixel
  std::vector<float> error;  // the largest of a pixel's three; 0 where nothing asks
};

struct Paint {
  enum class Kind : std::uint8_t { Solid, Linear, Radial, Soft, Image, Field, Form, Code, View };
  enum class Spread : std::uint8_t { Pad, Reflect, Repeat };
  enum class Space : std::uint8_t { Encoded, Linear, OkLab };
  struct Stop {
    double place = 0;                // in [0, 1], never falling
    std::array<double, 4> color{};   // encoded, straight alpha
    bool operator==(const Stop&) const = default;
  };
  /// The light between the sets of some pictures of distances (2026-12-24-c2-rest-and-field-paint-design.md, 2). Its space
  /// has the pictures from (0, 0) to (width, height), their first row along y = height. Its colours are `stops`.
  struct Field {
    struct Set {
      std::shared_ptr<const Numbers> picture;
      int distance = 0, softness = -1;  // channels; -1: none
      double weight = 0, low = 0, high = 1, softness_high = 0;
      bool operator==(const Set& o) const {
        return alike(picture, o.picture) && std::tie(distance, softness, weight, low, high, softness_high) ==
                                                std::tie(o.distance, o.softness, o.weight, o.low, o.high, o.softness_high);
      }
    };
    std::vector<Set> sets;
    double from = -0.5, to = 0.5, width = 1, height = 1, offset = 0, softness = 0;
    double grain = 0;  // how far the image's mean colour moves t
    bool keeps_width = true;
    bool operator==(const Field&) const = default;
  };
  /// Light on a form (2026-12-24-c2-form-light-design.md, 1, 2 and 6): `color`, or what `base` paints, and over it the
  /// lights. With a base, b its colour at a point as light and s = min(1, 20 Y)^2 of b's luminance Y, that point has
  /// shade (b + shade_sheen s) without a light, and a light `on_base` the colour factor (b + sheen s), both held to 1; it lies
  /// on what is there as far as that covers. After the last light each colour is held to the alpha.
  struct Form {
    struct Piece {
      enum class Shape : std::uint8_t { Capsule, Swell, Picture, Plane };
      Shape shape = Shape::Capsule;
      // A Plane stands alone: from = (n, r) of n . P + r = 0, to = (eye x, eye y, inverse eye distance, 0).
      std::array<double, 4> from{}, to{};  // the marks: x, y, z, r. A Swell and a Picture have `from` alone, a Picture its z
      double flat = 1;
      std::shared_ptr<const Numbers> picture;  // and its channel, and the heights of 0 and 1
      int channel = 0;
      std::array<double, 6> to_picture{1, 0, 0, 1, 0, 0};  // from the form's space to the picture's cells, rows from the top
      double low = 0, high = 1;
      bool operator==(const Piece& o) const {
        return alike(picture, o.picture) && std::tie(shape, from, to, flat, channel, to_picture, low, high) ==
                                                std::tie(o.shape, o.from, o.to, o.flat, o.channel, o.to_picture, o.low, o.high);
      }
    };
    struct Light {
      std::vector<Stop> stops;
      Space space = Space::Encoded;
      bool premultiplied = false;
      bool far = false, add = false, on_base = false;
      double from = -0.5, to = 0.5, cut = 0, rim_from = 0, rim_to = 0, grain = 0;
      std::array<double, 3> lamp{};
      double at = 0, softness = 0, gain = 1, reach = 0;
      std::array<double, 3> factor{1, 1, 1};  // as light
      double sheen = 0;
      double shadowed = 0;  // how much of a full shadow it has, 0 to 1
      bool operator==(const Light&) const = default;
    };
    // What takes the lamps from it (package.fbs FormPaint): capsules, in a space of their own. `place` leads from there to this
    // form's, where a height is the square root of its area times as much and `rise` more. `alpha`: how much of it is there.
    struct Caster {
      std::vector<Piece> capsules;
      std::array<double, 6> place{1, 0, 0, 1, 0, 0};
      double rise = 0, alpha = 1;
      bool operator==(const Caster&) const = default;
    };
    std::vector<Piece> pieces;  // those that are there; without one, or without a light, it is `color`
    double melt = 0;
    std::vector<Light> lights;
    double stroke_reach = 0, stroke_share = 0;  // of the image's red and green, along the axes of the drawing at rest
    std::array<double, 3> shade{1, 1, 1};  // as light
    double shade_sheen = 0;
    std::vector<Caster> casters;
    double shadow_reach = 0, shadow_softness = 0, shadow_lift = 0;  // a reach of 0 has no end, a softness of 0 a hard edge
    double shadow_spread = 0;  // what each unit of the way to what throws it adds to that softness
    double torn = 0;           // 0 to 1: how far the strokes have the borders; above 0 each point reads the image's pixel it lies in
    bool operator==(const Form&) const = default;
  };
  Kind kind = Kind::Solid;
  std::array<double, 4> color{};     // a Solid's: encoded, straight alpha
  std::vector<Stop> stops;           // two at least
  Spread spread = Spread::Pad;
  Space space = Space::Encoded;
  bool premultiplied = false;
  std::array<double, 6> to_gradient{1, 0, 0, 1, 0, 0};  // pixels to the gradient's coordinates, SVG order
  std::array<double, 3> from{}, to{};                   // x, y, radius
  // Of one that lies on a drawing at rest, any but a Solid and a Soft, and of every Field and Form: `to_gradient` leads to
  // the drawing's own coordinates, in which the net's triangles lie now, the net to the rest, and `from_rest` from there to
  // the paint's. A Form's `from_rest` leads there from now, too: only its pictures and its strokes lie at rest.
  std::shared_ptr<const Net> net;
  std::array<double, 6> from_rest{1, 0, 0, 1, 0, 0};
  std::shared_ptr<const Field> field;
  std::shared_ptr<const Form> form;
  // What a Form's lights lie on in place of `color`, whose alpha its own is multiplied by: any paint but a Soft and a Form. It
  // reads what it reads as it would by itself; its `to_gradient` leads on from where this one's has led.
  std::shared_ptr<const Paint> base;
  // A Linear's and a Radial's: how strongly `image`, all of whose alpha is 1, breaks up each way from one stop to the next, from
  // 0 to 1: at each point by g, the mean of its three colours, read smoothed. A share f of the way, after the spread, counts as 1/2 + (f - 1/2 + s (g - 1/2)) / (1 - s), kept in [0, 1]; for s = 1 as
  // the nearer of 0 and 1. `to_gradient` then leads to the drawing's coordinates and `from_rest` on, with a net or without,
  // and `to_image` to the image from the rest, or from the drawing's coordinates without a net.
  double grain = 0;
  // A Field's grain and a Form's strokes, if any: `image`, all of whose alpha is 1, read smoothed, once for a picture's own
  // pixel at its centre, but for a Form's that tear its borders. This leads to its pixels from the drawing's coordinates, a Form's from the rest.
  std::array<double, 6> to_image{1, 0, 0, 1, 0, 0};
  // A Soft: the picture `source`, whose coordinates `to_gradient` gives, spread by a Gaussian. `space` says which values
  // are averaged, Encoded or Linear.
  std::shared_ptr<const Picture> source;
  std::array<double, 2> sigma{};  // along x and y of the source's coordinates; one may be 0: along that axis it isn't spread
  double fade = 1;                // multiplies what is painted, after `inverse`
  double bright = 1;              // multiplies its premultiplied colour, whose alpha stays
  bool tinted = false;            // `color` in place of its colours; an Image's too
  bool inverse = false;           // of a tinted one: one less its alpha
  // An Image: `to_gradient` gives its pixels, the first from (0, 0) to (1, 1), the next to the right and the next row
  // below. In a picture's own pixels a smoothed one is read once for each (the definition page), within a Soft at points
  // and where `pointwise` says so.
  std::shared_ptr<const Pixels> image;
  bool pixelated = false, pointwise = false;
  // A Code: `to_gradient` gives the shape's own coordinates, in which its box is.
  std::shared_ptr<const PaintCode> code;
  // A View, one colour for each of the picture's own pixels: what it shows, and once that has been drawn what is seen.
  std::shared_ptr<const reference::View> view;
  std::shared_ptr<const Seen> seen;
  std::array<double, 4> box{};
  std::array<Spread, 2> wrap{};   // past its ends along a row, and along a column
  bool operator==(const Paint& o) const;
};

enum class Blend : std::uint8_t { Normal, Plus, Screen, Multiply, Darken, Lighten, Overlay, SoftLight, Atop,
                                  ColorDodge, ColorBurn, HardLight, Difference, Exclusion, Hue, Saturation, Color, Luminosity, PlusLighter };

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

/// How a fill ends at its outline (package.fbs Edge). About a point lies a disc as wide as the edge is there, and of its kernel
/// (1 - r^2)^2, r going from 0 to 1, a share is inside the outline, by its rule. Without stops and a grain that is what
/// the fill's alpha counts. t, from -1/2 to 1/2, is the depth at which a straight outline would show the share, -1/2 for all
/// of it. A grain takes t to (t + s (g - 1/2)) / (1 - s), held to those two, for s = 1 to the nearer of them; a t that is
/// one of them stays. The share is then that of a straight outline at t. With stops their colour and alpha at
/// (t - from) / (to - from) are what the fill's are multiplied by, channel by channel, and the share doesn't count. Past t = 1/2 there is nothing.
/// All of it is said in the coordinates in which the disc is round, those of the picture it was made for.
struct SoftEdge {
  Region outline;    // a fill's
  double softness = 0;  // how wide the edge is, at a place its share of that, elsewhere of the places' mean, each counting 1 / distance^2
  struct Place {
    P2 at;
    double share = 1;
    bool operator==(const Place&) const = default;
  };
  std::vector<Place> places;  // none: as wide everywhere
  std::vector<Paint::Stop> stops;
  Paint::Space space = Paint::Space::Encoded;
  bool premultiplied = false;
  double from = -0.5, to = 0.5;
  double grain = 0;  // s
  std::shared_ptr<const Pixels> image;
  std::array<Paint::Spread, 2> wrap{};
  std::shared_ptr<const Net> net;                   // of the grain alone
  std::array<double, 6> to_image{1, 0, 0, 1, 0, 0};  // from the rest, or without a net from the edge's own coordinates
  bool operator==(const SoftEdge& o) const {
    return std::tie(outline, softness, places, stops, space, premultiplied, from, to, grain, wrap, to_image) ==
               std::tie(o.outline, o.softness, o.places, o.stops, o.space, o.premultiplied, o.from, o.to, o.grain, o.wrap, o.to_image) &&
           alike(image, o.image) && alike(net, o.net);
  }
};

struct Draw {
  std::uint32_t node = 0;
  std::uint32_t region = 0;
  std::uint32_t group = 0;
  Paint paint;
  double alpha = 1;                  // FillOpacity or StrokeOpacity, times the inherited Opacity
  std::vector<std::uint32_t> clips;  // regions; it shows where all of them cover
  std::shared_ptr<const SoftEdge> edge;               // null: it ends where its region does. Else that covers all that the edge reaches
  std::array<double, 6> to_edge{1, 0, 0, 1, 0, 0};    // from the picture's coordinates to the edge's
  int tilt = -1;  // as a Region's: its paint and its edge are said in the coordinates that the tilt leads from
  bool operator==(const Draw& o) const {
    return std::tie(node, region, group, paint, alpha, clips, to_edge, tilt) == std::tie(o.node, o.region, o.group, o.paint, o.alpha, o.clips, o.to_edge, o.tilt) &&
           alike(edge, o.edge);
  }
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
  /// Of a flat drawing that was seen on a plane once: from the pixels that it was laid out in to the picture's, row by row, of
  /// (x, y, 1), the third number being what the first two are divided by. What it isn't above 0 for isn't shown. Where a
  /// smoothed image is read once for a pixel, the map counts there as the straight one that it is next to the pixel's centre.
  std::vector<std::array<double, 9>> tilts;
  std::vector<Draw> draws;             // from the lowest up; those of one group stand together, a mask's last in it
  bool operator==(const Picture&) const = default;
};

inline bool Paint::operator==(const Paint& o) const {
  const auto rest = [](const Paint& p) {
    return std::tie(p.kind, p.color, p.stops, p.spread, p.space, p.premultiplied, p.to_gradient, p.from_rest, p.to_image, p.from, p.to, p.sigma, p.fade, p.bright, p.grain,
                    p.tinted, p.inverse, p.pixelated, p.pointwise, p.wrap, p.code, p.box);
  };
  return rest(*this) == rest(o) && alike(source, o.source) && alike(net, o.net) && alike(image, o.image) && alike(field, o.field) && alike(form, o.form) && alike(base, o.base) && alike(view, o.view);
}

}  // namespace palladion::reference
