// Tier 1's shared path (tier1.h): CPU preparation of a frame's draws, the passes of one step through
// the RHI, and the pools that grow when a frame asks for more than they hold.
#include "palladion/render/tier1/tier1.h"

#include <flatbuffers/flatbuffers.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstring>
#include <map>
#include <stdexcept>
#include <string>

#include "internal.h"
#include "slug.h"
#include "palladion/eval/expr_graph.h"
#include "palladion/ir/light.h"
#include "palladion/ir/light_colour.h"
#include "palladion/rhi/shader.h"
#include "palladion/scene/stop_colours.h"
#include "palladion/shaders/pld_tier1_shaders.h"

namespace palladion::render::tier1 {

namespace S = palladion::schema;
using namespace palladion::rhi;

// abuf_px_cs needs 32-wide subgroups (its resolve, tier1_resolve.slang). That is not expressed as a
// variant capability: every Phase 1 device (Apple GPUs, the L4) has them, and Tier1Pass refuses a
// device without them when it is made.
void registerTier1Variants(VariantRegistry& r) {
  r.add({std::string(kTransparencyPass), std::string(kAbufPxCs), kBackendVulkan | kBackendMetal});
  r.add({std::string(kTransparencyPass), std::string(kTile), kBackendMetal, kCapTileMemory});
  r.prefer(kTransparencyPass, S::Backend::Vulkan, {kAbufPxCs});
  r.prefer(kTransparencyPass, S::Backend::Metal, {kTile, kAbufPxCs});
}

namespace {

std::string join_messages(const ir::Diagnostics& d) {
  std::string m;
  for (const ir::Diagnostic& x : d.items()) {
    if (!m.empty()) m += "; ";
    m += std::string(x.code->code) + ": " + x.message;
  }
  return m;
}


// ---- matrices (double, column-major: m[c * 4 + r]) ------------------------------------------

struct M4 {
  std::array<double, 16> m{};
  double& at(int r, int c) { return m[size_t(c * 4 + r)]; }
  double at(int r, int c) const { return m[size_t(c * 4 + r)]; }
};

M4 of(const S::Mat4f& f) {
  M4 a;
  for (int i = 0; i < 16; ++i) a.m[size_t(i)] = double(f.m()->Get(i));
  return a;
}

M4 mul(const M4& a, const M4& b) {
  M4 c;
  for (int r = 0; r < 4; ++r)
    for (int k = 0; k < 4; ++k) {
      double s = 0;
      for (int j = 0; j < 4; ++j) s += a.at(r, j) * b.at(j, k);
      c.at(r, k) = s;
    }
  return c;
}

// The inverse by cofactors; a singular matrix gives its adjugate (scale lost, direction kept).
M4 inverse(const M4& a) {
  const auto& m = a.m;
  M4 r;
  auto& inv = r.m;
  inv[0] = m[5] * m[10] * m[15] - m[5] * m[11] * m[14] - m[9] * m[6] * m[15] + m[9] * m[7] * m[14] + m[13] * m[6] * m[11] - m[13] * m[7] * m[10];
  inv[4] = -m[4] * m[10] * m[15] + m[4] * m[11] * m[14] + m[8] * m[6] * m[15] - m[8] * m[7] * m[14] - m[12] * m[6] * m[11] + m[12] * m[7] * m[10];
  inv[8] = m[4] * m[9] * m[15] - m[4] * m[11] * m[13] - m[8] * m[5] * m[15] + m[8] * m[7] * m[13] + m[12] * m[5] * m[11] - m[12] * m[7] * m[9];
  inv[12] = -m[4] * m[9] * m[14] + m[4] * m[10] * m[13] + m[8] * m[5] * m[14] - m[8] * m[6] * m[13] - m[12] * m[5] * m[10] + m[12] * m[6] * m[9];
  inv[1] = -m[1] * m[10] * m[15] + m[1] * m[11] * m[14] + m[9] * m[2] * m[15] - m[9] * m[3] * m[14] - m[13] * m[2] * m[11] + m[13] * m[3] * m[10];
  inv[5] = m[0] * m[10] * m[15] - m[0] * m[11] * m[14] - m[8] * m[2] * m[15] + m[8] * m[3] * m[14] + m[12] * m[2] * m[11] - m[12] * m[3] * m[10];
  inv[9] = -m[0] * m[9] * m[15] + m[0] * m[11] * m[13] + m[8] * m[1] * m[15] - m[8] * m[3] * m[13] - m[12] * m[1] * m[11] + m[12] * m[3] * m[9];
  inv[13] = m[0] * m[9] * m[14] - m[0] * m[10] * m[13] - m[8] * m[1] * m[14] + m[8] * m[2] * m[13] + m[12] * m[1] * m[10] - m[12] * m[2] * m[9];
  inv[2] = m[1] * m[6] * m[15] - m[1] * m[7] * m[14] - m[5] * m[2] * m[15] + m[5] * m[3] * m[14] + m[13] * m[2] * m[7] - m[13] * m[3] * m[6];
  inv[6] = -m[0] * m[6] * m[15] + m[0] * m[7] * m[14] + m[4] * m[2] * m[15] - m[4] * m[3] * m[14] - m[12] * m[2] * m[7] + m[12] * m[3] * m[6];
  inv[10] = m[0] * m[5] * m[15] - m[0] * m[7] * m[13] - m[4] * m[1] * m[15] + m[4] * m[3] * m[13] + m[12] * m[1] * m[7] - m[12] * m[3] * m[5];
  inv[14] = -m[0] * m[5] * m[14] + m[0] * m[6] * m[13] + m[4] * m[1] * m[14] - m[4] * m[2] * m[13] - m[12] * m[1] * m[6] + m[12] * m[2] * m[5];
  inv[3] = -m[1] * m[6] * m[11] + m[1] * m[7] * m[10] + m[5] * m[2] * m[11] - m[5] * m[3] * m[10] - m[9] * m[2] * m[7] + m[9] * m[3] * m[6];
  inv[7] = m[0] * m[6] * m[11] - m[0] * m[7] * m[10] - m[4] * m[2] * m[11] + m[4] * m[3] * m[10] + m[8] * m[2] * m[7] - m[8] * m[3] * m[6];
  inv[11] = -m[0] * m[5] * m[11] + m[0] * m[7] * m[9] + m[4] * m[1] * m[11] - m[4] * m[3] * m[9] - m[8] * m[1] * m[7] + m[8] * m[3] * m[5];
  inv[15] = m[0] * m[5] * m[10] - m[0] * m[6] * m[9] - m[4] * m[1] * m[10] + m[4] * m[2] * m[9] + m[8] * m[1] * m[6] - m[8] * m[2] * m[5];
  const double det = m[0] * inv[0] + m[1] * inv[4] + m[2] * inv[8] + m[3] * inv[12];
  if (det != 0)
    for (double& v : inv) v /= det;
  return r;
}

double det3(const M4& a) {
  return a.at(0, 0) * (a.at(1, 1) * a.at(2, 2) - a.at(1, 2) * a.at(2, 1)) - a.at(0, 1) * (a.at(1, 0) * a.at(2, 2) - a.at(1, 2) * a.at(2, 0)) +
         a.at(0, 2) * (a.at(1, 0) * a.at(2, 1) - a.at(1, 1) * a.at(2, 0));
}

// Clip from camera with reversed Z (rhi.h: clip z in [0, 1]; here 1 at near, 0 at far).
M4 projection(const S::CameraStep& c, double aspect) {
  M4 p;
  const double n = c.near(), f = c.far();
  if (c.projection() == S::Projection::Perspective) {
    const double t = 1.0 / std::tan(double(c.vertical_fov()) / 2.0);
    p.at(0, 0) = t / aspect;
    p.at(1, 1) = t;
    p.at(2, 2) = n / (f - n);
    p.at(2, 3) = n * f / (f - n);
    p.at(3, 2) = -1;
    if (c.shift()) p.at(0, 2) = -2 * c.shift()->x() / aspect, p.at(1, 2) = -2. * c.shift()->y();  // of w, the distance ahead
  } else {
    const double h = c.ortho_height();
    p.at(0, 0) = 2.0 / (h * aspect);
    p.at(1, 1) = 2.0 / h;
    p.at(2, 2) = 1.0 / (f - n);
    p.at(2, 3) = f / (f - n);
    p.at(3, 3) = 1;
    if (c.shift()) p.at(0, 3) = 2 * c.shift()->x() / aspect, p.at(1, 3) = 2. * c.shift()->y();
  }
  return p;
}

constexpr uint64_t kStoreBytesPerPixel = 64;

void put(float* dst, const M4& a) {
  for (int i = 0; i < 16; ++i) dst[i] = float(a.m[size_t(i)]);
}

// The path of a Draw2D as verbs and float64 points, and the hash its Slug data is cached by: a
// PathData resource's own hash, or for an inline path the hash of its content.
struct PathRef {
  std::span<const uint8_t> verbs;
  std::vector<double> points;
  ir::Hash hash;
};
PathRef path_of(const S::Draw2D& d, const ResourceFn& resources, const std::string& where) {
  PathRef r;
  if (const S::PathGeometry* g = d.geometry_as_PathGeometry()) {
    std::memcpy(r.hash.bytes.data(), g->path()->bytes()->data(), 32);
    const std::span<const uint8_t> bytes = resources ? resources(r.hash) : std::span<const uint8_t>();
    if (bytes.empty()) detail::refuse(ir::code("TIER1_RESOURCE_INVALID"), where + ": its path is not among the frame's resources");
    flatbuffers::Verifier v(bytes.data(), bytes.size());
    if (!v.VerifyBuffer<S::PathData>(nullptr)) detail::refuse(ir::code("TIER1_RESOURCE_INVALID"), where + ": its path is not a PathData");
    const S::PathData* pd = flatbuffers::GetRoot<S::PathData>(bytes.data());
    if (pd->verbs()) r.verbs = {pd->verbs()->data(), pd->verbs()->size()};
    if (pd->points()) r.points.assign(pd->points()->begin(), pd->points()->end());
    return r;
  }
  const S::InlinePath* ip = d.geometry_as_InlinePath();
  if (!ip) detail::refuse(ir::code("TIER1_CARD_UNSUPPORTED"), where + ": a draw without geometry");
  if (ip->verbs()) r.verbs = {ip->verbs()->data(), ip->verbs()->size()};
  if (ip->points())
    for (const S::Vec2f* q : *ip->points()) {
      r.points.push_back(double(q->x()));
      r.points.push_back(double(q->y()));
    }
  std::vector<uint8_t> key(r.verbs.begin(), r.verbs.end());
  key.insert(key.end(), reinterpret_cast<const uint8_t*>(r.points.data()),
             reinterpret_cast<const uint8_t*>(r.points.data() + r.points.size()));
  key.insert(key.end(), {'i', 'n', 'l', 'i', 'n', 'e'});
  r.hash = ir::blake3(key);
  return r;
}

uint64_t round_up(uint64_t v, uint64_t a) { return (v + a - 1) / a * a; }

uint64_t pow2_at_least(uint64_t v) { return std::bit_ceil(std::max<uint64_t>(v, 1)); }

}  // namespace

namespace detail {

void refuse(const ir::DiagnosticCode& code, std::string message) {
  ir::Diagnostics d;
  d.add(code, std::move(message));
  throw Refused(std::move(d));
}

uint16_t half_bits(float f) {
  const uint32_t x = std::bit_cast<uint32_t>(std::min(std::fabs(f), 65504.0f)) | (std::bit_cast<uint32_t>(f) & 0x80000000u);
  const uint32_t sign = (x >> 16) & 0x8000u;
  const int e = int((x >> 23) & 0xFFu) - 112;
  uint32_t m = x & 0x7FFFFFu, h;
  if (e <= 0) {
    if (e < -10) {
      h = sign;
    } else {
      m |= 0x800000u;
      const uint32_t shift = uint32_t(14 - e);
      h = m >> shift;
      const uint32_t rem = m & ((1u << shift) - 1u), halfway = 1u << (shift - 1u);
      if (rem > halfway || (rem == halfway && (h & 1u))) h++;
      h |= sign;
    }
  } else {
    h = (uint32_t(e) << 10) | (m >> 13);
    const uint32_t rem = m & 0x1FFFu;
    if (rem > 0x1000u || (rem == 0x1000u && (h & 1u))) h++;
    h |= sign;
  }
  return uint16_t(h);
}

float round_half(float f) {
  const uint32_t h = half_bits(f);
  const uint32_t s = uint32_t(h & 0x8000u) << 16, he = (h >> 10) & 0x1Fu, hm = h & 0x3FFu;
  if (he == 0) {
    const float v = float(hm) * 5.9604644775390625e-8f;
    return s ? -v : v;
  }
  return std::bit_cast<float>(s | ((he + 112u) << 23) | (hm << 13));
}

double srgb_decode(double e) {
  if (e < 0) return -srgb_decode(-e);
  return e <= 0.04045 ? e / 12.92 : std::pow((e + 0.055) / 1.055, 2.4);
}

void draw_list(RenderPass& pass, const Prepared& p, uint32_t step, std::span<const uint32_t> list, RenderPipeline* const pipelines[3],
               std::span<BindGroup* const> groups) {
  RenderPipeline* bound = nullptr;
  for (uint32_t i : list) {
    RenderPipeline* pipe = pipelines[int(p.cull_of(step, i))];
    if (pipe != bound) {
      pass.setPipeline(pipe);
      for (uint32_t g = 0; g < groups.size(); ++g) pass.setBindGroup(g, groups[g]);
      bound = pipe;
    }
    const DrawGeometry& g = p.geom(step, i);
    pass.setVertexBuffer(0, g.vertices, g.vertex_offset);
    pass.setIndexBuffer(g.indices, IndexType::Uint32, g.index_offset);
    pass.drawIndexed(g.index_count, 1, 0, 0, i);
  }
}

namespace {
// x truncated (toward zero) to `bits` significant bits, in double; 0 stays 0.
double trunc_bits(double x, int bits) {
  if (x == 0) return 0;
  int e = 0;
  const double m = std::frexp(x, &e);
  return std::ldexp(std::trunc(std::ldexp(m, bits)), e - bits);
}
// Double-double (hi + lo, about 106 bits): the plane is made from the float matrix to well past
// float's precision, so a card nearly edge-on, whose normal's z is the difference of near-equal
// products, keeps its slopes and depth (in double alone, they lost about an ulp of the depth).
struct DD {
  double hi = 0, lo = 0;
};
DD two_sum(double a, double b) {
  const double s = a + b, bv = s - a;
  return {s, (a - (s - bv)) + (b - bv)};
}
DD dd(double a) { return {a, 0}; }
DD operator+(DD a, DD b) {
  DD s = two_sum(a.hi, b.hi);
  s.lo += a.lo + b.lo;
  return two_sum(s.hi, s.lo);
}
DD operator-(DD a) { return {-a.hi, -a.lo}; }
DD operator-(DD a, DD b) { return a + -b; }
DD operator*(DD a, DD b) {
  const double p = a.hi * b.hi, e = std::fma(a.hi, b.hi, -p) + (a.hi * b.lo + a.lo * b.hi);
  return two_sum(p, e);
}
DD operator/(DD a, DD b) {
  const double q1 = a.hi / b.hi;
  const DD r = a - b * dd(q1);
  const double q2 = r.hi / b.hi;
  const DD r2 = r - b * dd(q2);
  return two_sum(q1, q2) + dd(r2.hi / b.hi);
}
}  // namespace

namespace {
// A function affine in the pixel's offset from the anchor (X0, Y0), a dX + b dY + z0, in the layout
// card_depth_plane's comment gives ([0..3] a's pieces, [4..7] b's, [8], [9] z0 as hi + lo, [10] the
// anchor's bits), which tier1_depth.slang's sums evaluate with exact products.
CardPlane plane_pieces(DD a, DD b, DD z0, std::uint32_t x0, std::uint32_t y0, int k) {
  const double tiny = std::ldexp(1.0, -100);  // card_depth_plane says why
  CardPlane q{};
  for (int axis = 0; axis < 2; ++axis) {
    DD r = axis == 0 ? a : b;
    for (int j = 0; j < 4; ++j) {
      double piece = trunc_bits(r.hi, k);
      if (std::abs(piece) < tiny) piece = 0;
      q[size_t(axis * 4 + j)] = float(piece);  // exact: k bits, in float's range
      r = r - dd(piece);
    }
  }
  const float hi = float(z0.hi);
  q[8] = hi;
  q[9] = float((z0 - dd(hi)).hi);
  q[10] = std::bit_cast<float>(x0 | (y0 << 16));
  return q;
}
}  // namespace

std::array<std::uint32_t, 2> card_anchor(const float mvp[16], std::uint32_t width, std::uint32_t height) {
  // The card's origin (column 3) projected, clamped to the frame; the frame's centre when the origin is
  // not in front of the camera.
  const double W = width, H = height, cx = mvp[12], cy = mvp[13], cw = mvp[15];
  if (!(cw > 0)) return {width / 2, height / 2};
  const double X = (cx / cw * 0.5 + 0.5) * W, Y = (0.5 - cy / cw * 0.5) * H;
  return {uint32_t(std::clamp(std::floor(X), 0.0, W - 1)), uint32_t(std::clamp(std::floor(Y), 0.0, H - 1))};
}

CardPlane card_depth_plane(const float mvp[16], std::uint32_t width, std::uint32_t height) {
  // A point of the card is clip = c0 x + c1 y + c3; the clip-space normal n of the span of c0, c1, c3
  // (n . v = det[c0 c1 c3 v]) holds n . (ndc, 1) = 0 for every point, so z_ndc is affine in x_ndc,
  // y_ndc: z = -(n0 xn + n1 yn + n3) / n2, xn = 2 X / W - 1, yn = 1 - 2 Y / H at framebuffer X, Y.
  // Each minor's products of three floats are exact in double-double (two of them exact in double).
  double c[3][4];
  for (int i = 0; i < 4; ++i) {
    c[0][i] = mvp[i];
    c[1][i] = mvp[4 + i];
    c[2][i] = mvp[12 + i];
  }
  DD n[4];
  for (int i = 0; i < 4; ++i) {
    int r[3], k = 0;
    for (int j = 0; j < 4; ++j)
      if (j != i) r[k++] = j;
    auto p3 = [](double a, double b, double d) { return dd(a * b) * dd(d); };
    const DD det = (p3(c[0][r[0]], c[1][r[1]], c[2][r[2]]) - p3(c[0][r[0]], c[1][r[2]], c[2][r[1]])) -
                   (p3(c[1][r[0]], c[0][r[1]], c[2][r[2]]) - p3(c[1][r[0]], c[0][r[2]], c[2][r[1]])) +
                   (p3(c[2][r[0]], c[0][r[1]], c[1][r[2]]) - p3(c[2][r[0]], c[0][r[2]], c[1][r[1]]));
    n[i] = i % 2 == 0 ? -det : det;  // (-1)^(i + 3) times the minor without row i
  }
  const double W = width, H = height;
  const auto [x0, y0] = card_anchor(mvp, width, height);
  const int k = int(card_piece_bits(width, height));
  // Two bounds that keep every product and sum of the shader's arithmetic finite and normal, not
  // tuning: a slope above 2^64 per pixel puts depths in [0, 1] only within 2^-64 of a pixel of the
  // card's line on screen, so at any sample the card covers the depth saturates to 0 or 1 with the
  // bound as without it; a piece below 2^-100 changes a depth by under 2^-86 across the largest
  // frame, below half an ulp of any depth above 2^-62, and a product of it could be subnormal, which
  // devices may flush differently.
  const double big = std::ldexp(1.0, 64), tiny = std::ldexp(1.0, -100);
  auto clamp_dd = [&](DD v) { return std::abs(v.hi) > big ? dd(std::copysign(big, v.hi)) : v; };
  DD a, b, z0;
  if (n[2].hi != 0) {
    a = clamp_dd(-(dd(2) * n[0]) / (dd(W) * n[2]));
    b = clamp_dd((dd(2) * n[1]) / (dd(H) * n[2]));
    // Over the common denominator W H, so that terms cancelling at the anchor cancel before any
    // division rounds: xn = (2 X0 + 1 - W) / W, yn = (H - 2 Y0 - 1) / H, integers over integers.
    const double xi = 2.0 * x0 + 1 - W, yi = H - 2.0 * y0 - 1;
    z0 = -(n[0] * dd(xi * H) + n[1] * dd(yi * W) + n[3] * dd(W * H)) / (n[2] * dd(W * H));
  } else if (c[2][3] != 0) {
    z0 = dd(c[2][2]) / dd(c[2][3]);  // edge-on: the origin's depth, the same at every pixel
  }
  z0 = clamp_dd(z0);
  CardPlane q = plane_pieces(a, b, z0, x0, y0, k);
  for (int axis = 0; axis < 2; ++axis) {
    const double sample = trunc_bits((axis == 0 ? a : b).hi, 22);  // contiguous 22 bits: by an odd eighth, an exact product
    q[size_t(12 + axis)] = std::abs(sample) < tiny ? 0.0f : float(sample);
  }
  return q;
}

float card_centre_depth(const CardPlane& q, int px, int py) {
  const std::uint32_t xy = std::bit_cast<std::uint32_t>(q[10]);
  const float dx = float(px - int(xy & 0xFFFFu)), dy = float(py - int(xy >> 16));
  float s = q[8], e = q[9];
  auto add = [&](float t) {  // TwoSum: s + t and its rounding error, the error into e
    const float n = s + t, bv = n - s, err = (s - (n - bv)) + (t - bv);
    s = n;
    e = e + err;
  };
  for (int j = 0; j < 4; ++j) {
    const float tx = q[size_t(j)] * dx, ty = q[size_t(4 + j)] * dy;
    add(tx);
    add(ty);
  }
  return s + e;
}

CardGlyphMap card_glyph_map(const float mvp[16], const float xf[6], std::uint32_t width, std::uint32_t height) {
  double d[16];
  for (int i = 0; i < 16; ++i) d[i] = mvp[i];
  return card_glyph_map(d, xf, width, height, card_anchor(mvp, width, height));
}

CardGlyphMap card_glyph_map(const double mvp[16], const float xf[6], std::uint32_t width, std::uint32_t height,
                            std::array<std::uint32_t, 2> anchor) {
  // A point (x, y) of the plane is clip = c0 x + c1 y + c3, and pixel (X, Y) = S (clip x, clip y,
  // clip w) / clip w with S = [[W/2, 0, W/2], [0, -H/2, H/2], [0, 0, 1]]: (X, Y, 1) ~ F (x, y, 1),
  // F = S N, N's rows clip x, y and w over the columns 0, 1 and 3; the plane's point of path point P is
  // G (P, 1), G = [[a, c, e], [b, d, f], [0, 0, 1]]. The map is (F G)'s adjugate, times the sign of its
  // determinant (its inverse up to a positive factor: w is 1 / clip w times |det F G|), taken to offsets
  // from the anchor's centre, (X, Y) = (X0 + 1/2 + dX, Y0 + 1/2 + dY), and scaled by a power of two so
  // that its largest entry is about 1: all in double (internal.h says why from the double matrix).
  const double W = width, Hh = height;
  double N[3][3];
  for (int r = 0; r < 3; ++r) {
    const int row = r < 2 ? r : 3;
    N[r][0] = mvp[row];
    N[r][1] = mvp[4 + row];
    N[r][2] = mvp[12 + row];
  }
  const double G[3][3] = {{xf[0], xf[2], xf[4]}, {xf[1], xf[3], xf[5]}, {0, 0, 1}};
  double F[3][3], FG[3][3];
  for (int j = 0; j < 3; ++j) {
    F[0][j] = 0.5 * W * N[0][j] + 0.5 * W * N[2][j];
    F[1][j] = -0.5 * Hh * N[1][j] + 0.5 * Hh * N[2][j];
    F[2][j] = N[2][j];
  }
  for (int r = 0; r < 3; ++r)
    for (int c = 0; c < 3; ++c) FG[r][c] = F[r][0] * G[0][c] + F[r][1] * G[1][c] + F[r][2] * G[2][c];
  double A[3][3];
  for (int r = 0; r < 3; ++r)
    for (int c = 0; c < 3; ++c) {
      // adj(FG)[r][c] is the cofactor of FG at (c, r)
      const int r0 = (c + 1) % 3, r1 = (c + 2) % 3, c0 = (r + 1) % 3, c1 = (r + 2) % 3;
      A[r][c] = FG[r0][c0] * FG[r1][c1] - FG[r0][c1] * FG[r1][c0];
    }
  const double det = FG[0][0] * A[0][0] + FG[0][1] * A[1][0] + FG[0][2] * A[2][0];
  CardGlyphMap m{};
  if (!(det != 0) || !std::isfinite(det)) return m;
  const auto [x0, y0] = anchor;
  for (auto& row : A) row[2] += row[0] * (x0 + 0.5) + row[1] * (y0 + 0.5);
  double most = 0;
  for (const auto& row : A)
    for (double v : row) most = std::max(most, std::abs(v));
  if (!(most > 0) || !std::isfinite(most)) return m;
  int e = 0;
  std::frexp(most, &e);
  const double k = std::ldexp(det > 0 ? 1.0 : -1.0, -e);  // exact
  const int bits = int(card_piece_bits(width, height));
  for (int r = 0; r < 3; ++r) m[size_t(r)] = plane_pieces(dd(A[r][0] * k), dd(A[r][1] * k), dd(A[r][2] * k), x0, y0, bits);
  return m;
}

CardGlyphRows card_glyph_rows(const CardGlyphMap& m, int px, int py) {
  // tier1_card_map.slang's cardRow, in its order.
  const std::uint32_t xy = std::bit_cast<std::uint32_t>(m[0][10]);
  const float dx = float(px - int(xy & 0xFFFFu)), dy = float(py - int(xy >> 16));
  CardGlyphRows v{};
  for (int r = 0; r < 3; ++r) {
    const CardPlane& q = m[size_t(r)];
    float s = q[8], e = q[9];
    auto add = [&](float t) {
      const float n = s + t, bv = n - s, err = (s - (n - bv)) + (t - bv);
      s = n;
      e = e + err;
    };
    for (int j = 0; j < 4; ++j) {
      add(q[size_t(j)] * dx);
      add(q[size_t(4 + j)] * dy);
    }
    const float n = s + e;
    v[size_t(r)] = {n, e - (n - s)};
  }
  return v;
}

CardGlyphPoint card_glyph_point(const CardGlyphMap& m, int px, int py) {
  // tier1_card_map.slang's cardRow, cardDiv, cardSlope and cardFootprint, in their order.
  const CardGlyphRows v = card_glyph_rows(m, px, py);
  CardGlyphPoint o{};
  if (!(v[2][0] > 0)) return o;
  for (int a = 0; a < 2; ++a) {
    const float q1 = v[a][0] / v[2][0];
    const float r1 = std::fma(-q1, v[2][0], v[a][0]);
    const float r2 = r1 + v[a][1];
    const float r3 = std::fma(-q1, v[2][1], r2);
    const float q2 = r3 / v[2][0];
    const float n = q1 + q2;
    o.hi[size_t(a)] = n;
    o.lo[size_t(a)] = q2 - (n - q1);
  }
  // tier1_card.slang's cardSlope.
  auto slope = [](const CardPlane& q, size_t at, float hi, float lo, const CardPlane& w) {
    const float f0 = std::fma(-hi, w[at], q[at]);
    const float f1 = std::fma(-hi, w[at + 1], q[at + 1]);
    const float f2 = std::fma(-hi, w[at + 2] + w[at + 3], q[at + 2] + q[at + 3]);
    const float lw = lo * (w[at] + w[at + 1]);
    return f0 + ((f1 + f2) - lw);
  };
  const float iw = 1.0f / v[2][0];
  for (int a = 0; a < 2; ++a) {
    const CardPlane& q = m[size_t(a)];
    o.d[size_t(a)] = slope(q, 0, o.hi[size_t(a)], o.lo[size_t(a)], m[2]) * iw;
    o.d[size_t(2 + a)] = slope(q, 4, o.hi[size_t(a)], o.lo[size_t(a)], m[2]) * iw;
  }
  o.ok = true;
  return o;
}

uint64_t most_nodes(uint64_t limit, uint64_t node_bytes, bool tile) {
  const uint64_t n = std::min<uint64_t>(limit, kMostNodeWords * 4) / node_bytes;
  return tile ? n / kTileStripes * kTileStripes : n;
}

void light_uniforms(const S::Tier1Section& t, std::uint32_t step, double exposure, StepUniforms& u) {
  // What a light is at this step: its one value, or the one the step names.
  const auto now = [step](const auto& light) {
    const auto* at = light.steps();
    return light.values()->Get(at && at->size() ? at->Get(step) : 0);
  };
  const auto floats = [](const S::Vec3f& v) { return std::array{v.x(), v.y(), v.z()}; };
  ir::SkyValue around;
  if (const S::SkyLight* sky = t.sky()) around = {floats(now(*sky)->overhead()), floats(now(*sky)->horizon()), floats(now(*sky)->ground())};
  ir::FillValue fill;
  if (const S::FillLight* f = t.fill()) {
    const std::uint32_t at = f->steps() && f->steps()->size() ? f->steps()->Get(step) : 0;
    fill = {floats(*f->values()->Get(at))};
  }
  ir::SentValue sent;
  std::size_t places = 0, beyond = 0;
  if (const S::SentAround* s = t.sent()) {
    places = s->places()->size(), beyond = s->beyond();
    constexpr std::size_t kEach = ir::SentValue::kNumbers;
    const std::size_t from = 3 * kEach * places * (s->steps() && s->steps()->size() ? s->steps()->Get(step) : 0);
    for (std::size_t i = 0; i < 3 * kEach * places; ++i) sent.at[i / (3 * kEach)][i / kEach % 3][i % kEach] = s->values()->Get(flatbuffers::uoffset_t(from + i));
  }
  const auto open = ir::OpenLight::of(around, fill, sent, places - beyond);
  for (std::size_t c = 0; c < 3; ++c) u.env[c] = float(open.level[c] * exposure);
  for (std::size_t k = 0; k < 9; ++k) (k < kMaxLights ? u.lightDir[k][3] : u.env[3]) = float(open.slope[k / 3][k % 3] * exposure);
  const std::uint32_t lights = t.lamps() ? t.lamps()->size() : 0;
  for (std::uint32_t l = 0; l < lights; ++l) {
    const S::LampValue* L = now(*t.lamps()->Get(l));
    const double dir[3] = {L->direction()->x(), L->direction()->y(), L->direction()->z()};
    const double len = std::sqrt(dir[0] * dir[0] + dir[1] * dir[1] + dir[2] * dir[2]);
    const double col[3] = {L->color()->x(), L->color()->y(), L->color()->z()};
    for (int c = 0; c < 3; ++c) {
      u.lightDir[l][c] = float(len > 0 ? dir[c] / len : 0);
      u.lightE[l][c] = float(col[c] * double(L->strength()) * exposure);
    }
  }
  u.band[1] = lights;
}

}  // namespace detail

using detail::DrawRecord;
using detail::StepUniforms;
using detail::kMaxLights;
using detail::kFlagTranslucent;
using detail::kFlagDisplay;
using detail::kUniformStride;
using detail::kNodeBytes;
using detail::refuse;
using detail::round_half;
using detail::srgb_decode;

Refused::Refused(ir::Diagnostics d) : diagnostics(std::move(d)), message(join_messages(diagnostics)) {}

void PreparedDeleter::operator()(Prepared* p) const { delete p; }

bool Tier1Pass::has_content(const S::FrameSnapshot& s) {
  const S::Tier1Section* t = s.tier1();
  return t && ((t->draws() && t->draws()->size() > 0) || (t->cards() && t->cards()->size() > 0));
}

bool Tier1Pass::reads_view_transform(const S::FrameSnapshot& s) {
  const S::Tier1Section* t = s.tier1();
  if (t && t->draws())
    for (const S::Tier1Draw* d : *t->draws())
      if (d->domain() == S::RadiometricDomain::SceneReferred) return true;
  if (t && t->cards())
    for (const S::InWorldCard* c : *t->cards())
      if (c->domain() == S::RadiometricDomain::SceneReferred && c->draws() && c->draws()->size() > 0) return true;
  return false;
}

std::uint32_t Tier1Pass::steps_3d(const Prepared& p) { return p.steps3d; }

std::array<float, 3> Tier1Pass::background_linear(const S::ViewSection& v) {
  const S::Vec3f& b = *v.background();
  return {round_half(float(srgb_decode(double(b.x())))), round_half(float(srgb_decode(double(b.y())))),
          round_half(float(srgb_decode(double(b.z()))))};
}

struct Tier1Pass::Impl {
  Device& dev;
  uint32_t width, height, slots;
  uint64_t limit;
  bool metal;
  bool tile;              // the variant: tile, else abuf_px_cs
  uint64_t node_bytes;    // one node of the variant's pool

