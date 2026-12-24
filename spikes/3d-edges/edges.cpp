// pld-edges: what each way of cleaning a solid's edges makes of a frame, against the same surfaces with the same shading
// seen at 256 places of every pixel. No GPU, and nothing of the engine: it reads what a view's raster draws (solids.h).
//
//   pld-edges OUT AGX.OCIO [--pan X Y N] [--glass] [--raw form,form] [--crop x,y,w,h] [--also F32,...] FILE...
//
// FILE...: one frame each, taken in order; a pair of neighbours is also compared as motion. --pan makes N frames of one
// file, each shifted by (X, Y) px more. --glass lays the see-through triangles over the solids. OUT gets one line of
// JSON a frame (OUT.json; pictures of light that gpu/bench.cpp wrote, named by --also, have their error in it too) and, for the forms named, pictures: 8 bits, RGB (OUT.<form>.<n>.rgb), whole or a crop.
//
// Of a pixel it is known which triangle each of its places sees. Triangles of one draw whose normals and planes agree are
// one surface, as in shaders/view3d/find_surfaces.slang. A form gives each surface a weight and a colour.
#include <OpenColorIO/OpenColorIO.h>

#include <atomic>
#include <bit>
#include <chrono>
#include <cstdio>
#include <iostream>
#include <map>
#include <memory>
#include <sstream>
#include <thread>

#include "solids.h"

namespace OCIO = OCIO_NAMESPACE;
using namespace edges;

namespace {
constexpr U kNone = ~0u;
unsigned threads() { static const unsigned n = std::getenv("THREADS") ? unsigned(std::atoi(std::getenv("THREADS"))) : std::thread::hardware_concurrency(); return n; }
template <class F>
void parallel(U n, F&& f) {
  std::atomic<U> next{0};
  std::vector<std::thread> pool;
  for (unsigned t = 0; t < threads(); ++t) pool.emplace_back([&, t] { for (U i; (i = next++) < n;) f(i, t); });
  for (auto& t : pool) t.join();
}

// ---- where a pixel is looked at ------------------------------------------------------------------------------------
enum Set : U { S4, S8, S16, S2x2, S16m, S8n, S16n, Truth, Sets };
constexpr U kFirst[Sets + 1] = {0, 4, 12, 28, 44, 60, 68, 84, 340};
constexpr U kPlaces = 340, kPadded = 352;
struct Places {
  alignas(64) float x[kPadded]{}, y[kPadded]{};
  U nearest4[kPlaces];  // of the four
  Places() {
    static const float four[4][2] = {{.375f, .125f}, {.875f, .375f}, {.125f, .625f}, {.625f, .875f}};
    static const float eight[8][2] = {{9, 5}, {7, 11}, {13, 9}, {5, 3}, {3, 13}, {1, 7}, {11, 15}, {15, 1}};
    static const float sixteen[16][2] = {{9, 9}, {7, 5}, {5, 10}, {12, 7}, {3, 6}, {10, 13}, {13, 11}, {11, 3}, {6, 14}, {8, 1}, {4, 2}, {2, 12}, {0, 8}, {15, 4}, {14, 15}, {1, 0}};
    U n = 0;
    const auto put = [&](float a, float b) { x[n] = a, y[n] = b, ++n; };
    for (auto& p : four) put(p[0], p[1]);
    for (auto& p : eight) put(p[0] / 16, p[1] / 16);
    for (auto& p : sixteen) put(p[0] / 16, p[1] / 16);
    for (int j = 0; j < 2; ++j)
      for (int i = 0; i < 2; ++i)
        for (auto& p : four) put((p[0] + float(i)) / 2, (p[1] + float(j)) / 2);  // the picture drawn twice as large
    for (auto& p : sixteen) put((p[0] + .5f) / 16, (p[1] + .5f) / 16);  // the standard sixteen are 1/32 px off the middle
    for (const U n8 : {8u, 16u})
      for (U i = 0; i < n8; ++i) {
        U a = 0, b = 0;
        for (U k = 0, v = 128; k < 8; ++k, v ^= v >> 1)
          if (i >> k & 1) a |= 128u >> k, b ^= v;
        put((float(a) + 128.f / float(n8)) / 256, (float(b) + 128.f / float(n8)) / 256);
      }
    // A (0,2)-sequence (van der Corput and Sobol'): 256 different columns and rows, sixteen in each sixteenth of the pixel.
    for (U i = 0; i < 256; ++i) {
      U a = 0, b = 0;
      for (U k = 0, v = 128; k < 8; ++k, v ^= v >> 1)
        if (i >> k & 1) a |= 128u >> k, b ^= v;
      put((float(a) + .5f) / 256, (float(b) + .5f) / 256);
    }
    for (U i = 0; i < kPlaces; ++i) {
      float best = 9;
      for (U s = 0; s < 4; ++s) {
        const float d = std::hypot(x[i] - x[s], y[i] - y[s]);
        if (d < best) best = d, nearest4[i] = s;
      }
    }
    for (U i = kPlaces; i < kPadded; ++i) x[i] = y[i] = .5f;
  }
} const kAt;

// ---- triangles in the picture --------------------------------------------------------------------------------------
struct Tri {
  double e[3][3];  // a corner's share, unscaled: e[0] x + e[1] y + e[2], positive inside
  double z[3];     // the depth, the same way
  U draw;          // of Solids::draws
  U first;         // in its mesh's indices
  bool front;
  std::int32_t x0, y0, x1, y1;  // px, the end outside
};
struct Lit {
  F3 o, l;  // display-linear, and radiance
  float a = 0;  // 1 where it is light, 0 where it is display-linear
};

struct Frame {
  const Solids& s;
  double dx, dy;
  std::vector<Tri> tris;       // the solids', then the see-through ones' from `glass` on
  U glass = 0;
  std::vector<U> first;        // per draw: its first triangle
  static constexpr int kTile = 16;
  int across, down;
  std::vector<std::vector<U>> tiles;

  Frame(const Solids& scene, double dx_, double dy_) : s(scene), dx(dx_), dy(dy_) {
    across = int(s.width + kTile - 1) / kTile, down = int(s.height + kTile - 1) / kTile;
    first.resize(s.draws.size());
    U n = 0;
    for (int pass = 0; pass < 2; ++pass) {
      if (pass) glass = n;
      for (U d = 0; d < s.draws.size(); ++d)
        if (bool(s.draws[d].translucent) == bool(pass)) first[d] = n, n += U(s.meshes[s.draws[d].mesh].indices.size() / 3);
    }
    tris.resize(n);
    parallel(U(s.draws.size()), [&](U d, unsigned) { for (U t = 0; t < s.meshes[s.draws[d].mesh].indices.size() / 3; ++t) make(d, t); });
    // Each tile's triangles in the order of their drawing.
    std::vector<std::vector<U>> rows(static_cast<std::size_t>(down));
    for (U t = 0; t < n; ++t)
      if (tris[t].x1 > tris[t].x0)
        for (int y = tris[t].y0 / kTile; y <= (tris[t].y1 - 1) / kTile; ++y) rows[std::size_t(y)].push_back(t);
    tiles.resize(std::size_t(across) * std::size_t(down));
    parallel(U(down), [&](U y, unsigned) {
      for (const U t : rows[y]) for (int x = tris[t].x0 / kTile; x <= (tris[t].x1 - 1) / kTile; ++x) tiles[y * std::size_t(across) + std::size_t(x)].push_back(t);
    });
  }

  const float* vertex(const Tri& t, U k) const {
    const Mesh& m = s.meshes[s.draws[t.draw].mesh];
    return m.vertices.data() + 6 * std::size_t(m.indices[t.first + k]);
  }

  void make(U d, U n) {
    Tri& t = tris[first[d] + n];
    t.draw = d, t.first = 3 * n, t.x0 = t.x1 = t.y0 = t.y1 = 0;
    const Record& r = s.records[s.draws[d].draw];
    double c[3][4];
    for (U k = 0; k < 3; ++k) {
      const float* v = vertex(t, k);
      // As the vertex shader has them: halves of nothing, single precision.
      for (int i = 0; i < 4; ++i) c[k][i] = double(r.mvp[i] * v[0] + r.mvp[4 + i] * v[1] + r.mvp[8 + i] * v[2] + r.mvp[12 + i]);
    }
    const auto turn = [&](const double* a, const double* b, double* o) {
      o[0] = a[1] * b[3] - a[3] * b[1], o[1] = a[3] * b[0] - a[0] * b[3], o[2] = a[0] * b[1] - a[1] * b[0];
    };
    double e[3][3];
    turn(c[1], c[2], e[0]), turn(c[2], c[0], e[1]), turn(c[0], c[1], e[2]);
    const double det = c[0][0] * e[0][0] + c[0][1] * e[0][1] + c[0][3] * e[0][2];
    if (!(det != 0) || !std::isfinite(det)) return;
    t.front = det > 0;
    if (!s.draws[d].both_sides && t.front == (r.meta[1] != 0)) return;
    // From the clip square to pixels: X = 2 (x + dx) / W - 1, Y = 1 - 2 (y + dy) / H.
    const double W = s.width, H = s.height, sign = det > 0 ? 1 : -1;
    for (int k = 0; k < 3; ++k) {
      const double a = e[k][0] * sign, b = e[k][1] * sign, g = e[k][2] * sign;
      t.e[k][0] = a * 2 / W, t.e[k][1] = -b * 2 / H, t.e[k][2] = g - a + b + a * 2 * dx / W - b * 2 * dy / H;
    }
    for (int i = 0; i < 3; ++i) t.z[i] = (t.e[0][i] * c[0][2] + t.e[1][i] * c[1][2] + t.e[2][i] * c[2][2]) / std::abs(det);
    // Its box. One that reaches behind the camera takes the whole picture.
    double lo[2] = {1e30, 1e30}, hi[2] = {-1e30, -1e30};
    bool behind = false;
    for (U k = 0; k < 3; ++k) {
      if (c[k][3] <= 1e-9) { behind = true; break; }
      const double x = (c[k][0] / c[k][3] + 1) * W / 2 - dx, y = (1 - c[k][1] / c[k][3]) * H / 2 - dy;
      lo[0] = std::min(lo[0], x), hi[0] = std::max(hi[0], x), lo[1] = std::min(lo[1], y), hi[1] = std::max(hi[1], y);
    }
    if (c[0][3] <= 1e-9 && c[1][3] <= 1e-9 && c[2][3] <= 1e-9) return;
    if (behind) lo[0] = lo[1] = 0, hi[0] = W, hi[1] = H;
    t.x0 = int(std::clamp(std::floor(lo[0]), 0., W)), t.x1 = int(std::clamp(std::floor(hi[0]) + 1, 0., W));
    t.y0 = int(std::clamp(std::floor(lo[1]), 0., H)), t.y1 = int(std::clamp(std::floor(hi[1]) + 1, 0., H));
    if (t.x0 >= t.x1 || t.y0 >= t.y1) t.x0 = t.x1 = t.y0 = t.y1 = 0;
  }

