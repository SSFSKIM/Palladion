#include "fields.h"

#include <algorithm>
#include <cstring>
#include <map>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <utility>

#include "palladion/eval/tables.h"
#include "palladion/ir/schema.h"
#include "palladion/scene/shaders.h"

namespace palladion::render::package {
namespace {

using scene::FieldSample;

gpu::Format format_of(const FieldSample& s) {
  using F = gpu::Format;
  static constexpr F kHalves[] = {F::R16Float, F::RG16Float, F::RGBA16Float, F::RGBA16Float}, kSingles[] = {F::R32Float, F::RG32Float, F::RGBA32Float, F::RGBA32Float};
  return (s.bits == 16 ? kHalves : kSingles)[s.width - 1];
}

/// `T` to a number of the texture, `parts` of them to a texel, of which the last is 1 where the values have none.
template <class T, class From>
void laid(const FieldSample& s, const From* from, std::span<std::byte> to, T one) {
  const eval::GridTexture shape = eval::GridTexture::of(s.count);
  const std::size_t width = s.width, parts = width == 3 ? 4 : width;
  T* const out = reinterpret_cast<T*>(to.data());
  if (std::size_t(shape.width) * shape.height * parts * sizeof(T) != to.size()) throw std::logic_error("a field's sample of another size than its texture");
  if (std::size_t(shape.width) * shape.height != std::size_t(s.count[0]) * s.count[1] * s.count[2]) std::memset(to.data(), 0, to.size());
  from += s.first;
  for (std::uint32_t z = 0; z < s.count[2]; ++z)
    for (std::uint32_t y = 0; y < s.count[1]; ++y)
      for (std::uint32_t x = 0; x < s.count[0];) {
        const std::uint32_t run = std::min(s.count[0] - x, eval::GridTexture::kMost - x % eval::GridTexture::kMost);
        const auto [u, v] = shape.texel(x, y, z);
        T* at = out + (std::size_t(v) * shape.width + u) * parts;
        if constexpr (std::is_same_v<T, From>) {
          if (parts == width) std::memcpy(at, from, run * width * sizeof(T)), from += run * width, x += run;
          if (parts == width) continue;
        }
        for (std::uint32_t k = 0; k < run; ++k, at += parts) {
          for (std::size_t c = 0; c < width; ++c) at[c] = T(*from++);
          if (parts > width) at[width] = one;
        }
        x += run;
      }
}

class Loader final : public loop::ResidentLoader {
 public:
  Loader(const std::vector<std::shared_ptr<const FieldSample>>& samples, ResourceFn resources) : resources_(std::move(resources)) {
    for (const auto& s : samples) samples_.emplace(s->hash, s);
  }
  loop::ResidentLayout measure(const ir::Hash& content) const override {
    const FieldSample& s = *samples_.at(content);
    const eval::GridTexture shape = eval::GridTexture::of(s.count);
    loop::ResidentLayout l;
    l.texture.format = format_of(s);
    l.texture.width = shape.width, l.texture.height = shape.height;
    l.texture.usage = gpu::kTexSampled | gpu::kTexCopyDst;
    l.bytes = gpu::textureBytes(l.texture);
    if (s.curve || s.bits == 64 || s.width == 3) l.writeNs = l.bytes / 8;
    return l;
  }
  void write(const ir::Hash& content, const loop::ResidentLayout&, std::span<std::byte> to) const override {
    const FieldSample& s = *samples_.at(content);
    if (s.curve) {
      const scene::CurveTexels texel(s);
      // Four independent binary64 planes become one texel in binary32. Split a long row or tile
      // a volume exactly as laid() does for the original values.
      const auto shape = eval::GridTexture::of(s.count);
      if (std::size_t(shape.width) * shape.height != std::size_t(s.count[0]) * s.count[1] * s.count[2]) std::memset(to.data(), 0, to.size());
      std::size_t i = 0;
      for (std::uint32_t z = 0; z < s.count[2]; ++z)
        for (std::uint32_t y = 0; y < s.count[1]; ++y)
          for (std::uint32_t x = 0; x < s.count[0];) {
            const auto [u, v] = shape.texel(x, y, z);
            const auto n = std::min(s.count[0] - x, shape.kMost - x % shape.kMost);
            auto* out = reinterpret_cast<float*>(to.data()) + (std::size_t(v) * shape.width + u) * 4;
            for (std::uint32_t j = 0; j < n; ++j, ++i) {
              const auto values = texel(i);
              for (const auto d : values) *out++ = float(d);
            }
            x += n;
          }
      return;
    }
    const auto bytes = resources_(s.resource);
    if (bytes.empty()) throw std::runtime_error(name(content) + " is of a resource the package does not hold");
    const auto* data = flatbuffers::GetRoot<schema::ColumnData>(bytes.data());
    if (s.bits == 16) laid<std::uint16_t>(s, data->halves()->data(), to, 0x3c00);
    else if (s.bits == 32) laid<float>(s, data->singles()->data(), to, 1.0f);
    else laid<float>(s, data->doubles()->data(), to, 1.0f);
  }
  std::string name(const ir::Hash& content) const override { return "a sample of numbers on a grid, " + content.hex(); }

 private:
  std::map<ir::Hash, std::shared_ptr<const FieldSample>> samples_;
  ResourceFn resources_;
};

}  // namespace

loop::ResidentRequest field_samples(const std::vector<std::shared_ptr<const FieldSample>>& samples, ResourceFn resources) {
  loop::ResidentRequest r;
  r.layout = "palladion.field.sample";
  r.version = 1;
  for (const auto& s : samples) r.contents.push_back(s->hash);
  r.loader = std::make_shared<const Loader>(samples, std::move(resources));
  return r;
}

}  // namespace palladion::render::package
