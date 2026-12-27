#include "palladion/render/view3d/crowd.h"
#include "palladion/render/view3d/bracket.h"

#include <flatbuffers/flatbuffers.h>

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <stdexcept>
#include <string>

#include "palladion/ir/schema.h"
#include "palladion/render/pictures/pictures.h"
#include "palladion/render/regions/context.h"
#include "palladion/render/rows/rows.h"
#include "palladion/render/view3d/shutter.h"
#include "palladion/render/view3d/surfaces.h"
#include "palladion/scene/moments.h"
#include "palladion/shaders/pld_crowd_shaders.h"
#include "shutter_step.h"

namespace palladion::render::view3d {
namespace {
using namespace graph;
using U = std::uint32_t;
using Bytes = std::uint64_t;
using enum gpu::Access;
constexpr U kFold = 32768, kRows = 64;                       // crowd_list.slang's
constexpr U kGroup = 256, kEntries = 1024, kDigits = 256;    // crowd_sort.slang's
constexpr U kCoarse = 4;                                     // px a side of the coarse layer's texels
constexpr U kMostRows = 1u << 22;
constexpr U kCardsInFull = 32768;                             // copies: with more of them the light of opaque ones is known at fewer moments: 13 MB
constexpr float kLargest = .043f;                            // times the focal length, 48 px at 1080 rows: the longest side of an opaque copy that lamps light and that is drawn so
constexpr U kRoom = 1u << 17;                                // for pieces
constexpr float kDense = 5;                                  // CrowdHead's: full pixels are then many enough to be closed

// ---- which draws

using P3 = std::array<double, 3>;
P3 minus(const P3& a, const P3& b) { return {a[0] - b[0], a[1] - b[1], a[2] - b[2]}; }
P3 cross(const P3& a, const P3& b) { return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]}; }
double dot(const P3& a, const P3& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }

std::optional<scene::FlatPicture> flat_mesh(const schema::MeshData& m) {
  if (!m.positions() || !m.indices() || m.indices()->size() != 6 || (m.colors() && m.colors()->size())) return std::nullopt;
  const auto& at = *m.positions();
  const auto& index = *m.indices();
  const auto place = [&](U corner) { const U v = index[corner]; return P3{at[3 * v], at[3 * v + 1], at[3 * v + 2]}; };
  P3 first[3], other{};
  double size = 0;
  for (U k = 0; k < 3; ++k) first[k] = place(k);
  for (U k = 0; k < 3; ++k) size = std::max(size, std::sqrt(dot(minus(first[k], first[0]), minus(first[k], first[0]))));
  const double near = 1e-6 * size;
  const auto same = [&](const P3& a, const P3& b) { const P3 d = minus(a, b); return dot(d, d) <= near * near; };
  // The second triangle has two corners of the first, and one that lies across from the first's third.
  int shared[3] = {-1, -1, -1}, alone = -1;
  U met = 0, fourth = 0;
  for (U k = 3; k < 6; ++k) {
    const P3 p = place(k);
    int is = -1;
    for (int j = 0; j < 3; ++j)
      if (same(p, first[j])) is = j;
    if (is < 0) other = p, fourth = k;
    else if (shared[is] < 0) shared[is] = int(k), ++met;
  }
  if (met != 2 || !fourth) return std::nullopt;
  for (int j = 0; j < 3; ++j)
    if (shared[j] < 0) alone = j;
  const int a = (alone + 1) % 3, b = (alone + 2) % 3;  // so that alone, a, b run as the triangle does
  const P3 across = minus(first[a], first[alone]), up = minus(first[b], first[alone]);
  if (!same({first[alone][0] + across[0] + up[0], first[alone][1] + across[1] + up[1], first[alone][2] + across[2] + up[2]}, other)) return std::nullopt;
  const P3 n = cross(across, up);
  const double area = std::sqrt(dot(n, n));
  if (!(area > 1e-9 * size * size)) return std::nullopt;
  if (m.normals() && m.normals()->size())
    for (U k = 0; k < 6; ++k) {
      const U v = index[k];
      const P3 own{(*m.normals())[3 * v], (*m.normals())[3 * v + 1], (*m.normals())[3 * v + 2]};
      if (std::abs(dot(own, n)) < .999 * area * std::sqrt(dot(own, own))) return std::nullopt;  // it is lit as if it were round
    }
  scene::FlatPicture out;
  for (int k = 0; k < 3; ++k) out.place[0][k] = float(first[alone][k]), out.place[1][k] = float(across[k]), out.place[2][k] = float(up[k]);
  // The second triangle has to be wound as the first is.
  {
    P3 q[3] = {place(3), place(4), place(5)};
    if (dot(cross(minus(q[1], q[0]), minus(q[2], q[0])), n) <= 0) return std::nullopt;
  }
  const flatbuffers::Vector<double>* sets[] = {m.uvs(), m.uvs2()};
  for (int s = 0; s < 2; ++s) {
    if (!sets[s] || !sets[s]->size()) continue;
    const auto uv = [&](U corner, int c) { return (*sets[s])[2 * index[corner] + U(c)]; };
    for (int c = 0; c < 2; ++c) {
      const double o = uv(U(alone), c), x = uv(U(a), c) - o, y = uv(U(b), c) - o;
      const double wide = std::abs(x) + std::abs(y) + 1e-9;
      if (std::abs(uv(fourth, c) - o - x - y) > 1e-5 * wide || std::abs(uv(U(shared[a]), c) - o - x) > 1e-5 * wide || std::abs(uv(U(shared[b]), c) - o - y) > 1e-5 * wide) return std::nullopt;
      out.uv[std::size_t(s)][0][std::size_t(c)] = float(o), out.uv[std::size_t(s)][1][std::size_t(c)] = float(x), out.uv[std::size_t(s)][2][std::size_t(c)] = float(y);
    }
  }
  return out;
}

// What an image shows with its opacity: the largest of those, and how large a square of texels may be over which it runs
// straight, 0 where it is cut off at an edge.
struct Shown {
  float most = 0, soft = 0, own = 0;  // and the mean of them, each by itself
};
Shown measured(U width, U height, std::span<const std::uint8_t> pixels) {
  Shown out;
  bool edge = false;
  double sum = 0, squares = 0;
  for (std::size_t i = 3; i < pixels.size(); i += 4) {
    const double a = pixels[i] / 255.;
    out.most = std::max(out.most, float(a)), sum += a, squares += a * a;
  }
  out.own = sum > 0 ? float(squares / sum) : 0;
  const auto alpha = [&](U x, U y) { return pixels[(std::size_t(y) * width + x) * 4 + 3]; };
  constexpr std::uint8_t kNone = 2;
  for (U x = 0; x < width; ++x) edge = edge || alpha(x, 0) > kNone || alpha(x, height - 1) > kNone;
  for (U y = 0; y < height; ++y) edge = edge || alpha(0, y) > kNone || alpha(width - 1, y) > kNone;
  if (edge || out.most == 0) return out;
  // Its smaller copies, as the texture has them, each held against the picture itself at places all over it.
  std::vector<std::byte> bytes(gpu::textureBytes(pictures::texture(pictures::Kind::Laid, width, height)));
  pictures::write(pictures::Kind::Laid, width, height, pixels, bytes);
  const auto* texels = reinterpret_cast<const std::uint8_t*>(bytes.data());
  // Each is held to be the picture where nobody sees the difference over a dark grey: light is mixed, and codes are compared.
  constexpr float kAway = 4.f / 255, kGrey = .05f;
  const auto light = [](float c) { return c <= .04045f ? c / 12.92f : std::pow((c + .055f) / 1.055f, 2.4f); };
  std::array<std::array<float, 256>, 2> known;  // a code's light, and its share
  for (U c = 0; c < 256; ++c) known[0][c] = light(float(c) / 255), known[1][c] = float(c) / 255;
  using Texel = std::array<float, 4>;
  const auto over = [](const Texel& t) {
    Texel o;
    for (U c = 0; c < 3; ++c) o[c] = 1.055f * std::pow(kGrey * (1 - t[3]) + t[c], 1 / 2.4f) - .055f;
    o[3] = t[3];
    return o;
  };
  const U step = std::max(1u, U(std::sqrt(double(width) * height / 65536)));
  const std::uint8_t* level = texels;
  U w = width, h = height;
  const auto texel = [&](const std::uint8_t* of, U across, U x, U y) {
    const std::uint8_t* t = of + (std::size_t(y) * across + x) * 4;
    return Texel{known[0][t[0]], known[0][t[1]], known[0][t[2]], known[1][t[3]]};
  };
  for (U k = 1; w > 4 && h > 4; ++k) {
    level += std::size_t(w) * h * 4;
    w = std::max(1u, w / 2), h = std::max(1u, h / 2);
    float worst = 0;
    for (U y = step / 2; y < height && worst <= kAway; y += step)
      for (U x = step / 2; x < width; x += step) {
        const float u = std::clamp((float(x) + .5f) / float(width) * float(w) - .5f, 0.f, float(w - 1)), v = std::clamp((float(y) + .5f) / float(height) * float(h) - .5f, 0.f, float(h - 1));
        const U x0 = std::min(U(u), w - 1), y0 = std::min(U(v), h - 1);
        Texel mixed{};
        for (U q = 0; q < 4; ++q) {
          const float fx = u - float(x0), fy = v - float(y0), by = (q & 1 ? fx : 1 - fx) * (q & 2 ? fy : 1 - fy);
          const Texel t = texel(level, w, std::min(x0 + (q & 1), w - 1), std::min(y0 + (q >> 1), h - 1));
          for (U c = 0; c < 4; ++c) mixed[c] += by * t[c];
        }
        const Texel a = over(mixed), b = over(texel(texels, width, x, y));
        for (U c = 0; c < 4; ++c) worst = std::max(worst, std::abs(a[c] - b[c]));
      }
    if (worst > kAway) break;
    out.soft = float(1u << k);
  }
  return out;
}