  // Which of a pixel's places the triangle covers, and its depth there. False where it has none.
  bool cover(const Tri& t, int px, int py, U places, float* __restrict depth) const {
    float e[4][3];
    bool all = true;
    for (int k = 0; k < 3; ++k) {
      const double at = t.e[k][0] * px + t.e[k][1] * py + t.e[k][2];
      const double low = at + std::min(t.e[k][0], 0.) + std::min(t.e[k][1], 0.), high = at + std::max(t.e[k][0], 0.) + std::max(t.e[k][1], 0.);
      if (high < 0) return false;
      all &= low >= 0;
      // To single precision without losing which side is which: by the side's own size.
      const double size = 1 / std::max({std::abs(t.e[k][0]), std::abs(t.e[k][1]), 1e-300});
      e[k][0] = float(t.e[k][0] * size), e[k][1] = float(t.e[k][1] * size), e[k][2] = float(at * size);
    }
    e[3][0] = float(t.z[0]), e[3][1] = float(t.z[1]), e[3][2] = float(t.z[0] * px + t.z[1] * py + t.z[2]);
    int any = 0;
    if (all) {
#pragma clang loop vectorize(enable)
      for (U i = 0; i < places; ++i) {
        const float z = e[3][0] * kAt.x[i] + e[3][1] * kAt.y[i] + e[3][2];
        const bool in = z >= 0 && z <= 1;
        depth[i] = in ? z : -1.f, any |= in;
      }
    } else {
#pragma clang loop vectorize(enable)
      for (U i = 0; i < places; ++i) {
        const float x = kAt.x[i], y = kAt.y[i];
        const float a = e[0][0] * x + e[0][1] * y + e[0][2], b = e[1][0] * x + e[1][1] * y + e[1][2], c = e[2][0] * x + e[2][1] * y + e[2][2];
        const float z = e[3][0] * x + e[3][1] * y + e[3][2];
        const bool in = (a >= 0) & (b >= 0) & (c >= 0) & (z >= 0) & (z <= 1);
        depth[i] = in ? z : -1.f, any |= in;
      }
    }
    return any != 0;
  }

  // ---- shading, shaders/view3d/shade.slang's triangleColour --------------------------------------------------------
  struct Spot {
    F3 world, normal, flat;
    float place = 0;
  };
  Spot spot(const Tri& t, double x, double y) const {
    const Record& r = s.records[s.draws[t.draw].draw];
    double w[3], sum = 0;
    for (int k = 0; k < 3; ++k) sum += w[k] = t.e[k][0] * x + t.e[k][1] * y + t.e[k][2];
    F3 at, n;
    for (U k = 0; k < 3; ++k) {
      const float* v = vertex(t, k);
      const float a = float(w[k] / sum);
      at += F3{v[0], v[1], v[2]} * a, n += F3{v[3], v[4], v[5]} * a;
    }
    Spot o;
    o.place = r.meta[3] ? r.base[0] * at.x + r.base[1] * at.y + r.base[2] * at.z + r.params[1] : 0;
    o.world = {r.model[0] * at.x + r.model[4] * at.y + r.model[8] * at.z + r.model[12], r.model[1] * at.x + r.model[5] * at.y + r.model[9] * at.z + r.model[13],
               r.model[2] * at.x + r.model[6] * at.y + r.model[10] * at.z + r.model[14]};
    const auto turned = [&](F3 v) { return F3{r.normal[0] * v.x + r.normal[4] * v.y + r.normal[8] * v.z, r.normal[1] * v.x + r.normal[5] * v.y + r.normal[9] * v.z,
                                              r.normal[2] * v.x + r.normal[6] * v.y + r.normal[10] * v.z}; };
    o.normal = unit(turned(n));
    if (t.front == (r.meta[1] != 0)) o.normal = o.normal * -1.f;
    const float *a = vertex(t, 0), *b = vertex(t, 1), *c = vertex(t, 2);
    o.flat = unit(turned(cross(F3{b[0] - a[0], b[1] - a[1], b[2] - a[2]}, F3{c[0] - a[0], c[1] - a[1], c[2] - a[2]})));
    const F3 to = s.step.camPos[3] > .5f ? F3{s.step.camPos[0], s.step.camPos[1], s.step.camPos[2]} - o.world : F3{s.step.camBack[0], s.step.camBack[1], s.step.camBack[2]};
    if (dot(o.flat, to) < 0) o.flat = o.flat * -1.f;
    if (!(dot(o.normal, o.normal) > .5f)) o.normal = o.flat;  // corners whose normals cancel out
    return o;
  }
  float depth_along(F3 at) const {
    return dot(F3{s.step.camPos[0], s.step.camPos[1], s.step.camPos[2]} - at, F3{s.step.camBack[0], s.step.camBack[1], s.step.camBack[2]});
  }
  Lit shade(U draw, const Spot& p) const {
    const Record& r = s.records[s.draws[draw].draw];
    F3 base{r.base[0], r.base[1], r.base[2]};
    if (r.meta[3]) {
      const float at = std::clamp(p.place, 0.f, 1.f) * 255.f;
      const U i = std::min(U(at), 254u);
      const auto entry = [&](U k) { const float* c = s.records[r.meta[3] + (k >> 2)].mvp + 4 * (k & 3); return F3{c[0], c[1], c[2]}; };
      base = entry(i) * (1 - (at - float(i))) + entry(i + 1) * (at - float(i));
    }
    if (r.meta[0] & 2u) return {base, {}, 0};
    const Step& u = s.step;
    const F3 v = u.camPos[3] > .5f ? unit(F3{u.camPos[0], u.camPos[1], u.camPos[2]} - p.world) : F3{u.camBack[0], u.camBack[1], u.camBack[2]}, n = p.normal;
    const float metal = r.params[0], a = std::max(r.emission[3] * r.emission[3], .002f), a2 = a * a, nv = std::max(dot(n, v), 1e-4f);
    const F3 diffuse = base * (1 - metal), f0 = F3{.04f, .04f, .04f} * (1 - metal) + base * metal, one{1, 1, 1};
    F3 L = F3{r.emission[0], r.emission[1], r.emission[2]} + F3{u.env[0], u.env[1], u.env[2]} * (diffuse * (one - f0) + f0);
    constexpr float pi = 3.14159265f;
    for (U k = 0; k < u.band[1]; ++k) {
      const F3 l{u.lightDir[k][0], u.lightDir[k][1], u.lightDir[k][2]};
      const float nl = dot(n, l);
      static const float least = std::getenv("NLMIN") ? float(std::atof(std::getenv("NLMIN"))) : 0;  // 2e-3 to compare with gpu/shade.slang
      if (nl <= least) continue;
      const F3 h = unit(v + l);
      const float nh = std::clamp(dot(n, h), 0.f, 1.f), q = 1 - std::clamp(dot(v, h), 0.f, 1.f), q5 = q * q * q * q * q;
      const F3 F = f0 + (one - f0) * q5;
      const float d = nh * nh * (a2 - 1) + 1, D = a2 / (pi * d * d);
      const float V = .5f / std::max(nl * std::sqrt(nv * nv * (1 - a2) + a2) + nv * std::sqrt(nl * nl * (1 - a2) + a2), 1e-7f);
      L += ((one - F) * diffuse * (1 / pi) + F * (D * V)) * F3{u.lightE[k][0], u.lightE[k][1], u.lightE[k][2]} * nl;
    }
    return {{}, L, 1};
  }
};

// ---- a look, and codes ----------------------------------------------------------------------------------------------
class Look {
 public:
  Look(U look, const char* config) : look_(look) {
    if (look == 1) return;
    const auto cfg = OCIO::Config::CreateFromFile(config);
    cpu_ = cfg->getProcessor(cfg->getViewTransform(look ? "AgX" : "AgX film")->getTransform(OCIO::VIEWTRANSFORM_DIR_FROM_REFERENCE))
               ->getOptimizedCPUProcessor(OCIO::BIT_DEPTH_F32, OCIO::BIT_DEPTH_F32, OCIO::OPTIMIZATION_LOSSLESS);
  }
  F3 operator()(F3 c) const {
    if (look_ != 1) {
      float v[3] = {c.x, c.y, c.z};
      cpu_->applyRGB(v);
      return {v[0], v[1], v[2]};
    }
    const float x = std::min({c.x, c.y, c.z}), off = x < .08f ? x - 6.25f * x * x : .04f;
    c = c - F3{off, off, off};
    const float peak = std::max({c.x, c.y, c.z}), d = 1 - .76f;
    if (peak < .76f) return c;
    const float now = 1 - d * d / (peak + d - .76f), g = 1 - 1 / (.15f * (peak - now) + 1);
    return c * (now / peak) * (1 - g) + F3{now, now, now} * g;
  }