  // One module per pass (shaders/tier1/tier1_scene.slang says why), each with the scene as group 0.
  ShaderModule *opaque_module = nullptr, *build_module = nullptr, *resolve_module = nullptr;
  BindGroupLayout* opaque_layouts[1] = {};
  BindGroupLayout* build_layouts[2] = {};
  BindGroupLayout* resolve_layouts[2] = {};
  // By light form (detail::light_form: 0..kLightsSpecialised lights compiled in, then the loop over
  // the step's count) and CullMode; a form's pipelines are made the first time a frame records it.
  RenderPipeline* opaque[detail::kLightForms][3] = {};
  RenderPipeline* build[detail::kLightForms][3] = {};
  bool form_ready[detail::kLightForms] = {};  // every pipeline of the form made (ensure_light_form)
  bool dynamic_lights = false;  // Limits::test_dynamic_lights
  ComputePipeline* resolve = nullptr;
  ShaderModule* card_module = nullptr;  // abuf_px_cs's build of cards (tier1_card_build.slang)
  BindGroupLayout* card_layouts[3] = {};  // the scene, the cards (gCard), the build (gBuild)
  RenderPipeline* card_build = nullptr;
  std::uint32_t card_pipelines_made = 0;  // make_cards' creations (tests: 0 until a card, then 1)
  // The tile variant: its native pass, its scene layout, and the copy of its depth into Y10.
  std::unique_ptr<detail::TilePass> tile_pass;
  ShaderModule* tile_depth_module = nullptr;
  BindGroupLayout* tile_layouts[2] = {};  // the scene, the cards
  BindGroupLayout* tile_depth_layouts[2] = {};
  ComputePipeline* tile_depth = nullptr;
  Texture* tile_resolved_depth = nullptr;
  Buffer* stripes = nullptr;
  // Limits::test_counter_seed and test_refused_seed: the counters' words as a seeded recording starts
  // them (kTileStripes stripes of kTileStripeStride bytes, words 0 and 1 of each the seeds; abuf_px_cs
  // copies the first 16 bytes), and whether the next slot to begin takes them (one frame's
  // recordings, the first; null and false without seeds).
  Buffer* seed_words = nullptr;
  bool seed_pending = false;
  uint32_t counter_seed = 0;

