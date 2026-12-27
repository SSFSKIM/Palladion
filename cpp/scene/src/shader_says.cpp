#include "palladion/scene/shader_says.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <map>
#include <mutex>
#include <optional>
#include <string_view>
#include <tuple>
#include <unordered_map>
#include <vector>

#include "palladion/eval/stop_colours.h"
#include "palladion/eval/tables.h"
#include "palladion/scene/shaders.h"
#include "palladion/shaderc/asked.h"
#include "scene_impl.h"
#include "shaders.h"

namespace palladion::scene {

namespace S = schema;

namespace {

/// A sample of a table or of numbers on a grid, as the texture that a kernel reads it from (tables.h GridTexture).
shaderc::RunTexture texture_of(const std::shared_ptr<const std::vector<float>>& numbers, const FieldSample& s, bool table) {
  shaderc::RunTexture out;
  const eval::GridTexture grid = table ? eval::GridTexture{} : eval::GridTexture::of(s.count);
  out.width = table ? s.count[0] : grid.width, out.height = table ? s.count[1] : grid.height;
  out.single = s.bits != 16;
  std::vector<std::uint32_t> where(std::size_t(out.width) * out.height, ~0u);  // by texel, the place's
  if (!table) {
    std::uint32_t at = 0;
    for (std::uint32_t z = 0; z < s.count[2]; ++z)
      for (std::uint32_t y = 0; y < s.count[1]; ++y)
        for (std::uint32_t x = 0; x < s.count[0]; ++x, ++at) {
          const auto [u, v] = grid.texel(x, y, z);
          where[std::size_t(v) * out.width + u] = at;
        }
  }
  out.texel = [numbers, where = std::move(where), table, wide = out.width, parts = std::size_t(s.width)](std::uint32_t, std::uint32_t x, std::uint32_t y) {
    std::array<std::uint32_t, 4> o{0, 0, 0, std::bit_cast<std::uint32_t>(1.f)};
    const std::uint32_t texel = y * wide + x, at = table ? texel : where[texel];
    for (std::size_t k = 0; k < parts && at != ~0u; ++k) o[k] = std::bit_cast<std::uint32_t>((*numbers)[at * parts + k]);
    return o;
  };
  return out;
}

/// A picture of the package, with its smaller copies, each texel the mean of the four under it: as a frame's (render/pictures). `light`: a
/// colour, whose parts are made linear before any mean.
shaderc::RunTexture texture_of(const S::ImageData& image, bool light) {
  static const auto codes = [] {
    std::array<std::array<float, 256>, 2> t;
    for (std::size_t k = 0; k < 256; ++k) t[0][k] = float(k) / 255, t[1][k] = float(eval::StopColours::decoded(double(k) / 255));
    return t;
  }();
  struct Copy {
    std::uint32_t width, height;
    std::vector<std::array<float, 4>> texels;
  };
  const std::uint32_t w = image.width(), h = image.height();
  const auto first = [from = image.pixels()->data(), w, light](std::uint32_t x, std::uint32_t y) {
    const std::uint8_t* t = from + 4 * (std::size_t(y) * w + x);
    return std::array{codes[light][t[0]], codes[light][t[1]], codes[light][t[2]], codes[0][t[3]]};
  };
  const auto smaller = std::make_shared<std::vector<Copy>>();
  for (std::uint32_t a = w, b = h; a > 1 || b > 1;) {
    const std::uint32_t c = std::max(a / 2, 1u), d = std::max(b / 2, 1u);
    Copy to{c, d, std::vector<std::array<float, 4>>(std::size_t(c) * d)};
    for (std::uint32_t y = 0; y < d; ++y)
      for (std::uint32_t x = 0; x < c; ++x) {
        auto& o = to.texels[std::size_t(y) * c + x];
        for (const auto [i, j] : {std::pair{0u, 0u}, {1u, 0u}, {0u, 1u}, {1u, 1u}}) {
          const std::uint32_t u = std::min(2 * x + i, a - 1), v = std::min(2 * y + j, b - 1);
          const auto t = smaller->empty() ? first(u, v) : smaller->back().texels[std::size_t(v) * a + u];
          for (std::size_t k = 0; k < 4; ++k) o[k] += t[k] / 4;
        }
      }
    smaller->push_back(std::move(to)), a = c, b = d;
  }
  shaderc::RunTexture out;
  out.width = w, out.height = h, out.levels = std::uint32_t(smaller->size()) + 1;
  out.texel = [first, smaller](std::uint32_t level, std::uint32_t x, std::uint32_t y) {
    const auto t = level ? (*smaller)[level - 1].texels[std::size_t(y) * (*smaller)[level - 1].width + x] : first(x, y);
    return std::array{std::bit_cast<std::uint32_t>(t[0]), std::bit_cast<std::uint32_t>(t[1]), std::bit_cast<std::uint32_t>(t[2]), std::bit_cast<std::uint32_t>(t[3])};
  };
  return out;
}

/// What a texel of a format keeps of the four parts that a shader gives it: what it lacks is 0, and 1 in alpha.
auto kept_by(S::TexelFormat format) {
  return [parts = std::size_t(1) << std::uint32_t(format) % 3, one = format >= S::TexelFormat::Uint ? 1u : std::bit_cast<std::uint32_t>(1.f)](shaderc::Asked::Texel t) {  // of one, two or four of each kind
    for (std::size_t k = parts; k < 4; ++k) t[k] = k == 3 ? one : 0;
    return t;
  };
}

/// What another shader makes, each texel as it is read.
shaderc::RunTexture texture_of(std::shared_ptr<const shaderc::Asked> maker, const ShaderCall& call) {
  struct Had {
    std::mutex lock;
    std::unordered_map<std::uint64_t, std::array<std::uint32_t, 4>> texels;
  };
  shaderc::RunTexture out;
  out.width = call.width, out.height = call.height;
  out.texel = [maker = std::move(maker), had = std::make_shared<Had>(), kept = kept_by(call.format)](std::uint32_t, std::uint32_t x, std::uint32_t y) {
    const std::uint64_t at = std::uint64_t(y) << 32 | x;
    {
      const std::lock_guard hold(had->lock);
      if (const auto t = had->texels.find(at); t != had->texels.end()) return t->second;
    }
    const auto now = kept(maker->texel(x, y).value_or(shaderc::Asked::Texel{}));
    const std::lock_guard hold(had->lock);
    return had->texels.try_emplace(at, now).first->second;
  };
  return out;
}

/// The numbers that a shader makes for a grid, each held from its least to its greatest, and beside them their smaller copies
/// (tables.h GridCopies; shaders/fields/held.slang).
shaderc::RunTexture texture_of(shaderc::RunTexture made, const MadeField& field) {
  struct Copies {
    std::once_flag once;
    std::vector<std::vector<std::array<float, 4>>> levels;  // from the first
  };
  const std::uint32_t w = made.width, h = made.height;
  const eval::GridCopies shape = eval::GridCopies::of(eval::GridTexture::of({w, h, 1}));
  shaderc::RunTexture out = made;
  out.width = shape.width, out.height = shape.height;
  const auto held = [from = std::move(made.texel), least = field.least, greatest = field.greatest](std::uint32_t x, std::uint32_t y) {
    const auto t = from(0, x, y);
    std::array<float, 4> v;
    for (std::size_t k = 0; k < 4; ++k) {
      const float n = std::bit_cast<float>(t[k]);
      v[k] = n >= least[k] ? std::min(n, greatest[k]) : least[k];  // no number is the least
    }
    return v;
  };
  const auto copies = [held, w, h, shape, kind = field.kind] {
    const auto places = [](std::uint32_t n, std::uint32_t l) { return ((n - 1) >> l) + 1; };
    std::vector<std::vector<std::array<float, 4>>> levels(shape.levels);
    std::vector<std::array<double, 4>> sums;  // of the level before
    for (std::uint32_t l = 1; l <= shape.levels; ++l) {
      const std::uint32_t across = places(w, l), down = places(h, l), a = places(w, l - 1), b = places(h, l - 1);
      std::vector<std::array<double, 4>> now(std::size_t(across) * down);
      if (kind != S::ColumnKind::Whole)
        for (std::uint32_t y = 0; y < b; ++y)
          for (std::uint32_t x = 0; x < a; ++x) {
            std::array<double, 4> v;
            if (l > 1) {
              v = sums[std::size_t(y) * a + x];
            } else {
              const auto n = held(x, y);
              const double share = kind == S::ColumnKind::Light ? n[3] : 1;
              v = {n[0] * share, n[1] * share, n[2] * share, n[3]};
            }
            auto& to = now[std::size_t(y / 2) * across + x / 2];
            for (std::size_t k = 0; k < 4; ++k) to[k] += v[k];
          }
      auto& level = levels[l - 1];
      level.reserve(now.size());
      for (std::uint32_t y = 0; y < down; ++y)
        for (std::uint32_t x = 0; x < across; ++x) {
          const std::uint32_t u = x << l, v = y << l;
          if (kind == S::ColumnKind::Whole) {
            level.push_back(held(std::min(u + (1u << l) / 2, w - 1), std::min(v + (1u << l) / 2, h - 1)));
            continue;
          }
          const auto& s = now[std::size_t(y) * across + x];
          const double many = double(std::min(u + (1u << l), w) - u) * double(std::min(v + (1u << l), h) - v), over = kind == S::ColumnKind::Light ? (s[3] > 0 ? s[3] : 1) : many;
          level.push_back({float(s[0] / over), float(s[1] / over), float(s[2] / over), float(s[3] / many)});
        }
      sums = std::move(now);
    }
    return levels;
  };
  out.texel = [held, copies, w, h, shape, had = std::make_shared<Copies>()](std::uint32_t, std::uint32_t x, std::uint32_t y) {
    std::array<float, 4> v{};
    if (x < w && y < h) {
      v = held(x, y);
    } else {
      std::call_once(had->once, [&] { had->levels = copies(); });
      const bool wide = w >= h;  // the copies lie below, one after another to the right
      const std::uint32_t along = wide ? x : y, aside = wide ? y - h : x - w;
      for (std::uint32_t l = shape.levels; l; --l) {
        const std::uint32_t from = eval::GridCopies::along(std::max(w, h), l), a = ((w - 1) >> l) + 1, b = ((h - 1) >> l) + 1;
        if (along < from) continue;
        if (along - from < (wide ? a : b) && aside < (wide ? b : a)) v = had->levels[l - 1][wide ? std::size_t(aside) * a + along - from : std::size_t(along - from) * a + aside];
        break;
      }
    }
    return std::array{std::bit_cast<std::uint32_t>(v[0]), std::bit_cast<std::uint32_t>(v[1]), std::bit_cast<std::uint32_t>(v[2]), std::bit_cast<std::uint32_t>(v[3])};
  };
  return out;
}

class Says final : public eval::ShaderSays {
 public:
  using Open = std::function<std::pair<std::shared_ptr<const shaderc::Asked>, float>()>;
  Says(Open open, bool matter) : open_(std::move(open)), matter_(matter) {}
  bool opens() const override {
    std::call_once(once_, [&] { std::tie(asked_, seconds_) = open_(); });
    return asked_ != nullptr;
  }
  Sent inside(const std::array<float, 3>& place, float width, float depth) const override {
    const auto o = matter_ ? asked_->inside({place, width, seconds_, depth}) : std::nullopt;
    return o ? Sent{o->color, o->light} : Sent{};
  }
  std::optional<Look> surface(const Point& p) const override {
    if (matter_) return std::nullopt;
    shaderc::SurfaceAsked at{.position = p.position, .position_x = p.position_x, .position_y = p.position_y, .own = p.own, .own_x = p.own_x, .own_y = p.own_y, .normal = p.normal, .flat = p.flat, .to_eye = p.flat,
                             .uv = p.uv, .uv_x = p.uv_x, .uv_y = p.uv_y, .uv2 = p.uv2, .uv2_x = p.uv2_x, .uv2_y = p.uv2_y, .color = p.color, .value = p.value, .tangent = p.tangent, .base = p.base, .frame = p.frame};
    if (!asked_->by_eye()) {
      const auto o = asked_->on(at);
      return o ? std::optional(Look{o->color, o->light, o->metal, o->roughness, o->opacity}) : std::nullopt;
    }
    // One that glows at its rim, say, sends its light to all sides: the mean of four, each of as much of it as any other, by the cosine.
    const auto& n = p.flat;
    const float s = n[2] < 0 ? -1.f : 1.f, a = -1 / (s + n[2]), b = n[0] * n[1] * a;
    const std::array<float, 3> x{1 + s * n[0] * n[0] * a, s * b, -s * n[0]}, y{b, s + n[1] * n[1] * a, -n[1]};
    Look mean{.opacity = 0};
    for (int k = 0; k < 4; ++k) {
      const float out = (float(k) + .5f) / 4, side = std::sqrt(out), up = std::sqrt(1 - out);
      const float c = k == 0 ? side : k == 2 ? -side : 0, d = k == 1 ? side : k == 3 ? -side : 0;
      for (std::size_t i = 0; i < 3; ++i) at.to_eye[i] = x[i] * c + y[i] * d + n[i] * up;
      const auto o = asked_->on(at);
      if (!o) return std::nullopt;
      for (std::size_t i = 0; i < 3; ++i) mean.color[i] += o->color[i] / 4, mean.light[i] += o->light[i] / 4;
      mean.metal += o->metal / 4, mean.roughness += o->roughness / 4, mean.opacity += o->opacity / 4;
    }
    return mean;
  }