 private:
  U look_;
  OCIO::ConstCPUProcessorRcPtr cpu_;
};
float code1(float v) {
  v = std::clamp(v, 0.f, 1.f);
  return 255 * (v <= .0031308f ? 12.92f * v : 1.055f * std::pow(v, 1 / 2.4f) - .055f);
}

// ---- the forms ------------------------------------------------------------------------------------------------------
enum Form : U {
  // what is
  kTruth,        // 256 places, each shaded
  kToday,        // four places, each triangle shaded at the pixel's middle
  // where the error of four places comes from; colours are each surface's true mean but in the first two
  kShadeOnce,    // true areas, one shade a surface at the middle of what is seen of it
  kLit4,         // four places, one shade a surface at the middle of its samples (engine.lit3d's)
  kArea4,        // four places
  kMissOwn,      // true areas, of the surfaces that one of the pixel's four samples sees
  kMissNear,     // true areas, of the surfaces that a sample of the pixel or of its eight neighbours sees
  // samples
  kArea8, kArea16, kArea2x2, kArea16m, kArea8n, kArea16n, kArea64,
  // areas from the triangles that samples name
  kClipOwn,      // the pixel's own four samples' triangles
  kClipNear,     // and its neighbours'
  kClipGrow,     // and those that hang on them across a side inside the pixel
  kClipOwnGrow,  // the own ones' alone, grown so
  kClip8Grow,    // eight samples' own, grown
  kClipRing,     // the pixel's and its neighbours', and what shares a side with one of them
  kClipIndex,    // the same, and the two before and after each in its mesh's list
  kClipIndexGrow,  // and so on from each that reaches the pixel
  kClipReach,    // from samples within half a pixel, grown as clip_grow
  kClipTile,     // all that a sample of the tile of 8 x 8 or of the pixels round it sees, and the two before and after each
  kClipTileRing, // the same, and what shares a side
  kClipTile64,   // clip_tile at 64 places
  kClipTileRing64,  // clip_tile_ring at 64 places
  kClipTile1,    // clip_tile_ring from one sample a pixel
  kClipTile2,    // from two
  kClipTileWide, // clip_tile with four before and after each
  kClipTileOnly, // clip_tile with none
  kClipTile2x,   // clip_tile of the pixels two round the tile
  kClipTile16,   // clip_tile from the samples of a tile of 16 x 16 and none round it: what a kernel in Apple's tile can see
  // clip_tile, and by the sides of what was added again and again: against cracks, where a triangle that no sample hits is
  // missing from a surface that is seen
  kSides1, kSides2, kSides3, kSides4,  // by the sides alone, so many steps
  kRing2, kRing3, kRing4,              // clip_tile_ring with one, two, three steps more
  kRing3At64,
  // ring3 at 64 places only where today's picture differs by so much among the pixel and the eight round it (OKLab x 100),
  // and four samples elsewhere
  kOver2, kOver4, kOver8, kOver16,
  // the same where the surfaces that the pixel's own four samples see differ so much, and in the eight pixels round such a
  // one; then in such pixels alone
  kOwn8, kOwn16, kOwn32, kAlone8, kAlone16, kAlone32,
  // sixteen places in the tiles of 8 x 8 with an edge, four elsewhere; where the four or a neighbour's see two surfaces
  kTiles16, kPixels16,
  // four times as fine, tone-mapped before it is averaged: how the distance was measured so far
  kMeanOfShown,
  Forms
};
const char* kNames[Forms] = {"truth", "today", "shade_once", "lit4", "area4", "miss_own", "miss_near", "area8", "area16", "area2x2", "area16m", "area8n", "area16n", "area64",
                             "clip_own", "clip_near", "clip_grow", "clip_own_grow", "clip8_grow", "clip_ring", "clip_index", "clip_index_grow", "clip_reach", "clip_tile", "clip_tile_ring", "clip_tile64", "clip_tile_ring64", "clip_tile1", "clip_tile2", "clip_tile_wide", "clip_tile_only", "clip_tile2x", "clip_tile16", "sides1", "sides2", "sides3", "sides4", "ring2", "ring3", "ring4", "ring3_64", "over2", "over4", "over8", "over16", "own8", "own16", "own32", "alone8", "alone16", "alone32", "tiles16", "pixels16", "mean_of_shown"};

struct Surface {
  U draw = kNone;         // kNone: the background
  F3 at, normal, flat;    // sums over its triangles' first spots
  U n = 0;
};

struct Picture {
  std::vector<std::array<F3, Forms>> px;  // codes
};

// Why the areas of clip_tile are wrong where they are: a pixel counts for the cause that most of its wrong places have.
struct Why {
  double error = 0, pixels = 0, big = 0;  // squared codes, pixels over 4, over 16
  double size = 0;                        // of the triangles that were missed, px, the middle one of each pixel's added up
};
enum Cause : U { UnseenThing, UnnamedTriangle, SameDepth, OnlyShade, Causes };
const char* kCauses[Causes] = {"no sample of the tile sees the thing", "a triangle of a thing that is seen", "two at one depth", "other"};
struct Counts {
  std::array<Why, Causes> why{}, why_ring{};
  double pixels = 0, edge4 = 0, edge_true = 0, surfaces = 0, tiles_edge = 0, own_tris = 0, near_tris = 0, grown_tris = 0, own_grown = 0, covered = 0, near_open = 0;
  double ring_tris = 0, index_tris = 0, index_grown = 0, tile_tris = 0, shades4 = 0, shades8 = 0, shades64 = 0;
  double crowd[9][4] = {};  // by how many triangles the tile's samples see (up to 4, 8, ...): open pixels, and squared codes of four samples, of clip_tile_ring, of ring3
  double ringed[9] = {}, ringed_pixels = 0;  // triangles of its tile, by an open pixel: seen; by sides 1 to 4; with the index's 2 to 4
  double label[4] = {0, 0, 0, 0}, labels = 0, cross[4] = {0, 0, 0, 0};  // squared codes under a label along the outline: four samples, areas with the label at four, areas with it at 64, both as averages over the four quarters
  std::vector<U> tiles;  // the triangles that a tile of 8 x 8 with an edge names
  std::array<double, 65> grown_hist{};
  void add(const Counts& o) {
    for (U i = 0; i < Causes; ++i)
      for (const auto& [to, from] : {std::pair(&why[i], &o.why[i]), std::pair(&why_ring[i], &o.why_ring[i])}) to->error += from->error, to->pixels += from->pixels, to->big += from->big, to->size += from->size;
    pixels += o.pixels, edge4 += o.edge4, edge_true += o.edge_true, surfaces += o.surfaces, tiles_edge += o.tiles_edge, own_tris += o.own_tris;
    near_tris += o.near_tris, grown_tris += o.grown_tris, own_grown += o.own_grown, covered += o.covered, near_open += o.near_open;
    for (U i = 0; i < 4; ++i) label[i] += o.label[i], cross[i] += o.cross[i];
    labels += o.labels;
    for (U i = 0; i < 9; ++i) ringed[i] += o.ringed[i];
    ringed_pixels += o.ringed_pixels;
    for (U i = 0; i < 9; ++i) for (U k = 0; k < 4; ++k) crowd[i][k] += o.crowd[i][k];
    ring_tris += o.ring_tris, index_tris += o.index_tris, index_grown += o.index_grown, tile_tris += o.tile_tris;
    shades4 += o.shades4, shades8 += o.shades8, shades64 += o.shades64;
    for (U i = 0; i < 65; ++i) grown_hist[i] += o.grown_hist[i];
  }
};

struct Pixel {  // what one thread works with
  alignas(64) float best[kPadded], now[kPadded];
  U id[kPlaces];
  std::uint16_t surface[kPlaces];
};

F3 oklab(F3 codes);
class Study {
 public:
  Study(const Solids& s, double dx, double dy, const Look& look, bool glass) : f(s, dx, dy), look_(look), glass_(glass) {
    const std::size_t n = std::size_t(s.width) * s.height;
    four.assign(4 * n, kNone);
    out.px.resize(n);
    std::vector<Pixel> work(threads());
    std::vector<Counts> each(threads());
    // First the four samples of every pixel, since a pixel asks for its neighbours'.
    over_tiles([&](int px, int py, const std::vector<U>& list, unsigned t) {
      visible(work[t], px, py, list, 4);
      std::copy_n(work[t].id, 4, four.begin() + std::ptrdiff_t(4 * at(px, py)));
    });
    two4.assign(n, 0), edge.assign(n, 0), own_range.assign(n, 0);
    // Whether a pixel's four see two surfaces, and with that which tiles have an edge.
    over_tiles([&](int px, int py, const std::vector<U>&, unsigned) { two4[at(px, py)] = two_surfaces(px, py); });
    tile_edge.assign(std::size_t((s.width + 7) / 8) * ((s.height + 7) / 8), 0);
    for (U y = 0; y < s.height; ++y) for (U x = 0; x < s.width; ++x) if (two4[at(int(x), int(y))]) tile_edge[(y / 8) * ((s.width + 7) / 8) + x / 8] = 1;
    over_tiles([&](int px, int py, const std::vector<U>& list, unsigned t) { pixel(work[t], px, py, list, each[t]); });
    for (const Counts& c : each) counts.add(c);
    for (auto v : tile_edge) counts.tiles_edge += v;
    counts.tiles_edge /= double(tile_edge.size());
    contrast();
    // A tile is worked on where it or a pixel beside it has an edge.
    for (U y = 0; y < f.s.height; y += 8)
      for (U x = 0; x < f.s.width; x += 8) {
        bool open = false;
        for (int b = std::max(int(y) - 1, 0); b <= std::min(int(y) + 8, int(f.s.height) - 1); ++b)
          for (int a = std::max(int(x) - 1, 0); a <= std::min(int(x) + 8, int(f.s.width) - 1); ++a) open |= two4[at(a, b)] != 0;
        if (open) counts.tiles.push_back(U(tile_named(int(x), int(y)).size()));
      }
    std::sort(counts.tiles.begin(), counts.tiles.end());
  }
  Picture out;
  Counts counts;
  std::vector<std::uint8_t> edge;  // the pixels with more than one surface
  std::vector<float> range;        // contrast()
  std::vector<float> own_range;    // how far apart the shown colours of the pixel's own four samples are
  bool open(U x, U y) const {  // a sample of the pixel or of the eight round it sees another surface than the rest
    for (U b = y ? y - 1 : 0; b <= std::min(y + 1, f.s.height - 1); ++b) for (U a = x ? x - 1 : 0; a <= std::min(x + 1, f.s.width - 1); ++a) if (two4[at(int(a), int(b))]) return true;
    return false;
  }

 private:
  Frame f;
  const Look& look_;
  bool glass_;
  const bool few_ = std::getenv("FEW") != nullptr;  // leaves out the clipping forms that were tried on the way
  const double scale_ = scale_of(f.s);
  std::vector<U> four;
  std::vector<std::uint8_t> two4, tile_edge;

  // How much the shown picture differs round each pixel, and the forms that ask it.
  void contrast() {
    const U W = f.s.width, H = f.s.height;
    std::vector<F3> lab(out.px.size());
    parallel(H, [&](U y, unsigned) { for (U x = 0; x < W; ++x) lab[at(int(x), int(y))] = oklab(out.px[at(int(x), int(y))][kToday]); });
    range.assign(out.px.size(), 0);
    parallel(H, [&](U y, unsigned) {
      for (U x = 0; x < W; ++x) {
        F3 lo{1e9f, 1e9f, 1e9f}, hi = lo * -1.f;
        for (U b = y ? y - 1 : 0; b <= std::min(y + 1, H - 1); ++b)
          for (U a = x ? x - 1 : 0; a <= std::min(x + 1, W - 1); ++a) {
            const F3 v = lab[at(int(a), int(b))];
            lo = {std::min(lo.x, v.x), std::min(lo.y, v.y), std::min(lo.z, v.z)}, hi = {std::max(hi.x, v.x), std::max(hi.y, v.y), std::max(hi.z, v.z)};
          }
        const F3 d = hi - lo;
        const float r = range[at(int(x), int(y))] = std::sqrt(dot(d, d));
        auto& o = out.px[at(int(x), int(y))];
        for (U k = 0; k < 4; ++k) o[kOver2 + k] = r > float(2u << k) ? o[kRing3At64] : o[kArea4];
        float most = 0;
        for (U b = y ? y - 1 : 0; b <= std::min(y + 1, H - 1); ++b) for (U a = x ? x - 1 : 0; a <= std::min(x + 1, W - 1); ++a) most = std::max(most, own_range[at(int(a), int(b))]);
        for (U k = 0; k < 3; ++k) o[kOwn8 + k] = most > float(8u << k) ? o[kRing3At64] : o[kArea4], o[kAlone8 + k] = own_range[at(int(x), int(y))] > float(8u << k) ? o[kRing3At64] : o[kArea4];
      }
    });
  }
  std::size_t at(int x, int y) const { return std::size_t(y) * f.s.width + std::size_t(x); }
  template <class F>
  void over_tiles(F&& g) {
    parallel(U(f.tiles.size()), [&](U tile, unsigned t) {
      const int x0 = int(tile) % f.across * Frame::kTile, y0 = int(tile) / f.across * Frame::kTile;
      for (int y = y0; y < std::min(y0 + Frame::kTile, int(f.s.height)); ++y)
        for (int x = x0; x < std::min(x0 + Frame::kTile, int(f.s.width)); ++x) g(x, y, f.tiles[tile], t);
    });
  }

  void visible(Pixel& w, int px, int py, const std::vector<U>& list, U places) const {
    std::fill_n(w.best, kPadded, -1.f), std::fill_n(w.id, kPlaces, kNone);
    for (const U n : list) {
      if (n >= f.glass) break;
      const Tri& t = f.tris[n];
      if (px < t.x0 || px >= t.x1 || py < t.y0 || py >= t.y1) continue;
      if (!f.cover(t, px, py, places, w.now)) continue;
      for (U i = 0; i < places; ++i)
        if (w.now[i] >= 0 && w.now[i] >= w.best[i]) w.best[i] = w.now[i], w.id[i] = n;
    }
  }

  // The surface of a triangle among those found so far: by its spot at a place it is seen at.
  U surface_of(std::vector<Surface>& all, U id, double x, double y) const {
    if (id == kNone) {
      for (U k = 0; k < all.size(); ++k) if (all[k].draw == kNone) return k;
      all.push_back({});
      return U(all.size() - 1);
    }
    const Tri& t = f.tris[id];
    const auto p = f.spot(t, x, y);
    const float near = 1.5f * pixel_size(p.world);
    for (U k = 0; k < all.size(); ++k) {
      const Surface& o = all[k];
      if (o.draw != t.draw) continue;
      if (dot(unit(o.normal), p.normal) > .9f && std::abs(dot(p.world - o.at * (1.f / float(o.n)), unit(o.flat))) < near) {
        all[k].at += p.world, all[k].normal += p.normal, all[k].flat += p.flat, ++all[k].n;
        return k;
      }
    }
    all.push_back({t.draw, p.world, p.normal, p.flat, 1});
    return U(all.size() - 1);
  }
  // The projection's scale: |d clip x / d world|, from any draw whose axes keep a length.
  static double scale_of(const Solids& s) {
    for (const auto& x : s.draws) {
      const auto& d = s.records[x.draw];
      double sum = 0;
      int k = 0;
      for (; k < 3; ++k) {
        const double len = std::sqrt(double(d.model[4 * k]) * d.model[4 * k] + double(d.model[4 * k + 1]) * d.model[4 * k + 1] + double(d.model[4 * k + 2]) * d.model[4 * k + 2]);
        if (len < 1e-9) break;
        sum += double(d.mvp[4 * k]) * d.mvp[4 * k] / (len * len);
      }
      if (k == 3) return std::sqrt(sum);
    }
    return 1;
  }
  // A pixel's side in the world there.
  float pixel_size(F3 at) const {
    const double side = 2 / (double(f.s.width) * std::max(scale_, 1e-12));
    return float(f.s.step.camPos[3] > .5f ? side * std::abs(f.depth_along(at)) : side);
  }