  Texture *opaque_color = nullptr, *opaque_draw = nullptr, *depth = nullptr;
  Buffer *heads = nullptr, *build_counter = nullptr, *resolve_counters = nullptr, *nodes = nullptr, *store = nullptr;
  Resolved3D y10;
  uint64_t node_cap = 0, store_cap = 0;
  uint32_t bands = 1;

  detail::MeshCache meshes;
  detail::SlugCache slugs;

  // KernelGeometry (FD11): the pre-pass, made with the first such draw; graphs by resource hash; and
  // surfaces by (kernel, outputs), as many per key as one frame draws of it, since a surface is
  // recorded once per submission (its compiled kernel is shared by structure inside the pre-pass).
  expr::Evaluator evaluator;
  std::unique_ptr<expr::Prepass> prepass;
  struct Kernel {
    eval::Graph graph;
    uint64_t last_used = 0;
  };
  std::map<ir::Hash, Kernel> graphs;
  struct SurfaceSet {
    std::vector<std::shared_ptr<expr::Surface>> surfaces;
    uint32_t leaf_count = 0;
    uint64_t frame = 0;  // the frame that last took one, and how many it took
    uint32_t taken = 0;
  };
  std::map<std::pair<ir::Hash, std::vector<uint32_t>>, SurfaceSet> surface_sets;
  uint64_t frames = 0;

