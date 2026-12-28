// A scene at one instant, as the light definition (docs/doperpowers/specs/2026-12-24-3d-light-definition.md) speaks of
// it: surfaces, what lights them, a camera. Made from a package (package.h) or by hand, for a closed form.
#pragma once
#include <algorithm>
#include <array>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "air.h"
#include "clear.h"
#include "lines.h"
#include "lobe.h"
#include "skin.h"
#include "tree.h"
#include "vec.h"
#include "written.h"

namespace palladion::reference::scene {

/// A surface given by a formula of two parameters, in its own space.
class Formula {
 public:
  struct At {
    Vec point, normal;  // the normal towards the front, unit
    double value = 0;   // the number its colour is read by, where it has one
    Vec lit{};          // the normal that it is lit by, on the same side, where that is another
    const Vec& lit_by() const { return dot(lit, lit) > 0 ? lit : normal; }
  };
  virtual ~Formula() = default;
  virtual At at(double u, double v) const = 0;
  /// The point and its two derivatives.
  virtual std::array<Vec, 3> moves(double u, double v) const = 0;
  virtual Vec point(double u, double v) const { return moves(u, v)[0]; }
  /// Whether the surface has the place (u, v).
  virtual bool has(double, double) const { return true; }
};

/// A colour by a number (package.fbs ColorBy, ColorScale).
struct Palette {
  enum class Space : std::uint8_t { Encoded, Linear, OkLab } space = Space::OkLab;
  struct Stop {
    double place;
    Vec color;  // sRGB-encoded
  };
  std::vector<Stop> stops;
  double low = 0, high = 1, share = 1;
  /// Of a ColorScale: how a number's place is found, which numbers have none, and that a number at a stop is told from it in 32 bits.
  struct Scale {
    bool by_ratio = false;
    std::optional<Vec> none;  // sRGB-encoded, over the base where a number has no place; without it the base alone
  };
  std::optional<Scale> scale;
  /// Linear, `share` of the way from `base`, not held to any range.
  Vec color(double value, const Vec& base) const;
};

/// An image on surfaces: 8 bits a number, r, g, b and straight alpha, rows from the top.
struct Image {
  std::uint32_t width = 0, height = 0;
  std::vector<std::uint8_t> texels;
};

/// An image's place on a surface and what it does there (package.fbs SurfaceMap).
struct SurfaceImage {
  enum class Kind : std::uint8_t { Color, MetalRoughness, Normal, Occlusion, Emission, Cut, Specular, Coat, CoatNormal, Anisotropy, Sheen, Through, ThroughColor } kind = Kind::Color;
  enum class Wrap : std::uint8_t { Pad, Reflect, Repeat } wrap_u = Wrap::Pad, wrap_v = Wrap::Pad;
  std::shared_ptr<const Image> image;
  std::array<double, 6> place{1, 0, 0, 1, 0, 0};  // from the image's unit square to (u, v)
  int set = 0;         // of the surface's coordinates
  bool nearest = false, alpha = false;
  double strength = 1;
  /// At (u, v): r, g and b as light for a Color or an Emission, else as numbers from 0 to 1, and alpha; a Normal's are the
  /// three numbers of its unit normals.
  std::array<double, 4> at(double u, double v) const;
};

/// Lines of constant u and of constant v on a formula's surface (package.fbs SurfaceLines): ink in the surface, which
/// covers by itself where that is see-through, for the eye and in mirrors; in no light's way.
struct SurfaceLines {
  std::array<std::uint32_t, 2> count{};  // evenly over the range that they are counted over, both ends among them
  double from = 0, to = 1;               // where in that range of u the surface's own begins and ends
  Vec color;                             // linear
  double opacity = 1;
  double width = 0, pixel = 0;  // a line's and a pixel's, as shares of the picture's height
};

/// What a body is made of, in its own space.
struct Shape {
  std::vector<Vec> points;
  std::vector<std::array<std::uint32_t, 3>> triangles;  // counter-clockwise seen from the front
  std::vector<Vec> normals;    // per corner, towards the front, of any length; empty: flat
  std::vector<Vec> colors;     // per corner, linear, which multiply the body's; or empty
  std::vector<double> alphas;  // per corner, which multiply the body's opacity where that is under 1; or empty
  std::vector<double> values;  // per corner: what a palette is read by, where there is no formula
  std::shared_ptr<const Formula> formula;     // what the triangles stand for
  std::vector<std::array<double, 2>> places;  // its parameters per corner
  // For images: (u, v) per corner, two sets; and where a normal's first number leans, per corner, with 1 or -1 by which
  // the second leans along the normal crossed with it: without those, as a triangle's own (u, v) says (way_of_u). A formula's are its
  // parameters over its `domain`.
  std::array<std::vector<std::array<double, 2>>, 2> uvs;
  std::vector<Vec> tangents;
  std::vector<double> turns;
  std::array<double, 4> domain{0, 1, 0, 1};  // u from and to, v from and to
};

/// Takes what lies in it away from the bodies that name it (docs/doperpowers/specs/2026-12-24-solids-cut-open.md).
struct Cutter {
  enum class Shape : std::uint8_t {
    HalfSpace,  // z > 0
    Box,        // |x|, |y|, |z| < 1/2
    Ball,       // |p| < 1/2
    Cylinder,   // x² + y² < 1/4, |z| < 1/2
  } shape = Shape::HalfSpace;
  Place place;  // pressed flat it takes nothing away
};

struct Body {
  std::string name;
  std::uint32_t node = 0;  // of the package; a copy's own, past all of those
  std::uint32_t of = ~0u, row = 0;  // of a copy: the node that it is one of, by which it lies among others at one depth, and which it is
  std::uint64_t order() const { return std::uint64_t(of == ~0u ? node : of) << 32 | row; }
  std::shared_ptr<const Shape> shape;
  Place place;  // its front stays its front where this mirrors
  Vec color{0.5, 0.5, 0.5};
  std::optional<Palette> palette;
  double opacity = 1;
  bool display_referred = false;  // shows `color` as it is, unlit, and is in no light's way
  double metalness = 0, roughness = 0.5;
  Vec emission;
  bool double_sided = false, casts_shadows = true;
  std::vector<SurfaceImage> images;  // color, metalness, roughness, emission and opacity are held to their range after them
  std::optional<SurfaceLines> lines;
  double fade = 1;                   // the part of `opacity` that fades lines too: not stated of the surface but of all above it
  std::vector<std::uint32_t> cut_by;  // of World::cutters
  bool solid = false;                 // it bounds what lies where it winds around more than zero times: where it is cut a face is left
  Vec cut_color, cut_emission;        // of these faces, linear
  Vec inside_light;                   // where it is stated what the inside sends, and not by `matter`: it lies on what a shader worn there sends
  bool cut_stated = false;            // `cut_color` is stated, and not what its skin makes of it
  std::shared_ptr<const Written> matter;  // or its faces look as this says, a Matter asked with `cut_color`
  Place rest;                         // from its own space to that of the body at rest, in metres
  std::shared_ptr<const Skin> skin;   // at rest, of all that bound the body, where what is asked on its faces looks at how deep they lie
  int with = -1;                      // of World::bodies: the first of several that bound one body only together, a solid; their faces look as it says
  double cut = 0;                    // where a Cut's alpha is under it there is no surface
  /// Says what it is made of where it is seen, by the eye and in mirrors: then `metalness`, `roughness` and `emission` count for
  /// nothing, and `color` where light is thrown on evenly.
  std::shared_ptr<const Written> written;
  /// Of its cut faces too, told that they are cut; but not where their colour is stated and it doesn't look at `base`, which is that colour there.
  bool looks_at_base = true;
  std::vector<std::uint32_t> told_of;  // of a painted one: the lamps that it is told of apart, of World::lamps, or ~0 for one that gives no light
  double specular = 1;               // times the white gloss of what is no metal, or what a thread's outside mirrors
  double lights_others = 1;          // times its emission where that lights: whole in what is polished, not at all seen straight
  double anisotropy = 0, anisotropy_turn = 0;  // how far its gloss is drawn out, along its u turned by so many radians towards its v
  double coat = 0, coat_roughness = 0;         // a clear coat over all that
  Vec sheen;                                   // and fibres over the coat, over sRGB's primaries
  double sheen_roughness = 0.3;
  /// It is a thread along its u, or many: of what is above it reads `color`, `roughness`, `specular` and `emission`.
  bool strand = false;
  double scale_tilt = 2 * kPi / 180;
  /// Light goes into it, wanders and comes out elsewhere (the definition's "A body"): `share` of the matte part is this.
  struct Inside {
    Vec free;            // how far light goes before it meets something, on average, by channel, in the body's own space
    double forward = 0;  // g: from -1 to 1
    double share = 1;
  };
  std::optional<Inside> inside;
  /// Or it is a sheet that lets this much light through, spread, beside what `color` sends back.
  std::optional<Vec> through;
  /// Light goes straight through it between its faces, where it bends (the definition's "Clear things that bend light"): of what is above
  /// it reads `color`, what white light has become after `depth`, `roughness`, its faces', and `opacity`, which fades the whole of it.
  struct Clear {
    double index = 1.5;
    double depth = 0;   // metres of the body's own space; 0: its mean thickness
    bool thin = false;  // a sheet or a shell with nothing in it, and `color` is what is left of light that crosses it upright
    bool flows = false;  // a liquid: where another that doesn't is as well, it isn't there
  };
  std::optional<Clear> clear;
  /// Or as a package states it: of the matte part `share` goes on through it, in `color`, of the surface's own there where `own`.
  struct Sheet {
    double share = 0;
    Vec color{1, 1, 1};
    bool own = true;
  };
  std::optional<Sheet> sheet;
};

/// 2D at a point: sRGB-encoded, premultiplied.
struct Paint {
  Vec color;
  double alpha = 0;
  bool past_white = false;  // under a finish: nothing is held at white
};

/// 2D drawings on a plane, mixed into one picture as they are flat.
class Sheet {
 public:
  virtual ~Sheet() = default;
  virtual Paint at(double x, double y) const = 0;
};

/// A sheet in the world, in the plane z = 0 of its own space. In no light's way.
struct Card {
  std::string name;
  std::uint32_t node = 0;
  std::shared_ptr<const Sheet> sheet;
  std::array<double, 4> box{};  // the lowest x and y and the highest that it may cover
  Place place;
  bool display_referred = false;  // unlit; else paper: roughness 1, both sides, no metal
  bool mirrored = true;           // a surface may mirror it; an annotation it does not
};

/// Some of World::bodies, World::cards and World::air, each sorted; or all.
struct Things {
  bool all = true;
  std::vector<std::uint32_t> bodies, cards, air;
  bool body(std::uint32_t b) const { return all || std::binary_search(bodies.begin(), bodies.end(), b); }
  bool card(std::uint32_t c) const { return all || std::binary_search(cards.begin(), cards.end(), c); }
  bool mist(std::uint32_t a) const { return all || std::binary_search(air.begin(), air.end(), a); }
};

struct Lamp {
  enum class Kind : std::uint8_t { Sun, Panel, Ball } kind = Kind::Sun;
  std::string name;
  Vec color{1, 1, 1};
  bool casts_shadows = true;
  double diffuse = 1, specular = 1;  // times the matte and the mirrored part of what surfaces make of its light
  Things lights, casts;              // what it lights, and what stands in its light's way
  // Sun: unit, towards the light; lux on what faces it; radians across.
  Vec to{0, 0, 1};
  double lux = 0, across = 0;
  // Panel: its middle, its two sides whole, the way it shines (unit); lumens.
  Vec middle, right, up, way;
  double lumens = 0;
  bool two_sided = false;
  // Ball: its middle, its lumens as if it had no cone; metres (0: a point); the cone about `way`, radians from rim to rim, and
  // the share of it over which the light falls off. And what of World::bodies it stands in, sorted: they are not in its
  // light's way, and it stands for what they send of themselves.
  double radius = 0, angle = 2 * kPi, softness = 0;
  std::vector<std::uint32_t> stands_in;
  bool housed = false;  // it is said to stand in something, also where that isn't there now or is of the air
  std::vector<std::uint32_t> stands_in_air;  // and of World::air, sorted: no mist of these is in its way
  /// What its cone leaves of its light at a place.
  double cone(const Vec& at) const;
  bool holds(std::uint32_t body) const { return std::binary_search(stands_in.begin(), stands_in.end(), body); }
};

/// A picture of all directions of its node's space: the middle column along +y, a quarter of it further right +x, the top row +z.
struct SkyPicture {
  struct Cap {  // a spot that lamps stand for, where what is brighter than `level` is scaled down to it
    Vec to;
    double half = 0, level = 0;
  };
  /// `colors`: three to a texel, linear and over sRGB's primaries, rows from the top.
  SkyPicture(std::uint32_t width, std::uint32_t height, std::vector<float> colors, const std::vector<Cap>& caps = {});
  /// From the unit direction `d`: linear between the texels' middles, round at the sides and on over the poles.
  Vec seen(const Vec& d) const { return at(d, colors_); }
  Vec lights(const Vec& d) const { return at(d, capped_.empty() ? colors_ : capped_); }  // with its caps filled
  const Vec& mean() const { return mean_; }  // of what it lights with, over all directions
  /// Of that the means over the half about `up`, over it times the sine of the height, and over the other half.
  std::array<Vec, 3> halves(const Vec& up) const;