  bool two_surfaces(int px, int py) const {
    const U* id = &four[4 * at(px, py)];
    if (id[0] == id[1] && id[0] == id[2] && id[0] == id[3]) return false;
    std::vector<Surface> all;
    for (U s = 0; s < 4; ++s) {
      bool seen = false;
      for (U k = 0; k < s; ++k) seen |= id[k] == id[s];
      if (!seen) (void)surface_of(all, id[s], px + kAt.x[s], py + kAt.y[s]);
    }
    return all.size() > 1;
  }

  // Which triangle each of the true places sees where only `named` ones are known. The background is known where `none`.
  // A place that none of them covers shows the background where `none` (it is among what was named), else what the nearest of
  // the pixel's own samples sees.
  void seen_among(Pixel& w, int px, int py, const std::vector<U>& named, bool none, const U* own, U own_n, U* id) const {
    alignas(64) float best[kPadded];
    std::fill_n(best, kPadded, -1.f);
    const U from = kFirst[Truth], to = kFirst[Truth + 1];
    for (U i = from; i < to; ++i) id[i - from] = kNone - 1;
    for (const U n : named) {
      const Tri& t = f.tris[n];
      if (px < t.x0 || px >= t.x1 || py < t.y0 || py >= t.y1) continue;
      if (!f.cover(t, px, py, to, w.now)) continue;
      for (U i = from; i < to; ++i)
        if (w.now[i] >= 0 && w.now[i] >= best[i]) best[i] = w.now[i], id[i - from] = n;
    }
    for (U i = from; i < to; ++i) {
      if (id[i - from] != kNone - 1) continue;
      U near = 0;
      float d = 9;
      const U base = own_n == 4 ? kFirst[S4] : kFirst[S8];
      for (U s = 0; s < own_n; ++s) {
        const float e = std::hypot(kAt.x[i] - kAt.x[base + s], kAt.y[i] - kAt.y[base + s]);
        if (e < d) d = e, near = s;
      }
      id[i - from] = none ? kNone : own[near];
    }
  }
  // A tile's triangles, and `steps` times those that share a side with one of them and reach the tile. A step after the
  // first goes on only from what the last one added. index: first the two before and after each in its mesh's list.
  const std::vector<U>& tile_ringed(int px, int py, U steps, bool index) const {
    static thread_local std::array<std::vector<U>, 10> each;
    static thread_local std::array<std::size_t, 10> places{};
    static thread_local std::array<const Study*, 10> studies{};
    const std::size_t slot = 2 * steps + index, tile = std::size_t(py / 8) * f.s.width + std::size_t(px / 8) + 1;
    std::vector<U>& all = each[slot];
    if (studies[slot] == this && places[slot] == tile) return all;
    studies[slot] = this, places[slot] = tile;
    all = tile_named(px, py);
    std::erase(all, kNone);
    const int x0 = px / 8 * 8, y0 = py / 8 * 8;
    const auto add = [&](std::vector<U>& to, U q) {
      const Tri& t = f.tris[q];
      if (t.x1 <= x0 || t.x0 >= x0 + 8 || t.y1 <= y0 || t.y0 >= y0 + 8 || std::binary_search(all.begin(), all.end(), q)) return;
      to.push_back(q);
    };
    const auto join = [&](std::vector<U>& fresh) {
      std::sort(fresh.begin(), fresh.end()), fresh.erase(std::unique(fresh.begin(), fresh.end()), fresh.end());
      const std::size_t half = all.size();
      all.insert(all.end(), fresh.begin(), fresh.end()), std::inplace_merge(all.begin(), all.begin() + std::ptrdiff_t(half), all.end());
    };
    std::vector<U> from = all, fresh;
    for (U step = 0; step < steps; ++step) {
      fresh.clear();
      for (const U n : from) {
        const Tri& t = f.tris[n];
        const Mesh& m = f.s.meshes[f.s.draws[t.draw].mesh];
        for (U side = 0; side < 3; ++side) for (U s = m.ring[t.first + side]; s != t.first + side; s = m.ring[s]) add(fresh, f.first[t.draw] + s / 3);
        if (index && !step) {
          const U first = f.first[t.draw], end = first + U(m.indices.size() / 3);
          for (U q = n >= first + 2 ? n - 2 : first; q <= std::min(n + 2, end - 1); ++q) add(fresh, q);
        }
      }
      join(fresh), from = fresh;
    }
    return all;
  }
  // All that hang on them across a side that runs through the pixel, one after another.
  void grow(int px, int py, std::vector<U>& named, U most) const {
    for (std::size_t k = 0; k < named.size() && named.size() < most; ++k) {
      const Tri& t = f.tris[named[k]];
      const Mesh& m = f.s.meshes[f.s.draws[t.draw].mesh];
      for (U side = 0; side < 3; ++side) {
        // The side from corner k to k + 1 is where the third one's share is zero.
        const double* e = t.e[(side + 2) % 3];
        const double v = e[0] * px + e[1] * py + e[2];
        if (v + std::min(e[0], 0.) + std::min(e[1], 0.) > 0 || v + std::max(e[0], 0.) + std::max(e[1], 0.) < 0) continue;
        const U own = t.first + side;
        for (U s = m.ring[own]; s != own; s = m.ring[s]) {
          const U n = f.first[t.draw] + s / 3;
          const Tri& o = f.tris[n];
          if (px < o.x0 || px >= o.x1 || py < o.y0 || py >= o.y1) continue;
          if (std::find(named.begin(), named.end(), n) == named.end()) named.push_back(n);
        }
      }
    }
  }

  // Those before and after each in its mesh's list, `by` each way; with `on` again from each of them that reaches the pixel.
  void beside(int px, int py, std::vector<U>& named, U by, bool on, U most) const {
    const std::size_t first = named.size();
    for (std::size_t k = 0; k < (on ? named.size() : first) && named.size() < most; ++k) {
      const U n = named[k], d = f.tris[n].draw, from = f.first[d], end = from + U(f.s.meshes[f.s.draws[d].mesh].indices.size() / 3);
      for (U q = n >= from + by ? n - by : from; q <= std::min(n + by, end - 1); ++q) {
        const Tri& o = f.tris[q];
        if (q == n || px < o.x0 || px >= o.x1 || py < o.y0 || py >= o.y1) continue;
        if (std::find(named.begin(), named.end(), q) == named.end()) named.push_back(q);
      }
    }
  }
  // Those that share a side with one of them.
  void ring(int px, int py, std::vector<U>& named) const {
    const std::size_t first = named.size();
    for (std::size_t k = 0; k < first; ++k) {
      const Tri& t = f.tris[named[k]];
      const Mesh& m = f.s.meshes[f.s.draws[t.draw].mesh];
      for (U side = 0; side < 3; ++side)
        for (U s = m.ring[t.first + side]; s != t.first + side; s = m.ring[s]) {
          const U q = f.first[t.draw] + s / 3;
          const Tri& o = f.tris[q];
          if (px < o.x0 || px >= o.x1 || py < o.y0 || py >= o.y1) continue;
          if (std::find(named.begin(), named.end(), q) == named.end()) named.push_back(q);
        }
    }
  }