 private:
  const Open open_;
  mutable std::once_flag once_;
  mutable std::shared_ptr<const shaderc::Asked> asked_;
  mutable float seconds_ = 0;
  const bool matter_;
};

class OfScene final : public eval::SceneSays {
 public:
  OfScene(const eval::SceneEvaluator::Impl& e, detail::ShaderPlan plan, const ExaminedCode& examined) : e_(e), plan_(std::move(plan)), examined_(examined) {}

  std::shared_ptr<const eval::ShaderSays> says(std::uint32_t shader, const Given& given) const override {
    const std::int64_t at = plan_.place(shader);
    if (at < 0) return nullptr;
    const S::ShaderPoint point = plan_.shaders[std::size_t(at)].fixed.point;
    if (point != S::ShaderPoint::Matter && point != S::ShaderPoint::SurfaceMaterial) return nullptr;
    const auto call = detail::material_at(plan_, shader, [&](std::uint32_t value, S::PropertyId, std::uint32_t component) { return given(value, component); });
    if (!call->finite) return nullptr;
    const std::lock_guard hold(lock_);
    auto& had = said_[call->hash];
    if (!had) {
      had = std::make_shared<Says>([this, call] { return asked(*call); }, point == S::ShaderPoint::Matter);
      had->hash = call->hash, had->reads_depth = call->reads_depth, had->uses_base = call->uses_base;
    }
    return had;
  }