  // The slot's readback, word by word. A node counter (abuf_px_cs: one per band; tile: one per stripe
  // per band, kTileStripeStride apart, the words between them Pad) is three words: Nodes, the nodes it
  // issued (from the recording's seed), then RefusedLo and RefusedHi, the allocations it refused.
  struct Readback {
    enum Kind : uint8_t { Nodes, RefusedLo, RefusedHi, Pad, Unresolved, Layers, Cut };
    std::vector<Kind> words;
  };
  struct Slot {
    Buffer* uniforms = nullptr;
    Buffer* draws = nullptr;
    Buffer* entities = nullptr;
    Buffer* glyphs = nullptr;  // the frame's cards (Prepared::glyphs, curves, words)
    Buffer* curves = nullptr;
    Buffer* words = nullptr;
    Buffer* readback = nullptr;
    uint64_t draws_step_bytes = 0;
    uint32_t bands = 1;  // the bands and capacities the slot's records were uploaded for
    uint64_t node_cap = 0, store_cap = 0;
    bool seeded = false;  // its node counters start at the seeds (Limits::test_counter_seed; only in a test)
    std::vector<BindGroup*> groups;
    Readback rb;
  };
  std::vector<Slot> slot;

  Impl(Device& d, uint32_t w, uint32_t h, uint32_t n, const Limits& lim, std::string_view variant, expr::Evaluator ev)
      : dev(d),
        width(w),
        height(h),
        slots(n),
        metal(d.caps().backend == Backend::Metal),
        tile(variant == kTile),
        node_bytes(tile ? detail::kTileNodeBytes : kNodeBytes),
        meshes(d, lim.mesh_cache_bytes, n),
        slugs(2 * uint64_t(n) + 2),
        evaluator(ev) {
    if (variant != kTile && variant != kAbufPxCs)
      throw std::invalid_argument("Tier1Pass: no transparency variant '" + std::string(variant) + "'");
    const Caps& caps = dev.caps();
    if (!w || !h || !n) throw std::invalid_argument("Tier1Pass: zero size or slots");
    if (!(caps.sampleCounts & 4u)) throw std::runtime_error("Tier1Pass: the device has no 4x multisampling");
    if (caps.subgroupSize != 32) throw std::runtime_error("Tier1Pass: the fused resolve needs 32-wide subgroups");
    limit = caps.maxStorageBufferBindingSize;
    if (lim.binding_limit) limit = std::min(limit, lim.binding_limit);
    // The pool is at least the sentinel, node 0, which is never issued (and one per tile stripe): a
    // pool of only that refuses every allocation, and check() then refuses the frame. A binding that
    // holds not even that, or (abuf_px_cs) not the list heads, is refused here: the limit comes from
    // the preset or the device, and nothing is recorded.
    const uint64_t most = most_nodes();
    if (most == 0)
      refuse(ir::code("TIER1_POOL_EXHAUSTED"), "a storage binding of " + std::to_string(limit) + " bytes holds no node of the " +
                                                   std::string(variant) + " pool (" + std::to_string(node_bytes) + " bytes each)");
    if (!tile && uint64_t(w) * h * 4 > limit)
      refuse(ir::code("TIER1_POOL_EXHAUSTED"), "the A-buffer's list heads (" + std::to_string(uint64_t(w) * h * 4) +
                                                   " bytes) exceed one storage binding (" + std::to_string(limit) + " bytes)");
    node_cap = std::clamp<uint64_t>(lim.initial_nodes ? lim.initial_nodes : uint64_t(w) * h, tile ? detail::kTileStripes : 1, most);
    if (tile) node_cap = node_cap / detail::kTileStripes * detail::kTileStripes;
    store_cap = std::min<uint64_t>(lim.initial_store ? lim.initial_store : std::max<uint64_t>(uint64_t(w) * h / 16, 64),
                                   limit / kStoreBytesPerPixel);
    dynamic_lights = lim.test_dynamic_lights;
    try {
      create_pipelines();
      create_targets();
      if (lim.test_counter_seed || lim.test_refused_seed) {
        std::vector<uint32_t> words(detail::kTileStripes * detail::kTileStripeStride / 4, 0);
        for (uint32_t s = 0; s < detail::kTileStripes; ++s) {
          words[s * detail::kTileStripeStride / 4] = lim.test_counter_seed;
          words[s * detail::kTileStripeStride / 4 + 1] = lim.test_refused_seed;
        }
        seed_words = buffer(words.size() * 4, kBufCopySrc | kBufCopyDst, "tier1.counter.seed");
        dev.writeBuffer(seed_words, 0, words.data(), words.size() * 4);
        seed_pending = true;
        counter_seed = lim.test_counter_seed;
      }
    } catch (...) {
      destroy_all();
      throw;
    }
    slot.resize(n);
  }

  // The card-only pipelines (abuf_px_cs's card build; the tile pass's card pipeline), made on demand:
  // a pass that has seen no card makes none (Tier1Pass::make_card_pipelines). Idempotent.
  void make_cards() {
    if (tile) {
      card_pipelines_made += tile_pass->make_cards() ? 1u : 0u;
      return;
    }
    if (card_build) return;
    const ShaderSource& src = shaders::tier1_card_build();  // each part made if missing, so a refusal can be retried
    if (!card_module && !(card_module = createShaderModule(dev, src)))
      throw std::runtime_error(std::string("Tier1Pass: the device refused the shader module ") + src.name);
    for (uint32_t g = 0; g < 3; ++g)
      if (!card_layouts[g] && !(card_layouts[g] = createBindGroupLayout(dev, src, g))) throw std::runtime_error("Tier1Pass: bind-group layout");
    RenderPipelineDesc c;  // no vertex buffer (vsCard reads its glyph records), both faces, as the mesh build
    c.vertex = {card_module, "vsCard"};
    c.fragment = {card_module, metal ? "fsCardBuildGated" : "fsCardBuild"};
    c.bindGroupLayouts = card_layouts;
    c.depth = {Format::Depth32Float, CompareOp::Always, false};
    c.cullMode = CullMode::None;
    c.sampleCount = 4;
    c.label = "tier1.abuf_px_cs.build.cards";
    if (!(card_build = dev.createRenderPipeline(c))) throw std::runtime_error("Tier1Pass: card build pipeline");
    ++card_pipelines_made;
  }

  ~Impl() { destroy_all(); }

  uint64_t most_nodes() const { return detail::most_nodes(limit, node_bytes, tile); }

  void create_pipelines() {
    auto module = [&](const ShaderSource& src, BindGroupLayout** layouts, uint32_t groups) {
      ShaderModule* m = createShaderModule(dev, src);
      if (!m) throw std::runtime_error(std::string("Tier1Pass: the device refused the shader module ") + src.name);
      for (uint32_t g = 0; g < groups; ++g)
        if (!(layouts[g] = createBindGroupLayout(dev, src, g))) throw std::runtime_error("Tier1Pass: bind-group layout");
      return m;
    };
    if (tile) {
      // The tile pass compiles tier1_tile's Metal output itself, with its own entry points appended
      // (tile_mtl.mm); here only its groups' layouts, from the module's reflection.
      for (uint32_t g = 0; g < 2; ++g)
        if (!(tile_layouts[g] = createBindGroupLayout(dev, shaders::tier1_tile(), g))) throw std::runtime_error("Tier1Pass: bind-group layout");
      tile_depth_module = module(shaders::tier1_tile_depth(), tile_depth_layouts, 2);
      ComputePipelineDesc c;
      c.compute = {tile_depth_module, "csTileDepth"};
      c.bindGroupLayouts = tile_depth_layouts;
      c.label = "tier1.tile.depth";
      if (!(tile_depth = dev.createComputePipeline(c))) throw std::runtime_error("Tier1Pass: tile depth pipeline");
      if (!(tile_pass = detail::make_tile_pass(dev, width, height))) throw std::runtime_error("Tier1Pass: the device has no tile memory");
      return;
    }
    opaque_module = module(shaders::tier1_opaque(), opaque_layouts, 1);
    build_module = module(shaders::tier1_build(), build_layouts, 2);
    resolve_module = module(shaders::tier1_resolve(), resolve_layouts, 2);
    ComputePipelineDesc r;
    r.compute = {resolve_module, "csResolve"};
    r.bindGroupLayouts = resolve_layouts;
    r.label = "tier1.abuf_px_cs.resolve";
    if (!(resolve = dev.createComputePipeline(r))) throw std::runtime_error("Tier1Pass: resolve pipeline");
  }

  // The opaque and build pipelines of light form `form`, made on its first use (in record, on the
  // recording thread): three cull modes each, from the modules made at construction. A creation that
  // throws leaves the form not ready, and the next use makes only what is missing.
  void ensure_light_form(uint32_t form) {
    if (form_ready[form]) return;
    const std::string suffix = detail::light_suffix(form);
    const std::string fs_opaque = "fsOpaque" + suffix, fs_build = std::string(metal ? "fsBuildGated" : "fsBuild") + suffix;
    static const VertexAttribute attrs[] = {{0, VertexFormat::Float3, 0}, {1, VertexFormat::Float3, 12}};
    const VertexBufferLayout vl[] = {{24, StepMode::Vertex, attrs}};
    const CullMode culls[3] = {CullMode::None, CullMode::Front, CullMode::Back};
    for (int c = 0; c < 3; ++c) {
      ColorTargetState ct[2];
      ct[0].format = Format::RGBA16Float;
      ct[1].format = Format::R32Uint;
      RenderPipelineDesc o;
      o.vertex = {opaque_module, "vsMesh"};
      o.fragment = {opaque_module, fs_opaque.c_str()};
      o.bindGroupLayouts = opaque_layouts;
      o.vertexBuffers = vl;
      o.colorTargets = ct;
      o.depth = {Format::Depth32Float, CompareOp::GreaterEqual, true};
      o.cullMode = culls[c];
      o.sampleCount = 4;
      o.label = "tier1.opaque";
      RenderPipeline*& op = opaque[form][int(culls[c])];
      if (!op && !(op = dev.createRenderPipeline(o))) throw std::runtime_error("Tier1Pass: opaque pipeline");
      RenderPipelineDesc b = o;
      b.vertex = {build_module, "vsMesh"};
      b.fragment = {build_module, fs_build.c_str()};
      b.bindGroupLayouts = build_layouts;
      b.colorTargets = {};
      b.depth = {Format::Depth32Float, CompareOp::Always, false};
      b.label = "tier1.abuf_px_cs.build";
      RenderPipeline*& bp = build[form][int(culls[c])];
      if (!bp && !(bp = dev.createRenderPipeline(b))) throw std::runtime_error("Tier1Pass: build pipeline");
    }
    form_ready[form] = true;
  }

  Texture* texture(Format f, uint32_t samples, uint32_t usage, const char* label) {
    TextureDesc d;
    d.format = f;
    d.width = width;
    d.height = height;
    d.sampleCount = samples;
    d.usage = usage;
    d.label = label;
    Texture* t = dev.createTexture(d);
    if (!t) throw std::runtime_error(std::string("Tier1Pass: texture ") + label);
    return t;
  }
  Buffer* buffer(uint64_t size, uint32_t usage, const char* label) {
    Buffer* b = dev.createBuffer({std::max<uint64_t>(size, 16), usage, label});
    if (!b) throw std::runtime_error(std::string("Tier1Pass: buffer ") + label);
    return b;
  }

  void create_targets() {
    const uint32_t ms = kTexRenderAttachment | kTexSampled;
    if (tile) {
      tile_resolved_depth = texture(Format::Depth32Float, 1, ms, "tier1.tile.depth");
      stripes = buffer(detail::kTileStripes * detail::kTileStripeStride, kBufStorage | kBufCopyDst | kBufCopySrc, "tier1.tile.stripes");
    } else {
      opaque_color = texture(Format::RGBA16Float, 4, ms, "tier1.opaque.color");
      opaque_draw = texture(Format::R32Uint, 4, ms, "tier1.opaque.draw");
      depth = texture(Format::Depth32Float, 4, ms, "tier1.opaque.depth");
      heads = buffer(uint64_t(width) * height * 4, kBufStorage | kBufCopyDst, "tier1.heads");
      build_counter = buffer(16, kBufStorage | kBufCopyDst | kBufCopySrc, "tier1.build.counter");
    }
    const uint32_t y10u = kTexStorage | kTexSampled | kTexCopySrc;
    y10.ow = texture(Format::RGBA16Float, 1, y10u, "y10.ow");
    y10.s = texture(Format::RGBA16Float, 1, y10u, "y10.s");
    y10.edge = texture(Format::R32Uint, 1, y10u, "y10.edge");
    y10.entity = texture(Format::R32Uint, 1, y10u, "y10.entity");
    y10.depth = texture(Format::R32Float, 1, y10u, "y10.depth");
    y10.width = width;
    y10.height = height;
    resolve_counters = buffer(16, kBufStorage | kBufCopyDst | kBufCopySrc, "tier1.resolve.counters");
    nodes = buffer(node_cap * node_bytes, kBufStorage, "tier1.nodes");
    store = buffer(store_cap * kStoreBytesPerPixel, kBufStorage | kBufCopySrc, "y10.store");
    y10.store = store;
  }