  void pixel(Pixel& w, int px, int py, const std::vector<U>& list, Counts& c) {
    auto& o = out.px[at(px, py)];
    ++c.pixels;
    visible(w, px, py, list, kPlaces);
    const auto show = [&](const Lit& v) {
      F3 b = v.o;
      if (v.a > 0) b += look_(v.l * (1 / v.a)) * v.a;
      return F3{code1(b.x), code1(b.y), code1(b.z)};
    };
    const Lit behind{{f.s.step.background[0], f.s.step.background[1], f.s.step.background[2]}, {}, 0};
    const auto light = [&](U id, double x, double y) { return id == kNone ? behind : f.shade(f.tris[id].draw, f.spot(f.tris[id], x, y)); };
    const auto add = [](Lit& to, const Lit& v, float by) { to.o += v.o * by, to.l += v.l * by, to.a += v.a * by; };

    // See-through things over every place, if asked: what is over it, and what it lets through.
    std::vector<Lit> over;
    std::vector<float> through;
    if (glass_) layers(w, px, py, list, over, through);

    bool one = !glass_ || over.empty();
    for (U i = 1; one && i < kPlaces; ++i) one = w.id[i] == w.id[0];
    c.covered += w.id[kFirst[Truth]] != kNone;
    if (one) {
      Lit t;
      if (w.id[0] == kNone) t = behind;
      else for (U i = 0; i < 16; ++i) add(t, light(w.id[0], px + kAt.x[kFirst[Truth] + i], py + kAt.y[kFirst[Truth] + i]), 1 / 16.f);
      const F3 truth = show(t), once = w.id[0] == kNone ? truth : show(light(w.id[0], px + .5, py + .5));
      c.shades4 += w.id[0] != kNone, c.shades8 += w.id[0] != kNone, c.shades64 += w.id[0] != kNone;
      o.fill(truth), o[kToday] = o[kShadeOnce] = o[kLit4] = once;
      if (w.id[0] != kNone) {
        F3 mean;
        for (U i = 0; i < 16; ++i) {
          const Lit v = light(w.id[0], px + kAt.x[kFirst[Truth] + i], py + kAt.y[kFirst[Truth] + i]);
          mean += (v.o + (v.a > 0 ? look_(v.l) : F3{})) * (1 / 16.f);
        }
        o[kMeanOfShown] = {code1(mean.x), code1(mean.y), code1(mean.z)};
      }
      return;
    }

    // The surfaces of all places, and what every form weighs them with.
    std::vector<Surface> all;
    std::vector<std::pair<U, U>> known;  // a triangle, its surface
    const auto of = [&](U id, double x, double y) {
      for (const auto& [t, k] : known) if (t == id) return k;
      const U k = surface_of(all, id, x, y);
      known.push_back({id, k});
      return k;
    };
    for (U i = 0; i < kPlaces; ++i) w.surface[i] = std::uint16_t(of(w.id[i], px + kAt.x[i], py + kAt.y[i]));
    const U four_seen = U(all.size());
    (void)four_seen;

    const U T = kFirst[Truth];
    std::vector<Lit> each(256);
    for (U i = 0; i < 256; ++i) each[i] = light(w.id[T + i], px + kAt.x[T + i], py + kAt.y[T + i]);
    if (glass_ && !over.empty()) return see_through(w, px, py, each, over, through, light, show, o);

    std::vector<Lit> mean(all.size()), middle(all.size());
    std::vector<float> area(all.size());
    struct Sum { F3 world, normal; float place = 0; U n = 0; };
    const auto once = [&](U from, U to, std::vector<Lit>& into, std::vector<float>& weight) {
      std::vector<Sum> sum(all.size());
      std::vector<U> draw(all.size(), kNone);
      for (U i = from; i < to; ++i) {
        const U k = w.surface[i];
        ++sum[k].n;
        if (w.id[i] == kNone) continue;
        const auto p = f.spot(f.tris[w.id[i]], px + kAt.x[i], py + kAt.y[i]);
        sum[k].world += p.world, sum[k].normal += p.normal, sum[k].place += p.place, draw[k] = f.tris[w.id[i]].draw;
      }
      for (U k = 0; k < all.size(); ++k) {
        weight[k] = float(sum[k].n) / float(to - from);
        if (!sum[k].n) continue;
        const float by = 1.f / float(sum[k].n);
        into[k] = draw[k] == kNone ? behind : f.shade(draw[k], {sum[k].world * by, unit(sum[k].normal), {}, sum[k].place * by});
      }
    };
    once(T, T + 256, middle, area);
    for (U i = 0; i < 256; ++i) add(mean[w.surface[T + i]], each[i], 1);
    for (U k = 0; k < all.size(); ++k) {
      const float n = area[k] * 256;
      if (n > 0) mean[k] = {mean[k].o * (1 / n), mean[k].l * (1 / n), mean[k].a / n};
      else for (U i = 0; i < T; ++i) if (w.surface[i] == k) { mean[k] = light(w.id[i], px + kAt.x[i], py + kAt.y[i]); break; }  // seen by a sample alone
    }
    const auto mixed = [&](const std::vector<float>& weight, const std::vector<Lit>& colour) {
      Lit v;
      float sum = 0;
      for (U k = 0; k < weight.size(); ++k) sum += weight[k];
      for (U k = 0; k < weight.size(); ++k) if (weight[k] > 0) add(v, colour[k], weight[k] / sum);
      return show(v);
    };
    const auto share = [&](U from, U to) {
      std::vector<float> v(all.size());
      for (U i = from; i < to; ++i) v[w.surface[i]] += 1.f / float(to - from);
      return v;
    };
    const auto w4 = share(0, 4), w8 = share(kFirst[S8], kFirst[S16]), w16 = share(kFirst[S16], kFirst[S2x2]);
    o[kArea16m] = mixed(share(kFirst[S16m], kFirst[S8n]), mean), o[kArea8n] = mixed(share(kFirst[S8n], kFirst[S16n]), mean), o[kArea16n] = mixed(share(kFirst[S16n], T), mean);
    o[kTruth] = mixed(area, mean), o[kShadeOnce] = mixed(area, middle);
    o[kArea4] = mixed(w4, mean), o[kArea8] = mixed(w8, mean), o[kArea16] = mixed(w16, mean);
    o[kArea2x2] = mixed(share(kFirst[S2x2], kFirst[S16m]), mean), o[kArea64] = mixed(share(T, T + 64), mean);
    {
      Lit today;
      F3 lab[4];
      for (U s = 0; s < 4; ++s) {
        const Lit one = light(w.id[s], px + .5, py + .5);
        add(today, one, .25f);
        if (two4[at(px, py)]) lab[s] = oklab(show(one));
      }
      if (two4[at(px, py)]) for (U s = 1; s < 4; ++s) for (U q = 0; q < s; ++q) { const F3 d = lab[s] - lab[q]; own_range[at(px, py)] = std::max(own_range[at(px, py)], std::sqrt(dot(d, d))); }
      o[kToday] = show(today);
      std::vector<Lit> colour(all.size());
      std::vector<float> weight(all.size());
      once(0, 4, colour, weight);
      o[kLit4] = mixed(weight, colour);
      // Tone-mapped in sixteen parts of the pixel, as a frame drawn four times as large is.
      std::array<Lit, 16> part{};
      for (U i = 0; i < 256; ++i) add(part[U(kAt.x[T + i] * 4) + 4 * U(kAt.y[T + i] * 4)], each[i], 1 / 16.f);
      F3 sum;
      for (const Lit& v : part) sum += (v.o + (v.a > 0 ? look_(v.l * (1 / v.a)) * v.a : F3{})) * (1 / 16.f);
      o[kMeanOfShown] = {code1(sum.x), code1(sum.y), code1(sum.z)};
    }
    // What the neighbours' samples see: triangles, and by them surfaces.
    std::vector<U> own, near;
    bool open = two4[at(px, py)] != 0;
    for (int y = std::max(py - 1, 0); y <= std::min(py + 1, int(f.s.height) - 1); ++y)
      for (int x = std::max(px - 1, 0); x <= std::min(px + 1, int(f.s.width) - 1); ++x) {
        open |= two4[at(x, y)] != 0;
        for (U s = 0; s < 4; ++s) {
          const U id = four[4 * at(x, y) + s];
          if (x == px && y == py && std::find(own.begin(), own.end(), id) == own.end()) own.push_back(id);
          if (std::find(near.begin(), near.end(), id) == near.end()) near.push_back(id);
        }
      }
    {
      std::vector<float> miss = area;
      std::vector<bool> has(all.size());
      for (U s = 0; s < 4; ++s) has[w.surface[s]] = true;
      float left = 0;
      for (U k = 0; k < all.size(); ++k) if (!has[k]) miss[k] = 0; else left += miss[k];
      o[kMissOwn] = left > 0 ? mixed(miss, mean) : o[kArea4];
      miss = area, left = 0;
      const std::size_t before = all.size();
      for (const U id : near) {
        U k = kNone;
        for (const auto& [t, q] : known) if (t == id) k = q;
        if (k == kNone && id != kNone) {
          // Another triangle of a surface that is here: the same draw, a normal and a plane that agree, a little further off.
          const Tri& t = f.tris[id];
          const F3 mid = seen_spot(id, px, py);
          const auto p = f.spot(t, mid.x, mid.y);
          for (U q = 0; q < before; ++q)
            if (all[q].draw == t.draw && dot(unit(all[q].normal), p.normal) > .8f &&
                std::abs(dot(p.world - all[q].at * (1.f / float(all[q].n)), unit(all[q].flat))) < 4 * pixel_size(p.world)) has[q] = true;
        } else if (k != kNone) has[k] = true;
        else for (U q = 0; q < before; ++q) if (all[q].draw == kNone) has[q] = true;
      }
      for (U k = 0; k < all.size(); ++k) if (!has[k]) miss[k] = 0; else left += miss[k];
      o[kMissNear] = left > 0 ? mixed(miss, mean) : o[kArea4];
    }
    U seen = 0;
    for (const float a : area) seen += a > 0;
    for (U k = 0; k < all.size(); ++k) c.shades4 += k < w4.size() && w4[k] > 0;
    {
      const auto w64 = share(T, T + 64);
      for (const float v : w64) c.shades64 += v > 0;
      for (const float v : w8) c.shades8 += v > 0;
    }
    c.edge4 += two4[at(px, py)], c.edge_true += seen > 1, c.near_open += open, edge[at(px, py)] = seen > 1;

    // Areas from named triangles.
    U shown[256];
    const auto blame = [&](F3 codes, std::array<Why, Causes>& to) {
      const F3 d = codes - o[kTruth];
      const float e = std::max({std::abs(d.x), std::abs(d.y), std::abs(d.z)});
      if (e < .05f) return;
      const std::vector<U>& named = tile_named(px, py);
      std::array<U, Causes> places{};
      std::vector<float> sizes;
      for (U i = 0; i < 256; ++i) {
        const U t = w.id[T + i], c = shown[i];
        if (t == c || w.surface[T + i] == of(c, px + kAt.x[T + i], py + kAt.y[T + i])) continue;
        if (t == kNone) { ++places[OnlyShade]; continue; }
        const Tri& a = f.tris[t];
        const auto deep = [&](const Tri& q) { return q.z[0] * (px + kAt.x[T + i]) + q.z[1] * (py + kAt.y[T + i]) + q.z[2]; };
        if (c != kNone && std::abs(deep(a) - deep(f.tris[c])) < 1e-7 * std::abs(deep(a))) { ++places[SameDepth]; continue; }
        bool seen = false;
        for (const U n : named) seen |= n != kNone && f.tris[n].draw == a.draw;
        ++places[seen ? UnnamedTriangle : UnseenThing];
        // Its area in the picture: half of what its three sides' worths add up to, by how they are scaled.
        const double q = a.e[0][0] * a.e[1][1] - a.e[0][1] * a.e[1][0], sum = std::abs((a.e[0][0] + a.e[1][0] + a.e[2][0]) * px + (a.e[0][1] + a.e[1][1] + a.e[2][1]) * py + a.e[0][2] + a.e[1][2] + a.e[2][2]);
        sizes.push_back(float(q != 0 ? .5 * sum * sum / std::abs(q) : 0));
      }
      const U cause = U(std::max_element(places.begin(), places.end()) - places.begin());
      Why& y = to[places[cause] ? cause : U(OnlyShade)];
      y.error += dot(d, d), y.pixels += e > 4, y.big += e > 16;
      if (!sizes.empty() && e > 4) std::nth_element(sizes.begin(), sizes.begin() + std::ptrdiff_t(sizes.size() / 2), sizes.end()), y.size += sizes[sizes.size() / 2];
    };
    enum How { AsNamed, Grown, Ring, Index, IndexGrown, RingIndex, IndexWide, Sky };
    const auto clipped = [&](std::vector<U> named, int how, const U* mine, U n, double* tris, U places = 256) {
      const bool open_sky = std::erase(named, kNone) != 0 && how;
      if (how == Grown) grow(px, py, named, 512);
      if (how == Ring || how == RingIndex) ring(px, py, named);
      if (how == Index || how == IndexGrown || how == RingIndex) beside(px, py, named, 2, how == IndexGrown, 512);
      if (how == IndexWide) beside(px, py, named, 4, false, 512);
      if (tris) *tris += double(named.size());
      U id[256];
      seen_among(w, px, py, named, open_sky, mine, n, id);
      std::copy_n(id, 256, shown);
      std::vector<float> v(all.size());
      for (U i = 0; i < places; ++i) {
        const U k = of(id[i], px + kAt.x[T + i], py + kAt.y[T + i]);
        if (k >= v.size()) v.resize(k + 1);
        if (k >= mean.size()) mean.resize(k + 1);
        if (k >= area.size()) area.resize(k + 1);
        if (mean[k].a == 0 && dot(mean[k].o, mean[k].o) == 0) mean[k] = light(id[i], px + kAt.x[T + i], py + kAt.y[T + i]);  // shown by this form alone
        v[k] += 1 / float(places);
      }
      return mixed(v, mean);
    };
    // Only where something says that an edge is near; elsewhere the four agree and are taken.
    const U* mine = &four[4 * at(px, py)];
    if (few_) o[kClipOwn] = o[kClipOwnGrow] = o[kArea4];
    else if (own.size() > 1) o[kClipOwn] = clipped(own, AsNamed, mine, 4, &c.own_tris), o[kClipOwnGrow] = clipped(own, Grown, mine, 4, &c.own_grown);
    else o[kClipOwn] = o[kClipOwnGrow] = o[kArea4];
    if (near.size() > 1) {
      double now = 0;
      if (!few_) {
      o[kClipNear] = clipped(near, AsNamed, mine, 4, &c.near_tris), o[kClipGrow] = clipped(near, Grown, mine, 4, &now);
      c.grown_tris += now, ++c.grown_hist[std::min<U>(U(now), 64)];
      o[kClipRing] = clipped(near, Ring, mine, 4, &c.ring_tris), o[kClipIndex] = clipped(near, Index, mine, 4, &c.index_tris);
      o[kClipIndexGrow] = clipped(near, IndexGrown, mine, 4, &c.index_grown);
      std::vector<U> reach;
      for (int y = std::max(py - 1, 0); y <= std::min(py + 1, int(f.s.height) - 1); ++y)
        for (int x = std::max(px - 1, 0); x <= std::min(px + 1, int(f.s.width) - 1); ++x)
          for (U s = 0; s < 4; ++s) {
            const float ax = float(x - px) + kAt.x[s], ay = float(y - py) + kAt.y[s];
            const U id = four[4 * at(x, y) + s];
            if (ax > -.5f && ax < 1.5f && ay > -.5f && ay < 1.5f && std::find(reach.begin(), reach.end(), id) == reach.end()) reach.push_back(id);
          }
      o[kClipReach] = clipped(reach, Grown, mine, 4, nullptr);
      }
      const std::vector<U>& tile = tile_named(px, py);
      std::vector<U> here;
      for (const U id : tile)
        if (id == kNone || (px >= f.tris[id].x0 && px < f.tris[id].x1 && py >= f.tris[id].y0 && py < f.tris[id].y1)) here.push_back(id);
      // The tile's list is grown as a whole: what hangs on any of them, if it reaches the pixel.
      o[kClipTile] = clipped(tile, Index, mine, 4, nullptr), blame(o[kClipTile], c.why);
      o[kClipTileRing] = clipped(tile, RingIndex, mine, 4, nullptr), blame(o[kClipTileRing], c.why_ring);
      o[kClipTile64] = clipped(tile, Index, mine, 4, nullptr, 64), o[kClipTileRing64] = clipped(tile, RingIndex, mine, 4, nullptr, 64);
      c.tile_tris += double(here.size());
      const bool sky = std::find(tile.begin(), tile.end(), kNone) != tile.end();
      const auto ringed = [&](U steps, bool index, U places = 256) {
        std::vector<U> named = tile_ringed(px, py, steps, index);
        c.ringed[std::min<U>(steps + (index ? 4 : 0), 8)] += double(places == 256 ? named.size() : 0);
        if (sky) named.push_back(kNone);
        return clipped(std::move(named), Sky, mine, 4, nullptr, places);
      };
      o[kSides1] = ringed(1, false), o[kSides2] = ringed(2, false), o[kSides3] = ringed(3, false), o[kSides4] = ringed(4, false);
      o[kRing2] = ringed(2, true), o[kRing3] = ringed(3, true), o[kRing4] = ringed(4, true), o[kRing3At64] = ringed(3, true, 64);
      c.ringed[0] += double(tile.size()), ++c.ringed_pixels;
      {
        double* by = c.crowd[std::min(8, std::max(0, int(std::bit_width(tile.size() - 1)) - 2))];
        const auto off = [&](U form) { const F3 d = o[form] - o[kTruth]; return double(dot(d, d)); };
        ++by[0], by[1] += off(kArea4), by[2] += off(kClipTileRing), by[3] += off(kRing3);
      }
      o[kClipTile16] = clipped(tile_named(px, py, 4, 0, 16), Index, mine, 4, nullptr);
      if (!few_) {
      const std::vector<U> one = tile_named(px, py, 1, 1), two = tile_named(px, py, 2, 1), wide = tile_named(px, py, 4, 2);
      o[kClipTile1] = clipped(one, RingIndex, mine, 4, nullptr), o[kClipTile2] = clipped(two, RingIndex, mine, 4, nullptr);
      o[kClipTileWide] = clipped(tile, IndexWide, mine, 4, nullptr), o[kClipTileOnly] = clipped(tile, Sky, mine, 4, nullptr);
      o[kClipTile2x] = clipped(wide, Index, mine, 4, nullptr);
      }
    } else o[kSides1] = o[kSides2] = o[kSides3] = o[kSides4] = o[kRing2] = o[kRing3] = o[kRing4] = o[kRing3At64] = o[kClipTile1] = o[kClipTile2] = o[kClipTileWide] = o[kClipTileOnly] = o[kClipTile2x] = o[kClipTile16] = o[kClipNear] = o[kClipGrow] = o[kClipRing] = o[kClipIndex] = o[kClipIndexGrow] = o[kClipReach] = o[kClipTile] = o[kClipTileRing] = o[kClipTile64] = o[kClipTileRing64] = o[kArea4];
    {
      std::vector<U> eight;
      U ids[8];
      for (U s = 0; s < 8; ++s) {
        ids[s] = w.id[kFirst[S8] + s];
        if (std::find(eight.begin(), eight.end(), ids[s]) == eight.end()) eight.push_back(ids[s]);
      }
      o[kClip8Grow] = eight.size() > 1 && !few_ ? clipped(eight, Grown, ids, 8, nullptr) : o[kArea8];
    }
    if (static const char* asked = std::getenv("PIXEL"); asked) {
      int ax = 0, ay = 0;
      std::sscanf(asked, "%d,%d", &ax, &ay);
      if (ax == px && ay == py) {
        for (U k = 0; k < area.size(); ++k) {
          std::fprintf(stderr, "surface %u draw %u area %.3f four %.2f mean o %.3f %.3f %.3f l %.4f %.4f %.4f normal %.2f %.2f %.2f\n", k, k < all.size() ? all[k].draw : 0, area[k], k < w4.size() ? w4[k] : 0.f, mean[k].o.x, mean[k].o.y,
                       mean[k].o.z, mean[k].l.x, mean[k].l.y, mean[k].l.z, unit(all[k].normal).x, unit(all[k].normal).y, unit(all[k].normal).z);
        }
        for (const auto& [t, k] : known) if (t != kNone) {
          U n = 0;
          for (U i = 0; i < 256; ++i) n += w.id[T + i] == t;
          const auto p = f.spot(f.tris[t], px + .5, py + .5);
          std::fprintf(stderr, "  triangle %u of draw %u, surface %u, %u places, named by the tile %d, front %d, depth %.4f, z %.3g, normal %.2f %.2f %.2f, flat %.2f %.2f %.2f\n", t - f.first[f.tris[t].draw], f.tris[t].draw, k, n,
                       int(std::find(tile_named(px, py).begin(), tile_named(px, py).end(), t) != tile_named(px, py).end()), f.tris[t].front, f.depth_along(p.world), f.tris[t].z[0] * px + f.tris[t].z[1] * py + f.tris[t].z[2], p.normal.x, p.normal.y,
                       p.normal.z, p.flat.x, p.flat.y, p.flat.z);
        }
      }
    }
    // An opaque white label whose edge runs along this pixel's outline: it covers the surface that has most of the pixel, and
    // the rest shows. As root I4 has it, with what is known of the label at the four samples, or at every place.
    if (seen > 1 && near.size() > 1) {
      const U under = U(std::max_element(area.begin(), area.end()) - area.begin());
      const float a = under < area.size() ? area[under] : 0;
      const auto laid = [&](const std::vector<float>& weight) {
        const F3 b = mixed(weight, mean);
        return F3{255 * a + (1 - a) * b.x, 255 * a + (1 - a) * b.y, 255 * a + (1 - a) * b.z};
      };
      std::vector<float> rest = area;
      rest[under] = 0;
      const F3 right = laid(rest);
      float q[4], sum = 0;
      for (U s = 0; s < 4; ++s) sum += q[s] = w.surface[s] == under ? 0.f : 1.f;
      for (float& v : q) v = sum > 0 ? v / sum : .25f;
      std::vector<float> four_way(mean.size()), cells(mean.size()), whole(mean.size());
      for (U s = 0; s < 4; ++s) four_way[w.surface[s]] += q[s];
      (void)clipped(tile_named(px, py), Index, mine, 4, nullptr, 64);
      float in[4] = {0, 0, 0, 0}, open_places = 0;
      for (U i = 0; i < 64; ++i) in[kAt.nearest4[T + i]] += 1;
      cells.resize(mean.size()), whole.resize(mean.size());
      for (U i = 0; i < 64; ++i) {
        const U k = of(shown[i], px + kAt.x[T + i], py + kAt.y[T + i]), s = kAt.nearest4[T + i];
        cells[k] += q[s] / in[s];
        if (w.surface[T + i] != under) whole[k] += 1, open_places += 1;
      }
      std::vector<float> quarters(mean.size());
      float open_in[4] = {0, 0, 0, 0};
      for (U i = 0; i < 64; ++i) if (w.surface[T + i] != under) open_in[kAt.nearest4[T + i]] += 1;
      for (U i = 0; i < 64; ++i) {
        const U k = of(shown[i], px + kAt.x[T + i], py + kAt.y[T + i]), s = kAt.nearest4[T + i];
        quarters[k] += open_places > 0 ? open_in[s] / in[s] / in[s] / (open_in[0] / in[0] + open_in[1] / in[1] + open_in[2] / in[2] + open_in[3] / in[3]) : 1 / 64.f;
      }
      if (open_places == 0) whole = cells;
      // Each surface's area goes to the samples that see it first, as much as a quarter holds, and what is left to where there
      // is room: the four parts still add up to the areas, and the label's four samples still meet what lies under them.
      std::vector<std::array<float, 4>> part(mean.size(), {0, 0, 0, 0});
      {
        std::vector<float> has(mean.size());
        for (U i = 0; i < 64; ++i) has[of(shown[i], px + kAt.x[T + i], py + kAt.y[T + i])] += 1 / 64.f;
        float room[4] = {.25f, .25f, .25f, .25f};
        for (U k = 0; k < mean.size(); ++k) {
          U n = 0;
          for (U s = 0; s < 4; ++s) n += w.surface[s] == k;
          if (!n) continue;
          const float each = std::min(.25f, has[k] / float(n));
          for (U s = 0; s < 4; ++s) if (w.surface[s] == k) part[k][s] += each, room[s] -= each;
          has[k] -= each * float(n);
        }
        const float all = room[0] + room[1] + room[2] + room[3];
        if (all > 0) for (U k = 0; k < mean.size(); ++k) for (U s = 0; s < 4; ++s) part[k][s] += std::max(has[k], 0.f) * room[s] / all;
      }
      const auto over = [&](const float (&share)[4]) {
        std::vector<float> weight(mean.size());
        for (U k = 0; k < mean.size(); ++k) for (U s = 0; s < 4; ++s) weight[k] += 4 * part[k][s] * share[s];
        return weight;
      };
      const F3 d[4] = {laid(four_way) - right, laid(over(q)) - right, laid(whole) - right, laid(quarters) - right};
      for (U i = 0; i < 4; ++i) c.label[i] += double(dot(d[i], d[i]));
      // The same of a label whose edge crosses the pixel anywhere.
      {
        U h = U(px) * 73856093u ^ U(py) * 19349663u;
        h ^= h >> 13, h *= 0x5bd1e995u, h ^= h >> 15;
        const float turn = float(h & 1023) / 1024 * 6.2831853f, off = (float(h >> 10 & 1023) / 1024 - .5f) * .9f, cx = std::cos(turn), sy = std::sin(turn);
        const auto under_label = [&](U place) { return cx * (kAt.x[place] - .5f) + sy * (kAt.y[place] - .5f) + off > 0; };
        std::vector<float> truth(mean.size()), today(mean.size()), exact(mean.size());
        float covered = 0, seen4 = 0, open64 = 0, share[4];
        for (U i = 0; i < 256; ++i) if (under_label(T + i)) covered += 1 / 256.f; else truth[w.surface[T + i]] += 1;
        for (U s = 0; s < 4; ++s) seen4 += share[s] = under_label(s) ? 0.f : 1.f;
        for (float& v : share) v = seen4 > 0 ? v / seen4 : .25f;
        for (U s = 0; s < 4; ++s) today[w.surface[s]] += share[s];
        for (U i = 0; i < 64; ++i) if (!under_label(T + i)) exact[of(shown[i], px + kAt.x[T + i], py + kAt.y[T + i])] += 1, open64 += 1;
        if (open64 == 0) exact = over(share);
        const auto laid2 = [&](const std::vector<float>& weight) { const F3 b = mixed(weight, mean); return F3{255 * covered + (1 - covered) * b.x, 255 * covered + (1 - covered) * b.y, 255 * covered + (1 - covered) * b.z}; };
        if (covered < 1) {
          const F3 r = laid2(truth), e[4] = {laid2(today) - r, laid2(over(share)) - r, laid2(exact) - r, laid2(over({.25f, .25f, .25f, .25f})) - r};
          for (U i = 0; i < 4; ++i) c.cross[i] += double(dot(e[i], e[i]));
        }
      }
      c.labels += 1;
    }
    const bool tile = tile_edge[std::size_t(py / 8) * ((f.s.width + 7) / 8) + std::size_t(px / 8)] != 0;
    o[kTiles16] = tile ? o[kArea16] : o[kArea4];
    o[kPixels16] = open ? o[kArea16] : o[kArea4];
  }