 private:
  std::pair<std::shared_ptr<const shaderc::Asked>, float> asked(const ShaderCall& call) const {
    const std::lock_guard hold(opening_);
    auto g = kernel(call);
    if (!g) return {};
    const auto of = call.point == S::ShaderPoint::Matter ? &shaderc::Asked::matter : &shaderc::Asked::surface;
    return {of(g->code, std::move(g->words), std::move(g->with)), g->seconds};
  }
  /// The texture that one makes, once for all who read it.
  std::optional<shaderc::RunTexture> made(const ShaderCall& call) const {
    const auto [had, fresh] = made_.try_emplace(call.hash);
    if (!fresh) return had->second;
    auto g = kernel(call);
    if (!g) return std::nullopt;
    std::optional<shaderc::RunTexture> out;
    if (const S::BakedShader& row = *e_.pkg->baked()->shaders()->Get(call.shader); row.passes()) {
      const std::span<const std::uint8_t> bytes = resource(e_.container->resources[row.passes()->index()].hash);
      const auto* rule = bytes.empty() ? nullptr : flatbuffers::GetRoot<S::ShaderBinary>(bytes.data());
      if (rule && rule->code())
        out = shaderc::Asked::in_passes(g->code, {rule->code()->data(), rule->code()->size()}, std::move(g->words), std::move(g->with), call.width, call.height, call.seed, kept_by(call.format));
    } else if (auto code = shaderc::Asked::texture(g->code, std::move(g->words), std::move(g->with), call.width, call.height, call.seed)) {
      out = texture_of(std::move(code), call);
    }
    if (out) out->single = full(call);
    return had->second = std::move(out);
  }
  static bool full(const ShaderCall& call) { return call.point == S::ShaderPoint::DataTexel && call.format >= S::TexelFormat::Float && call.format <= S::TexelFormat::Float4; }
  /// What a kernel is asked with; nothing where it can't be.
  struct Kernel {
    std::span<const std::uint8_t> code;
    std::vector<std::uint32_t> words;
    std::vector<shaderc::RunResource> with;
    float seconds = 0;
  };
  std::optional<Kernel> kernel(const ShaderCall& call) const {
    const S::BakedShader& row = *e_.pkg->baked()->shaders()->Get(call.shader);
    Kernel out{.code = examined_(e_.container->resources[row.source()->index()].hash, row.type_name()->string_view(), eval::key_of(row.formula_key()), row.point(), full(call)), .words = params_words(row, call)};
    if (out.code.empty()) return std::nullopt;
    auto& [code, words, with, seconds] = out;
    // Its numbers, without the engine's own, which are told with the place; and what its handles stand for: both in the order of its fields.
    std::size_t word = 0, texture = 0, sampler = 0;
    for (std::uint32_t k = 0; row.fields() && k < row.fields()->size(); ++k) {
      const S::ShaderField& f = *row.fields()->Get(k);
      if (eval::holds_numbers(f.type())) {
        const std::size_t n = std::size_t(f.size()) * f.elements();
        const std::string_view name = f.name()->string_view();
        if (name != eval::kSecondsField && name != eval::kInsideWayField && name != eval::kInsideLightField && name != eval::kInsideRestField) {
          word += n;
          continue;
        }
        if (name == eval::kSecondsField) seconds = std::bit_cast<float>(words[word]);
        words.erase(words.begin() + std::ptrdiff_t(word), words.begin() + std::ptrdiff_t(word + n));
      } else if (f.type() == S::ShaderFieldType::Sampler) {
        const ShaderCall::Sampler& s = call.samplers[sampler++];
        with.emplace_back().sampler = {s.smooth, std::uint8_t(s.u), std::uint8_t(s.v)};
      } else if (eval::grid_axes(f.type())) {
        for (std::uint32_t n = 0; n < kFieldTextures; ++n, ++texture) {
          const ShaderCall::Texture& t = call.textures[texture];
          if (t.sample) {
            with.emplace_back().texture = texture_of(numbers_of(*t.sample), *t.sample, false);
          } else if (call.again(texture)) {
            with.push_back(with.back());
          } else {
            auto by = t.field ? made(*t.field->maker) : std::nullopt;
            if (!by) return std::nullopt;
            with.emplace_back().texture = texture_of(std::move(*by), *t.field);
          }
        }
      } else {
        const ShaderCall::Texture& t = call.textures[texture++];
        if (t.sample) {
          with.emplace_back().texture = texture_of(numbers_of(*t.sample), *t.sample, true);
        } else if (t.made) {
          auto by = made(*t.made);
          if (!by) return std::nullopt;
          with.emplace_back().texture = std::move(by);
        } else {
          const std::span<const std::uint8_t> bytes = resource(t.image);
          const auto* image = bytes.empty() ? nullptr : flatbuffers::GetRoot<S::ImageData>(bytes.data());
          if (!image || !image->pixels() || !image->width() || !image->height()) return std::nullopt;
          auto& had = pictures_[{t.image, f.color()}];
          if (!had) had = std::make_shared<const shaderc::RunTexture>(texture_of(*image, f.color()));
          with.emplace_back().texture = *had;
        }
      }
    }
    return out;
  }
  std::span<const std::uint8_t> resource(const Hash& h) const {
    const auto at = std::ranges::find(e_.container->resources, h, [](const auto& r) { return r.hash; });
    return at == e_.container->resources.end() ? std::span<const std::uint8_t>() : e_.container->resource(std::size_t(at - e_.container->resources.begin()));
  }
  std::shared_ptr<const std::vector<float>> numbers_of(const FieldSample& s) const {
    auto& at = numbers_[s.hash];
    if (!at)
      at = std::make_shared<const std::vector<float>>(numbers(s, [&](const Hash& h) { return resource(h); }, 0, std::size_t(s.count[0]) * s.count[1] * s.count[2] * s.width));
    return at;
  }

