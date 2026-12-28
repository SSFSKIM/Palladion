#include "palladion/render/pictures/pictures.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstring>
#include <numbers>
#include <stdexcept>
#include <string>
#include <utility>

#include "halve_lanes.h"
#include "palladion/ir/light_colour.h"
#include "palladion/ir/schema.h"

namespace palladion::render::pictures {
namespace {

using Texel = std::array<float, 4>;

double to_linear(double c) { return c <= 0.04045 ? c / 12.92 : std::pow((c + 0.055) / 1.055, 2.4); }

/// The light of each byte, and the byte nearest to each light, in the encoded values.
struct Curve {
  std::array<float, 256> light;
  std::array<float, 256> above;  // the light half way to the next byte
  std::array<std::uint8_t, 4097> first;
  Curve() {
    for (int k = 0; k < 256; ++k) light[std::size_t(k)] = float(to_linear(k / 255.0)), above[std::size_t(k)] = k < 255 ? float(to_linear((k + 0.5) / 255.0)) : 2.0f;
    int b = 0;
    for (int k = 0; k <= 4096; ++k) {
      while (above[std::size_t(b)] <= float(k) / 4096.0f) ++b;
      first[std::size_t(k)] = std::uint8_t(b);
    }
  }
  std::uint8_t encoded(float v) const {
    v = std::clamp(v, 0.0f, 1.0f);
    std::uint8_t b = first[std::size_t(v * 4096.0f)];
    while (above[b] <= v) ++b;
    return b;
  }
};
const Curve& curve() {
  static const Curve c;
  return c;
}

/// A texel of a normal map as a unit vector, 0 to 1; one that points nowhere is upright.
Texel unit(const std::uint8_t* p) {
  const float x = p[0] / 127.5f - 1, y = p[1] / 127.5f - 1, z = p[2] / 127.5f - 1, length = std::sqrt(x * x + y * y + z * z);
  const float s = length > 0.05f ? 0.5f / length : 0;
  return {x * s + 0.5f, y * s + 0.5f, s > 0 ? z * s + 0.5f : 1, p[3] * (1.0f / 255.0f)};
}

/// Which texels one of a copy covers on one side, and how much of each: at most four, as a side at least halves.
struct Cover {
  std::uint32_t from = 0, count = 0;
  std::array<float, 4> share{};
};
std::vector<Cover> covers(std::uint32_t of, std::uint32_t to) {
  std::vector<Cover> all(to);
  for (std::uint64_t k = 0; k < to; ++k) {
    // In parts of 1 / to of a texel, so the shares are exact.
    const std::uint64_t low = k * of, high = low + of;
    Cover& c = all[k];
    c.from = std::uint32_t(low / to);
    for (std::uint64_t t = c.from; t * to < high; ++t) c.share[c.count++] = float(double(std::min((t + 1) * to, high) - std::max(t * to, low)) / double(of));
  }
  return all;
}

/// The copies while both sides halve evenly, which is nearly all of the work: written to `to`, which goes past them. The
/// last one's texels are left in `had`, and its size in `width` and `height`. Each row is made as soon as the two that it
/// is of are there, so nothing goes out to memory and back.
void halves(std::uint32_t& width, std::uint32_t& height, const std::uint8_t* pixels, bool light, std::vector<Texel>& had, std::uint8_t*& to) {
  struct Copy {
    std::size_t width;
    std::uint8_t* bytes;
    std::vector<Texel> rows;  // the last two, and of the last copy all
  };
  std::vector<Copy> all;
  const std::size_t w = width, h = height;
  while (((width | height) & 1) == 0) {
    width /= 2, height /= 2;
    all.push_back({width, to, std::vector<Texel>(std::size_t(width) * std::min(height, 2u))});
    to += std::size_t(width) * height * 4;
  }
  if (all.empty()) return;
  all.back().rows.resize(std::size_t(width) * height);
  const lanes::Halve& of = lanes::halve();
  const auto row = [&](std::size_t k, std::size_t y) { return all[k].rows[(k + 1 < all.size() ? y & 1 : y) * all[k].width].data(); };
  for (std::size_t y = 0; y < h; y += 2) {
    std::size_t at = y / 2;
    of.first(pixels + y * w * 4, pixels + (y + 1) * w * 4, w / 2, light, row(0, at), all[0].bytes + at * w / 2 * 4);
    for (std::size_t k = 1; k < all.size() && (at & 1); ++k, at /= 2)
      of.next(row(k - 1, at - 1), row(k - 1, at), all[k].width, light, row(k, at / 2), all[k].bytes + at / 2 * all[k].width * 4);
  }
  had = std::move(all.back().rows);
}

template <Kind kind>
void copies(std::uint32_t width, std::uint32_t height, std::span<const std::uint8_t> pixels, std::uint8_t* to) {
  const Curve& c = curve();
  std::vector<Texel> had, made, line(width);
  if constexpr (kind == Kind::Color || kind == Kind::Numbers) halves(width, height, pixels.data(), kind == Kind::Color, had, to);
  const auto row = [&](std::uint32_t y, std::uint32_t w) -> const Texel* {
    if (!had.empty()) return had.data() + std::size_t(y) * w;
    const std::uint8_t* p = pixels.data() + std::size_t(y) * w * 4;
    if constexpr (kind == Kind::Normals) {
      for (std::uint32_t x = 0; x < w; ++x, p += 4) line[x] = unit(p);
      return line.data();
    }
    for (std::uint32_t x = 0; x < w; ++x, p += 4)
      for (std::size_t k = 0; k < 4; ++k) line[x][k] = kind == Kind::Color && k < 3 ? c.light[p[k]] : float(p[k]) * (1.0f / 255.0f);
    return line.data();
  };
  while (width > 1 || height > 1) {
    const std::uint32_t w = std::max(1u, width / 2), h = std::max(1u, height / 2);
    const std::vector<Cover> across = covers(width, w), down = covers(height, h);
    made.assign(std::size_t(w) * h, {});
    std::vector<Texel> plain(kind == Kind::Color ? w : 0);
    for (std::uint32_t y = 0; y < h; ++y) {
      Texel* out = made.data() + std::size_t(y) * w;
      std::fill(plain.begin(), plain.end(), Texel{});
      for (std::uint32_t j = 0; j < down[y].count; ++j) {
        const Texel* in = row(down[y].from + j, width);
        for (std::uint32_t x = 0; x < w; ++x) {
          const Cover& a = across[x];
          for (std::uint32_t i = 0; i < a.count; ++i) {
            const Texel& t = in[a.from + i];
            const float share = a.share[i] * down[y].share[j];
            if constexpr (kind == Kind::Color) {
              for (std::size_t k = 0; k < 3; ++k) out[x][k] += t[k] * t[3] * share, plain[x][k] += t[k] * share;
              out[x][3] += t[3] * share;
            } else {
              for (std::size_t k = 0; k < 4; ++k) out[x][k] += t[k] * share;
            }
          }
        }
      }
      for (std::uint32_t x = 0; x < w; ++x) {
        Texel& t = out[x];
        if constexpr (kind == Kind::Color)
          for (std::size_t k = 0; k < 3; ++k) t[k] = t[3] > 0 ? t[k] / t[3] : plain[x][k];
        for (std::size_t k = 0; k < 4; ++k) *to++ = kind == Kind::Color && k < 3 ? c.encoded(t[k]) : std::uint8_t(std::clamp(t[k], 0.0f, 1.0f) * 255.0f + 0.5f);
      }
    }
    std::swap(had, made);
    width = w, height = h;
  }
}

/// A Cut and its copies: how much of each texel's area is no hole is found from the picture as it is seen from near, between
/// its texels.
void cuts(std::uint32_t width, std::uint32_t height, std::span<const std::uint8_t> pixels, std::uint8_t cut, std::uint8_t* to) {
  using Pair = std::array<float, 2>;
  const auto alpha = [&](std::int64_t x, std::int64_t y) {
    return float(pixels[(std::size_t(std::clamp<std::int64_t>(y, 0, height - 1)) * width + std::size_t(std::clamp<std::int64_t>(x, 0, width - 1))) * 4 + 3]);
  };
  const auto put = [&](const Pair& p) {
    for (const float v : p) *to++ = std::uint8_t(std::clamp(v, 0.0f, 1.0f) * 255.0f + 0.5f);
  };
  std::vector<Pair> had(std::size_t(width) * height), made;
  for (std::uint32_t y = 0; y < height; ++y)
    for (std::uint32_t x = 0; x < width; ++x) {
      const float own = alpha(x, y);
      int in = 0;
      for (const int i : {-1, 1})
        for (const int j : {-1, 1})
          in += own * (9.f / 16) + (alpha(std::int64_t(x) + i, y) + alpha(x, std::int64_t(y) + j)) * (3.f / 16) + alpha(std::int64_t(x) + i, std::int64_t(y) + j) * (1.f / 16) >= float(cut) - .5f;
      put(had[std::size_t(y) * width + x] = {own / 255, float(in) / 4});
    }
  while (width > 1 || height > 1) {
    const std::uint32_t w = std::max(1u, width / 2), h = std::max(1u, height / 2);
    const std::vector<Cover> across = covers(width, w), down = covers(height, h);
    made.assign(std::size_t(w) * h, {});
    for (std::uint32_t y = 0; y < h; ++y)
      for (std::uint32_t x = 0; x < w; ++x) {
        Pair& out = made[std::size_t(y) * w + x];
        for (std::uint32_t j = 0; j < down[y].count; ++j)
          for (std::uint32_t i = 0; i < across[x].count; ++i)
            for (std::size_t k = 0; k < 2; ++k)
              out[k] += had[std::size_t(down[y].from + j) * width + across[x].from + i][k] * across[x].share[i] * down[y].share[j];
        put(out);
      }
    std::swap(had, made);
    width = w, height = h;
  }
}

/// A picture of linear light and its copies, with an alpha of 1.
void lights(std::uint32_t width, std::uint32_t height, std::span<const std::uint8_t> halves, std::byte* to) {
  using Light = std::array<float, 3>;
  const auto put = [&](const Light& c) {
    const _Float16 v[4] = {_Float16(c[0]), _Float16(c[1]), _Float16(c[2]), 1};
    std::memcpy(to, v, sizeof v), to += sizeof v;
  };
  std::vector<Light> had(std::size_t(width) * height), made;
  for (std::size_t i = 0; i < had.size(); ++i) {
    _Float16 v[3];
    std::memcpy(v, halves.data() + i * sizeof v, sizeof v);
    put(had[i] = {float(v[0]), float(v[1]), float(v[2])});
  }
  while (width > 1 || height > 1) {
    const std::uint32_t w = std::max(1u, width / 2), h = std::max(1u, height / 2);
    const std::vector<Cover> across = covers(width, w), down = covers(height, h);
    made.assign(std::size_t(w) * h, {});
    for (std::uint32_t y = 0; y < h; ++y)
      for (std::uint32_t x = 0; x < w; ++x) {
        Light& out = made[std::size_t(y) * w + x];
        for (std::uint32_t j = 0; j < down[y].count; ++j)
          for (std::uint32_t i = 0; i < across[x].count; ++i)
            for (std::size_t k = 0; k < 3; ++k)
              out[k] += had[std::size_t(down[y].from + j) * width + across[x].from + i][k] * (across[x].share[i] * down[y].share[j]);
        put(out);
      }
    std::swap(had, made);
    width = w, height = h;
  }
}

// ---- a sky's picture as it is mirrored

using Light = std::array<float, 3>;
constexpr std::uint32_t kWidestSky = 4096;
/// How far a size of so many texels round the sky is blurred, as the spread of a Gaussian in radians.
double blur_of(std::uint32_t width) { return .6 * 2 * std::numbers::pi / width; }

/// The picture with its caps filled, by package.fbs' rule, halved until it is as wide as asked: each texel the mean of those it covers.
std::vector<Light> capped(std::uint32_t& width, std::uint32_t& height, std::span<const std::uint8_t> halves, std::span<const Cap> caps, std::uint32_t to_width) {
  std::vector<Light> had(std::size_t(width) * height), made;
  std::vector<std::array<float, 2>> round(width);
  for (std::uint32_t x = 0; x < width; ++x) {
    const double a = 2 * std::numbers::pi * ((x + .5) / width - .5);
    round[x] = {float(std::sin(a)), float(std::cos(a))};
  }
  for (std::uint32_t y = 0; y < height; ++y) {
    const double down = std::numbers::pi * (y + .5) / height;
    const float z = float(std::cos(down)), flat = float(std::sin(down));
    for (std::uint32_t x = 0; x < width; ++x) {
      const std::size_t i = std::size_t(y) * width + x;
      _Float16 v[3];
      std::memcpy(v, halves.data() + i * sizeof v, sizeof v);
      Light& c = had[i] = {float(v[0]), float(v[1]), float(v[2])};
      for (const Cap& cap : caps)
        if (flat * (round[x][0] * cap.way[0] + round[x][1] * cap.way[1]) + z * cap.way[2] > std::cos(cap.half_angle))
          if (const double bright = ir::light_luminance(ir::to_light(std::array<double, 3>{c[0], c[1], c[2]})); bright > cap.level)
            for (float& k : c) k *= float(cap.level / bright);
    }
  }
  while (width > to_width) {
    const std::uint32_t w = std::max(to_width, width / 2), h = std::max(1u, std::uint32_t(std::uint64_t(height) * w / width));
    const std::vector<Cover> across = covers(width, w), down = covers(height, h);
    made.assign(std::size_t(w) * h, {});
    for (std::uint32_t y = 0; y < h; ++y)
      for (std::uint32_t j = 0; j < down[y].count; ++j)
        for (std::uint32_t x = 0; x < w; ++x)
          for (std::uint32_t i = 0; i < across[x].count; ++i)
            for (std::size_t k = 0; k < 3; ++k)
              made[std::size_t(y) * w + x][k] += had[std::size_t(down[y].from + j) * width + across[x].from + i][k] * (across[x].share[i] * down[y].share[j]);
    std::swap(had, made);
    width = w, height = h;
  }
  return had;
}

/// Half as wide and half as high, blurred by `spread` more, alike in all directions on the sphere: a texel near a pole takes many of a row.
std::vector<Light> blurred(std::span<const Light> had, std::uint32_t width, std::uint32_t height, double spread) {
  const std::uint32_t w = std::max(1u, width / 2), h = std::max(1u, height / 2);
  std::vector<Light> out(std::size_t(w) * h);
  const double sharp = 1 / (spread * spread), reach = std::min(3 * spread, std::numbers::pi);
  const auto down = [](std::uint32_t y, std::uint32_t of) { return std::numbers::pi * (y + .5) / of; };
  std::vector<std::array<double, 3>> line(w);
  for (std::uint32_t y = 0; y < h; ++y) {
    double all = 0;
    std::ranges::fill(line, std::array<double, 3>{});
    // By a pole a texel holds the mean over its height: how much sky a row covers grows from nothing there, and what the blur has at a
    // row's middle would count a spot overhead for a seventh too much, in each size again.
    const std::uint32_t near = std::min(y, h - 1 - y), parts = near < 3 ? 4 : near < 16 ? 2 : 1;
    for (std::uint32_t of = 0; of < parts * height; ++of) {
      const std::uint32_t j = of % height;
      const double at = down(y * parts + of / height, h * parts), z = std::cos(at), flat = std::sin(at);
      const double there = down(j, height);
      if (std::fabs(there - at) > reach) continue;
      const double z2 = std::cos(there), flat2 = std::sin(there), both = flat * flat2;
      const double most = both > 0 ? (std::cos(reach) - z * z2) / both : -1;
      if (most > 1) continue;
      const double half = std::acos(std::clamp(most, -1.0, 1.0)) * width / (2 * std::numbers::pi);
      const Light* row = had.data() + std::size_t(j) * width;
      // Texel x of the smaller size lies between 2x and 2x + 1 of the larger one: what those beside it weigh is the same for each.
      const std::int64_t from = std::max<std::int64_t>(std::int64_t(std::ceil(.5 - half)), -std::int64_t(width / 2) + 1), to = std::min<std::int64_t>(from + width - 1, std::int64_t(std::floor(.5 + half)));
      for (std::int64_t d = from; d <= to; ++d) {
        const double turn = (double(d) - .5) * 2 * std::numbers::pi / width, share = std::exp(sharp * (z * z2 + both * std::cos(turn) - 1)) * flat2 * flat;
        all += share;
        std::uint32_t k = std::uint32_t((d + std::int64_t(width)) % width);
        for (std::uint32_t x = 0; x < w; ++x, k += 2) {
          if (k >= width) k -= width;
          for (std::size_t c = 0; c < 3; ++c) line[x][c] += share * row[k][c];
        }
      }
    }
    for (std::uint32_t x = 0; x < w; ++x)
      for (std::size_t c = 0; c < 3; ++c) out[std::size_t(y) * w + x][c] = all > 0 ? float(line[x][c] / all) : 0;
  }
  return out;
}

std::uint32_t sky_width(std::uint32_t width) { return std::min(std::bit_floor(width), kWidestSky); }

/// What an ImageData holds for `kind`: 4 bytes a pixel, or of a Light three halves. Empty where it has not that.
std::span<const std::uint8_t> held(Kind kind, const schema::ImageData& image) {
  const std::uint64_t pixels = std::uint64_t(image.width()) * image.height();
  if (kind == Kind::Light) {
    if (!image.halves() || image.channels() != 3 || image.halves()->size() != pixels * 3) return {};
    return {reinterpret_cast<const std::uint8_t*>(image.halves()->data()), std::size_t(image.halves()->size()) * 2};
  }
  if (!image.pixels() || image.pixels()->size() != pixels * 4) return {};
  return {image.pixels()->data(), image.pixels()->size()};
}

constexpr std::uint32_t kVersion = 1;

class Loader final : public loop::ResidentLoader {
 public:
  Loader(Kind kind, ResourceFn resources, std::uint8_t cut) : kind_(kind), cut_(cut), resources_(std::move(resources)) {}
  loop::ResidentLayout measure(const ir::Hash& id) const override {
    if (const auto e = resources_.made(id)) return layout(id, e->width, e->height, 4);
    const auto bytes = resources_ ? resources_(id) : std::span<const std::uint8_t>{};
    flatbuffers::Verifier v(bytes.data(), bytes.size());
    if (bytes.empty() || !v.VerifyBuffer<schema::ImageData>(nullptr)) throw std::runtime_error("picture " + id.hex() + " is no ImageData");
    const auto& image = *flatbuffers::GetRoot<schema::ImageData>(bytes.data());
    if (held(kind_, image).empty())
      throw std::runtime_error("picture " + id.hex() + " has not the pixels of its size");
    return layout(id, image.width(), image.height(), 0);
  }
  void write(const ir::Hash& id, const loop::ResidentLayout& layout, std::span<std::byte> to) const override {
    if (to.size() != layout.bytes) throw std::invalid_argument("picture " + id.hex() + ": memory of another size");
    if (const auto e = resources_.made(id)) {
      const auto pixels = resources_.pixels(id);
      return pictures::write(kind_, e->width, e->height, *pixels, to, cut_);
    }
    const auto& image = *flatbuffers::GetRoot<schema::ImageData>(resources_(id).data());
    pictures::write(kind_, image.width(), image.height(), held(kind_, image), to, cut_);
  }