  // What the samples of the pixel's tile of 8 x 8 and of the pixels round it see.
  const std::vector<U>& tile_named(int px, int py, U samples = 4, int border = 1, int side = 8) const {
    static thread_local std::array<std::vector<U>, 16> each;
    static thread_local std::array<std::size_t, 16> places{};
    static thread_local std::array<const Study*, 16> studies{};
    const U slot = samples - 1 + 4 * U(border);
    std::vector<U>& named = each[slot];
    const Study*& of = studies[slot];
    std::size_t& which = places[slot];
    const std::size_t tile = std::size_t(py / side) * f.s.width + std::size_t(px / side) + 1;
    if (of == this && which == tile) return named;
    of = this, which = tile;
    named.clear();
    for (int y = std::max(py / side * side - border, 0); y <= std::min(py / side * side + side - 1 + border, int(f.s.height) - 1); ++y)
      for (int x = std::max(px / side * side - border, 0); x <= std::min(px / side * side + side - 1 + border, int(f.s.width) - 1); ++x)
        for (U s = 0; s < samples; ++s) named.push_back(four[4 * at(x, y) + (samples == 2 ? 3 * s : s)]);
    std::sort(named.begin(), named.end());
    named.erase(std::unique(named.begin(), named.end()), named.end());
    return named;
  }

