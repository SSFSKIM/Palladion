#include "palladion/shaderc/asked.h"

#include <algorithm>
#include <atomic>
#include <bit>
#include <cmath>
#include <cstring>
#include <thread>
#include <type_traits>
#include <utility>

#include "palladion/shaderc/passes.h"
#include "palladion/shaderc/pushed.h"

namespace palladion::shaderc {
namespace {

constexpr std::uint64_t kMostSteps = 4'000'000;  // the checker's

/// A colour of ten bits a part, by its root (shader.slang).
std::array<float, 3> colour_of(std::uint32_t w) {
  const auto part = [&](int by) {
    const float c = float(w >> by & 1023u) / 1023.f;
    return c * c;
  };
  return {part(0), part(10), part(20)};
}

}  // namespace

std::shared_ptr<Asked> Asked::open(std::span<const std::uint8_t> examined, std::size_t before, std::vector<std::uint32_t> words, std::vector<RunResource> resources) {
  std::vector<std::uint32_t> code(examined.size() / 4);
  std::memcpy(code.data(), examined.data(), 4 * code.size());
  Fault why;
  auto module = parse(code, why);
  if (!module) return nullptr;
  const std::shared_ptr<Asked> out(new Asked(std::move(*module)));
  words.resize(words.size() + (words.size() & 1));  // a handle lies on 8 bytes, as the compiler has it (block_of)
  const auto from = std::uint32_t(before + words.size()), handles = std::uint32_t(resources.size()), leaves = from + 2 * handles + 4;  // two more: the output's, and a frame's that none of these reads
  out->given_ = {from, leaves, {}, {}};
  out->push_.resize(leaves);
  std::ranges::copy(words, out->push_.begin() + std::ptrdiff_t(before));
  for (std::uint32_t k = 0; k < handles; ++k) out->push_[from + 2 * k] = k;
  out->push_[from + 2 * handles] = 0xffffu;
  out->push_[from + 2 * handles + 2] = handles;
  out->resources_ = std::move(resources);
  return out;
}

std::shared_ptr<const Asked> Asked::matter(std::span<const std::uint8_t> examined, std::vector<std::uint32_t> words, std::vector<RunResource> resources) {
  return open(examined, kInsideWords, std::move(words), std::move(resources));
}
std::shared_ptr<const Asked> Asked::surface(std::span<const std::uint8_t> examined, std::vector<std::uint32_t> words, std::vector<RunResource> resources) {
  auto out = open(examined, kPointWords, std::move(words), std::move(resources));
  if (!out) return nullptr;
  constexpr std::uint32_t kToEye = 30;  // SurfaceAsked::to_eye, after ten parts of three
  const auto read = pushed_leaves_read(out->module_, out->given_);
  out->by_eye_ = read[kToEye] || read[kToEye + 1] || read[kToEye + 2];
  return out;
}
std::shared_ptr<const Asked> Asked::texture(std::span<const std::uint8_t> examined, std::vector<std::uint32_t> words, std::vector<RunResource> resources, std::uint32_t width,
                                            std::uint32_t height, std::uint32_t seed) {
  auto out = open(examined, 8, std::move(words), std::move(resources));
  if (out) std::ranges::copy(std::array{0u, 0u, width, height, width, height, seed, 0u}, out->push_.begin());
  return out;
}

std::optional<RunTexture> Asked::in_passes(std::span<const std::uint8_t> examined, std::span<const std::uint8_t> rule, std::vector<std::uint32_t> words, std::vector<RunResource> resources,
                                           std::uint32_t width, std::uint32_t height, std::uint32_t seed, const std::function<Texel(Texel)>& kept) {
  std::vector<std::uint32_t> code(rule.size() / 4);
  std::memcpy(code.data(), rule.data(), 4 * code.size());
  Fault why;
  const auto stands = PassRule::open(code, std::uint32_t(words.size()), {}, why);
  const auto passes = stands ? stands->run(words, width, height, 0, why) : std::nullopt;
  if (!passes) return std::nullopt;
  std::uint64_t all = 0;
  for (const auto& [w, h] : passes->each) all += std::uint64_t(w) * h;
  if (all > kMostMade) return std::nullopt;
  const std::size_t before = resources.size();
  resources.push_back({RunTexture{1, 1, 1, [](std::uint32_t, std::uint32_t, std::uint32_t) { return Texel{}; }}, {}});  // before the first there is none
  const auto out = open(examined, kRepeatWords, std::move(words), std::move(resources));
  if (!out) return std::nullopt;
  const std::size_t to = out->given_.handles_to;  // the last three: the output's, a frame's, and that of the pass before
  out->push_[to - 6] = 0xffffu, out->push_[to - 4] = out->push_[to - 2] = std::uint32_t(before);
  const auto both = [](const std::array<std::uint32_t, 2>& e) { return e[0] | e[1] << 16; };
  std::shared_ptr<const std::vector<Texel>> had;
  for (std::uint32_t k = 0; k < passes->each.size(); ++k) {
    const auto [w, h] = passes->each[k];
    const std::array told{0u, 0u, w, h, both({w, h}), both({width, height}), seed, k ? both(passes->each[k - 1]) : 0u, k, std::uint32_t(passes->each.size())};
    static_assert(told.size() == kRepeatWords);
    std::ranges::copy(told, out->push_.begin());
    const auto now = std::make_shared<std::vector<Texel>>(std::size_t(w) * h);
    std::atomic<std::uint32_t> next = 0;
    std::atomic<bool> well = true;
    const auto rows = [&] {
      for (std::uint32_t y; well && (y = next++) < h;)
        for (std::uint32_t x = 0; x < w && well; ++x)
          if (const auto t = out->texel(x, y)) (*now)[std::size_t(y) * w + x] = kept(*t);
          else well = false;
    };
    {
      std::vector<std::jthread> threads;
      for (std::uint64_t n = std::min<std::uint64_t>({std::uint64_t(w) * h / 2048, h, std::max(1u, std::thread::hardware_concurrency()), 16}); n > 1; --n) threads.emplace_back(rows);
      rows();
    }
    if (!well) return std::nullopt;
    had = now;
    out->resources_[before].texture = RunTexture{w, h, 1, [had, w](std::uint32_t, std::uint32_t x, std::uint32_t y) { return (*had)[std::size_t(y) * w + x]; }};
  }
  return std::move(*out->resources_[before].texture);
}

std::optional<Outcome> Asked::run(std::span<const std::uint32_t> point, std::array<std::uint32_t, 3> thread) const {
  std::unique_ptr<Runner> runner;
  {
    const std::lock_guard hold(lock_);
    if (!idle_.empty()) runner = std::move(idle_.back()), idle_.pop_back();
  }
  if (!runner) runner = std::make_unique<Runner>(module_, given_);
  std::vector<std::uint32_t> push = push_;
  std::ranges::copy(point, push.begin());
  Outcome o = runner->run(push, thread, resources_, kMostSteps);
  {
    const std::lock_guard hold(lock_);
    idle_.push_back(std::move(runner));
  }
  if (!o.stored || o.fault || std::ranges::any_of(o.odd, [](const auto& f) { return f.has_value(); })) return std::nullopt;
  return o;
}

std::optional<Asked::Matter> Asked::inside(const InsideAsked& at) const {
  std::array<std::uint32_t, kInsideWords> point{};
  const auto put = [&](std::uint32_t word, float v) { point[word] = std::bit_cast<std::uint32_t>(v); };
  for (std::uint32_t k = 0; k < 3; ++k) put(kInPlace + k, at.at[k]);
  put(kInWidth, at.width), put(kInSeconds, at.seconds), put(kInDepth, at.depth);
  point[kInOne] = point[kInLit] = point[kInAsks] = 1;
  const auto o = run(point);
  if (!o) return std::nullopt;
  Matter out;
  if ((o->bits[0] >> 30 & 1u) != 0) out.color = colour_of(o->bits[0]);  // Matter::told
  if ((o->bits[0] >> 31) != 0) out.light = std::array{std::bit_cast<float>(o->bits[1]), std::bit_cast<float>(o->bits[2]), std::bit_cast<float>(o->bits[3])};
  return out;
}

std::optional<Asked::Surface> Asked::on(const SurfaceAsked& at) const {
  std::array<std::uint32_t, kPointWords> point{};
  std::size_t to = 0;
  const auto put = [&](const auto&... parts) {
    const auto one = [&](const auto& part) {
      if constexpr (std::is_same_v<std::remove_cvref_t<decltype(part)>, bool>) point[to++] = part;
      else if constexpr (std::is_same_v<std::remove_cvref_t<decltype(part)>, float>) point[to++] = std::bit_cast<std::uint32_t>(part);
      else
        for (const float v : part) point[to++] = std::bit_cast<std::uint32_t>(v);
    };
    (one(parts), ...);
  };
  const auto& [position, position_x, position_y, own, own_x, own_y, normal, normal_x, normal_y, flat, to_eye, front, uv, uv_x, uv_y, uv2, uv2_x, uv2_y, color, color_x, color_y, value, value_x, value_y, tangent, base, frame, cut, inside_given] = at;
  put(position, position_x, position_y, own, own_x, own_y, normal, normal_x, normal_y, flat, to_eye, front, uv, uv_x, uv_y, uv2, uv2_x, uv2_y, color, color_x, color_y, value, value_x, value_y, tangent, base, frame, cut, inside_given);
  static_assert(kPointAsks == 71);  // so many words they are
  point[kPointOne] = point[kPointLit] = 1;
  const auto o = run(point);
  if (!o) return std::nullopt;
  // Its record at an exposure of 1 (shader.slang, Material::packed).
  Surface out;
  if ((o->bits[0] >> 30) == 2) {  // light alone
    for (std::size_t c = 0; c < 3; ++c) out.light[c] = std::bit_cast<float>(o->bits[1 + c]);
    out.roughness = 1;
    if (o->bits[0] >> 29 & 1u) out.opacity = float(o->bits[0] & 0xffffu) / 65535.f;
    return out;
  }
  if ((o->bits[0] >> 30) > 1) return std::nullopt;
  out.color = colour_of(o->bits[0]);
  out.metal = float(o->bits[1] & 255u) / 255.f, out.roughness = float(o->bits[1] >> 8 & 255u) / 255.f;
  if (const std::uint32_t last = o->bits[3]; last >> 31) out.opacity = o->bits[0] >> 30 ? float(last >> 24 & 127u) / 127.f : float(last & 0xffffu) / 65535.f;
  const std::uint32_t w = o->bits[2];
  for (std::size_t c = 0; c < 3; ++c) out.light[c] = std::ldexp(float(w >> 9 * c & 511u), int(w >> 27) - 24);
  return out;
}

std::optional<Asked::Texel> Asked::texel(std::uint32_t x, std::uint32_t y) const {
  const auto o = run({}, {x, y, 0});
  return o ? std::optional(o->bits) : std::nullopt;
}

}  // namespace palladion::shaderc