  void destroy_groups(Slot& s) {
    for (BindGroup* g : s.groups) dev.destroy(g);
    s.groups.clear();
  }

  void destroy_all() {
    for (Slot& s : slot) {
      destroy_groups(s);
      for (Buffer* b : {s.uniforms, s.draws, s.entities, s.glyphs, s.curves, s.words, s.readback})
        if (b) dev.destroy(b);
    }
    meshes.clear();  // a mesh a Prepared still pins goes with it
    surface_sets.clear();
    prepass.reset();
    tile_pass.reset();
    for (Texture* t : {opaque_color, opaque_draw, depth, y10.ow, y10.s, y10.edge, y10.entity, y10.depth, tile_resolved_depth})
      if (t) dev.destroy(t);
    for (Buffer* b : {heads, build_counter, resolve_counters, nodes, store, stripes, seed_words})
      if (b) dev.destroy(b);
    if (tile_depth) dev.destroy(tile_depth);
    for (BindGroupLayout* l : {tile_layouts[0], tile_layouts[1], tile_depth_layouts[0], tile_depth_layouts[1]})
      if (l) dev.destroy(l);
    for (ShaderModule* m : {tile_depth_module})
      if (m) dev.destroy(m);
    for (auto& form : opaque)
      for (RenderPipeline* p : form)
        if (p) dev.destroy(p);
    for (auto& form : build)
      for (RenderPipeline* p : form)
        if (p) dev.destroy(p);
    if (resolve) dev.destroy(resolve);
    if (card_build) dev.destroy(card_build);
    for (BindGroupLayout* l : {opaque_layouts[0], build_layouts[0], build_layouts[1], resolve_layouts[0], resolve_layouts[1], card_layouts[0],
                               card_layouts[1], card_layouts[2]})
      if (l) dev.destroy(l);
    for (ShaderModule* m : {opaque_module, build_module, resolve_module, card_module})
      if (m) dev.destroy(m);
  }

  // The frame's cards (FD10): their glyph records, the Slug data of the paths they draw (placed once
  // in the frame's curves and words), and their entity slots. Returns each card's first slot.
  std::vector<uint32_t> prepare_cards(Prepared& p, const S::Tier1Section& t1, uint32_t ndraws, const std::vector<M4>& PVs,
                                      const ResourceFn& resources) {
    const ir::DiagnosticCode& unsupported = ir::code("TIER1_CARD_UNSUPPORTED");  // a Diagnostic points at it
    const uint32_t ncards = t1.cards() ? t1.cards()->size() : 0;
    std::vector<uint32_t> slots;
    std::map<const detail::SlugShape*, std::pair<uint32_t, uint32_t>> placed;  // first curve, first word
    for (uint32_t c = 0; c < ncards; ++c) {
      const S::InWorldCard* card = t1.cards()->Get(c);
      const std::string where = "tier1.cards[" + std::to_string(c) + "]";
      const uint32_t nd = card->draws() ? card->draws()->size() : 0;
      if (nd > 65535) refuse(unsupported, where + ": " + std::to_string(nd) + " draws, at most 65535 (a key's sub-element)");
      if (card->groups() && card->groups()->size()) refuse(unsupported, where + ".groups[0]: a group that shows as one (a fade, a blend, a clip or a mask)");
      slots.push_back(uint32_t(p.entities.size()));
      Prepared::Card pc{ndraws + c, uint32_t(p.glyphs.size()), 0};
      for (uint32_t j = 0; j < nd; ++j) {
        const S::Draw2D* d = card->draws()->Get(j);
        const std::string at = where + ".draws[" + std::to_string(j) + "]";
        p.entities.push_back(d->entity() ? d->entity() : card->entity());
        if (d->stroke()) refuse(unsupported, at + ": a stroke (a card draws fills)");
        if (d->blend()) refuse(unsupported, at + ": it blends by " + S::EnumNameBlendMode(*d->blend()));
        if (!d->transform()) refuse(unsupported, at + ": no transform");
        const S::SolidPaint* paint = d->paint_as_SolidPaint();
        if (!paint || !paint->color()) refuse(unsupported, at + ": a paint other than a solid one");
        const S::Vec4f& col = *paint->color();
        for (float v : {col.x(), col.y(), col.z(), col.w(), d->opacity()})
          if (!(std::isfinite(v) && v >= 0 && v <= 1)) refuse(unsupported, at + ": a colour or opacity outside [0, 1]");
        const PathRef path = path_of(*d, resources, at);
        std::shared_ptr<const detail::SlugShape> shape;
        try {
          shape = slugs.get(path.hash, [&] {
            // Cubic segments become quadratics within 1/8192 of the path's extent: under a pixel's
            // 1/16 for a path up to 512 pixels across.
            double lo[2] = {INFINITY, INFINITY}, hi[2] = {-INFINITY, -INFINITY};
            for (size_t q = 0; q + 1 < path.points.size(); q += 2)
              for (int a = 0; a < 2; ++a) {
                lo[a] = std::min(lo[a], path.points[q + size_t(a)]);
                hi[a] = std::max(hi[a], path.points[q + size_t(a)]);
              }
            const double extent = std::max(hi[0] - lo[0], hi[1] - lo[1]);
            return detail::build_slug(path.verbs, path.points, std::isfinite(extent) && extent > 0 ? extent / 8192 : 1.0);
          });
        } catch (const std::invalid_argument& e) {
          refuse(ir::code("TIER1_RESOURCE_INVALID"), at + ": its path: " + e.what());
        }
        if (shape->empty()) continue;
        auto [it, fresh] = placed.try_emplace(shape.get(), uint32_t(p.curves.size() / 8), uint32_t(p.words.size()));
        if (fresh) {
          p.curves.insert(p.curves.end(), shape->curves.begin(), shape->curves.end());
          p.words.insert(p.words.end(), shape->words.begin(), shape->words.end());
        }
        detail::CardGlyph g{};
        const auto& m = *d->transform()->m();
        g.xf[0] = m[0], g.xf[1] = m[1], g.xf[2] = m[2], g.xf[3] = m[3];
        g.xfe[0] = m[4], g.xfe[1] = m[5];
        // The quad: the curves' bounds and 1.5 pixels around them at every step's camera, for the
        // coverage filter's half pixel and the four samples' spread: the margin the step that needs
        // the most path units takes, at most half the shape's size.
        const float* b = shape->box;
        const double size = std::max(double(b[2]) - b[0], double(b[3]) - b[1]);
        double need = 0;
        bool seen = false;
        for (uint32_t k = 0; k < PVs.size(); ++k) {
          const M4 P = of(*card->plane()->Get(std::min<uint32_t>(k, card->plane()->size() - 1)));
          const M4 T = mul(PVs[k], P);
          double px[4][2];
          bool ok = true;
          for (int q = 0; q < 4; ++q) {
            const double lx = (q == 1 || q == 2) ? b[2] : b[0], ly = q >= 2 ? b[3] : b[1];
            const double x = m[0] * lx + m[2] * ly + m[4], y = m[1] * lx + m[3] * ly + m[5];
            const double cw = T.at(3, 0) * x + T.at(3, 1) * y + T.at(3, 3);
            if (!(cw > 0)) ok = false;
            px[q][0] = (T.at(0, 0) * x + T.at(0, 1) * y + T.at(0, 3)) / cw * 0.5 * width;
            px[q][1] = (T.at(1, 0) * x + T.at(1, 1) * y + T.at(1, 3)) / cw * 0.5 * height;
          }
          if (!ok) continue;
          // Pixels a path unit spans, the least along either side of the quad.
          double ppu = INFINITY;
          if (b[2] > b[0]) ppu = std::min(ppu, std::hypot(px[1][0] - px[0][0], px[1][1] - px[0][1]) / (double(b[2]) - b[0]));
          if (b[3] > b[1]) ppu = std::min(ppu, std::hypot(px[3][0] - px[0][0], px[3][1] - px[0][1]) / (double(b[3]) - b[1]));
          if (ppu > 0 && std::isfinite(ppu)) need = std::max(need, 1.5 / ppu), seen = true;
        }
        double pad = seen ? std::min(need, 0.5 * size) : 0.5 * size;
        if (!std::isfinite(pad)) pad = 0;
        g.box[0] = float(b[0] - pad), g.box[1] = float(b[1] - pad), g.box[2] = float(b[2] + pad), g.box[3] = float(b[3] + pad);
        for (int a = 0; a < 4; ++a) g.band[a] = shape->band[a];
        for (int a = 0; a < 3; ++a) g.color[a] = float(srgb_decode(double(a == 0 ? col.x() : a == 1 ? col.y() : col.z())));
        if (card->domain() != S::RadiometricDomain::DisplayReferred) ir::turn_to_light(g.color);
        g.color[3] = col.w() * d->opacity();
        g.loc[0] = it->second.first, g.loc[1] = it->second.second, g.loc[2] = shape->bands;
        g.loc[3] = ndraws + 2 * ncards + uint32_t(p.glyphs.size());  // its pixel map's record (prepare)
        g.meta[0] = ndraws + c, g.meta[1] = j, g.meta[2] = d->fill_rule() == S::FillRule::EvenOdd ? 1u : 0u;
        p.glyphs.push_back(g);
      }
      pc.glyphs = uint32_t(p.glyphs.size()) - pc.first_glyph;
      if (pc.glyphs) p.cards.push_back(pc);
    }
    return slots;
  }

  // Draw i's KernelGeometry: its graph (the ExprGraph resource it names), a surface of this frame's
  // own, its grid and leaves.
  Prepared::KernelDraw kernel_draw(uint32_t i, const S::KernelGeometry& k, const ResourceFn& resources) {
    const std::string where = "tier1.draws[" + std::to_string(i) + "]";
    ir::Hash h;
    std::memcpy(h.bytes.data(), k.kernel()->bytes()->data(), 32);
    auto g = graphs.find(h);
    if (g == graphs.end()) {
      const std::span<const uint8_t> bytes = resources ? resources(h) : std::span<const uint8_t>();
      if (bytes.empty()) refuse(ir::code("TIER1_RESOURCE_INVALID"), where + ": kernel " + h.hex() + " is not among the frame's resources");
      eval::TablesByContent tables;
      auto graph = eval::kernel_graph(bytes, resources, tables);
      if (!graph) refuse(ir::code("TIER1_RESOURCE_INVALID"), where + ": kernel " + h.hex() + " is not an ExprGraph");
      g = graphs.emplace(h, Kernel{std::move(*graph), 0}).first;
    }
    g->second.last_used = frames;
    if (!prepass) {
      std::string error;
      expr::PrepassOptions o;
      o.evaluator = evaluator;
      if (!(prepass = expr::Prepass::create(dev, o, error))) throw std::runtime_error("Tier1Pass: the expression pre-pass: " + error);
    }
    const std::vector<uint32_t> outs(k.outputs()->begin(), k.outputs()->end());
    SurfaceSet& set = surface_sets[{h, outs}];
    if (set.frame != frames) {
      set.frame = frames;
      set.taken = 0;
    }
    Prepared::KernelDraw kd;
    kd.draw = i;
    if (set.taken < set.surfaces.size() && set.leaf_count == k.leaf_count()) {
      kd.surface = set.surfaces[set.taken];
    } else {
      std::string error;
      kd.surface = prepass->prepare(g->second.graph, k, error);
      if (!kd.surface) refuse(ir::code("TIER1_KERNEL_GEOMETRY_INVALID"), where + ": " + error);
      if (set.leaf_count != k.leaf_count()) set.surfaces.clear();
      set.leaf_count = k.leaf_count();
      if (set.taken < set.surfaces.size()) set.surfaces[set.taken] = kd.surface;
      else set.surfaces.push_back(kd.surface);
    }
    ++set.taken;
    const S::Vec4f& dom = *k.domain();
    kd.grid = {k.u_samples(), k.v_samples(), dom.x(), dom.y(), dom.z(), dom.w()};
    if (k.params()) kd.leaves.assign(k.params()->begin(), k.params()->end());
    return kd;
  }