 private:
  /// `nanos`: about what a pixel takes a core to make, beyond its copies.
  loop::ResidentLayout layout(const ir::Hash& id, std::uint32_t width, std::uint32_t height, std::uint64_t nanos) const {
    if (std::max(width, height) > kMostSide)
      throw std::runtime_error("picture " + id.hex() + " is " + std::to_string(width) + " x " + std::to_string(height) + "; a texture has at most " + std::to_string(kMostSide) + " a side");
    loop::ResidentLayout out;
    out.texture = texture(kind_, width, height);
    out.bytes = gpu::textureBytes(out.texture);
    out.writeNs = std::uint64_t(width) * height * nanos;
    return out;
  }
  static constexpr std::uint32_t kMostSide = 16384;  // what every device of ours has
  const Kind kind_;
  const std::uint8_t cut_;
  const ResourceFn resources_;
};

/// An ImageData's light, or nothing.
const schema::ImageData* light_of(std::span<const std::uint8_t> bytes) {
  flatbuffers::Verifier v(bytes.data(), bytes.size());
  if (bytes.empty() || !v.VerifyBuffer<schema::ImageData>(nullptr)) return nullptr;
  const auto* image = flatbuffers::GetRoot<schema::ImageData>(bytes.data());
  return held(Kind::Light, *image).empty() ? nullptr : image;
}
class SkyLoader final : public loop::ResidentLoader {
 public:
  SkyLoader(std::vector<Cap> caps, ResourceFn resources) : caps_(std::move(caps)), resources_(std::move(resources)) {}
  loop::ResidentLayout measure(const ir::Hash& id) const override {
    const auto* image = resources_ ? light_of(resources_(id)) : nullptr;
    if (!image) throw std::runtime_error("the sky's picture " + id.hex() + " holds no light");
    loop::ResidentLayout out;
    out.texture = sky_texture(image->width()), out.bytes = gpu::textureBytes(out.texture);
    out.writeNs = std::uint64_t(image->width()) * image->height() * 40 + std::uint64_t(out.texture.width) * out.texture.height * 60;
    return out;
  }
  void write(const ir::Hash& id, const loop::ResidentLayout& layout, std::span<std::byte> to) const override {
    if (to.size() != layout.bytes) throw std::invalid_argument("the sky's picture " + id.hex() + ": memory of another size");
    const auto& image = *light_of(resources_(id));
    write_sky(image.width(), image.height(), held(Kind::Light, image), caps_, to);
  }