 private:
  Vec at(const Vec& d, const std::vector<float>& of) const;
  std::uint32_t width_, height_;
  std::vector<float> colors_, capped_;
  Vec mean_;
};

struct Sky {
  Vec overhead, horizon, ground;  // radiance
  struct Pictured {
    std::shared_ptr<const SkyPicture> picture;
    Vec x, y, z;  // the axes of its node's space, turned alone
    Vec color;    // over sRGB's primaries, times its strength
    Primaries primaries = Primaries::Srgb;
    Vec seen(const Vec& d) const { return lit_in(primaries, picture->seen({dot(d, x), dot(d, y), dot(d, z)}) * color); }
    Vec lights(const Vec& d) const { return lit_in(primaries, picture->lights({dot(d, x), dot(d, y), dot(d, z)}) * color); }
  };
  std::vector<Pictured> pictures;
  Vec from(const Vec& d) const {
    Vec out = d.z < 0 ? ground : horizon + (overhead - horizon) * d.z;
    if (pictures.empty()) return out;
    for (const Pictured& p : pictures) out += p.lights(d);
    return out;
  }
  /// The overhead, the horizon and the ground of a sky without pictures that is most like it: with as much light in its upper
  /// half and as much on a floor under that, and as much in its lower half.
  std::array<Vec, 3> as_three() const;
};

struct Fill {
  Vec radiance;
  double reach = 1.2;
  bool whole = false;  // a see-through layer takes its opacity at any distance, as engines did until 2026-12-24
  /// What the scene's surfaces send on of its light, measured (the definition's "What surfaces send on, measured"): for each
  /// colour what comes from all round alike, how that grows along x, y and z, and what a hollow lacks of it; of all lights
  /// together at an instant.
  using Sent = std::array<std::array<double, 5>, 3>;
  struct Place {
    Vec at;
    double reach = 1;
    Sent sent{};
  };
  std::vector<Place> places;
  /// How much of it a surface gets: by the page as it was until 27 December 2026 (`measured-1`), or since (`measured-2`), by which a
  /// surface never gets more than would arrive with all of it open, and may get nothing.
  /// The third (`measured-3`), the page's since 28 December, is the second with what a near thing gives back of the fill growing evenly to all of
  /// it, from 0.7 of the reach to 16/13 of it, without a step.
  enum class Rule : std::uint8_t { First, Second, Third } rule = Rule::Third;
  /// What a thing met so far off gives back of the fill: half as much as its distance is of the reach, and past that all of it.
  double gives(double at) const {
    const double x = at / reach;
    return rule == Rule::Third ? std::min(1.0, std::max(0.5 * x, 0.35 + 1.224638 * (x - 0.7))) : x < 1 ? 0.5 * x : 1;
  }
  /// As far as anything takes from it.
  double ends() const { return rule == Rule::Third ? reach * (0.7 + 0.65 / 1.224638) : reach; }
  bool some() const { return largest(radiance) > 0 || !places.empty(); }
  /// The places' numbers at a point, the nearer ones' most.
  Sent sent(const Vec& at) const;
  /// What of them comes along the way `to`, to what mirrors: at least 0.3 of what comes from all round alike, as the first rule has it of all
  /// and the second of threads and mists.
  static Vec along(const Sent& sent, const Vec& to);
  /// By the second rule, to a lobe of the width `alpha` about the normal `n`.
  static Vec along(const Sent& sent, const Vec& to, const Vec& n, double alpha);
  /// And the share of that by how much of even light arrives there at all.
  static double opened(double open) { return std::clamp(open / 0.4, 0.0, 1.0); }
  /// What an even surface of the colour `color` gets of both, times 1 / its colour: `open` of even light arrives there, and
  /// from about `toward`; `normal` is the surface's.
  Vec even(const Sent* sent, double open, const Vec& toward, const Vec& normal, const Vec& color) const;
  /// The same where of each colour another share arrives, as past clear things that are dyed.
  Vec even(const Sent* sent, const Vec& open, const std::array<Vec, 3>& toward, const Vec& normal, const Vec& color) const {
    return {even(sent, open.x, toward[0], normal, color).x, even(sent, open.y, toward[1], normal, color).y, even(sent, open.z, toward[2], normal, color).z};
  }
};

struct Camera {
  Place place;  // rigid; it looks along its -z, its y up
  bool perspective = true;
  double height = 1;  // of what it sees: at distance 1 in perspective, else in metres
  double pixel = 1.0 / 1080;  // a pixel's side, as a share of that: only what a shader is told of it
  double near = 0, far = 1e300;
  double ev100 = 0;
  // A perspective camera's lens: an even round disc about the eye, `aperture` across (0: a point), parallel to the
  // picture, through which what is `focus` ahead, along the axis, is sharp. The picture is moved by `shift`, as shares of
  // its height, to the right and up.
  double aperture = 0, focus = 1;
  std::array<double, 2> shift{};
  double exposure() const { return 1 / (1.2 * std::exp2(ev100)); }
};

/// The surface of the light definition, or half of it, by which another renderer can be compared.
enum class Surfaces : std::uint8_t {
  Defined,
  Matte,   // base / π alone
  Mirror,  // D V alone: F = 1, B = 1, no matte part
};

struct World {
  /// Of light: the lamps', the sky's, the fill's and the scene-lit air's colours here are over these primaries. What is written of
  /// surfaces and cards is over sRGB's, is made whole there, and goes over where it meets light.
  Primaries primaries = Primaries::Srgb;
  Surfaces surfaces = Surfaces::Defined;
  std::vector<Body> bodies;
  std::vector<Cutter> cutters;
  std::vector<Card> cards;
  std::vector<Lamp> lamps;
  /// Seen by the eye and in mirrors. With `all_light` it lies on every way, as the definition's "The air, with all the light" has it: it
  /// lights surfaces too, and takes from what lights them; else it does neither.
  std::vector<Density> air;
  std::vector<Line> lines;  // seen by the eye alone
  bool stands_apart = false;  // stand_apart has seen to it
  Sky sky;
  Fill fill;
  /// What surfaces mirror of the two, where that is other light than what their matte parts are given.
  std::optional<Sky> sky_mirrored;
  bool sky_kept_off = true;  // by what stands in its way; else all of it is everywhere
  std::optional<Vec> fill_mirrored;
  /// How many mirrored steps (the definition's "What a surface mirrors"). Along a mirrored direction comes the light of
  /// what stands there, each thing's own with one step less; with none only the sky's and the fill's, and what stands
  /// there is black.
  int steps = 0;
  /// The definition's "All the light": along every direction, of the matte part as of the mirrored one, comes the whole light
  /// of what stands there, and so on. The fill then counts for nothing, and `steps` neither.
  bool all_light = false;
  /// With `all_light`, how many times as much of what surfaces send on comes to what they light (`fill_light` of a scene): once, however
  /// often it was sent on, and not to what mirrors them, which shows them as they are lit themselves. What lamps, the sky and a glowing
  /// thing give straight is left as it is, and so is what a mist spreads.
  double surfaces_send = 1;
  Camera camera;
  Vec background;  // display-linear
  std::vector<Sky::Pictured> behind;  // what the camera sees in its place, as the scene's light: all of them together
  std::string look = "film";
  /// How the light that lamps send through clear things is found where it lands: by how many ways from them, and over what about a
  /// place, by its radius in pixels.
  struct Thrown {
    std::size_t many = 1u << 20;
    double radius = 0.35;
    std::uint64_t seed = 0;
  } thrown;
};

/// What stands on something else has air under it: where the faces of a clear body lie on a thing that is none, but for a hair, they are taken
/// back into it by about as much. So light comes out before it meets the thing, whatever rounding makes of the two. What a clear body
/// wets lies in it. Two clear ones that share a face stay joined.
void stand_apart(World& world);

/// What several instants of a scene have in common: a tree for each shape that moves, and one of all that never does.
class Trees {
 public:
  /// Of the instants of one frame.
  explicit Trees(std::span<const World> instants);
  bool still(const Body& body) const;  // has it one shape at one place at every instant
  const std::shared_ptr<const Tree>& all_still() const { return still_; }
  std::shared_ptr<const Tree> of(const std::shared_ptr<const Shape>& shape) const { return moving_.at(shape.get()); }

