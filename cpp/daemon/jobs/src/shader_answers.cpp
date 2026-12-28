// What the shaders of a scene answer at points of the surfaces that wear them, for the light that those send on (eval/sent_light.h): the
// code that the build's compiler has examined, run here on the scene's own numbers, tables and images.
#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <map>
#include <mutex>
#include <vector>

#include "palladion/eval/scene.h"
#include "palladion/eval/shaders.h"
#include "palladion/eval/tables.h"
#include "palladion/ir/container.h"
#include "palladion/ir/light_colour.h"
#include "palladion/scene/shaders.h"
#include "palladion/shaderc/answers.h"
#include "shader_stage.h"

namespace palladion::daemon::jobs::detail {
namespace {

namespace S = palladion::schema;
namespace W = palladion::shaderc::wire;
using Texel = std::array<float, 4>;
using Resource = std::function<std::span<const std::uint8_t>(const ir::Hash&)>;

/// An image as a shader samples it: a texel of a small copy is the mean of what it covers, of 16 texels at most where the image is large.
/// What an answer stands for is wide, so that small ones are nearly all that is read.
class Picture {
 public:
  Picture(const S::ImageData& image, bool color) : image_(image), color_(color), width_(image.width()), height_(image.height()) {
    for (std::size_t k = 0; k < 256; ++k) {
      const double v = double(k) / 255;
      codes_[k] = float(v), light_[k] = float(v <= .04045 ? v / 12.92 : std::pow((v + .055) / 1.055, 2.4));
    }
    while (std::max(side(width_, first_), side(height_, first_)) > kSmall) ++first_;
    for (std::uint32_t level = first_; level < levels(); ++level) {
      const std::uint32_t w = side(width_, level), h = side(height_, level);
      std::vector<Texel> made(std::size_t(w) * h);
      for (std::uint32_t y = 0; y < h; ++y)
        for (std::uint32_t x = 0; x < w; ++x) {
          if (level == first_) {
            made[std::size_t(y) * w + x] = covered(level, x, y);
            continue;
          }
          const std::uint32_t w0 = side(width_, level - 1), h0 = side(height_, level - 1);
          Mean mean;
          for (std::uint32_t v = y * h0 / h; v < std::max((y + 1) * h0 / h, y * h0 / h + 1); ++v)
            for (std::uint32_t u = x * w0 / w; u < std::max((x + 1) * w0 / w, x * w0 / w + 1); ++u) mean.add(small_.back()[std::size_t(v) * w0 + u], color_);
          made[std::size_t(y) * w + x] = mean.of(color_);
        }
      small_.push_back(std::move(made));
    }
  }
  std::uint32_t levels() const { return std::uint32_t(std::bit_width(std::max(width_, height_))); }
  Texel at(std::uint32_t level, std::uint32_t x, std::uint32_t y) const {
    return level < first_ ? covered(level, x, y) : small_[level - first_][std::size_t(y) * side(width_, level) + x];
  }
  std::uint32_t width() const { return width_; }
  std::uint32_t height() const { return height_; }

 private:
  static constexpr std::uint32_t kSmall = 64, kWhole = 1 << 18;
  /// A colour counts by its alpha.
  struct Mean {
    Texel sum{}, plain{};
    float many = 0;
    void add(const Texel& t, bool color) {
      for (std::size_t k = 0; k < 3; ++k) sum[k] += t[k] * (color ? t[3] : 1), plain[k] += t[k];
      sum[3] += t[3], ++many;
    }
    Texel of(bool color) const {
      Texel o;
      for (std::size_t k = 0; k < 3; ++k) o[k] = !color ? sum[k] / many : sum[3] > 0 ? sum[k] / sum[3] : plain[k] / many;
      o[3] = sum[3] / many;
      return o;
    }
  };
  static std::uint32_t side(std::uint32_t n, std::uint32_t level) { return std::max(n >> level, 1u); }