  // A place near the pixel where a neighbour's sample sees the triangle.
  F3 seen_spot(U id, int px, int py) const {
    for (int y = std::max(py - 1, 0); y <= std::min(py + 1, int(f.s.height) - 1); ++y)
      for (int x = std::max(px - 1, 0); x <= std::min(px + 1, int(f.s.width) - 1); ++x)
        for (U s = 0; s < 4; ++s) if (four[4 * at(x, y) + s] == id) return {float(x) + kAt.x[s], float(y) + kAt.y[s], 0};
    return {float(px) + .5f, float(py) + .5f, 0};
  }

  void layers(Pixel& w, int px, int py, const std::vector<U>& list, std::vector<Lit>& over, std::vector<float>& through) const {
    struct Part { float z; U order; Lit c; float a; };
    static thread_local std::vector<std::vector<Part>> parts(kPlaces);
    bool any = false;
    for (auto from = std::lower_bound(list.begin(), list.end(), f.glass); from != list.end(); ++from) {
      const Tri& t = f.tris[*from];
      if (px < t.x0 || px >= t.x1 || py < t.y0 || py >= t.y1 || !f.cover(t, px, py, kPlaces, w.now)) continue;
      const Record& r = f.s.records[f.s.draws[t.draw].draw];
      // Coloured once, at the middle of what it covers, for every form alike: only its edges are judged here.
      float x = 0, y = 0, n = 0;
      for (U i = 0; i < kPlaces; ++i) if (w.now[i] >= 0) x += kAt.x[i], y += kAt.y[i], ++n;
      const Lit c = f.shade(t.draw, f.spot(t, px + x / n, py + y / n));
      if (!any) for (auto& p : parts) p.clear();
      any = true;
      for (U i = 0; i < kPlaces; ++i) if (w.now[i] >= 0 && w.now[i] >= w.best[i]) parts[i].push_back({w.now[i], *from, c, r.base[3]});
    }
    if (!any) return;
    over.assign(kPlaces, {}), through.assign(kPlaces, 1);
    for (U i = 0; i < kPlaces; ++i) {
      std::sort(parts[i].begin(), parts[i].end(), [](const Part& a, const Part& b) { return a.z != b.z ? a.z > b.z : a.order > b.order; });
      for (const Part& p : parts[i]) {
        over[i].o += p.c.o * (p.a * through[i]), over[i].l += p.c.l * (p.a * through[i]), over[i].a += p.c.a * p.a * through[i];
        through[i] *= 1 - p.a;
      }
    }
  }
  // Under see-through things only four, eight and sixteen places are compared, each place with its own true shade.
  template <class L, class S>
  void see_through(Pixel& w, int px, int py, const std::vector<Lit>& each, const std::vector<Lit>& over, const std::vector<float>& through, L&& light, S&& show, std::array<F3, Forms>& o) {
    const auto sum = [&](U from, U to, bool centre) {
      Lit v;
      const float by = 1.f / float(to - from);
      for (U i = from; i < to; ++i) {
        const Lit under = i >= kFirst[Truth] && !centre ? each[i - kFirst[Truth]] : centre ? light(w.id[i], px + .5, py + .5) : light(w.id[i], px + kAt.x[i], py + kAt.y[i]);
        v.o += (over[i].o + under.o * through[i]) * by, v.l += (over[i].l + under.l * through[i]) * by, v.a += (over[i].a + under.a * through[i]) * by;
      }
      return show(v);
    };
    o.fill(sum(kFirst[Truth], kPlaces, false));
    o[kToday] = sum(0, 4, true), o[kLit4] = o[kArea4] = sum(0, 4, false);
    o[kArea8] = sum(kFirst[S8], kFirst[S16], false), o[kArea16] = sum(kFirst[S16], kFirst[S2x2], false), o[kArea2x2] = sum(kFirst[S2x2], kFirst[S16m], false);
    o[kArea16m] = sum(kFirst[S16m], kFirst[S8n], false), o[kArea8n] = sum(kFirst[S8n], kFirst[S16n], false), o[kArea16n] = sum(kFirst[S16n], kFirst[Truth], false);
    o[kArea64] = sum(kFirst[Truth], kFirst[Truth] + 64, false);
  }
};

struct Error {
  double sum = 0, worst = 0, over4 = 0, over16 = 0, n = 0;
  U at = 0;
  void take(F3 d, U where) {
    sum += double(dot(d, d));
    const double m = std::max({std::abs(d.x), std::abs(d.y), std::abs(d.z)});
    if (m > worst) worst = m, at = where;
    over4 += m > 4, over16 += m > 16, ++n;
  }
  std::string text(U width) const {
    char t[200];
    std::snprintf(t, sizeof t, "[%.4f,%.1f,%.3f,%.4f,%u,%u]", std::sqrt(sum / (3 * n)), worst, 100 * over4 / n, 100 * over16 / n, at % width, at / width);
    return t;
  }
};
// How visible it is: distances in OKLab times 100, where 2 is just visible (the design's floor: a frame's worst hundredth of
// pixels under 2). Here also at the pixels that an edge runs through alone, since a frame with few edges hides them.
F3 oklab(F3 codes) {
  const auto line = [](float v) { v = std::clamp(v / 255, 0.f, 1.f); return v <= .04045f ? v / 12.92f : std::pow((v + .055f) / 1.055f, 2.4f); };
  const float r = line(codes.x), g = line(codes.y), b = line(codes.z);
  const float l = std::cbrt(.4122214708f * r + .5363325363f * g + .0514459929f * b), m = std::cbrt(.2119034982f * r + .6806995451f * g + .1073969566f * b),
              s = std::cbrt(.0883024619f * r + .2817188376f * g + .6299787005f * b);
  return F3{.2104542553f * l + .7936177850f * m - .0040720468f * s, 1.9779984951f * l - 2.4285922050f * m + .4505937099f * s, .0259040371f * l + .7827717662f * m - .8086757660f * s} * 100;
}
struct Visible {
  static constexpr U kSteps = 2000;  // of 1/40, up to 50
  std::array<double, kSteps + 1> all{}, edge{};
  void take(F3 d, bool at_edge) {
    const U k = std::min(U(std::sqrt(dot(d, d)) * 40), kSteps);
    ++all[k];
    if (at_edge) ++edge[k];
  }
  void operator+=(const Visible& o) { for (U k = 0; k <= kSteps; ++k) all[k] += o.all[k], edge[k] += o.edge[k]; }
  static std::array<double, 2> read(const std::array<double, kSteps + 1>& h) {  // the worst hundredth begins here; % over 2
    double n = 0, over = 0, sum = 0;
    for (U k = 0; k <= kSteps; ++k) n += h[k], over += k >= 80 ? h[k] : 0;
    U k = kSteps;
    for (; k > 0 && (sum += h[k]) < .01 * n; --k) {}
    return {double(k) / 40, n > 0 ? 100 * over / n : 0};
  }
  std::string text() const {
    const auto a = read(all), e = read(edge);
    char t[100];
    std::snprintf(t, sizeof t, "[%.3f,%.3f,%.3f,%.3f]", a[0], a[1], e[0], e[1]);
    return t;
  }
};
// Of `count` pictures against the first; with `before`, of their changes since then.
template <class Get>
std::vector<Visible> look_at(U width, U height, U count, const std::vector<std::uint8_t>& edge, Get&& get, bool changes) {
  std::vector<std::vector<Visible>> part(std::max(1u, std::thread::hardware_concurrency()), std::vector<Visible>(count));
  parallel(height, [&](U y, unsigned t) {
    for (std::size_t i = std::size_t(y) * width; i < std::size_t(y + 1) * width; ++i) {
      const F3 right = changes ? oklab(get(i, 0, false)) - oklab(get(i, 0, true)) : oklab(get(i, 0, false));
      for (U k = 1; k < count; ++k) part[t][k].take((changes ? oklab(get(i, k, false)) - oklab(get(i, k, true)) : oklab(get(i, k, false))) - right, edge[i] != 0);
    }
  });
  for (std::size_t t = 1; t < part.size(); ++t) for (U k = 0; k < count; ++k) part[0][k] += part[t][k];
  return std::move(part[0]);
}
}  // namespace