 private:
  std::shared_ptr<const Tree> still_;
  std::vector<std::uint32_t> nodes_;  // of the still ones, sorted
  std::map<const Shape*, std::shared_ptr<const Tree>> moving_;
};

/// For a run that looks for faults and at no figures (tests/sparing_main.cpp): not 0, no batch of a pixel has more points than so many, a power
/// of two, whatever is asked, and lamps throw 256 ways for each of them through clear things.
inline std::uint32_t sparing = 0;

/// A world made ready for rays.
class Stage {
 public:
  /// Throws on what is not a scene (an index out of range, a corner that is not finite).
  explicit Stage(World world, int threads = 1);  // an instant by itself, made by hand
  Stage(World world, const Trees& trees, int threads);
  const World& world() const { return world_; }

  /// Where a ray from the camera ends: the light it brings (in the camera's exposure), or the background.
  struct Seen {
    Vec display;   // of what is display-referred, weighted: O
    Vec scene;     // the weight of what is scene-referred, by channel: W
    Vec light;     // its radiance, weighted, times the exposure: S
    Vec radiance;  // without the exposure
    double much = 0;  // the luminance of `light`
    Vec sent;      // the cover at which it was sent, by channel, times its luminance (I4's o)
    bool air = false;  // there may be light that covers nothing
  };
  /// What a ray from the camera meets, for whoever asks what of the shown colours stands before the light (I4's F and V).
  struct Layer {
    double from, to;  // its depth; of the air a stretch, over which it lies evenly
    Vec shown, veil;  // a display-referred thing: what it adds to O, and the share of the picture that it takes
    double light;     // or the luminance of light that comes from there
    /// Of the air; and what a written light takes, by where it does. That is of all that is seen through the light, so light of
    /// the air has the whole of it before itself wherever it comes from, and a surface's what lies nearer.
    bool air = false, glare = false;
  };
  /// How the light from all round is looked for at a point.
  struct Search {
    std::uint32_t ways = 1;      // so many directions of each kind for one ray from the camera
    const Bend* bend = nullptr;  // where they go oftener
    Bend* learnt = nullptr;      // takes in where it was found, without a bend
    double* parted = nullptr;    // with two ways: adds the square of half the difference between what the two brought
    // With World::steps the mirrored directions, which cost more, have a number of their own.
    std::uint32_t mirrored = 0;  // 0: as many as `ways`
    const Bend* bend_mirrored = nullptr;  // as `bend` and `learnt`, of the lobe's own directions
    Bend* learnt_mirrored = nullptr;
    struct Parts {
      double even = 0, mirrored = 0;  // as `parted`, of each kind of direction
    };
    Parts* parts = nullptr;
    std::uint32_t store = 0;  // which of the kStores of light that lamps threw, each found by ways of its own
  };
  static constexpr std::uint32_t kStores = 32;
  /// Of the picture's point (x, y), both 0 to 1 from its top left corner, `aspect` its width over its height.
  Seen see(double x, double y, double aspect, const Point& point, const Search& search, std::vector<Layer>* layers = nullptr) const;
  /// The first opaque thing that the eye sees at a place of the picture, by a lens without width: how deep it lies, and its true
  /// surface's normal; at 0 there is none.
  struct Front {
    double depth = 0;
    Vec normal;
  };
  /// What the measured light is worked out from at the nearest opaque thing there, by the page's names, the sums over 4096 directions: o, t (of green
  /// light: beside clear things each colour has its own), n,
  /// a, b·t, b·n, c, and what an even part gets; or nothing.
  std::optional<std::array<double, 22>> terms(double x, double y, double aspect) const;
  Front front(double x, double y, double aspect) const;
  /// Whether something that shows a colour of its own may stand before light.
  bool layered() const { return layered_; }