  // Graphs and surfaces no frame of the last slots drew leave (a Prepared keeps its own surfaces).
  void evict_kernels() {
    for (auto it = surface_sets.begin(); it != surface_sets.end();)
      it = it->second.frame + slots < frames ? surface_sets.erase(it) : std::next(it);
    for (auto it = graphs.begin(); it != graphs.end();) it = it->second.last_used + slots < frames ? graphs.erase(it) : std::next(it);
  }

  // Records step `step` of the tile variant, band by band (tile_mtl.mm).
  template <class SceneGroup>
  void record_tile(CommandEncoder& enc, Slot& S, const Prepared& p, uint32_t step, uint32_t form, SceneGroup& scene_group, PassTimer* timer);

  // A buffer of at least `size` bytes, replaced (the old one released once its submissions complete).
  void ensure(Buffer*& b, uint64_t size, uint32_t usage, const char* label) {
    if (b && b->desc.size >= size) return;
    if (b) dev.destroy(b);
    b = nullptr;
    b = buffer(pow2_at_least(size), usage, label);
  }
};

template <class SceneGroup>
void Tier1Pass::Impl::record_tile(CommandEncoder& enc, Slot& S, const Prepared& p, uint32_t step, uint32_t form, SceneGroup& scene_group,
                                  PassTimer* timer) {
  enc.clearBuffer(resolve_counters, 0, 16);
  BindGroup* depth_group = nullptr;
  {
    const BindGroupEntry e[2] = {{0, nullptr, 0, 0, tile_resolved_depth}, {1, nullptr, 0, 0, y10.depth}};
    depth_group = dev.createBindGroup({tile_depth_layouts[1], e, "tier1.tile.depth"});
    if (!depth_group) throw std::runtime_error("Tier1Pass: tile depth bind group");
    S.groups.push_back(depth_group);
  }
  BindGroup* card_group = nullptr;
  {
    const BindGroupEntry e[3] = {{0, S.glyphs}, {1, S.curves}, {2, S.words}};
    card_group = dev.createBindGroup({tile_layouts[1], e, "tier1.tile.card"});
    if (!card_group) throw std::runtime_error("Tier1Pass: tile card bind group");
    S.groups.push_back(card_group);
  }
  const uint64_t stripe_bytes = detail::kTileStripes * detail::kTileStripeStride;
  for (uint32_t b = 0; b < S.bands; ++b) {
    const uint32_t y0 = uint32_t(uint64_t(height) * b / S.bands), y1 = uint32_t(uint64_t(height) * (b + 1) / S.bands);
    if (S.seeded)
      enc.copyBufferToBuffer(seed_words, 0, stripes, 0, stripe_bytes);
    else
      enc.clearBuffer(stripes, 0, stripe_bytes);
    detail::TileBindings t;
    t.light_form = form;
    t.scene = scene_group(b, tile_layouts[0]);
    t.uniforms = S.uniforms;
    t.draws = S.draws;
    t.entities = S.entities;
    t.card = card_group;
    t.glyphs = S.glyphs;
    t.curves = S.curves;
    t.words = S.words;
    t.stripes = stripes;
    t.nodes = nodes;
    t.counters = resolve_counters;
    t.store = store;
    t.y10 = &y10;
    t.depth = tile_resolved_depth;
    t.y0 = y0;
    t.y1 = y1;
    if (timer) timer->begin(enc, Phase::Tile);
    tile_pass->record(enc, p, step, t);
    if (timer) timer->end(enc, Phase::Tile);
    enc.copyBufferToBuffer(stripes, 0, S.readback, S.rb.words.size() * 4, stripe_bytes);
    for (uint32_t k = 0; k < detail::kTileStripes; ++k) {
      S.rb.words.insert(S.rb.words.end(), {Readback::Nodes, Readback::RefusedLo, Readback::RefusedHi});
      S.rb.words.insert(S.rb.words.end(), detail::kTileStripeStride / 4 - 3, Readback::Pad);
    }
    // Sample 0 of the band's depth into Y10 before the next band's pass resolves its own over it.
    BindGroup* scene = scene_group(b, tile_depth_layouts[0]);
    BindGroup* groups[] = {scene, depth_group};
    if (timer) timer->begin(enc, Phase::TileDepth);
    ComputePass* c = enc.beginComputePass({groups, "tier1.tile.depth"});
    if (!c) throw std::runtime_error("Tier1Pass: the tile depth pass was refused");
    c->setPipeline(tile_depth);
    c->setBindGroup(0, scene);
    c->setBindGroup(1, depth_group);
    c->dispatch((width + 7) / 8, (y1 - y0 + 7) / 8, 1);
    c->end();
    if (timer) timer->end(enc, Phase::TileDepth);
  }
  enc.copyBufferToBuffer(resolve_counters, 0, S.readback, S.rb.words.size() * 4, 12);
  S.rb.words.push_back(Readback::Unresolved);
  S.rb.words.push_back(Readback::Layers);
  S.rb.words.push_back(Readback::Cut);
}

Tier1Pass::Tier1Pass(Device& device, uint32_t width, uint32_t height, uint32_t slots, Limits limits, std::string_view variant,
                     expr::Evaluator evaluator)
    : impl_(std::make_unique<Impl>(device, width, height, slots, limits, variant, evaluator)) {}
Tier1Pass::~Tier1Pass() = default;

const Resolved3D& Tier1Pass::y10() const { return impl_->y10; }
uint32_t Tier1Pass::bands() const { return impl_->bands; }
void Tier1Pass::make_card_pipelines() { impl_->make_cards(); }
std::uint32_t Tier1Pass::card_pipelines_made() const { return impl_->card_pipelines_made; }

expr::PrepassStats Tier1Pass::prepass_stats() const { return impl_->prepass ? impl_->prepass->stats() : expr::PrepassStats{}; }
uint64_t Tier1Pass::node_capacity() const { return impl_->node_cap; }
uint64_t Tier1Pass::store_capacity() const { return impl_->store_cap; }
uint64_t Tier1Pass::device_bytes() const {
  const Impl& I = *impl_;
  const uint64_t px = uint64_t(I.width) * I.height;
  // Y10: ow and s RGBA16Float, edge, entity and depth 4 bytes.
  uint64_t b = px * (8 + 8 + 4 + 4 + 4) + I.store_cap * kStoreBytesPerPixel + I.node_cap * I.node_bytes;
  if (I.tile) b += px * 4 + detail::kTileStripes * detail::kTileStripeStride;  // sample 0's depth; 4x attachments are memoryless
  else b += px * 4 * (8 + 4 + 4) + px * 4;                                     // 4x colour, draw and depth; the heads
  return b;
}
bool Tier1Pass::caches_mesh(const ir::Hash& h) const { return impl_->meshes.holds(h); }

PreparedPtr Tier1Pass::prepare(const S::FrameSnapshot& snap, uint32_t shutter_steps, const ResourceFn& resources) {
  Impl& I = *impl_;
  I.meshes.next_frame();
  ++I.frames;
  const S::Tier1Section& t1 = *snap.tier1();
  const S::ViewSection& view = *snap.view();
  I.slugs.next_frame();
  const uint32_t nlights = t1.lamps() ? t1.lamps()->size() : 0;
  for (uint32_t l = 0; l < nlights; ++l)
    if (t1.lamps()->Get(l)->kind() != S::LightKind::Directional)
      refuse(ir::code("NOT_DRAWN_YET"), "tier1.lamps[" + std::to_string(l) + "]: a " + S::EnumNameLightKind(t1.lamps()->Get(l)->kind()) + " light");
  if (t1.draw_lamps() && t1.draw_lamps()->size()) refuse(ir::code("NOT_DRAWN_YET"), "tier1.draw_lamps: a lamp for some things and not for others");
  if (nlights > kMaxLights)
    refuse(ir::code("TIER1_LIGHTS_EXCEEDED"), "tier1.lamps: " + std::to_string(nlights) + " lamps, at most " + std::to_string(kMaxLights));
  const uint32_t ndraws = t1.draws() ? t1.draws()->size() : 0;
  const uint32_t ncards = t1.cards() ? t1.cards()->size() : 0;
  // A fragment's key holds the draw in 16 bits, and 0xFFFFFFFF is no draw (tier1_list.slang).
  if (uint64_t(ndraws) + ncards > 65535)
    refuse(ir::code("TIER1_DRAWS_EXCEEDED"), "tier1: " + std::to_string(ndraws) + " draws and " + std::to_string(ncards) + " cards, at most 65535");
  if (ncards) I.make_cards();  // the card-only pipelines, on the first snapshot with a card (make_card_pipelines)

  PreparedPtr p(new Prepared);
  p->draw_count = ndraws + ncards;
  bool per_step = view.steps()->size() > 1 || (t1.sky() && t1.sky()->values()->size() > 1) ||
                  (t1.fill() && t1.fill()->values()->size() > 1) || (t1.sent() && t1.sent()->steps() && t1.sent()->steps()->size());
  for (uint32_t l = 0; l < nlights; ++l) per_step = per_step || t1.lamps()->Get(l)->values()->size() > 1;
  for (uint32_t c = 0; c < ncards; ++c) per_step = per_step || t1.cards()->Get(c)->plane()->size() > 1;
  for (uint32_t i = 0; i < ndraws; ++i) {
    const S::Tier1Draw* d = t1.draws()->Get(i);
    per_step = per_step || d->model()->size() > 1;
    if (const S::KernelGeometry* k = d->geometry_as_KernelGeometry())
      per_step = per_step || (k->params() && k->params()->size() > k->leaf_count());
  }
  p->steps3d = per_step ? shutter_steps : 1;
  p->lights = nlights;

  const double exposure = 1.0 / (1.2 * std::exp2(double(view.exposure_ev100())));
  const double aspect = double(I.width) / double(I.height);
  const std::array<float, 3> bg = background_linear(view);

  // Geometry, entities, cull modes and the draw lists.
  const uint32_t nall = p->draw_count;
  p->entities.resize(ndraws);
  p->cull.resize(size_t(p->steps3d) * nall);
  p->geometry.resize(size_t(p->steps3d) * nall);
  std::map<const detail::Mesh*, bool> used;
  for (uint32_t i = 0; i < ndraws; ++i) {
    const S::Tier1Draw* d = t1.draws()->Get(i);
    p->entities[i] = d->entity();
    (d->translucent() ? p->translucent : p->opaque).push_back(i);
    if (const S::KernelGeometry* k = d->geometry_as_KernelGeometry()) {
      p->kernels.push_back(I.kernel_draw(i, *k, resources));
      continue;
    }
    ir::Hash h;
    std::memcpy(h.bytes.data(), d->geometry_as_MeshGeometry()->mesh()->bytes()->data(), 32);
    std::shared_ptr<const detail::Mesh> m = I.meshes.get(h, resources, i);
    if (!used[m.get()]) {
      used[m.get()] = true;
      p->vertex_buffers.push_back(m->vertices);
      p->index_buffers.push_back(m->indices);
    }
    for (uint32_t k = 0; k < p->steps3d; ++k) p->geometry[size_t(k) * nall + i] = {m->vertices, 0, m->indices, 0, m->index_count};
    p->meshes.push_back(std::move(m));
  }
  p->mesh_buffers = p->vertex_buffers.size();
  p->outputs.resize(p->kernels.size());
  // Every pre-pass job is checked before any is recorded, so a frame refused for one records none
  // (prepass then refuses only what the device itself fails to create).
  for (const Prepared::KernelDraw& kd : p->kernels)
    if (std::string why = I.prepass->check(*kd.surface, kd.grid, kd.leaves); !why.empty())
      refuse(ir::code("TIER1_KERNEL_GEOMETRY_INVALID"), "tier1.draws[" + std::to_string(kd.draw) + "]: the pre-pass refuses it: " + why);

  // The cameras of the 3D steps, which the cards' glyph quads are padded by.
  std::vector<M4> Vs(p->steps3d), PVs(p->steps3d);
  for (uint32_t k = 0; k < p->steps3d; ++k) {
    const S::CameraStep& cam = *view.steps()->Get(std::min<uint32_t>(k, view.steps()->size() - 1));
    Vs[k] = of(*cam.view_from_world());
    PVs[k] = mul(projection(cam, aspect), Vs[k]);
  }
  const std::vector<uint32_t> card_slots = I.prepare_cards(*p, t1, ndraws, PVs, resources);

  p->steps.resize(p->steps3d);
  p->record_count = nall + ncards + uint32_t(p->glyphs.size());
  // The colours of a surface coloured by value (tier1_geometry.slang's surfaceColour), a table a draw.
  constexpr uint32_t kColours = 256, kColourRecords = kColours / 4;
  std::vector<std::pair<scene::ValueColor, uint32_t>> colours(ndraws);  // the draw's, and its first record
  std::vector<std::vector<std::array<float, 4>>> tables;
  const uint32_t first_colour = p->record_count;
  for (uint32_t i = 0; i < ndraws; ++i)
    if (const S::ValueColor* c = t1.draws()->Get(i)->material()->color_by()) {
      const S::Vec4f& base = *t1.draws()->Get(i)->material()->base_color();
      scene::StopList list;
      for (flatbuffers::uoffset_t s = 0; s < c->stops()->places()->size(); ++s) {
        const S::Vec4f& rgba = *c->stops()->colors()->Get(s);
        list.stops.push_back({c->stops()->places()->Get(s), {rgba.x(), rgba.y(), rgba.z(), rgba.w()}});
      }
      list.interpolation = c->stops()->interpolation();
      tables.push_back(scene::linear_table(list, c->share(), {base.x(), base.y(), base.z(), 1}, kColours));
      if (t1.draws()->Get(i)->domain() != S::RadiometricDomain::DisplayReferred)
        for (auto& rgba : tables.back()) ir::turn_to_light(rgba);
      colours[i] = {{c->value(), c->low(), c->high(), nullptr, 1}, p->record_count};
      p->record_count += kColourRecords;
    }
  p->records.resize(size_t(p->steps3d) * p->record_count);
  for (uint32_t k = 0; k < p->steps3d; ++k)
    for (size_t t = 0; t < tables.size(); ++t)
      for (uint32_t e = 0; e < kColours; ++e)
        std::copy_n(tables[t][e].data(), 4,
                    p->records[size_t(k) * p->record_count + first_colour + t * kColourRecords + e / 4].mvp + 4 * (e % 4));
  std::vector<M4> card_mvp;  // each card's plane -> clip at the step, in double (its glyphs' maps)
  for (uint32_t k = 0; k < p->steps3d; ++k) {
    const S::CameraStep& cam = *view.steps()->Get(std::min<uint32_t>(k, view.steps()->size() - 1));
    const M4 V = of(*cam.view_from_world());
    const M4 Vinv = inverse(V);
    const M4 PV = mul(projection(cam, aspect), V);
    StepUniforms& u = p->steps[k];
    std::memset(&u, 0, sizeof u);
    const bool persp = cam.projection() == S::Projection::Perspective;
    for (int c = 0; c < 3; ++c) u.camPos[c] = float(Vinv.at(c, 3));
    u.camPos[3] = persp ? 1.0f : 0.0f;
    {
      double b[3] = {Vinv.at(0, 2), Vinv.at(1, 2), Vinv.at(2, 2)};
      const double len = std::sqrt(b[0] * b[0] + b[1] * b[1] + b[2] * b[2]);
      for (int c = 0; c < 3; ++c) u.camBack[c] = float(len > 0 ? b[c] / len : 0);
    }
    detail::light_uniforms(t1, k, exposure, u);
    for (int c = 0; c < 3; ++c) u.background[c] = bg[c];
    u.size[0] = I.width;
    u.size[1] = I.height;

    for (uint32_t i = 0; i < ndraws; ++i) {
      const S::Tier1Draw* d = t1.draws()->Get(i);
      const M4 Mo = of(*d->model()->Get(std::min<uint32_t>(k, d->model()->size() - 1)));
      const M4 N = inverse(Mo);  // the normal matrix is its transpose: column c of N^T is row c of N
      DrawRecord& r = p->records[size_t(k) * p->record_count + i];
      std::memset(&r, 0, sizeof r);
      put(r.mvp, mul(PV, Mo));
      put(r.model, Mo);
      for (int c = 0; c < 3; ++c)
        for (int j = 0; j < 3; ++j) r.normal[c * 4 + j] = float(N.at(c, j));
      const S::Material& mat = *d->material();
      r.base[0] = mat.base_color()->x();
      r.base[1] = mat.base_color()->y();
      r.base[2] = mat.base_color()->z();
      r.base[3] = mat.base_color()->w();
      const bool display = d->domain() == S::RadiometricDomain::DisplayReferred;
      if (!display) ir::turn_to_light(r.base);
      r.emission[0] = float(double(mat.emission()->x()) * exposure);
      r.emission[1] = float(double(mat.emission()->y()) * exposure);
      r.emission[2] = float(double(mat.emission()->z()) * exposure);
      ir::turn_to_light(r.emission);
      r.emission[3] = mat.roughness();
      r.params[0] = mat.metalness();
      if (const auto& [by, first] = colours[i]; first) {
        const auto place = scene::value_place(by);
        std::copy_n(place.data(), 3, r.base);
        r.params[1] = place[3];
        r.meta[3] = first;
      }
      r.meta[0] = (d->translucent() ? kFlagTranslucent : 0u) | (display ? kFlagDisplay : 0u);
      const bool mirrored = det3(mul(V, Mo)) < 0;
      r.meta[1] = mirrored ? 1u : 0u;
      r.meta[2] = i;  // its entity slot
      p->cull[size_t(k) * nall + i] = d->double_sided() ? CullMode::None : mirrored ? CullMode::Front : CullMode::Back;
    }
    card_mvp.resize(ncards);
    for (uint32_t c = 0; c < ncards; ++c) {
      const S::InWorldCard* card = t1.cards()->Get(c);
      const M4 P = of(*card->plane()->Get(std::min<uint32_t>(k, card->plane()->size() - 1)));
      const M4 N = inverse(P);
      const uint32_t i = ndraws + c;
      DrawRecord& r = p->records[size_t(k) * p->record_count + i];
      std::memset(&r, 0, sizeof r);
      card_mvp[c] = mul(PV, P);
      put(r.mvp, card_mvp[c]);
      put(r.model, P);
      for (int a = 0; a < 3; ++a)
        for (int j = 0; j < 3; ++j) r.normal[a * 4 + j] = float(N.at(a, j));
      r.base[3] = 1.0f;
      r.emission[3] = 1.0f;  // roughness 1, no metal, no emission: a SceneReferred card is lit paper
      const bool display = card->domain() == S::RadiometricDomain::DisplayReferred;
      r.meta[0] = kFlagTranslucent | (display ? kFlagDisplay : 0u);
      r.meta[1] = det3(mul(V, P)) < 0 ? 1u : 0u;
      r.meta[2] = card_slots[c];
      r.meta[3] = nall + c;  // its depth plane's record (internal.h, card_depth_plane)
      DrawRecord& plane = p->records[size_t(k) * p->record_count + nall + c];
      std::memset(&plane, 0, sizeof plane);
      const detail::CardPlane q = detail::card_depth_plane(r.mvp, I.width, I.height);
      std::memcpy(plane.mvp, q.data(), sizeof q);
      p->cull[size_t(k) * nall + i] = CullMode::None;
    }
    // Each glyph's pixel map (internal.h, card_glyph_map), in a record of its own: rows x, y and w in
    // its mvp, model and normal.
    for (const detail::CardGlyph& g : p->glyphs) {
      const float xf[6] = {g.xf[0], g.xf[1], g.xf[2], g.xf[3], g.xfe[0], g.xfe[1]};
      const DrawRecord& card = p->records[size_t(k) * p->record_count + g.meta[0]];
      DrawRecord& r = p->records[size_t(k) * p->record_count + g.loc[3]];
      std::memset(&r, 0, sizeof r);
      const detail::CardGlyphMap m = detail::card_glyph_map(card_mvp[g.meta[0] - ndraws].m.data(), xf, I.width, I.height,
                                                            detail::card_anchor(card.mvp, I.width, I.height));
      std::memcpy(r.mvp, m[0].data(), sizeof r.mvp);
      std::memcpy(r.model, m[1].data(), sizeof r.model);
      std::memcpy(r.normal, m[2].data(), sizeof r.normal);
    }
  }
  I.meshes.evict();
  I.slugs.evict();
  I.evict_kernels();
  return p;
}

void Tier1Pass::prepass(CommandEncoder& enc, Prepared& p) {
  Impl& I = *impl_;
  if (p.kernels.empty()) return;
  p.vertex_buffers.resize(p.mesh_buffers);
  p.index_buffers.resize(p.mesh_buffers);
  for (size_t j = 0; j < p.kernels.size(); ++j) {
    Prepared::KernelDraw& kd = p.kernels[j];
    expr::Outputs o = I.prepass->record(enc, *kd.surface, kd.grid, kd.leaves);
    // prepare checked every job (Prepass::check), so a job not recorded is the device's failure.
    if (!o.buffer)
      throw std::runtime_error("tier1.draws[" + std::to_string(kd.draw) + "]: the device failed the pre-pass: " + o.error);
    for (uint32_t k = 0; k < p.steps3d; ++k) {
      const uint32_t sk = std::min(k, o.steps - 1);
      p.geometry[size_t(k) * p.draw_count + kd.draw] = {o.buffer, o.draw_offset(sk), o.buffer, o.index_offset(sk), o.cells * 6};
    }
    if (std::find(p.vertex_buffers.begin(), p.vertex_buffers.end(), o.buffer) == p.vertex_buffers.end()) {
      p.vertex_buffers.push_back(o.buffer);
      p.index_buffers.push_back(o.buffer);
    }
    p.outputs[j] = std::move(o);
  }
}

void Tier1Pass::begin(uint32_t s, const Prepared& p) {
  Impl& I = *impl_;
  Impl::Slot& S = I.slot.at(s);
  I.destroy_groups(S);
  S.bands = I.bands;
  S.node_cap = I.node_cap;
  S.store_cap = I.store_cap;
  S.seeded = I.seed_pending;
  I.seed_pending = false;
  const uint64_t entries = uint64_t(p.steps3d) * I.bands;
  I.ensure(S.uniforms, entries * kUniformStride, kBufUniform | kBufCopyDst, "tier1.uniforms");
  std::vector<uint8_t> u(entries * kUniformStride, 0);
  for (uint32_t k = 0; k < p.steps3d; ++k)
    for (uint32_t b = 0; b < I.bands; ++b) {
      StepUniforms x = p.steps[k];
      x.size[2] = uint32_t(std::min<uint64_t>(I.node_cap, 0xFFFFFFFFu));
      x.size[3] = uint32_t(std::min<uint64_t>(I.store_cap, 0xFFFFFFFFu));
      x.band[0] = uint32_t(uint64_t(I.height) * b / I.bands);
      x.band[2] = uint32_t(uint64_t(I.height) * (b + 1) / I.bands);
      std::memcpy(&u[(uint64_t(k) * I.bands + b) * kUniformStride], &x, sizeof x);
    }
  I.dev.writeBuffer(S.uniforms, 0, u.data(), u.size());
  S.draws_step_bytes = round_up(std::max<uint64_t>(uint64_t(p.record_count) * sizeof(DrawRecord), 16), 256);
  I.ensure(S.draws, S.draws_step_bytes * p.steps3d, kBufStorage | kBufCopyDst, "tier1.draws");
  for (uint32_t k = 0; k < p.steps3d && p.record_count; ++k)
    I.dev.writeBuffer(S.draws, S.draws_step_bytes * k, &p.records[size_t(k) * p.record_count], uint64_t(p.record_count) * sizeof(DrawRecord));
  auto upload = [&](Buffer*& b, const void* data, uint64_t bytes, const char* label) {
    I.ensure(b, std::max<uint64_t>(bytes, 16), kBufStorage | kBufCopyDst, label);
    if (bytes) I.dev.writeBuffer(b, 0, data, bytes);
  };
  upload(S.entities, p.entities.data(), uint64_t(p.entities.size()) * 4, "tier1.entities");
  upload(S.glyphs, p.glyphs.data(), uint64_t(p.glyphs.size()) * sizeof(detail::CardGlyph), "tier1.card.glyphs");
  upload(S.curves, p.curves.data(), uint64_t(p.curves.size()) * 4, "tier1.card.curves");
  upload(S.words, p.words.data(), uint64_t(p.words.size()) * 4, "tier1.card.words");
  const uint64_t node_words = I.tile ? detail::kTileStripes * detail::kTileStripeStride / 4 : 3;
  I.ensure(S.readback, uint64_t(p.steps3d) * (I.bands * node_words + 3) * 4, kBufReadback | kBufCopyDst, "tier1.readback");
  S.rb.words.clear();
}

const Resolved3D& Tier1Pass::record(CommandEncoder& enc, uint32_t s, const Prepared& p, uint32_t step, PassTimer* timer) {
  Impl& I = *impl_;
  Impl::Slot& S = I.slot.at(s);
  const uint32_t bands = S.bands;
  if (bands != I.bands) throw std::logic_error("Tier1Pass::record: the pools changed since begin");

  // The scene (group 0) of one band, made from the layout of the module that will read it.
  auto scene_group = [&](uint32_t band, BindGroupLayout* layout) {
    const BindGroupEntry e[2] = {{0, S.uniforms, (uint64_t(step) * bands + band) * kUniformStride, sizeof(StepUniforms)},
                                 {1, S.draws, S.draws_step_bytes * step, S.draws_step_bytes}};
    BindGroup* g = I.dev.createBindGroup({layout, e, "tier1.scene"});
    if (!g) throw std::runtime_error("Tier1Pass: scene bind group");
    S.groups.push_back(g);
    return g;
  };
  const uint32_t form = detail::light_form(p.lights, I.dynamic_lights);
  if (I.tile) {
    I.record_tile(enc, S, p, step, form, scene_group, timer);
    return I.y10;
  }
  I.ensure_light_form(form);
  BindGroup* scene0 = scene_group(0, I.opaque_layouts[0]);

  // Opaque pass: every target cleared, so a frame with no opaque draw still holds "nothing drawn".
  {
    ColorAttachment ca[2];
    ca[0].texture = I.opaque_color;
    ca[1].texture = I.opaque_draw;
    RenderPassDesc rp;
    rp.color = ca;
    rp.depth.texture = I.depth;
    rp.depth.clear = 0.0f;
    BindGroup* groups[] = {scene0};
    rp.bindGroups = groups;
    rp.vertexBuffers = p.vertex_buffers;
    rp.indexBuffers = p.index_buffers;
    rp.label = "tier1.opaque";
    if (timer) timer->begin(enc, Phase::Opaque);
    RenderPass* pass = enc.beginRenderPass(rp);
    if (!pass) throw std::runtime_error("Tier1Pass: the opaque pass was refused");
    detail::draw_list(*pass, p, step, p.opaque, I.opaque[form], groups);
    pass->end();
    if (timer) timer->end(enc, Phase::Opaque);
  }

  enc.clearBuffer(I.heads, 0, uint64_t(I.width) * I.height * 4);
  enc.clearBuffer(I.resolve_counters, 0, 16);
  BindGroup* build_group = nullptr;
  {
    const BindGroupEntry e[5] = {{0, nullptr, 0, 0, I.depth}, {1, nullptr, 0, 0, I.opaque_draw}, {2, I.heads}, {3, I.build_counter}, {4, I.nodes}};
    build_group = I.dev.createBindGroup({I.build_layouts[1], e, "tier1.build"});
    if (!build_group) throw std::runtime_error("Tier1Pass: build bind group");
    S.groups.push_back(build_group);
  }
  BindGroup* resolve_group = nullptr;
  {
    const BindGroupEntry e[13] = {{0, nullptr, 0, 0, I.opaque_color}, {1, nullptr, 0, 0, I.opaque_draw}, {2, nullptr, 0, 0, I.depth},
                                  {3, I.heads}, {4, I.nodes}, {5, S.entities}, {6, I.resolve_counters}, {7, I.store},
                                  {8, nullptr, 0, 0, I.y10.ow}, {9, nullptr, 0, 0, I.y10.s}, {10, nullptr, 0, 0, I.y10.edge},
                                  {11, nullptr, 0, 0, I.y10.entity}, {12, nullptr, 0, 0, I.y10.depth}};
    resolve_group = I.dev.createBindGroup({I.resolve_layouts[1], e, "tier1.resolve"});
    if (!resolve_group) throw std::runtime_error("Tier1Pass: resolve bind group");
    S.groups.push_back(resolve_group);
  }
  BindGroup* card_build_group = nullptr;
  BindGroup* card_group = nullptr;
  if (!p.cards.empty()) {
    const BindGroupEntry e[5] = {{0, nullptr, 0, 0, I.depth}, {1, nullptr, 0, 0, I.opaque_draw}, {2, I.heads}, {3, I.build_counter}, {4, I.nodes}};
    card_build_group = I.dev.createBindGroup({I.card_layouts[2], e, "tier1.card.build"});
    const BindGroupEntry c[3] = {{0, S.glyphs}, {1, S.curves}, {2, S.words}};
    card_group = I.dev.createBindGroup({I.card_layouts[1], c, "tier1.card"});
    if (!card_build_group || !card_group) throw std::runtime_error("Tier1Pass: card bind groups");
    S.groups.push_back(card_build_group);
    S.groups.push_back(card_group);
  }
  for (uint32_t b = 0; b < bands; ++b) {
    const uint32_t y0 = uint32_t(uint64_t(I.height) * b / bands), y1 = uint32_t(uint64_t(I.height) * (b + 1) / bands);
    if (!p.translucent.empty() || !p.cards.empty()) {
      BindGroup* scene = scene_group(b, I.build_layouts[0]);
      BindGroup* card_scene = p.cards.empty() ? nullptr : scene_group(b, I.card_layouts[0]);
      if (S.seeded)
        enc.copyBufferToBuffer(I.seed_words, 0, I.build_counter, 0, 16);
      else
        enc.clearBuffer(I.build_counter, 0, 16);
      RenderPassDesc rp;
      rp.depth.texture = I.depth;
      rp.depth.load = LoadOp::Load;
      rp.depth.readOnly = true;
      BindGroup* groups[] = {scene, build_group, card_scene, card_group, card_build_group};
      rp.bindGroups = std::span<BindGroup* const>(groups, p.cards.empty() ? 2 : 5);
      rp.vertexBuffers = p.vertex_buffers;
      rp.indexBuffers = p.index_buffers;
      rp.label = "tier1.abuf_px_cs.build";
      rp.raceFreeBuffers = {&I.nodes, 1};  // race-free (rhi.h): a fragment writes only its own atomically indexed node; none is read here
      if (timer) timer->begin(enc, Phase::Build);
      RenderPass* pass = enc.beginRenderPass(rp);
      if (!pass) throw std::runtime_error("Tier1Pass: the build pass was refused");
      pass->setScissor(0, y0, I.width, y1 - y0);
      detail::draw_list(*pass, p, step, p.translucent, I.build[form], std::span<BindGroup* const>(groups, 2));
      if (!p.cards.empty()) {
        // The cards' glyph quads, six vertices each, after the translucent meshes (FD10).
        pass->setPipeline(I.card_build);
        pass->setBindGroup(0, card_scene);
        pass->setBindGroup(1, card_group);
        pass->setBindGroup(2, card_build_group);
        for (const Prepared::Card& c : p.cards) pass->draw(6 * c.glyphs, 1, 6 * c.first_glyph, 0);
      }
      pass->end();
      if (timer) timer->end(enc, Phase::Build);
      enc.copyBufferToBuffer(I.build_counter, 0, S.readback, S.rb.words.size() * 4, 12);
      S.rb.words.insert(S.rb.words.end(), {Impl::Readback::Nodes, Impl::Readback::RefusedLo, Impl::Readback::RefusedHi});
    }
    BindGroup* scene = scene_group(b, I.resolve_layouts[0]);
    BindGroup* groups[] = {scene, resolve_group};
    if (timer) timer->begin(enc, Phase::Resolve);
    ComputePass* c = enc.beginComputePass({groups, "tier1.abuf_px_cs.resolve"});
    if (!c) throw std::runtime_error("Tier1Pass: the resolve pass was refused");
    c->setPipeline(I.resolve);
    c->setBindGroup(0, scene);
    c->setBindGroup(1, resolve_group);
    c->dispatch((I.width + 7) / 8, y1 - y0, 1);
    c->end();
    if (timer) timer->end(enc, Phase::Resolve);
  }
  enc.copyBufferToBuffer(I.resolve_counters, 0, S.readback, S.rb.words.size() * 4, 12);
  S.rb.words.push_back(Impl::Readback::Unresolved);
  S.rb.words.push_back(Impl::Readback::Layers);
  S.rb.words.push_back(Impl::Readback::Cut);
  return I.y10;
}

Usage Tier1Pass::check(uint32_t s) {
  Impl& I = *impl_;
  Impl::Slot& S = I.slot.at(s);
  Usage u;
  if (S.rb.words.empty()) return u;
  const uint32_t* w = static_cast<const uint32_t*>(I.dev.mapRead(S.readback));
  // Null when the frame's submission failed (rhi.h: mapRead refuses its bytes): a device failure, not a refusal.
  if (!w) throw std::runtime_error("Tier1Pass::check: the slot's pool counters cannot be read (the device refused the readback)");
  bool nodes_over = false;
  for (size_t i = 0; i < S.rb.words.size(); ++i) {
    if (S.rb.words[i] == Impl::Readback::Nodes) {
      // A counter's demand: the nodes it issued and the allocations it refused. A tile stripe holds
      // 1/kTileStripes of the pool, so the pool it asks for is its demand that many times.
      const uint64_t issued = uint32_t(w[i] - (S.seeded ? I.counter_seed : 0u));
      const uint64_t refused = uint64_t(w[i + 1]) | uint64_t(w[i + 2]) << 32;
      const uint64_t demand = issued + refused;
      u.nodes = std::max<uint64_t>(u.nodes, I.tile ? demand * detail::kTileStripes : demand);
      u.issued = std::max(u.issued, issued);
      u.refused += refused;
      nodes_over = nodes_over || refused != 0;
    }
    if (S.rb.words[i] == Impl::Readback::Unresolved) u.unresolved = std::max<uint64_t>(u.unresolved, w[i]);
    if (S.rb.words[i] == Impl::Readback::Layers) u.max_layers = std::max(u.max_layers, w[i]);
    if (S.rb.words[i] == Impl::Readback::Cut && w[i] != 0)
      refuse(ir::code("TIER1_LAYERS_EXCEEDED"), "a pixel's transparency list holds more than 4096 fragments, more than the resolve walks");
  }
  // The node pool ran out wherever a counter refused an allocation (node 0 is never allocated, so a
  // band asking for n nodes needs a capacity above n, and refuses one otherwise); the store holds at
  // most its capacity in pixels, judged against the capacity this slot's frame was recorded with
  // (another slot's frame may have grown the pools since).
  const bool store_over = u.unresolved > S.store_cap;
  u.overflow = nodes_over || store_over;
  const uint64_t want = pow2_at_least(u.nodes + u.nodes / 4 + 1);
  // Only a seeded recording refuses below its capacity (Limits::test_counter_seed): it is recorded
  // again with the pools as they are.
  if (nodes_over && S.node_cap == I.node_cap && S.bands == I.bands && want > I.node_cap) {
    const uint64_t most = I.most_nodes();
    if (want <= most) {
      I.node_cap = want;
    } else {
      I.node_cap = most;
      if (I.bands * 2 > I.height)
        refuse(ir::code("TIER1_POOL_EXHAUSTED"), "the A-buffer needs more than one storage binding (" + std::to_string(I.limit) +
                                                   " bytes) for a band of one row: " + std::to_string(u.nodes) + " nodes");
      I.bands *= 2;
    }
    I.dev.destroy(I.nodes);
    I.nodes = nullptr;
    I.nodes = I.buffer(I.node_cap * I.node_bytes, kBufStorage, "tier1.nodes");
  }
  if (store_over && u.unresolved > I.store_cap) {
    const uint64_t most = I.limit / kStoreBytesPerPixel;
    if (u.unresolved > most)
      refuse(ir::code("TIER1_POOL_EXHAUSTED"), "the unresolved-sample store needs " + std::to_string(u.unresolved * kStoreBytesPerPixel) +
                                                 " bytes, more than one storage binding (" + std::to_string(I.limit) + ")");
    I.store_cap = std::min(most, u.unresolved + u.unresolved / 4 + 64);
    I.dev.destroy(I.store);
    I.store = nullptr;
    I.store = I.buffer(I.store_cap * kStoreBytesPerPixel, kBufStorage | kBufCopySrc, "y10.store");
    I.y10.store = I.store;
  }
  return u;
}

}  // namespace palladion::render::tier1
