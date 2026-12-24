// A scene at one instant, as the light definition (docs/doperpowers/specs/2026-12-24-3d-light-definition.md) speaks of
// it: surfaces, what lights them, a camera. Made from a package (package.h) or by hand, for a closed form.
#pragma once
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "lobe.h"
#include "tree.h"
#include "vec.h"

namespace palladion::reference::scene {

struct Body {
  std::string name;
  // Corners in the world, counter-clockwise seen from the front whatever the transform mirrors.
  std::vector<Vec> points;
  std::vector<std::array<std::uint32_t, 3>> triangles;
  std::vector<Vec> normals;  // per corner, towards the front, of any length; empty: flat
  std::vector<Vec> colors;   // per corner, linear, in place of `color`; or empty
  Vec color{0.5, 0.5, 0.5};
  double metalness = 0, roughness = 0.5;
  Vec emission;
  bool double_sided = false, casts_shadows = true;
};

struct Lamp {
  enum class Kind : std::uint8_t { Sun, Panel } kind = Kind::Sun;
  std::string name;
  Vec color{1, 1, 1};
  bool casts_shadows = true;
  // Sun: unit, towards the light; lux on what faces it; radians across.
  Vec to{0, 0, 1};
  double lux = 0, across = 0;
  // Panel: its middle, its two sides whole, the way it shines (unit); lumens.
  Vec middle, right, up, way;
  double lumens = 0;
  bool two_sided = false;
};

struct Sky {
  Vec overhead, horizon, ground;  // radiance
  Vec from(const Vec& d) const { return d.z < 0 ? ground : horizon + (overhead - horizon) * d.z; }
};

struct Fill {
  Vec radiance;
  double reach = 1.2;
  Vec lean;  // g t of an automatic fill: at a normal n its radiance is times max(0, 1 + n·lean)
};

struct Camera {
  Place place;  // rigid; it looks along its -z, its y up
  bool perspective = true;
  double height = 1;  // of what it sees: at distance 1 in perspective, else in metres
  double near = 0, far = 1e300;
  double ev100 = 0;
  double exposure() const { return 1 / (1.2 * std::exp2(ev100)); }
};

struct World {
  std::vector<Body> bodies;
  std::vector<Lamp> lamps;
  Sky sky;
  Fill fill;
  Camera camera;
  Vec background;  // display-linear
  std::string look = "film";
};

/// An automatic fill (package.fbs Light.automatic): its radiance and lean from the lamps that shine.
Fill automatic_fill(const std::vector<Lamp>& lamps, const Vec& mean_color, double area, double illuminance, double lean);

/// A world made ready for rays.
class Stage {
 public:
  /// Keeps `world`. Throws on what is not a scene (an index out of range, a corner that is not finite).
  explicit Stage(World world, int threads = 1);
  const World& world() const { return world_; }

  /// Where a ray from the camera ends: the light it brings (in the camera's exposure), or the background.
  struct Seen {
    Vec display;       // of what is display-referred, weighted: O
    double scene = 0;  // the weight of what is scene-referred: W
    Vec light;         // its radiance, weighted: S
  };
  /// Of the picture's point (x, y), both 0 to 1 from its top left corner, `aspect` its width over its height.
  Seen see(double x, double y, double aspect, const Point& point) const;

  /// Rays traced so far by the calling thread.
  static std::uint64_t& rays();

 private:
  struct Spot;
  Vec shade(const Spot& spot, const Point& point) const;
  Vec lamp_light(const Spot& spot, const Lamp& lamp, Pair pair, const Vec& mirrored_way, double mirrored_density) const;
  double open(const Vec& from, const Vec& way, double reach) const;
  double nearest(const Vec& from, const Vec& way) const;
  World world_;
  Tree tree_;
  std::vector<std::shared_ptr<const Lobe>> lobes_;  // by body
  bool skylit_ = false, filled_ = false;
};

}  // namespace palladion::reference::scene