int main(int argc, char** argv) try {
  if (argc < 4) throw std::invalid_argument("usage: pld-edges OUT AGX.OCIO [--pan X Y N] [--glass] [--raw form,...] [--crop x,y,w,h] FILE...");
  const std::string out = argv[1];
  double pan[2] = {0, 0};
  U panned = 0, crop[4] = {0, 0, 0, 0};
  bool glass = false;
  std::vector<U> raw;
  std::vector<std::string> files, also;
  for (int i = 3; i < argc; ++i) {
    const std::string a = argv[i];
    if (a == "--pan") pan[0] = std::stod(argv[i + 1]), pan[1] = std::stod(argv[i + 2]), panned = U(std::stoul(argv[i + 3])), i += 3;
    else if (a == "--glass") glass = true;
    else if (a == "--raw") {
      std::stringstream names(argv[++i]);
      for (std::string n; std::getline(names, n, ',');) for (U k = 0; k < Forms; ++k) if (n == kNames[k]) raw.push_back(k);
    } else if (a == "--also") {
      std::stringstream names(argv[++i]);
      for (std::string n; std::getline(names, n, ',');) also.push_back(n);
    } else if (a == "--crop") std::sscanf(argv[++i], "%u,%u,%u,%u", crop, crop + 1, crop + 2, crop + 3);
    else files.push_back(a);
  }
  std::ofstream json(out + ".json", std::ios::app);
  std::unique_ptr<Solids> scene;
  std::unique_ptr<Look> look;
  Picture before;
  std::array<Error, Forms> moving{}, changing{};
  std::vector<Visible> flicker(Forms);
  const U frames = panned ? panned : U(files.size());
  U width = 0;
  for (U n = 0; n < frames; ++n) {
    const auto t0 = std::chrono::steady_clock::now();
    if (!n || !panned) {
      scene = std::make_unique<Solids>(files.at(n));
      parallel(U(scene->meshes.size()), [&](U m, unsigned) { scene->meshes[m].find_rings(); });
      if (!look) look = std::make_unique<Look>(scene->look, argv[2]);
    }
    width = scene->width;
    Study study(*scene, pan[0] * n, pan[1] * n, *look, glass);
    std::array<Error, Forms> e{}, shown{};
    const auto& px = study.out.px;
    for (U i = 0; i < px.size(); ++i)
      for (U k = 0; k < Forms; ++k) {
        e[k].take(px[i][k] - px[i][kTruth], i), shown[k].take(px[i][k] - px[i][kMeanOfShown], i);
        if (n) moving[k].take((px[i][k] - before.px[i][k]) - (px[i][kTruth] - before.px[i][kTruth]), i), changing[k].take(px[i][k] - before.px[i][k], i);
      }
    const auto visible = look_at(scene->width, scene->height, Forms, study.edge, [&](std::size_t i, U k, bool) { return px[i][k]; }, false);
    if (n) {
      const auto now = look_at(scene->width, scene->height, Forms, study.edge, [&](std::size_t i, U k, bool old) { return old ? before.px[i][k] : px[i][k]; }, true);
      for (U k = 0; k < Forms; ++k) flicker[k] += now[k];
    }
    for (const U k : raw) {
      std::ofstream file(out + "." + kNames[k] + "." + std::to_string(n) + ".rgb", std::ios::binary);
      const U w = crop[2] ? crop[2] : scene->width, h = crop[3] ? crop[3] : scene->height;
      std::vector<std::uint8_t> bytes(std::size_t(w) * h * 3);
      for (U y = 0; y < h; ++y)
        for (U x = 0; x < w; ++x) {
          const F3 v = px[std::size_t(y + crop[1]) * scene->width + x + crop[0]][k];
          std::uint8_t* to = &bytes[(std::size_t(y) * w + x) * 3];
          to[0] = std::uint8_t(v.x + .5f), to[1] = std::uint8_t(v.y + .5f), to[2] = std::uint8_t(v.z + .5f);
        }
      file.write(reinterpret_cast<const char*>(bytes.data()), std::streamsize(bytes.size()));
    }
    const Counts& c = study.counts;
    std::size_t solid = 0, clear = 0;
    for (const auto& d : scene->draws) (d.translucent ? clear : solid) += scene->meshes[d.mesh].indices.size() / 3;
    std::ostringstream row;
    const auto tenth = [&](double at) { return c.tiles.empty() ? 0u : c.tiles[std::min(c.tiles.size() - 1, std::size_t(at * double(c.tiles.size())))]; };
    double all_named = 0;
    for (const U t : c.tiles) all_named += t;
    row << "{\"file\":\"" << files[panned ? 0 : n] << "\",\"n\":" << n << ",\"glass\":" << glass << ",\"triangles\":" << solid << ",\"glass_triangles\":" << clear << ",\"cards\":" << scene->cards
        << ",\"covered\":" << c.covered / c.pixels << ",\"edge4\":" << c.edge4 / c.pixels << ",\"edge_true\":" << c.edge_true / c.pixels << ",\"near_open\":" << c.near_open / c.pixels
        << ",\"tiles_edge\":" << c.tiles_edge << ",\"own_tris\":" << c.own_tris / c.pixels << ",\"near_tris\":" << c.near_tris / c.pixels << ",\"grown_tris\":" << c.grown_tris / c.pixels
        << ",\"own_grown\":" << c.own_grown / c.pixels << ",\"ring_tris\":" << c.ring_tris / c.pixels << ",\"index_tris\":" << c.index_tris / c.pixels
        << ",\"index_grown\":" << c.index_grown / c.pixels << ",\"tile_tris\":" << c.tile_tris / c.pixels << ",\"label\":[" << std::sqrt(c.label[0] / (3 * std::max(1., c.labels))) << "," << std::sqrt(c.label[1] / (3 * std::max(1., c.labels))) << "," << std::sqrt(c.label[2] / (3 * std::max(1., c.labels))) << "," << std::sqrt(c.label[3] / (3 * std::max(1., c.labels))) << "],\"cross\":[" << std::sqrt(c.cross[0] / (3 * std::max(1., c.labels))) << "," << std::sqrt(c.cross[1] / (3 * std::max(1., c.labels))) << "," << std::sqrt(c.cross[2] / (3 * std::max(1., c.labels))) << "," << std::sqrt(c.cross[3] / (3 * std::max(1., c.labels))) << "]"
        << ",\"shades\":[" << c.shades4 / c.pixels << "," << c.shades8 / c.pixels << "," << c.shades64 / c.pixels << "]"
        << ",\"open_tiles\":" << c.tiles.size() << ",\"tile_named\":[" << tenth(.5) << "," << tenth(.9) << "," << tenth(.99) << "," << tenth(1) << "],\"tile_named_all\":" << all_named << ",\"grown_hist\":[";
    for (U i = 0; i < 65; ++i) row << (i ? "," : "") << c.grown_hist[i] / c.pixels;
    row << "],\"ringed\":[";
    for (U i = 0; i < 9; ++i) row << (i ? "," : "") << c.ringed[i] / std::max(1., c.ringed_pixels);
    double kept[5] = {};
    for (U y = 0; y < scene->height; ++y) for (U x = 0; x < scene->width; ++x) if (study.open(x, y)) { ++kept[0]; for (U k = 0; k < 4; ++k) kept[k + 1] += study.range[std::size_t(y) * scene->width + x] > float(2u << k); }
    double own[6] = {};
    for (U y = 0; y < scene->height; ++y) for (U x = 0; x < scene->width; ++x) for (U k = 0; k < 3; ++k) {
      const float c = float(8u << k);
      own[3 + k] += study.own_range[std::size_t(y) * scene->width + x] > c;
      bool any = false;
      for (U b = y ? y - 1 : 0; b <= std::min(y + 1, scene->height - 1); ++b) for (U a = x ? x - 1 : 0; a <= std::min(x + 1, scene->width - 1); ++a) any |= study.own_range[std::size_t(b) * scene->width + a] > c;
      own[k] += any;
    }
    row << "],\"own\":[" << own[0];
    for (U k = 1; k < 6; ++k) row << "," << own[k];
    row << "],\"kept\":[" << kept[0];
    for (U k = 1; k < 5; ++k) row << "," << kept[k];
    if (std::getenv("MASKS")) for (U k = 0; k < 4; ++k) {  // for the bench: a bit for each pixel by tiles of 8 x 8, where the contrast is large enough
      const U tx = (scene->width + 7) / 8, ty = (scene->height + 7) / 8;
      std::vector<U> bits(std::size_t(tx) * ty * 2);
      for (U y = 0; y < scene->height; ++y) for (U x = 0; x < scene->width; ++x) if (study.range[std::size_t(y) * scene->width + x] > float(2u << k)) bits[(std::size_t(y / 8) * tx + x / 8) * 2 + (y & 7) / 4] |= 1u << ((y & 3) * 8 + (x & 7));
      std::ofstream(files[panned ? 0 : n] + ".mask" + std::to_string(2u << k), std::ios::binary).write(reinterpret_cast<const char*>(bits.data()), std::streamsize(bits.size() * 4));
    }
    row << "],\"crowd\":[";
    for (U i = 0; i < 9; ++i) row << (i ? ",[" : "[") << c.crowd[i][0] << "," << std::sqrt(c.crowd[i][1] / (3 * c.pixels)) << "," << std::sqrt(c.crowd[i][2] / (3 * c.pixels)) << "," << std::sqrt(c.crowd[i][3] / (3 * c.pixels)) << "]";
    row << "],\"why\":{";
    for (U r = 0; r < 2; ++r)
      for (U i = 0; i < Causes; ++i) {
        const Why& y = (r ? c.why_ring : c.why)[i];
        row << (r + i ? "," : "") << "\"" << (r ? "ring: " : "") << kCauses[i] << "\":[" << std::sqrt(y.error / (3 * c.pixels)) << "," << y.pixels << "," << y.big << "," << y.size / std::max(1., y.pixels) << "]";
      }
    row << "},\"error\":{";
    for (U k = 1; k < Forms; ++k) row << (k > 1 ? "," : "") << '"' << kNames[k] << "\":" << e[k].text(width);
    std::string also_seen;
    for (const std::string& name : also) {
      std::ifstream in(name, std::ios::binary);
      std::vector<float> v(px.size() * 8);
      if (!in.read(reinterpret_cast<char*>(v.data()), std::streamsize(v.size() * 4))) throw std::runtime_error("short file: " + name);
      std::array<Error, 3> far{};
      std::vector<F3> codes(px.size());
      parallel(scene->height, [&](U y, unsigned) {
        for (std::size_t i = std::size_t(y) * scene->width; i < std::size_t(y + 1) * scene->width; ++i) {
          const float* a = &v[8 * i];
          F3 b{a[0], a[1], a[2]};
          if (a[3] > 0) b += (*look)(F3{a[4], a[5], a[6]} * (1 / a[3])) * a[3];
          codes[i] = {code1(b.x), code1(b.y), code1(b.z)};
        }
      });
      if (!raw.empty()) {
        std::vector<std::uint8_t> bytes(codes.size() * 3);
        for (std::size_t i = 0; i < codes.size(); ++i) bytes[3 * i] = std::uint8_t(codes[i].x + .5f), bytes[3 * i + 1] = std::uint8_t(codes[i].y + .5f), bytes[3 * i + 2] = std::uint8_t(codes[i].z + .5f);
        std::ofstream(name + ".rgb", std::ios::binary).write(reinterpret_cast<const char*>(bytes.data()), std::streamsize(bytes.size()));
      }
      also_seen += ",\"" + name + "\":" + look_at(scene->width, scene->height, 2, study.edge, [&](std::size_t i, U k, bool) { return k ? codes[i] : px[i][kTruth]; }, false)[1].text();
      for (U i = 0; i < px.size(); ++i) far[0].take(codes[i] - px[i][kTruth], i), far[1].take(codes[i] - px[i][kShadeOnce], i), far[2].take(codes[i] - px[i][kLit4], i);
      row << ",\"" << name << "\":" << far[0].text(width) << ",\"" << name << " to shade_once\":" << far[1].text(width) << ",\"" << name << " to lit4\":" << far[2].text(width);
    }
    row << "},\"visible\":{";
    for (U k = 1; k < Forms; ++k) row << (k > 1 ? "," : "") << '"' << kNames[k] << "\":" << visible[k].text();
    row << also_seen << "},\"to_mean_of_shown\":{\"today\":" << shown[kToday].text(width) << ",\"truth\":" << shown[kTruth].text(width) << ",\"area16\":" << shown[kArea16].text(width) << "}}";
    json << row.str() << std::endl;
    std::fprintf(stderr, "%s %u: %.1f s\n", files[panned ? 0 : n].c_str(), n, std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count());
    before = std::move(study.out);
  }
  if (frames > 1) {
    json << "{\"file\":\"" << files[0] << "\",\"frames\":" << frames << ",\"pan\":[" << pan[0] << "," << pan[1] << "],\"motion\":{";
    for (U k = 0; k < Forms; ++k) json << (k ? "," : "") << '"' << kNames[k] << "\":" << (k ? moving[k] : changing[k]).text(width);
    json << "},\"flicker\":{";
    for (U k = 1; k < Forms; ++k) json << (k > 1 ? "," : "") << '"' << kNames[k] << "\":" << flicker[k].text();
    json << "}}" << std::endl;
  }
  return 0;
} catch (const std::exception& e) {
  std::cerr << "pld-edges: " << e.what() << '\n';
  return 1;
}