 private:
  const std::vector<Cap> caps_;
  const ResourceFn resources_;
};

}  // namespace

gpu::TextureDesc texture(Kind kind, std::uint32_t width, std::uint32_t height) {
  gpu::TextureDesc d;
  d.format = kind == Kind::Color ? gpu::Format::RGBA8UnormSrgb : kind == Kind::Cut ? gpu::Format::RG8Unorm : kind == Kind::Light ? gpu::Format::RGBA16Float : gpu::Format::RGBA8Unorm;
  d.width = width, d.height = height;
  d.levels = std::uint32_t(std::bit_width(std::max(width, height)));
  d.usage = gpu::kTexSampled | gpu::kTexCopyDst;
  return d;
}

void write(Kind kind, std::uint32_t width, std::uint32_t height, std::span<const std::uint8_t> pixels, std::span<std::byte> to, std::uint8_t cut) {
  if (kind == Kind::Light) return lights(width, height, pixels, to.data());
  if (kind == Kind::Cut) return cuts(width, height, pixels, cut, reinterpret_cast<std::uint8_t*>(to.data()));
  std::memcpy(to.data(), pixels.data(), pixels.size());
  auto* rest = reinterpret_cast<std::uint8_t*>(to.data()) + pixels.size();
  if (kind == Kind::Normals) {
    auto* texel = reinterpret_cast<std::uint8_t*>(to.data());
    for (std::size_t i = 0; i < pixels.size(); i += 4) {
      const Texel t = unit(pixels.data() + i);
      for (std::size_t k = 0; k < 3; ++k) texel[i + k] = std::uint8_t(t[k] * 255.0f + 0.5f);
    }
  }
  if (kind == Kind::Color) copies<Kind::Color>(width, height, pixels, rest);
  else if (kind == Kind::Normals) copies<Kind::Normals>(width, height, pixels, rest);
  else copies<Kind::Numbers>(width, height, pixels, rest);
}

std::string layout_name(Kind k, std::uint8_t cut) {
  return k == Kind::Cut ? "picture.cut." + std::to_string(cut) : k == Kind::Color ? "picture.color" : k == Kind::Normals ? "picture.normals" : k == Kind::Light ? "picture.light" : "picture.numbers";
}

loop::ResidentRequest request(Kind kind, std::vector<ir::Hash> pictures, ResourceFn resources, std::uint8_t cut) {
  loop::ResidentRequest r;
  r.layout = layout_name(kind, cut);
  r.version = kVersion;
  r.contents = std::move(pictures);
  r.loader = std::make_shared<Loader>(kind, std::move(resources), cut);
  return r;
}

gpu::TextureDesc sky_texture(std::uint32_t width) {
  const std::uint32_t w = sky_width(width);
  return texture(Kind::Light, w, std::max(1u, w / 2));
}

void write_sky(std::uint32_t width, std::uint32_t height, std::span<const std::uint8_t> halves, std::span<const Cap> caps, std::span<std::byte> to) {
  std::byte* at = to.data();
  const auto put = [&](std::span<const Light> level) {
    for (const Light& c : level) {
      const _Float16 v[4] = {_Float16(c[0]), _Float16(c[1]), _Float16(c[2]), 1};
      std::memcpy(at, v, sizeof v), at += sizeof v;
    }
  };
  std::vector<Light> level = capped(width, height, halves, caps, sky_width(width));
  put(level);
  for (double had = 0; width > 1 || height > 1;) {
    const std::uint32_t w = std::max(1u, width / 2);
    const double blur = blur_of(w);
    level = blurred(level, width, height, std::sqrt(blur * blur - had * had));
    had = blur, width = w, height = std::max(1u, height / 2);
    put(level);
  }
}

std::string sky_layout(const std::vector<Cap>& caps) {
  static_assert(sizeof(Cap) == 20);
  return "picture.sky." + ir::blake3({reinterpret_cast<const std::uint8_t*>(caps.data()), caps.size() * sizeof(Cap)}).hex();
}

loop::ResidentRequest sky(ir::Hash picture, std::vector<Cap> caps, ResourceFn resources) {
  loop::ResidentRequest r;
  r.layout = sky_layout(caps);
  r.version = kVersion;
  r.contents = {picture};
  r.loader = std::make_shared<SkyLoader>(std::move(caps), std::move(resources));
  return r;
}

}  // namespace palladion::render::pictures