const Crowd& crowd_of(const void* frame) {
  const auto& c = regions::FrameContext::from(frame).producers.crowd;
  if (!c) throw std::invalid_argument("the frame context holds no crowd (view3d::Crowd)");
  return *c;
}

using M4 = std::array<double, 16>;  // by columns
M4 mul(const M4& a, const M4& b) {
  M4 out{};
  for (int c = 0; c < 4; ++c)
    for (int r = 0; r < 4; ++r)
      for (int k = 0; k < 4; ++k) out[std::size_t(c * 4 + r)] += a[std::size_t(k * 4 + r)] * b[std::size_t(c * 4 + k)];
  return out;
}
// Of an affine matrix.
M4 back(const M4& m) {
  const P3 x{m[0], m[1], m[2]}, y{m[4], m[5], m[6]}, z{m[8], m[9], m[10]}, at{m[12], m[13], m[14]};
  const P3 a = cross(y, z), b = cross(z, x), c = cross(x, y);
  const double v = dot(x, a);
  M4 out{};
  const P3 rows[3] = {a, b, c};
  for (int r = 0; r < 3; ++r) {
    for (int k = 0; k < 3; ++k) out[std::size_t(k * 4 + r)] = rows[r][std::size_t(k)] / v;
    out[std::size_t(12 + r)] = -dot(rows[r], at) / v;
  }
  out[15] = 1;
  return out;
}

// The space of the camera at a moment: right, down and ahead of it in the scene's units, as wide at a distance as the picture
// is with the focal length `focal`, px.
struct Eye {
  M4 from_scene{};
  Eye(const scene::FrameDescription& d, double sixteenths, double height, double focal) {
    const auto& steps = d.view->steps;
    const Bracket k = bracket(steps.size(), d.scene3->middle, sixteenths);
    const scene::EyeBetween eye(steps.size() < 2 ? steps : std::vector<scene::CameraStep>{steps[k.a], steps[k.b]});
    const auto lens = eye.lens(k.at);
    const M4 world = eye.world_from_view(k.at), view = back(world);
    const double unit = std::hypot(world[8], world[9], world[10]), own = height / 2 / std::tan(double(lens.vertical_fov) / 2);
    const double by[3] = {unit * own / focal, -unit * own / focal, -unit};
    for (int c = 0; c < 4; ++c)
      for (int r = 0; r < 3; ++r) from_scene[std::size_t(c * 4 + r)] = view[std::size_t(c * 4 + r)] * by[r];
    from_scene[15] = 1;
  }
};
void put_rows(float (*to)[4], const M4& m) {
  for (int r = 0; r < 3; ++r)
    for (int c = 0; c < 4; ++c) to[r][c] = float(m[std::size_t(c * 4 + r)]);
}
// Beside one another, in about the picture's shape.
std::array<U, 2> beside(U n) { return n == 1 ? std::array{1u, 1u} : n == 4 ? std::array{2u, 2u} : std::array{4u, 4u}; }

// A still frame may name its camera three times (scene::middle_of_still).
bool moves(const scene::FrameDescription& d) {
  const scene::EyeBetween eye(d.view->steps);
  return eye.moves() || eye.zooms() || (d.scene3 && std::ranges::any_of(d.scene3->runs, [](const auto& placed) { return placed.run->steps > 1; }));
}
constexpr bool takes_low(const scene::Draw3& d) { return d.apart() && d.flat->soft > 0; }

}  // namespace

std::shared_ptr<const scene::FlatPicture> FlatPictures::of(const scene::Draw3& d, const ResourceFn& resources) {
  using Kind = schema::SurfaceMapKind;
  if (d.kind != scene::Draw3::Kind::Mesh || !d.copied || d.glass || d.shader || d.color_by || d.lines || d.layers || !d.cut_by.empty() || d.vertex_colors) return nullptr;
  const scene::SurfaceMap *colour = nullptr, *glow = nullptr;
  for (const scene::SurfaceMap& m : d.maps) {
    if (m.kind == Kind::Color && m.alpha == d.translucent && !colour) colour = &m;
    else if (m.kind == Kind::Emission && !glow) glow = &m;
    else return nullptr;
  }
  std::lock_guard lock(m_);
  auto [mesh, is_new] = meshes_.try_emplace(d.mesh);
  if (is_new) {
    const auto bytes = resources(d.mesh);
    if (bytes.size() >= 8 && bytes.size() < FLATBUFFERS_MAX_BUFFER_SIZE) {
      flatbuffers::Verifier v(bytes.data(), bytes.size());
      if (v.VerifyBuffer<schema::MeshData>(nullptr)) mesh->second = flat_mesh(*flatbuffers::GetRoot<schema::MeshData>(bytes.data()));
    }
  }
  if (!mesh->second) return nullptr;
  auto out = std::make_shared<scene::FlatPicture>(*mesh->second);
  if (!colour || !d.translucent) return out;
  auto [image, first] = images_.try_emplace(colour->image);
  if (first) {
    const auto bytes = resources(colour->image);
    flatbuffers::Verifier v(bytes.data(), bytes.size());
    if (bytes.size() >= 8 && v.VerifyBuffer<schema::ImageData>(nullptr))
      if (const auto& i = *flatbuffers::GetRoot<schema::ImageData>(bytes.data()); i.pixels() && i.width() && i.height() && i.pixels()->size() == Bytes(i.width()) * i.height() * 4) {
        const Shown s = measured(i.width(), i.height(), {i.pixels()->data(), i.pixels()->size()});
        image->second = Facts{s.most, s.soft, s.own};
      }
  }
  if (!image->second) return nullptr;
  out->most = image->second->most, out->own = image->second->own;
  // A part of an image has edges that the whole has not, and another image may be finer.
  const auto& uv = out->uv[colour->uv_set ? 1 : 0];
  const auto& t = colour->to_image;
  const auto whole = [&](int row) {
    double lo = 1e30, hi = -1e30;
    for (int c = 0; c < 4; ++c) {
      double at[2];
      for (int k = 0; k < 2; ++k) at[k] = double(uv[0][std::size_t(k)]) + (c & 1 ? uv[1][std::size_t(k)] : 0.f) + (c & 2 ? uv[2][std::size_t(k)] : 0.f);
      const double x = t[std::size_t(row)] * at[0] + t[std::size_t(2 + row)] * at[1] + t[std::size_t(4 + row)];
      lo = std::min(lo, x), hi = std::max(hi, x);
    }
    return std::abs(lo) < 1e-3 && std::abs(hi - 1) < 1e-3;
  };
  if (whole(0) && whole(1) && (!glow || glow->image == colour->image)) out->soft = image->second->soft;
  return out;
}