  const eval::SceneEvaluator::Impl& e_;
  const detail::ShaderPlan plan_;
  const ExaminedCode& examined_;
  mutable std::mutex lock_, opening_;  // of said_, and of the rest
  mutable std::map<Hash, std::shared_ptr<Says>> said_;                                 // by the call's
  mutable std::map<Hash, std::optional<shaderc::RunTexture>> made_;                    // likewise
  mutable std::map<Hash, std::shared_ptr<const std::vector<float>>> numbers_;          // by the sample's
  mutable std::map<std::pair<Hash, bool>, std::shared_ptr<const shaderc::RunTexture>> pictures_;  // and whether it is a colour
};

class Opens final : public eval::OpensShaderSays {
 public:
  explicit Opens(ExaminedCode examined) : examined_(std::move(examined)) {}
  std::unique_ptr<const eval::SceneSays> of(const eval::SceneEvaluator& scene) const override {
    const eval::SceneEvaluator::Impl& e = eval::impl_of(scene);
    if (!e.pkg->baked() || !e.pkg->baked()->shaders()) return nullptr;
    ir::Diagnostics none;
    auto plan = detail::shader_plan(e, none);
    return plan ? std::make_unique<const OfScene>(e, std::move(*plan), examined_) : nullptr;
  }

 private:
  const ExaminedCode examined_;
};

}  // namespace

std::unique_ptr<const eval::OpensShaderSays> shader_says(ExaminedCode examined) { return std::make_unique<const Opens>(std::move(examined)); }

}  // namespace palladion::scene