  Texel stored(std::uint32_t x, std::uint32_t y) const {
    const std::size_t at = std::size_t(y) * width_ + x;
    if (const auto* p = image_.pixels(); p && p->size()) {
      const std::uint8_t* t = p->data() + 4 * at;
      const auto& of = color_ ? light_ : codes_;
      return {of[t[0]], of[t[1]], of[t[2]], codes_[t[3]]};
    }
    Texel o{0, 0, 0, 1};
    for (std::size_t k = 0; k < std::min<std::size_t>(image_.channels(), 4); ++k) {
      const flatbuffers::uoffset_t i = flatbuffers::uoffset_t(at * image_.channels() + k);
      o[k] = image_.halves() && image_.halves()->size() ? eval::half_value(image_.halves()->Get(i)) : float(image_.numbers()->Get(i)) / 65535;
    }
    return o;
  }
  Texel covered(std::uint32_t level, std::uint32_t x, std::uint32_t y) const {
    if (!level) return stored(x, y);
    const auto part = [](std::uint32_t k, std::uint32_t n, std::uint32_t of) { return std::array{std::uint32_t(std::uint64_t(k) * n / of), std::uint32_t(std::uint64_t(k + 1) * n / of)}; };
    const auto [x0, x1] = part(x, width_, side(width_, level));
    const auto [y0, y1] = part(y, height_, side(height_, level));
    // One of each part of it, anywhere there: at even steps a pattern of fine lines would answer with one of its colours.
    const std::uint32_t wide = std::max(x1 - x0, 1u), high = std::max(y1 - y0, 1u), most = std::uint64_t(width_) * height_ <= kWhole ? 16 : 4, across = std::min(wide, most), down = std::min(high, most);
    std::uint32_t any = (x * 73856093u) ^ (y * 19349663u) ^ (level * 83492791u);
    Mean mean;
    for (std::uint32_t j = 0; j < down; ++j)
      for (std::uint32_t i = 0; i < across; ++i) {
        any = any * 1664525u + 1013904223u;
        const std::uint32_t u0 = i * wide / across, u1 = (i + 1) * wide / across, v0 = j * high / down, v1 = (j + 1) * high / down;
        mean.add(stored(x0 + u0 + (any >> 16) % (u1 - u0), y0 + v0 + (any >> 8 & 0xff) % (v1 - v0)), color_);
      }
    return mean.of(color_);
  }

  const S::ImageData& image_;
  bool color_;
  std::uint32_t width_, height_, first_ = 0;
  std::array<float, 256> codes_, light_;
  std::vector<std::vector<Texel>> small_;  // from `first_` on
};
std::array<std::uint32_t, 4> bits(const Texel& t) {
  return {std::bit_cast<std::uint32_t>(t[0]), std::bit_cast<std::uint32_t>(t[1]), std::bit_cast<std::uint32_t>(t[2]), std::bit_cast<std::uint32_t>(t[3])};
}

/// A table or one sample of numbers on a grid.
shaderc::RunTexture numbers_of(std::shared_ptr<const scene::FieldSample> s, const Resource& resource, bool table) {
  const eval::GridTexture shape = eval::GridTexture::of(s->count);
  shaderc::RunTexture out{shape.width, shape.height, 1, nullptr};
  out.single = table && s->bits != 16;
  out.texel = [s = std::move(s), shape, &resource](std::uint32_t, std::uint32_t x, std::uint32_t y) {
    // The other way round from GridTexture::texel.
    std::uint32_t z = 0;
    if (shape.count[2] > 1) z = y / shape.count[1] * shape.across + x / shape.count[0], x %= shape.count[0], y %= shape.count[1];
    else if (shape.count[0] > shape.kMost) x += shape.kMost * (y / shape.count[1]), y %= shape.count[1];
    else if (shape.count[1] > shape.kMost) y += shape.kMost * (x / shape.count[0]), x %= shape.count[0];
    Texel t{0, 0, 0, 1};
    if (x >= shape.count[0] || y >= shape.count[1] || z >= shape.count[2]) return std::array<std::uint32_t, 4>{};
    const std::vector<float> v = scene::numbers(*s, resource, ((std::size_t(z) * shape.count[1] + y) * shape.count[0] + x) * s->width, s->width);
    std::copy_n(v.begin(), std::min<std::size_t>(v.size(), 4), t.begin());
    return bits(t);
  };
  return out;
}

using Numbers = std::vector<std::array<double, 4>>;
struct Call final : eval::SurfaceAnswers::Call {
  std::unique_ptr<W::CheckT> question;
  shaderc::SceneGives gives;
  std::function<std::shared_ptr<const eval::SurfaceAnswers::Call>(std::span<const eval::SurfaceAnswers::Own>)> again;