CrowdNodes add_crowd_on(GraphBuilder& b, const scene::FrameDescription& d, U width, U height, const CrowdView& hides, NodeRef surfaces, NodeRef need, std::optional<NodeRef> glass,
                        const CrowdShares& shares) {
  if (CrowdPlan::of(d, width, height).slices == 1) return add_crowd(b, d, width, height, hides, surfaces, glass, shares);
  const NodeRef then = b.add(kCrowdHides, {Value::of(d.view->hash), Value::of(d.scene3->hash), Value::u32(hides.margin), Value::u32(hides.step), Value::u32(2 * width), Value::u32((glass ? 3 : 2) * height)},
                             {{graph::Input::of(need)}, glass ? std::vector{graph::Input::of(*glass)} : std::vector<graph::Input>{}, {graph::Input::of(surfaces)}});
  CrowdNodes out = add_crowd(b, d, width, height, hides, then, glass ? std::optional(then) : std::nullopt, shares);
  out.hides = then;
  return out;
}

bool has_crowd(const scene::FrameDescription& d) {
  return d.scene3 && std::ranges::any_of(d.scene3->runs, [](const auto& placed) { return placed.run->crowd; });
}

CrowdPlan CrowdPlan::of(const scene::FrameDescription& d, U width, U height, bool parted) {
  CrowdPlan p;
  p.parted = parted;
  bool light = false, shown = false;
  for (const auto& placed : d.scene3->runs)
    for (std::size_t k = 0; placed.run->crowd && k < placed.run->draws.size(); ++k)
      if (const scene::Draw3& draw = placed.run->draws[k]; draw.flat) {
        p.cards = p.cards || !draw.apart();
        (draw.domain == schema::RadiometricDomain::DisplayReferred ? shown : light) = true;
        p.low = p.low || takes_low(draw);
      }
  const bool moving = moves(d);
  p.more = p.light = light, p.shown = shown;
  p.low = p.low && light != shown;  // the layer has room for one kind
  p.slices = moving ? abi::kCrowdPoses - 1 : 1;
  const auto one = beside(p.slices), levels = beside(abi::kCrowdLevels);
  p.size = {width * one[0], height * one[1]};
  p.low_size = {(width + kCoarse - 1) / kCoarse * levels[0], (height + kCoarse - 1) / kCoarse * levels[1]};
  return p;
}

const Crowd& Crowd::of_frame(const void* frame) { return crowd_of(frame); }

std::shared_ptr<const Crowd> Crowd::of(std::shared_ptr<const FrameData> view, const CrowdView& hides) {
  const FrameData& f = *view;
  const scene::FrameDescription& d = *f.source;
  if (!has_crowd(d)) return nullptr;
  const scene::Scene3& s = *d.scene3;
  auto out = std::make_shared<Crowd>();
  out->view = view, out->hides = hides, out->works = rows::works_of(s);
  const CrowdPlan plan = CrowdPlan::of(d, f.width, f.height);
  abi::CrowdHead& h = out->head;
  h.slices = plan.slices, h.poses = h.slices > 1 ? h.slices + 1 : 1;
  const auto one = beside(h.slices), levels = beside(abi::kCrowdLevels);
  h.size[0] = f.width, h.size[1] = f.height, h.beside[0] = one[0], h.beside[1] = one[1];
  h.margin[0] = h.margin[1] = hides.margin;
  h.coarse = plan.low ? kCoarse : 0, h.dense = kDense;
  h.low[0] = (f.width + kCoarse - 1) / kCoarse, h.low[1] = (f.height + kCoarse - 1) / kCoarse, h.low_beside[0] = levels[0], h.low_beside[1] = levels[1];
  const auto& hiding = d.view->steps[std::min<std::size_t>(hides.step, d.view->steps.size() - 1)];
  if (hiding.projection != schema::Projection::Perspective) throw std::invalid_argument("copies of flat pictures: of a camera without perspective they are not drawn apart");
  const double focal = f.height / 2. / std::tan(double(hiding.vertical_fov) / 2);
  h.focal = float(focal), h.middle[0] = f.width / 2.f, h.middle[1] = f.height / 2.f, h.near = hiding.near;
  const auto depth = raster_depth(hiding);
  h.depth[0] = depth[0], h.depth[1] = depth[1];
  put_rows(h.scene, back(Eye(d, 8, f.height, focal).from_scene));
  std::vector<M4> eyes;
  const auto time = [&](U pose) { return h.poses == 1 ? 8. : 16. * pose / (h.poses - 1); };
  for (U p = 0; p < h.poses; ++p) eyes.push_back(Eye(d, time(p), f.height, focal).from_scene);
  Bytes units = 0;
  double count[2] = {}, own[2] = {};  // of those of light, and of those shown
  s.each_draw([&](U i, const scene::Draw3& draw) {
    if (!draw.flat) return;
    const scene::FlatPicture& flat = *draw.flat;
    const eval::RowWork& w = *draw.copied->places;
    const rows::Layout l = rows::layout_of(w);
    Draw& to = out->draws.emplace_back();
    to.scene = i;
    to.work = U(std::ranges::find(out->works, w.hash, [](const auto& x) { return x->hash; }) - out->works.begin());
    abi::CrowdDraw& c = to.draw;
    c = {};
    c.rows = l.rows, c.child = draw.copied->child, c.row_steps = l.steps;
    c.fourths = s.middle && l.steps == 3;
    c.first_unit = U(units), c.units = (l.rows + kRows - 1) / kRows, c.first_pose = U(out->poses.size());
    units += c.units;
    if (units * kRows > kMostRows) throw std::invalid_argument("copies of flat pictures: more than " + std::to_string(kMostRows) + " in one frame");
    std::ranges::copy(draw.copied->own, c.own);
    if (std::ranges::any_of(c.own, [](U k) { return k != UINT32_MAX; }))
      to.values = U(std::ranges::find(out->works, draw.copied->looks->hash, [](const auto& x) { return x->hash; }) - out->works.begin());
    const abi::Look look = look_of(draw);
    std::ranges::copy(look.base, c.base), std::ranges::copy(look.emission, c.emission), std::ranges::copy(look.params, c.params);
    const bool display = draw.domain == schema::RadiometricDomain::DisplayReferred;
    (display ? out->shown : out->light) = true;
    count[display] += l.rows, own[display] += double(l.rows) * (draw.apart() ? look.base[3] * flat.own : 1);
    for (U p = 0; p < h.poses; ++p) {
      abi::CrowdPose& pose = out->poses.emplace_back();
      const Bracket at = bracket(draw.model.size(), s.middle, time(p));
      const M4 model = draw.model.size() < 2 ? scene::Between(draw.model[0], draw.model[0]).at(4) : scene::Between(draw.model[at.a], draw.model[at.b]).at(at.at);
      M4 here = model;
      for (int k = 0; k < 3; ++k) here[std::size_t(12 + k)] -= s.origin[std::size_t(k)];
      put_rows(pose.over, mul(eyes[p], here));
      const auto wide = [](const scene::Mat4& m) { M4 o; std::copy(m.begin(), m.end(), o.begin()); return o; };
      const auto& below = draw.copied->below;
      const Bracket b = bracket(below.size(), s.middle, time(p));
      const M4 under = below.empty() ? M4{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1} : below.size() < 2 ? wide(below[0]) : scene::Between(wide(below[b.a]), wide(below[b.b])).at(b.at);
      float* const parts[3] = {pose.corner, pose.across, pose.up};
      for (std::size_t q = 0; q < 3; ++q)
        for (std::size_t r = 0; r < 3; ++r) {
          double v = q == 0 ? under[12 + r] : 0;
          for (std::size_t k = 0; k < 3; ++k) v += under[k * 4 + r] * flat.place[q][k];
          parts[q][r] = float(v);
        }
    }
  });
  out->cards = plan.cards;
  h.holds = (out->light ? abi::kHoldsLight : 0) | (out->shown ? abi::kHoldsShown : 0) | (plan.more ? abi::kHoldsSecond : 0);
  h.own = count[0] > 0 ? float(own[0] / count[0]) : 0, h.own_shown = count[1] > 0 ? float(own[1] / count[1]) : 0;
  const auto& lit = f.view3d.steps;
  h.exposure = lit[std::min<std::size_t>(hides.step, lit.size() - 1)].exposure;
  h.largest = kLargest * h.focal;
  h.draws = U(out->draws.size()), h.units = U(units), h.rows = U(units) * kRows;
  h.card_light = !out->cards ? 0 : h.rows <= kCardsInFull ? 8 : h.rows <= 4 * kCardsInFull ? 2 : 1;
  // No more than every copy in every square.
  h.room = U((std::min<Bytes>(kRoom, Bytes(h.rows) * ((f.width + 7) / 8) * ((f.height + 7) / 8)) + kRows - 1) / kRows * kRows);
  return out;
}