  /// Rays traced so far by the calling thread.
  static std::uint64_t& rays();

 private:
  struct Spot;
  struct Eye;
  /// A body or a card that a ray meets.
  struct Met {
    double at;
    std::uint64_t order;  // what lies over what at one depth
    std::uint32_t of;     // which body or card
    bool card;
    Meeting surface;
    double x, y;     // of a card's own space
    double opacity;  // of a body
    double first = 0;    // where the nearest of those that it touches lies, itself perhaps
    int face = kNoFace;  // of a clear body: which of the faces along the ray; or that the ray begins in one
    static constexpr int kNoFace = -1, kWithin = -2;
  };
  /// Where a ray meets the face of a clear body, of glasses_, and what rules before and past it: another of these, or -1, the air.
  struct Face {
    enum class Does : std::uint8_t { Nothing, Bends, Sheets };  // nothing where both sides have one index; a smooth sheet leaves ways as they are
    double at;
    std::uint32_t of;
    int before, after;
    Does does;
    Meeting surface;
  };
  struct Faces {
    int start = -1;  // what rules where the ray begins
    std::vector<Face> all;
    const Face* first() const {  // that does anything
      for (const Face& f : all)
        if (f.does != Face::Does::Nothing) return &f;
      return nullptr;
    }
  };
  /// All that `ray` meets as far as `end`, for one that has `eye`; with `but` only of these.
  void faces(const Ray& ray, double end, const Eye& eye, Faces& out, const std::vector<char>* but = nullptr) const;
  /// What clear bodies leave of light along `ray` as far as `end`, smooth sheets that it goes through among them.
  Vec within(const Faces& faces, const Ray& ray, double end) const;
  /// As far along `ray` what lies in a face, as a table under a glass, is met before it.
  double touching(const Face& face, const Ray& ray) const;
  /// A clear face's true and shading normals where it is met, on the side of `v`.
  std::array<Vec, 2> normals(const Face& face, const Vec& v) const;
  /// A way on through clear things, to what it ends on.
  struct Track;
  struct Asked {
    bool seen = false;   // it is the eye's own
    bool things = true;  // it meets what is shown and not lit, and cards
    bool casting = false;  // it meets those things alone that keep light off
    bool lamps = true;   // it takes with it what lamps send on at its faces
    bool back = false;   // of the first face, a sheet, the mirrored part alone
    const Spot* from = nullptr;  // or it is a surface's, whose own share of the lamps' light comes straight to it
    int lamp = -1;  // of World::lamps: it is for this one alone, and what stands in none of its light's way isn't there
  };
  /// Whether a thing keeps light off: with World::all_light too what lamps and the sky send to a matte place comes as if the others weren't
  /// there. What the scene does not light is no part of its light: it gives matte places nothing. What is sent on comes from what a way meets first, whether it does or not: were it added to all from behind it, a place among
  /// many of them would get more than any of them gives.
  bool casts(const Met& met) const { return !met.card && casts(world_.bodies[met.of]); }
  static bool casts(const Body& body) { return body.casts_shadows && !body.display_referred; }
  /// On from `first`, a face that `ray`, of unit length, meets; or from where it begins.
  /// What lamps, in whose light's way not every clear body stands, send along `ray` from a spot by the faces of those that do: each by a way
  /// of its own, to which the others are nothing. The spot's other ways leave that out.
  Vec lamps_by_themselves(const Spot& spot, const Ray& ray, const Eye& eye, const Point& point, std::uint32_t pair) const;
  void track(const Ray& ray, const Face* first, const Eye& eye, const Asked& asked, const Point& point, std::uint32_t pair, Track& out) const;
  struct Draws;
  struct Lamplit;
  struct Turned {
    Vec to, left;
    bool back, straight;
  };
  /// What a face does with a way that comes along -v. `least`: the least width that it has. `light`: the way is light's own, and not that of
  /// one who looks. With `lamps` adds what they send on there.
  Turned turned(const Face& face, const Vec& g, const Vec& n, const Vec& v, double least, bool light, bool back, Draws& next, const Lamplit* lamps) const;
  /// What lamps send towards `v` at a dull face; `sides`: 1 by being mirrored, 2 by going through, 3 by both.
  Vec glints(const Lamplit& at, const Vec& g, const Vec& n, const Vec& v, const Facets& f, int sides, Draws& next) const;
  /// What clear things leave of a lamp's light from `reach` away: nothing where one of their faces turns it.
  Vec past(const Ray& ray, double reach, const Eye& eye, const std::vector<char>* but) const;
  /// What comes along the way of a track that meets nothing.
  Vec beyond(const Track& track, bool seen) const;
  Vec kept_of(std::uint32_t glass, std::uint32_t store) const;
  /// Follows light from the lamps through clear things to where it lands.
  void throw_light(int threads);
  /// What of it the matte part of a spot sends on.
  Vec thrown_on(const Spot& spot) const;
  /// With so many mirrored steps, of World::steps.
  Vec shade(const Spot& spot, const Point& point, std::uint32_t pair, const Search& search, int steps) const;
  /// Puts the cards that `ray` meets, or those of them that surfaces mirror, as far as `end` to what it met, and all in the order in which it is seen.
  void put_cards(const Ray& ray, double end, bool mirrored, std::vector<Met>& met, bool eyes = false) const;
  /// So near one another along a ray two surfaces touch: 1/256 of a pixel across the surface with this normal, or 2^-18 of the depth. Of a
  /// ray that isn't the eye's the pixel is one of the same angle, seen from where the ray begins.
  double near_to(const Vec& normal, const Ray& ray, double at, bool eyes) const;
  double near_to(const Met& met, const Ray& ray, bool eyes) const;
  /// By depth, and of those that touch the later draw in front.
  void lay(const Ray& ray, bool eyes, std::vector<Met>& met) const;
  /// All that a ray from the camera's near clip meets as far as the nearest opaque thing, in the order in which it is seen, and how far that is.
  /// And, with `faces`, the clear faces before that, as far as one that turns the way.
  double before_eye(const Ray& seen, const Eye& eye, std::vector<Met>& met, Faces* faces = nullptr) const;
  bool hides(const Met& met, const Ray& seen, const Strip& strip) const;
  /// What the surfaces before a line let through of it, along the ray from the near clip to its own place.
  double lets(const Ray& seen, const Eye& eye, const Strip& strip) const;
  /// What shows of `met` towards `v`: `opacity` is a card's too, and with `display` only the spot's colour counts. False
  /// where a card has nothing there.
  bool shown(const Met& met, const Ray& ray, const Vec& v, const Eye& eye, Spot& spot, double& opacity, bool& display) const;
  /// Adds the light of all that stands along `way`, of so many steps, to `light`, and gives what that lets through, by channel.
  /// `density` is that with which `way` was chosen (see `aim`). `out`: the way as it goes on past clear things, where it met any.
  Vec neighbours(const Spot& spot, const Vec& along, double density, const Point& point, std::uint32_t pair, int steps, Vec& light, Vec& out) const;
  /// All that the ray from a spot along `way` meets as far as the nearest opaque thing, in its order, and from where it is seen.
  /// Or as far as the first clear face there that does anything.
  /// `matte`: it is a matte way, which clear bodies that cast no shadows are nothing to.
  Eye ahead(const Spot& spot, const Vec& way, std::vector<Met>& met, Faces& faces, bool matte = false) const;
  /// With World::all_light: what comes along `way`, in the spot's frame, by one path that goes on from thing to thing.
  /// `mirrored`: the share of the spot's answer that is mirrored, by channel, which alone takes the glow of what a lamp stands in.
  Vec gathered(const Spot& spot, const Vec& along, double density, const Vec& mirrored, const Point& point, std::uint32_t pair) const;
  /// What glows may be too small for the directions of a surface to meet it, so one more goes to a point of it: `along`, in
  /// the spot's frame, chosen with `density`, brings `light` over that density. Both ways of meeting it share what it sends
  /// by how likely each is to (Veach's power heuristic). False where it does not see it. `dull`: how much of it lights the
  /// spot's matte part, through the air. `mirrored`: what of it the spot mirrors, f (n·l), through the air.
  bool aim(const Spot& spot, Pair pick, Pair place, Vec& along, Vec& light, double& density, Vec& dull, Vec& mirrored) const;
  /// The share of what a direction met that is its own, and the density with which `aim` would have chosen it.
  double own_share(const Spot& spot, const Vec& along, const Met& met, const Vec& way, double density) const;
  /// With `misty` as the air leaves it, where that is in light's way.
  Vec lamp_light(const Spot& spot, const Lamp& lamp, Pair pair, const Vec& mirrored_way, double mirrored_density, bool misty = true) const;
  Spot spot(const Meeting& meeting, const Vec& v, const Eye& eye) const;
  /// How much of a formula surface's place the ink of its lines covers.
  double inked(const Body& body, const Meeting& meeting, const Eye& eye) const;
  /// How opaque a body is where the eye meets it, its lines' ink included.
  double seen_opacity(const Body& body, const Meeting& meeting, const Vec& v, const Eye& eye) const;
  /// Where on a body, in the world, a ray meets it; its two normals and what else its corners hold, mixed.
  struct On;
  On on(const Body& body, const Meeting& meeting) const;
  /// What its shader is told of a place that is seen along -v.
  Told told(const Body& body, const Meeting& meeting, const On& on, const Vec& v, const Eye& eye) const;
  Spot spot(const Card& card, const Vec& at, const Vec& color, const Vec& v) const;
  /// How far off a thread's own far side is, along a way that goes in under its surface at the spot; or -1. It is the
  /// first meeting with the same surface where that is met from within, and it stands in nobody's way.
  double far_side(const Spot& spot, const Vec& way) const;
  /// Whether a way goes out through the front of what it meets.
  bool leaves(const Meeting& meeting, const Vec& way) const;
  /// The rest of a spot that has its place, normals, colour and lobe.
  /// With `along` the lobe is drawn out along that way in the surface.
  void made_of(Spot& spot, const Vec& shading_normal, const Vec& v, double metalness, const Vec* along = nullptr) const;
  void made_of(Spot& spot, const Answered& answered, const Vec& shading_normal, const Vec& v) const;
  /// What of its matte part goes in, or through.
  void goes_in(Spot& spot, const Body& body, double metalness) const;
  /// What lies over a surface at a place, each number held to its range later.
  struct Layers {
    double coat = 0, coat_roughness = 0;
    Vec coat_normal;  // on the viewer's side, unit
    Vec sheen;        // over sRGB's primaries
    double sheen_roughness = 0;
  };
  /// Lays them over a spot that is made.
  void laid_over(Spot& spot, const Layers& layers, const Vec& v) const;
  /// What a painted surface shows of a place that is seen along -v, once what arrives there is known well enough for that.
  Shown painted(const Meeting& meeting, const Vec& v, const Eye& eye) const;
  /// How opaque a body is where it is met.
  double opacity(const Body& body, const Meeting& meeting) const;
  /// What `lamp`, `reach` away, still sends through all that stands before it.
  Vec open(const Spot& spot, const Vec& way, double reach, const Lamp& lamp) const;
  /// And through the mists before it, with World::all_light.
  double clear(const Spot& spot, const Vec& way, double reach, const Lamp& lamp) const;
  /// Where light that leaves the spot from within its body came in: one way through the inside, ended at a place whose light it takes. Its matte
  /// part is what the way leaves of that light, and it has no other. None for a way that brings nothing.
  std::optional<Spot> wandered(const Spot& spot, const Point& point, std::uint32_t pair) const;
  /// A place of the air, by World::air's `mist`, that throws on what comes to it, towards `v`.
  Spot spread(const Vec& at, const Vec& v, std::uint32_t mist, const Eye& eye) const;
  /// The other side of a sheet, as matte as that lets through.
  Spot behind(const Spot& spot) const;
  /// How much of what a body sends of itself counts for what the spot mirrors along `way`: less where it is a lamp's, which
  /// is mirrored there by itself.
  double own_glow(const Spot& spot, const Vec& way, std::uint32_t body) const;
  /// The same at the last face of a track that lamps were asked at.
  /// Of a surface's (`from`), or of the eye's own.
  double own_glow(const Track& track, const Spot* from) const;
  /// And of what no lamp stands in, by how much it lights others; `thrown`: what whoever looks along it makes of that.
  Vec glows(const Track& track, const Vec& thrown) const;
  /// What of the sky and of the fill comes along `way`.
  struct Around {
    Vec sky{1, 1, 1}, fill{1, 1, 1};
    std::optional<Vec> to;  // where that sky is, past clear things
    Vec glint;              // what lamps send on along it by faces of these, where they are asked for
  };
  Around around(const Spot& spot, const Vec& way, bool lamps = false, bool matte = false) const;
  /// What a surface's even part gets of the fill and of what surfaces send on.
  struct Filled {
    Vec even;             // in the place of a radiance from all round
    Vec stated;           // of that what isn't sent on by surfaces, where a cloth asks
    Vec opened{1, 1, 1};  // Fill::opened, for what mirrors
  };
  Filled filled(const Spot& s, std::uint64_t seed) const;
  /// The longest edge of a triangle that is met, in the world.
  double edge(const Meeting& meeting) const;
  bool own_grain(const Spot& spot, const Vec& way, const Meeting& meeting) const;
  /// Calls `met(Meeting, reach)` for all that a ray meets of every body, as Tree::walk does, with the body's place among
  /// the world's bodies; and for the faces of those that are cut.
  template <class F>
  void walk(const Ray& ray, double reach, F&& met) const;
  static std::uint64_t count();
  const std::uint64_t id_ = count();  // no other has it, but a copy
  World world_;
  std::shared_ptr<const Tree> still_;
  std::vector<std::uint32_t> body_of_;  // by node
  struct Mover {
    std::uint32_t body;
    std::shared_ptr<const Tree> tree;
    Place back;  // from the world to the shape
    Vec low, high;
  };
  /// What is left of a body that is cut, along a ray to its end: its own surface where that bounds something left, and the
  /// faces of a solid. `parts` are its movers, the first of them the one by which its faces look.
  void carve(const std::vector<std::uint32_t>& parts, const Ray& ray, std::vector<Meeting>& met) const;
  static bool reaches(const Mover& mover, const Ray& ray, double far);
  std::vector<Mover> movers_;
  /// A clear body, which stands in no tree of the others: it is met only where it is asked for.
  struct Glass {
    Mover mover;
    double index = 1.5, alpha = 0;
    bool sheet = false;
    int side = 1;     // -1 where its fronts look inwards
    Vec takes;        // from light, for each metre of the world
    Vec through;      // a sheet's: what it leaves of light that crosses it upright
    double size = 0;  // the box about it in its own space, as large as it is in the world
    int fades = -1;   // which it is of those that are there for a part of all light, and that part
    double opacity = 1;
    std::vector<Vec> keeps;  // the share of even light that goes in and never comes out, by store found anew: each by ways of its own
  };
  std::vector<Glass> glasses_;  // those that flow last, and else the smaller the sooner: the first of those about a place rules it
  std::vector<std::vector<char>> in_way_;  // by lamp: which of these are in its light's way; or none for all
  std::vector<std::vector<char>> beside_;  // and which it doesn't stand in, for which alone it isn't there; or none for all
  bool uncast_ = false;                    // some of these cast no shadows
  bool passed_ = false;                    // some things here keep no light off (casts)
  std::vector<Landed> landed_;
  std::vector<std::vector<std::uint32_t>> carved_;  // of movers: each body that is cut
  std::vector<Place> into_;      // by cutter: from the world to its own space
  std::vector<double> volumes_;  // by body, where it is cut: in the world, with all that bound it
  std::vector<std::shared_ptr<const Lobe>> lobes_;  // by body
  std::shared_ptr<const Lobe> paper_;               // the cards'
  std::shared_ptr<const Widths> widths_;            // where an image gives a roughness
  std::vector<std::shared_ptr<const Lobe>> coats_;       // by body: its coat's, where it has one of one roughness
  std::vector<std::shared_ptr<const DrawnOut>> drawn_;   // by body: what its lobe sends back, where that is drawn out
  /// The triangles that glow, in the world, where what stands about a thing is looked for.
  struct Glowing {
    Triangle triangle;
    std::uint32_t body;
    double upto;  // the sum of their weights as far as this one: of area times emission
  };
  std::vector<Glowing> glowing_;
  std::vector<char> lamps_;     // by body: a lamp stands in it
  std::vector<double> glow_;    // by body: its emission's luminance, or 0 where `aim` passes it over
  std::vector<double> grain_;                       // by body: how far off a formula's triangles may meet its own points
  // With World::all_light, of the air: what lies on a matte way that ends on something, on one that ends in the sky, which no haze
  // dims, and by lamp the mists in its light's way.
  std::vector<Density> lighting_, lighting_far_;
  std::vector<std::uint32_t> far_of_;  // by lighting_far_: which of World::air
  std::vector<std::vector<Density>> mists_;
  Lines lines_;
  bool skylit_ = false, filled_ = false, layered_ = false, spreads_ = false;
};

}  // namespace palladion::reference::scene