  std::shared_ptr<const eval::SurfaceAnswers::Call> with(std::span<const eval::SurfaceAnswers::Own> own) const override { return again(own); }

  void at(std::span<const eval::SurfacePoint> points, std::span<eval::SurfaceAnswer> answers) const override {
    std::vector<shaderc::SurfaceAt> to;
    for (const eval::SurfacePoint& p : points)
      to.push_back({p.position, p.x, p.y, p.own, p.own_x, p.own_y, p.normal, p.front, p.uv, p.uv_x, p.uv_y, p.uv2, p.uv2_x, p.uv2_y, p.color, p.color_x, p.color_y, p.value, p.value_x, p.value_y, p.base, p.frame});
    std::vector<shaderc::SurfaceSaid> said(points.size());
    shaderc::surface_answers(*question, gives, to, said);
    for (std::size_t i = 0; i < said.size(); ++i) {
      const auto light = [&](std::array<float, 3> v) {
        if (said[i].screens) v = ir::to_light(v);
        for (float& c : v) c = std::max(c, 0.f);
        return v;
      };
      answers[i] = {said[i].known, light(said[i].matte), light(said[i].mirror), light(said[i].glow), said[i].rough, said[i].opacity, said[i].steps, said[i].metal};
    }
  }
};

}  // namespace

class ShaderStage::Answers final : public eval::SurfaceAnswers {
 public:
  Answers(const ShaderStage& stage, const ir::Container& package, std::unique_ptr<scene::MaterialCalls> calls) : stage_(stage), package_(package), calls_(std::move(calls)) {
    for (std::size_t i = 0; i < package.resources.size(); ++i) resources_.try_emplace(package.resources[i].hash, i);
  }

  std::shared_ptr<const eval::SurfaceAnswers::Call> call(std::uint32_t surface, const eval::EvaluatedScene& now) override {
    const auto& paints = now.nodes[surface].paints;
    return paints ? of(surface, std::make_shared<const Numbers>(paints->shader.begin(), paints->shader.end()), {}) : nullptr;
  }