namespace {

Cost texels(Bytes each) {
  Cost c;
  c.fixed = Cost::Fs::fs(20'000'000), c.counts = {{"texels", Cost::Fs::fs(each)}};
  return c;
}

// ---- engine.crowd.list
namespace list {
enum Slot : U { Initial, Poses, Draws, Pairs, Pairs2, Table, Sums, Pieces, Ranks, Slots };
enum Pass : U { Initialize, Keys, Room, Cut, FirstSort };
enum Sorting : U { Count, Blocks, Before, Move, Sorts };
constexpr U kRounds = 4, Records = FirstSort + kRounds * Sorts, Arguments = Records + 1;
struct Push {
  Bytes head, poses, draws, pairs, copies, pieces, ranks, seen, taken;
  U base, end;
};
struct SortPush {
  Bytes from, to, table, sums;
  U n, shift;
};
static_assert(sizeof(Push) == shaders::push::crowd_list::gPush::size && sizeof(SortPush) == shaders::push::crowd_sort::gPush::size);

Bytes groups(const Crowd& c) { return (Bytes(c.records()) + kGroup - 1) / kGroup; }
Bytes blocks(const Crowd& c) { return (kDigits * groups(c) + kEntries - 1) / kEntries; }

Fragment plan(const NodeShape& node) {
  constexpr U cs = gpu::kStageCompute, copy = gpu::kStageCopy;
  constexpr auto stream = gpu::Memory::Stream;
  constexpr auto bytes = gpu::SlotKind::Bytes;
  Fragment f;
  f.cpu = true;
  f.slots = {{"initial", bytes, stream}, {"poses", bytes, stream}, {"draws", bytes, stream}, {"pairs"}, {"other pairs"}, {"table"}, {"sums"}, {"pieces"}, {"ranks"}};
  const auto own = [](U slot, gpu::Access a) { return UseTemplate{SlotRef::own(slot), a, cs}; };
  const auto out = [](U component, gpu::Access a) { return UseTemplate{SlotRef::output(Port::Main, component), a, cs}; };
  const auto pass = [&](std::string name, std::vector<UseTemplate> uses, const char* axis, Bytes unit) {
    PassTemplate p;
    p.name = std::move(name), p.uses = std::move(uses);
    p.cost.emplace();
    p.cost->fixed = Cost::Fs::fs(25'000'000'000), p.cost->unit = Cost::Fs::fs(unit);  // provisional: engine.copies'
    if (axis) p.cut = CutAxis{axis, 1, std::nullopt};
    f.passes.push_back(std::move(p));
  };
  const auto with_rows = [&](std::vector<UseTemplate> uses) {
    for (U k = 0; k < node.inputs[0].size(); ++k) uses.push_back({SlotRef::input(0, std::int32_t(k)), Read, cs});
    return uses;
  };
  {
    PassTemplate p;
    p.name = "crowd.initialize", p.kind = gpu::PassKind::Copy;
    p.uses = {{SlotRef::own(Initial), Read, copy}, {SlotRef::output(Port::Main, CrowdListHead), Write, copy}};
    f.passes.push_back(std::move(p));
  }
  pass("crowd.keys", with_rows({out(CrowdListHead, ReadWrite), own(Poses, Read), own(Draws, Read), own(Pairs, Write), own(Ranks, Write), out(CrowdListTaken, Write)}), "units", 60'000'000);
  pass("crowd.room", {out(CrowdListHead, Read), own(Pairs, Write)}, nullptr, 0);
  pass("crowd.pieces", with_rows({out(CrowdListHead, ReadWrite), own(Poses, Read), own(Draws, Read), own(Pairs, ReadWrite), own(Pieces, Write)}), "units", 60'000'000);
  for (U round = 0; round < kRounds; ++round) {
    const U from = round % 2 ? Pairs2 : Pairs, to = round % 2 ? Pairs : Pairs2;
    pass("crowd.count", {own(from, Read), own(Table, Write)}, nullptr, 0);
    pass("crowd.blocks", {own(Table, Read), own(Sums, Write)}, nullptr, 0);
    pass("crowd.before", {own(Table, ReadWrite), own(Sums, Read)}, nullptr, 0);
    pass("crowd.move", {own(from, Read), own(Table, Read), own(to, Write)}, nullptr, 0);
  }
  pass("crowd.write", with_rows({out(CrowdListHead, ReadWrite), own(Poses, Read), own(Draws, Read), own(Pairs, Read), own(Pieces, Read), own(Ranks, Read), out(CrowdListCopies, Write), out(CrowdListSeen, Write)}), "records", 60'000'000);
  pass("crowd.arguments", {out(CrowdListHead, ReadWrite), own(Pairs, Read)}, nullptr, 0);
  f.passes[Keys].table = f.passes[Cut].table = f.passes[Records].table = Draws;
  return f;
}

Sizes sizes(const SizeContext& c) {
  Sizes s;
  try {
    const Crowd& all = crowd_of(c.frame);
    if (c.slot_bytes_limit && all.copy_bytes() > c.slot_bytes_limit)
      s.error = "engine.crowd.list: the copies need " + std::to_string(all.copy_bytes()) + " bytes as one buffer; the device binds at most " + std::to_string(c.slot_bytes_limit);
    if (c.nodes.front()->inputs[0].size() != all.works.size()) s.error = "engine.crowd.list: the frame's rows are not the node's inputs";
    if (!s.error.empty()) return s;
    const Bytes rows = std::max<Bytes>(all.records(), 1);
    s.counts = {{"units", std::max(all.head.units, 1u), std::nullopt}, {"records", U((rows + kRows - 1) / kRows), std::nullopt}};
    s.slots = {all.head_bytes(), std::max<std::size_t>(all.poses.size(), 1) * sizeof(abi::CrowdPose), all.draws.size() * sizeof(abi::CrowdDraw),
               8 * rows, 8 * rows, 4 * 2 * kDigits * std::max<Bytes>(groups(all), 1), 4 * std::max<Bytes>(blocks(all), 1), 8 * std::max<Bytes>(all.head.room, 1), 4 * std::max<Bytes>(all.head.rows, 1)};
  } catch (const std::exception& e) {
    s.error = e.what();
  }
  return s;
}

void upload(const CpuContext& c) {
  const Crowd& all = crowd_of(c.frame);
  const FrameData& f = *all.view;
  std::byte* to = c.stream[Initial].data();
  abi::CrowdHead head = all.head;
  head.between = regions::FrameContext::from(c.frame).producers.view->between();
  std::memcpy(to, &head, sizeof head);
  std::memset(to + sizeof head, 0, sizeof(abi::CrowdFound));
  to += sizeof head + sizeof(abi::CrowdFound);
  for (const Crowd::Draw& d : all.draws) {
    const scene::Draw3& draw = f.source->scene3->draw(d.scene);
    abi::CrowdWear w{};
    w.flags = look_of(draw).meta[0] & 0xFFFu;
    if (!draw.double_sided) w.flags |= abi::kCrowdOneSided;
    w.draw = d.scene;
    if (!draw.apart()) w.flags |= abi::kCrowdOpaque;
    w.most = draw.flat->most, w.soft = all.head.coarse ? draw.flat->soft : 0;
    ir::Hash shown{};
    for (std::size_t k = 0; k < draw.maps.size(); ++k) {
      const scene::SurfaceMap& m = draw.maps[k];
      const auto image = f.image_of(d.scene, k);
      const bool colour = m.kind == schema::SurfaceMapKind::Color;
      if (colour) w.flags |= abi::kCrowdPicture, w.picture = image.image, w.read = image.sampler, shown = m.image;
      else w.flags |= abi::kCrowdGlow, w.glow = image.image, w.read_glow = image.sampler;
      const auto& uv = draw.flat->uv[m.uv_set ? 1 : 0];
      for (std::size_t row = 0; row < 2; ++row) {
        float* const at = colour ? (row ? w.v : w.u) : (row ? w.v2 : w.u2);
        const auto& t = m.to_image;
        at[0] = t[row] * uv[1][0] + t[2 + row] * uv[1][1], at[1] = t[row] * uv[2][0] + t[2 + row] * uv[2][1], at[2] = t[row] * uv[0][0] + t[2 + row] * uv[0][1] + t[4 + row];
      }
      // How many texels its two sides are long.
      float* const u = colour ? w.u : w.u2;
      float* const v = colour ? w.v : w.v2;
      const float sides[2] = {std::hypot(u[0] * float(image.width), v[0] * float(image.height)), std::hypot(u[1] * float(image.width), v[1] * float(image.height))};
      u[3] = sides[0], v[3] = sides[1];
    }
    // The light that it gives off by the image that it wears is read with it.
    if ((w.flags & abi::kCrowdGlow) && (w.flags & abi::kCrowdPicture) && w.glow == w.picture && w.read == w.read_glow && std::equal(w.u, w.u + 4, w.u2) && std::equal(w.v, w.v + 4, w.v2))
      w.flags = (w.flags & ~abi::kCrowdGlow) | abi::kCrowdSame;
    std::memcpy(to, &w, sizeof w), to += sizeof w;
  }
  if (!all.poses.empty()) std::memcpy(c.stream[Poses].data(), all.poses.data(), all.poses.size() * sizeof(abi::CrowdPose));
}

void record(RecordContext& c) {
  const Crowd& all = crowd_of(c.frame);
  const U pass = c.template_index;
  if (pass == Initialize) {
    c.list.copy(c.pass, 0, 0, all.head_bytes());
    return;
  }
  auto* e = c.open();
  if (!e) return;
  const auto address = [&](SlotRef slot) {
    const auto it = std::ranges::find(c.tmpl.uses, slot, &UseTemplate::slot);
    return it == c.tmpl.uses.end() ? Bytes(0) : e->address(c.uses[std::size_t(it - c.tmpl.uses.begin())][0]);
  };
  if (pass >= FirstSort && pass < Records) {
    const U round = (pass - FirstSort) / Sorts, what = (pass - FirstSort) % Sorts;
    const SortPush push{address(SlotRef::own(round % 2 ? Pairs2 : Pairs)), address(SlotRef::own(round % 2 ? Pairs : Pairs2)), address(SlotRef::own(Table)), address(SlotRef::own(Sums)), all.records(), 8 * round};
    const Bytes n = what == Count || what == Move ? groups(all) : blocks(all);
    if (n) e->dispatch(c.pipelines[3 + what], &push, sizeof push, U(n));
    return e->end();
  }
  Push push{address(SlotRef::output(Port::Main, CrowdListHead)), address(SlotRef::own(Poses)), 0, address(SlotRef::own(Pairs)), address(SlotRef::output(Port::Main, CrowdListCopies)), address(SlotRef::own(Pieces)), address(SlotRef::own(Ranks)),
            address(SlotRef::output(Port::Main, CrowdListSeen)), address(SlotRef::output(Port::Main, CrowdListTaken)), U(c.chunk.begin), U(c.chunk.end)};
  if (pass == Arguments || pass == Room) {
    const U n = pass == Room ? all.head.room / kRows : 1;
    if (n) e->dispatch(c.pipelines[pass == Room ? 7 : 2], &push, sizeof push, n);
    return e->end();
  }
  const TableRow row = c.table(*e);
  if (row.bytes.empty()) return;  // the recording is refused
  const auto rows_at = [&](U work) { return address(SlotRef::input(0, std::int32_t(work))); };
  for (std::size_t i = 0; i < all.draws.size(); ++i) {
    const auto& d = all.draws[i];
    abi::CrowdDraw to = d.draw;
    const rows::Layout l = rows::layout_of(*all.works[d.work]);
    const Bytes at = rows_at(d.work);
    to.which = at + 4 * l.which, to.matrices = at + 4 * l.matrices;
    if (d.values != UINT32_MAX) {
      const rows::Layout of = rows::layout_of(*all.works[d.values]);
      to.values = rows_at(d.values);
      for (U& own : to.own)
        if (own != UINT32_MAX) own = U(of.kept.at(own));
    }
    to.which_stride = U(l.which_of(1) - l.which), to.matrix_stride = U(l.matrices_of(1) - l.matrices);
    std::memcpy(row.bytes.data() + i * sizeof to, &to, sizeof to);
  }
  push.draws = row.address;
  const U count = all.head.units ? push.end - push.base : 0;
  if (count) e->dispatch(c.pipelines[pass == Keys ? 0 : pass == Cut ? 8 : 1], &push, sizeof push, std::min(count, kFold), (count + kFold - 1) / kFold);
  e->end();
}
}  // namespace list

// ---- what draws
struct DrawPush {
  Bytes head, copies;
  U batch, flags;
  Bytes about, light, solids, then, low, parts;
};
static_assert(sizeof(DrawPush) == shaders::push::crowd_draw::gPush::size);
struct LayPush {
  U both, pad;
  Bytes light, shown = 0, under = 0, under_shown = 0;
};
static_assert(sizeof(LayPush) == shaders::push::crowd_lay::gPush::size);
struct SolidsPush {
  Bytes head, about, depth, low, sums;
};
static_assert(sizeof(SolidsPush) == shaders::push::crowd_solids::gPush::size);
constexpr U kWhole = UINT32_MAX, kNearestFlag = 1, kCoarseFlag = 2, kUnderLow = 4, kBoth = 8, kParted = 16, kHides = 32;

// The handles of the draws' images were written before the recording: it holds them.
bool holds_images(RecordContext& c) {
  const auto& residents = crowd_of(c.frame).view->residents();
  return !residents || residents->pin(c).size() == residents->size();
}

gpu::RenderPipelineDesc pipeline(const char* fragment, U targets, bool shut = false) {
  gpu::RenderPipelineDesc p;
  p.module = shaders::crowd_draw(), p.vertex = shut ? "vsShut" : "vsCrowd", p.fragment = fragment, p.label = std::string("crowd.") + fragment;
  for (U k = 0; k < targets; ++k) p.colors.push_back({gpu::Format::RGBA16Float, true, gpu::BlendFactor::DstAlpha, gpu::BlendFactor::One});
  return p;
}

// A pass whose targets begin with nothing in them, through which all comes; `depth` is there already.
gpu::PassEncoder* open_clear(RecordContext& c, U targets, std::optional<SlotRef> depth, bool own) {
  std::array<gpu::Attachment, 5> all;
  U n = 0;
  if (depth) all[n].use = c.use(*depth), all[n].load = true, all[n++].store = false;
  for (U k = 0; k < targets; ++k) all[n].use = c.use(own ? SlotRef::own(k) : SlotRef::output(Port::Main, k)), all[n++].clear[3] = 1;
  return c.list.render(c.pass, std::span<const gpu::Attachment>(all).first(n));
}

constexpr U kLight = 1;  // engine.crowd.light's port of all that draws

namespace low {
enum Slot : U { Levels };
enum Pass : U { Draw, Sum };
Fragment plan() {
  constexpr U cs = gpu::kStageCompute, vf = gpu::kStageVertex | gpu::kStageFragment;
  Fragment f;
  f.slots = {{"levels", gpu::SlotKind::Texture, gpu::Memory::Scratch, gpu::Format::RGBA16Float, gpu::kTexColorTarget | gpu::kTexSampled}};
  const auto listed = [](U component, U stages) { return UseTemplate{SlotRef::input(0, 0, component), Read, stages}; };
  PassTemplate draw, sum;
  draw.name = "crowd.low", draw.kind = gpu::PassKind::Render;
  draw.uses = {listed(CrowdListHead, vf | gpu::kStageIndirect), listed(CrowdListCopies, gpu::kStageVertex), {SlotRef::input(kLight), Read, gpu::kStageVertex}, {SlotRef::own(Levels), Write, gpu::kStageColorTarget}};
  sum.name = "crowd.sums";
  sum.uses = {listed(CrowdListHead, cs), {SlotRef::own(Levels), Read, cs}, {SlotRef::output(), Write, cs}};
  draw.cost = sum.cost = texels(400'000);
  f.passes = {std::move(draw), std::move(sum)};
  return f;
}
Sizes sizes(const SizeContext&) {
  Sizes s;
  s.slots = {0};
  return s;
}
void record(RecordContext& c) {
  const Crowd& all = crowd_of(c.frame);
  auto* e = c.template_index == Draw ? open_clear(c, 1, {}, true) : c.open();
  if (!e) return;
  const SlotRef head = SlotRef::input(0, 0, CrowdListHead);
  if (c.template_index == Draw) {
    if (holds_images(c)) {
      const DrawPush push{c.address(*e, head), c.address(*e, SlotRef::input(0, 0, CrowdListCopies)), kWhole, kCoarseFlag, 0, c.address(*e, SlotRef::input(kLight)), 0, 0, 0, 0};
      e->drawIndirect(c.pipelines[0], &push, sizeof push, c.use(head), sizeof(abi::CrowdHead) + offsetof(abi::CrowdFound, low));
    }
  } else {
    const SolidsPush push{c.address(*e, head), 0, 0, c.handle(*e, SlotRef::own(Levels)), c.handle(*e, SlotRef::output())};
    e->dispatch(c.pipelines[1], &push, sizeof push, (all.head.low[0] + 7) / 8, (all.head.low[1] + 7) / 8);
  }
  e->end();
}
}  // namespace low

namespace sharp {
enum Slot : U { Depth, About };
enum Pass : U { NearFar, Nearest, Front, FirstBatch, Laid = FirstBatch + 2 * abi::kCrowdBatches };  // then what closes full pixels and what draws, for each batch
enum Pipe : U { NearFarOf, NearestOf, FrontOf, ShutOf, BehindOf, LaidOf };
constexpr U kPort = 2, kSolids = 3, kCards = 4, kParts = 5;
bool there(const NodeShape& n, U port) { return port < n.inputs.size() && !n.inputs[port].empty() && n.inputs[port][0].from != InputShape::From::Absent; }
bool there(const Node& n, U port) { return port < n.inputs.size() && !n.inputs[port].empty() && n.inputs[port][0].from != Input::From::Absent; }

std::array<U, 2> squares(const Crowd& c) { return {(c.head.size[0] + 7) / 8, (c.head.size[1] + 7) / 8}; }
Bytes about_bytes(const Crowd& c) { return Bytes(8) * squares(c)[0] * squares(c)[1]; }

Fragment plan(const NodeShape& node, bool more, bool parted) {
  constexpr U cs = gpu::kStageCompute, fs = gpu::kStageFragment, vf = gpu::kStageVertex | fs;
  Fragment f;
  f.slots = {{"nearest", gpu::SlotKind::Texture, gpu::Memory::Scratch, gpu::Format::Depth32Float, gpu::kTexDepthTarget}, {"about"}};
  const auto head = [](U stages) { return UseTemplate{SlotRef::input(0, 0, CrowdListHead), Read, stages}; };
  const bool cards = there(node, kCards), solids = there(node, kSolids) || cards, under = there(node, kPort), then = cards || (solids && node.inputs[kSolids][0].form == kCrowdHidesForm);
  const U hides = cards ? kCards : kSolids;  // they are nearer than what is solid where they hide it
  const auto pass = [&](std::string name, gpu::PassKind kind, std::vector<UseTemplate> uses, Bytes texel) {
    PassTemplate p;
    p.name = std::move(name), p.kind = kind, p.uses = std::move(uses);
    p.cost = texels(texel);
    f.passes.push_back(std::move(p));
  };
  if (solids && !then) pass("crowd.about", gpu::PassKind::Compute, {head(cs), {SlotRef::input(kSolids, 0, DrawnDepth), Read, cs}, {SlotRef::own(About), Write, cs}}, 50'000);
  const auto drawn = [&](std::vector<UseTemplate> uses) {
    std::vector<UseTemplate> all{head(vf | gpu::kStageIndirect), {SlotRef::input(0, 0, CrowdListCopies), Read, gpu::kStageVertex}, {SlotRef::input(kLight), Read, vf}};
    all.insert(all.end(), uses.begin(), uses.end());
    return all;
  };
  const auto lit = [&](gpu::Access target, gpu::Access depth) {
    std::vector<UseTemplate> uses{{SlotRef::own(Depth), depth, gpu::kStageDepthTarget}};
    for (U k = 0; k < (1u + more) * (1u + parted); ++k) uses.push_back({SlotRef::output(Port::Main, k), target, gpu::kStageColorTarget});
    if (then) uses.push_back({SlotRef::input(hides, 0, HidesThen), Read, fs}), uses.push_back({SlotRef::input(hides, 0, HidesAbout), Read, fs});
    else if (solids) uses.push_back({SlotRef::input(kSolids, 0, DrawnDepth), Read, fs}), uses.push_back({SlotRef::own(About), Read, fs});
    if (under) uses.push_back({SlotRef::input(kPort), Read, fs});
    if (parted && !then) uses.push_back({SlotRef::input(kParts, 0, GlassNear), Read, fs});
    return drawn(std::move(uses));
  };
  pass("crowd.nearest", gpu::PassKind::Render, drawn({{SlotRef::own(Depth), Write, gpu::kStageDepthTarget}}), 300'000);
  pass("crowd.front", gpu::PassKind::Render, lit(Write, Read), 800'000);
  for (U b = 0; b < abi::kCrowdBatches; ++b) {
    pass("crowd.shut", gpu::PassKind::Render, {head(vf | gpu::kStageIndirect), {SlotRef::own(Depth), ReadWrite, gpu::kStageDepthTarget}, {SlotRef::output(Port::Main, 0), Read, fs}, {SlotRef::input(kLight), Read, fs}}, 50'000);
    pass("crowd.behind", gpu::PassKind::Render, lit(ReadWrite, Read), 800'000);
  }
  if (cards) {
    const bool both = node.inputs[kCards][0].form == cards_form(true, parted);
    std::vector<UseTemplate> uses;
    for (U k = 0; k < (1u + both) * (1u + parted); ++k) uses.push_back({SlotRef::input(kCards, 0, CardsSlabs + k), Read, fs});
    for (U k = 0; k < (1u + more) * (1u + parted); ++k) uses.push_back({SlotRef::output(Port::Main, k), ReadWrite, gpu::kStageColorTarget});
    pass("crowd.laid", gpu::PassKind::Render, std::move(uses), 100'000);
  }
  return f;
}
Sizes sizes(const SizeContext& c) {
  Sizes s;
  const Crowd& all = crowd_of(c.frame);
  const bool cards = there(*c.nodes.front(), kCards), solids = there(*c.nodes.front(), kSolids) || cards, parted = there(*c.nodes.front(), kParts);
  if (all.head.slices > 1 && parted && !solids) s.error = "engine.crowd: what parts copies in a shutter comes with what hides them (engine.crowd.hides)";
  s.slots = {0, solids && all.head.slices == 1 ? about_bytes(all) : 8};
  s.extents = {{0, 0}, {0, 0}};
  return s;
}
void record(RecordContext& c, bool more) {
  const Crowd& all = crowd_of(c.frame);
  const bool cards = there(*c.nodes.front(), kCards), solids = there(*c.nodes.front(), kSolids) || cards, under = there(*c.nodes.front(), kPort), parted = there(*c.nodes.front(), kParts), then = solids && all.head.slices > 1;
  const U hides = cards ? kCards : kSolids, pass = c.template_index + (solids && !then ? 0 : 1);
  auto* e = pass == Front ? open_clear(c, (1 + more) * (1 + parted), SlotRef::own(Depth), false) : c.open();
  if (!e) return;
  const SlotRef head = SlotRef::input(0, 0, CrowdListHead), depth = SlotRef::input(kSolids, 0, DrawnDepth);
  if (pass == NearFar) {
    const SolidsPush push{c.address(*e, head), c.address(*e, SlotRef::own(About)), c.handle(*e, depth), 0, 0};
    e->dispatch(c.pipelines[NearFarOf], &push, sizeof push, (squares(all)[0] + 7) / 8, (squares(all)[1] + 7) / 8);
    return e->end();
  }
  if (pass == Laid) {
    const auto slab = [&](bool under_, bool shown) { return c.handle(*e, SlotRef::input(kCards, 0, card_slab(parted, under_, shown))); };
    const bool both = all.light && all.shown;
    LayPush push{both, 0, slab(false, false)};
    if (both) push.shown = slab(false, true);
    if (parted) push.under = slab(true, false);
    if (both && parted) push.under_shown = slab(true, true);
    e->draw(c.pipelines[LaidOf], &push, sizeof push, 3);
    return e->end();
  }
  constexpr Bytes found = sizeof(abi::CrowdHead);
  const U batch = pass < FirstBatch ? 0 : (pass - FirstBatch) / 2;
  if (pass >= FirstBatch && (pass - FirstBatch) % 2 == 0) {
    const DrawPush push{c.address(*e, head), 0, 0, 0, 0, c.address(*e, SlotRef::input(kLight)), 0, 0, c.handle(*e, SlotRef::output(Port::Main, 0)), 0};
    e->drawIndirect(c.pipelines[ShutOf], &push, sizeof push, c.use(head), found + offsetof(abi::CrowdFound, shut) + 16 * Bytes(batch));
    return e->end();
  }
  if (holds_images(c)) {
    const bool nearest = pass == Nearest, whole = nearest || pass == Front;
    DrawPush push{c.address(*e, head), c.address(*e, SlotRef::input(0, 0, CrowdListCopies)), whole ? kWhole : batch, 0, 0, c.address(*e, SlotRef::input(kLight)), 0, 0, 0, 0};
    push.flags = (nearest ? kNearestFlag : 0) | (under ? kUnderLow : 0) | (all.light && all.shown ? kBoth : 0) | (parted ? kParted : 0) | (solids ? kHides : 0);
    if (!nearest) {
      if (then) push.about = c.address(*e, SlotRef::input(hides, 0, HidesAbout)), push.then = c.handle(*e, SlotRef::input(hides, 0, HidesThen));
      else if (solids) push.about = c.address(*e, SlotRef::own(About)), push.solids = c.handle(*e, depth);
      if (under) push.low = c.handle(*e, SlotRef::input(kPort));
      if (parted && !then) push.parts = c.handle(*e, SlotRef::input(kParts, 0, GlassNear));
    }
    e->drawIndirect(c.pipelines[nearest ? NearestOf : whole ? FrontOf : BehindOf], &push, sizeof push, c.use(head),
                    found + (whole ? offsetof(abi::CrowdFound, all) : offsetof(abi::CrowdFound, behind) + 16 * Bytes(batch)));
  }
  e->end();
}
}  // namespace sharp

void require(bool ok, const std::string& error) {
  if (!ok) throw std::logic_error("crowd: " + error);
}
}  // namespace

std::string crowd_kind(bool more, bool parted) { return std::string(kCrowd) + (more ? ".more" : "") + (parted ? ".parted" : ""); }
std::string crowd_form(bool more, bool parted) { return std::string("crowd") + (more ? "_more" : "") + (parted ? "_parted" : "") + ".v1"; }
std::string cards_kind(bool both, bool parted) { return std::string(kCrowdCards) + (both ? ".both" : "") + (parted ? ".parted" : ""); }
std::string cards_form(bool both, bool parted) { return std::string("crowd_cards") + (both ? "_both" : "") + (parted ? "_parted" : "") + ".v1"; }

namespace {
U each_unit(const scene::Scene3& s, const auto& of) {
  U units = 0;
  s.each_draw([&](U i, const scene::Draw3& draw) {
    if (draw.flat) of(i, units), units += (rows::layout_of(*draw.copied->places).rows + kRows - 1) / kRows;
  });
  return units;
}
}  // namespace
std::vector<std::pair<U, U>> crowd_units(const scene::Scene3& s) {
  std::vector<std::pair<U, U>> out;
  each_unit(s, [&](U draw, U unit) { out.emplace_back(draw, unit); });
  return out;
}
U crowd_rows(const scene::Scene3& s) { return kRows * each_unit(s, [](U, U) {}); }

NodeRef add_crowd_list(GraphBuilder& b, const scene::FrameDescription& d, const CrowdView& hides) {
  std::vector<graph::Input> rows;
  for (const auto& w : rows::works_of(*d.scene3)) rows.push_back(graph::Input::of(b.add(rows::kKind, {Value::of(w->hash)})));
  return b.add(kCrowdList, {Value::of(d.view->hash), Value::of(d.scene3->hash), Value::u32(hides.margin), Value::u32(hides.step)}, {std::move(rows)});
}

CrowdNodes add_crowd(GraphBuilder& b, const scene::FrameDescription& d, U width, U height, const CrowdView& hides, std::optional<NodeRef> solids, std::optional<NodeRef> parts, const CrowdShares& shares) {
  const CrowdPlan plan = CrowdPlan::of(d, width, height, parts.has_value());
  const Params what{Value::of(d.view->hash), Value::of(d.scene3->hash), Value::u32(hides.margin), Value::u32(hides.step)};
  const auto sized = [&](const std::array<U, 2>& size) {
    Params p = what;
    p.push_back(Value::u32(size[0])), p.push_back(Value::u32(size[1]));
    return p;
  };
  CrowdNodes out;
  out.list = add_crowd_list(b, d, hides);
  const graph::Input list = graph::Input::of(out.list);
  std::vector<graph::Input> arrives;
  if (plan.light && shares)
    for (const NodeRef n : shares(b, out.list)) arrives.push_back(graph::Input::of(n));
  const graph::Input light = graph::Input::of(b.add(kCrowdLight, what, {{list}, std::move(arrives)}));
  if (plan.low) out.low = b.add(kCrowdLow, sized(plan.low_size), {{list}, {light}});
  const auto maybe = [](const std::optional<NodeRef>& n) { return n ? std::vector{graph::Input::of(*n)} : std::vector<graph::Input>{}; };
  if (plan.cards) {
    if (plan.slices == 1) throw std::invalid_argument("copies of flat pictures: opaque ones are drawn so where something moves");
    out.cards = b.add(cards_kind(plan.light && plan.shown, plan.parted), sized({plan.size[0], plan.size[1] / 2 * (plan.parted ? 3 : 2)}), {{list}, {light}, maybe(out.low), maybe(solids)});
  }
  std::vector<std::vector<graph::Input>> inputs{{list}, {light}, maybe(out.low), maybe(solids), maybe(out.cards)};
  if (plan.parted) inputs.push_back(maybe(parts));
  out.crowd = b.add(crowd_kind(plan.more, plan.parted), sized(plan.size), std::move(inputs));
  return out;
}

void ensure_crowd_list_form(Registry& r) {
  if (r.form(kCrowdListForm)) return;
  std::string error;
  const auto bytes = [](const char* name, U record) { return Component{name, gpu::SlotKind::Bytes, gpu::Format::Undefined, 0, record}; };
  require(r.add_form({kCrowdListForm, {bytes("head", 16), bytes("copies", 4), bytes("seen", 4), bytes("taken", 8)}, ""}, &error), error);
}

void register_crowd_kinds(Registry& r) {
  if (r.kind(kCrowdList)) return;
  ensure_crowd_list_form(r);
  std::string error;
  rows::ensure_form(r);
  const auto bytes = [](const char* name, U record) { return Component{name, gpu::SlotKind::Bytes, gpu::Format::Undefined, 0, record}; };
  const auto texture = [](const char* name, U more) { return Component{name, gpu::SlotKind::Texture, gpu::Format::RGBA16Float, gpu::kTexSampled | gpu::kTexCopySrc | more}; };
  require(r.add_form({kCrowdLightForm, {bytes("light", 4)}, ""}, &error), error);
  require(r.add_form({kCrowdLowForm, {texture("sums", gpu::kTexStorage)}, ""}, &error), error);
  Component then = texture("then", gpu::kTexStorage | gpu::kTexCopyDst);
  then.format = gpu::Format::RG32Float;
  require(r.add_form({kCrowdHidesForm, {then, bytes("about", 8)}, ""}, &error), error);
  for (const bool more : {false, true})
    for (const bool parted : {false, true}) {
      std::vector<Component> slabs;
      for (const char* name : {"light", "second", "under", "under_second"})
        if ((more || !std::string(name).ends_with("second")) && (parted || !std::string(name).starts_with("under"))) slabs.push_back(texture(name, gpu::kTexColorTarget));
      require(r.add_form({crowd_form(more, parted), std::move(slabs), ""}, &error), error);
    }
  for (const bool both : {false, true})
    for (const bool parted : {false, true}) {
      std::vector<Component> parts{then, bytes("about", 8), texture("light", gpu::kTexStorage)};
      if (parted) parts.push_back(texture("under", gpu::kTexStorage));
      if (both) parts.push_back(texture("shown", gpu::kTexStorage));
      if (both && parted) parts.push_back(texture("under_shown", gpu::kTexStorage));
      require(r.add_form({cards_form(both, parted), std::move(parts), ""}, &error), error);
    }
  const auto param = [](std::string name, ParamType type, bool shape = false) {
    ParamDecl p;
    p.name = std::move(name), p.type = type, p.shape = shape;
    return p;
  };
  const auto port = [](std::string name, bool list) {
    PortDecl p;
    p.name = std::move(name), p.domain = Domain::Data, p.list = list;
    return p;
  };
  const auto add = [&](std::string id, std::vector<PortDecl> ports, bool sized) {
    NodeKind k;
    k.id = std::move(id);
    k.stage = Stage::Data;
    k.conversion = Conversion::None;
    k.scene_form = SceneForm::None;
    k.inputs = std::move(ports);
    k.params = {param("view", ParamType::Hash), param("scene3", ParamType::Hash), param("margin", ParamType::U32), param("step", ParamType::U32)};
    if (sized) {
      k.params.push_back(param("across", ParamType::U32, true)), k.params.push_back(param("down", ParamType::U32, true));
      k.output = [](const TypeArgs& a) {
        ProductType t{Domain::Data, Structure::PerPixel, graph::Coverage::None, {}};
        t.raster.grid = Grid::extent(a.params[4].u, a.params[5].u);
        return t;
      };
    } else {
      k.output = fixed(ProductType{Domain::Data, Structure::Records, graph::Coverage::None, {}});
    }
    k.ids = false;
    k.reuse = Reuse::Frame;
    k.stochastic = false;
    k.frame_cache = false;
    require(r.add_kind(std::move(k), &error), error);
  };
  PortDecl rows = port("rows", true), list = port("list", false);
  PortDecl light = port("light", false), shares = port("shares", true);
  rows.structure = list.structure = light.structure = shares.structure = Structure::Records;
  add(kCrowdList, {rows}, false);
  add(kCrowdLight, {list, shares}, false);
  add(kCrowdLow, {list, light}, true);
  add(kCrowdHides, {port("need", false), port("glass", true), port("surfaces", false)}, true);
  for (const bool both : {false, true})
    for (const bool parted : {false, true}) add(cards_kind(both, parted), {list, light, port("low", true), port("solids", true)}, true);
  for (const bool more : {false, true})
    for (const bool parted : {false, true}) {
      std::vector<PortDecl> ports{list, light, port("low", true), port("solids", true), port("cards", true)};
      if (parted) ports.push_back(port("parts", false));
      add(crowd_kind(more, parted), std::move(ports), true);
    }
}

void register_crowd(Registry& r) {
  ensure_glass_form(r);
  register_crowd_hides(r), register_crowd_light(r), register_crowd_cards(r);
  std::string error;
  const auto start = [](const std::string& kind, const std::string& form) {
    Implementation i;
    i.kind = kind, i.id = i.group = kind;
    i.classes = {gpu::DeviceClass::VulkanCore};
    i.forms = {form, "", {}};
    return i;
  };
  const auto finish = [&](Implementation i) {
    const std::string kind = i.kind;
    require(r.add_implementation(std::move(i), &error) && r.prefer(kind, gpu::DeviceClass::VulkanCore, {kind}, &error), error);
  };
  {
    Implementation i = start(kCrowdList, kCrowdListForm);
    i.forms.inputs = {{rows::kForm}};
    i.exec.modules = {shaders::crowd_list(), shaders::crowd_sort()};
    for (const char* entry : {"crowdKeys", "crowdWrite", "crowdArguments"}) i.exec.pipelines.push_back(gpu::ComputePipelineDesc{i.exec.modules[0], entry, entry});
    for (const char* entry : {"sortCount", "sortBlocks", "sortBefore", "sortMove"}) i.exec.pipelines.push_back(gpu::ComputePipelineDesc{i.exec.modules[1], entry, std::string("crowd.") + entry});
    for (const char* entry : {"crowdRoom", "crowdPieces"}) i.exec.pipelines.push_back(gpu::ComputePipelineDesc{i.exec.modules[0], entry, entry});
    i.exec.plan = [](std::span<const NodeShape> nodes, const PlanContext&) { return list::plan(nodes.front()); };
    i.exec.sizes = list::sizes;
    i.exec.outputs = [](const SizeContext& c) {
      const Crowd& all = crowd_of(c.frame);
      return std::vector<std::vector<Bytes>>{{all.head_bytes(), std::max<Bytes>(all.copy_bytes(), 4), 4 * std::max<Bytes>(all.head.rows, 1), 8 * std::max<Bytes>(all.head.units, 1)}};
    };
    i.exec.cpu = list::upload;
    i.exec.record = list::record;
    finish(std::move(i));
  }
  {
    Implementation i = start(kCrowdLow, kCrowdLowForm);
    i.forms.inputs = {{kCrowdListForm}, {kCrowdLightForm}};
    i.exec.modules = {shaders::crowd_draw(), shaders::crowd_solids()};
    i.exec.pipelines = {pipeline("fsLow", 1), gpu::ComputePipelineDesc{i.exec.modules[1], "crowdSums", "crowd.sums"}};
    i.exec.plan = [](std::span<const NodeShape>, const PlanContext&) { return low::plan(); };
    i.exec.sizes = low::sizes;
    i.exec.record = low::record;
    finish(std::move(i));
  }
  for (U which = 0; which < 4; ++which) {
    const bool more = which & 1, parted = which & 2;
    Implementation i = start(crowd_kind(more, parted), crowd_form(more, parted));
    i.forms.inputs = {{kCrowdListForm}, {kCrowdLightForm}, {kCrowdLowForm}, {kDrawnForm, kCrowdHidesForm}, {cards_form(false, parted), cards_form(true, parted)}};
    if (parted) i.forms.inputs.push_back({kGlassForm, kCrowdHidesForm});
    i.exec.modules = {shaders::crowd_solids(), shaders::crowd_draw(), shaders::crowd_lay()};
    const auto drawn = [&](gpu::CompareOp compare) {
      auto p = pipeline(more ? (parted ? "fsCrowdMoreParted" : "fsCrowdMore") : parted ? "fsCrowdParted" : "fsCrowd", (1 + more) * (1 + parted));
      p.depth = gpu::Format::Depth32Float, p.depthCompare = compare;
      return p;
    };
    auto nearest = pipeline("fsNearest", 0), shut = pipeline("fsShut", 0, true);
    nearest.depth = shut.depth = gpu::Format::Depth32Float, nearest.depthWrite = shut.depthWrite = true;
    nearest.depthCompare = gpu::CompareOp::Greater;
    i.exec.pipelines = {gpu::ComputePipelineDesc{i.exec.modules[0], "crowdNearFar", "crowd.about"}, nearest, drawn(gpu::CompareOp::GreaterEqual), shut, drawn(gpu::CompareOp::Less)};
    auto lay = pipeline("", (1 + more) * (1 + parted));
    lay.module = i.exec.modules[2], lay.vertex = "vsLay", lay.fragment = std::string("fsLay") + (more ? "More" : "") + (parted ? "Parted" : ""), lay.label = "crowd.lay";
    i.exec.pipelines.push_back(std::move(lay));
    i.exec.plan = [more, parted](std::span<const NodeShape> nodes, const PlanContext&) { return sharp::plan(nodes.front(), more, parted); };
    i.exec.sizes = sharp::sizes;
    i.exec.record = [more](RecordContext& c) { sharp::record(c, more); };
    finish(std::move(i));
  }
}

}  // namespace palladion::render::view3d