 private:
  std::shared_ptr<const eval::SurfaceAnswers::Call> of(std::uint32_t surface, std::shared_ptr<const Numbers> numbers, std::span<const Own> own) {
    const auto c = calls_->at(surface, *numbers, own);
    // What a body is made of has no answer here: its examined code says no colour (shaderc's wrapper.h, MatterSaid).
    if (!c->finite || !eval::on_surface(c->point) || c->point == S::ShaderPoint::Matter) return nullptr;
    if (kept_.size() > 1024) kept_.clear();
    auto& at = kept_[{surface, c->hash}];
    if (at) return at;
    auto made = std::make_shared<detail::Call>();
    made->follows = c->hash;
    made->question = question(*c, made->gives);
    made->again = [this, surface, numbers](std::span<const Own> other) { return of(surface, numbers, other); };
    if (made->question) at = std::move(made);
    return at;
  }
  /// The moment's question, whose code and textures are the scene's own; null where the build has not that shader.
  std::unique_ptr<W::CheckT> question(const scene::ShaderCall& c, shaderc::SceneGives& gives) {
    const Source* x = stage_.source_of(package_, c);
    if (!x) return nullptr;
    const W::CompiledT& code = *x->got->compiled;
    auto& module = modules_[x];
    if (!module) {
      std::vector<std::uint32_t> words(code.examined.size() / 4);
      std::memcpy(words.data(), code.examined.data(), words.size() * 4);
      shaderc::Fault why;
      auto parsed = shaderc::parse(words, why);
      if (!parsed) return nullptr;
      module = std::make_shared<const shaderc::Module>(std::move(*parsed));
    }
    auto q = std::make_unique<W::CheckT>();
    gives.modules[q.get()] = module;
    q->point = code.point, q->reads = code.reads, q->lamps = code.lamps, q->passes = code.passes;
    for (const auto& f : code.fields) q->fields.push_back(std::make_unique<W::FieldT>(*f));
    q->width = c.width, q->height = c.height, q->seed = c.seed, q->format = std::uint8_t(c.format);
    W::CheckValuesT& given = *q->scene.emplace_back(std::make_unique<W::CheckValuesT>());
    given.words = scene::params_words(*package_.package()->baked()->shaders()->Get(c.shader), c);
    std::size_t k = 0;
    for (const auto& f : code.fields) {
      const auto type = S::ShaderFieldType(f->type);
      if (eval::holds_numbers(type) || type == S::ShaderFieldType::Sampler) continue;
      const bool grid = eval::grid_axes(type) != 0;
      for (const std::size_t end = k + (grid ? scene::kFieldTextures : 1); k < end && k < c.textures.size(); ++k) {
        const auto& t = c.textures[k];
        W::CheckTextureT& to = *given.textures.emplace_back(std::make_unique<W::CheckTextureT>());
        if (t.made) to.maker = question(*t.made, gives);
        else if (t.sample) gives.textures[&to] = numbers_of(t.sample, resource_, !grid);
        else if (t.field) continue;  // a made field's smaller copies are the frame's to make: nobody can tell it here
        else if (const auto p = picture(t.image, f->color))
          gives.textures[&to] = {p->width(), p->height(), p->levels(), [p](std::uint32_t level, std::uint32_t u, std::uint32_t v) { return bits(p->at(level, u, v)); }};
      }
    }
    for (const auto& s : c.samplers) {
      given.samplers.push_back(std::make_unique<W::CheckSamplerT>());
      given.samplers.back()->smooth = s.smooth, given.samplers.back()->wrap_u = std::uint8_t(s.u), given.samplers.back()->wrap_v = std::uint8_t(s.v);
    }
    return q;
  }
  /// Null for a clip's: its pictures are in no package.
  std::shared_ptr<const Picture> picture(const ir::Hash& hash, bool color) {
    const auto i = resources_.find(hash);
    if (i == resources_.end()) return nullptr;
    auto& held = pictures_[{hash, color}];
    if (!held) held = std::make_shared<const Picture>(*flatbuffers::GetRoot<S::ImageData>(package_.resource(i->second).data()), color);
    return held;
  }

  const ShaderStage& stage_;
  const ir::Container& package_;
  const std::unique_ptr<scene::MaterialCalls> calls_;
  std::map<ir::Hash, std::size_t> resources_;
  const Resource resource_ = [this](const ir::Hash& r) { return package_.resource(resources_.at(r)); };
  std::map<std::pair<std::uint32_t, ir::Hash>, std::shared_ptr<const eval::SurfaceAnswers::Call>> kept_;
  std::map<const Source*, std::shared_ptr<const shaderc::Module>> modules_;
  std::map<std::pair<ir::Hash, bool>, std::shared_ptr<const Picture>> pictures_;
};

eval::OpenSurfaceAnswers ShaderStage::answers() const {
  if (std::ranges::none_of(sources_, &Source::material)) return {};
  return [this](const ir::Container& package, const eval::SceneEvaluator& scene) -> std::unique_ptr<eval::SurfaceAnswers> {
    ir::Diagnostics said;  // the build's own check of its shaders tells what is wrong with one
    auto calls = scene::MaterialCalls::of(scene, said);
    return calls ? std::make_unique<Answers>(*this, package, std::move(calls)) : nullptr;
  };
}

}  // namespace palladion::daemon::jobs::detail
