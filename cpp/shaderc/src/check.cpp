#include "check.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <unordered_map>
#include <utility>

#include "modules.h"
#include "palladion/shaderc/spirv.h"
#include "wrapper.h"

namespace palladion::shaderc {
namespace {

// An invocation this long could be drawn by no GPU: at 1920 x 1080 it is 8e12 steps a frame. And all of a check's, with
// those of the textures it reads: a shader that takes them all is tried at fewer places and on less of its ranges.
constexpr std::uint64_t kMostSteps = 4'000'000, kAllSteps = 40'000'000;

/// The same numbers on every machine.
struct Random {
  std::uint64_t s;
  std::uint32_t next() {
    s += 0x9e3779b97f4a7c15ull;
    std::uint64_t z = s;
    z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ull;
    z = (z ^ (z >> 27)) * 0x94d049bb133111ebull;
    return std::uint32_t((z ^ (z >> 31)) >> 32);
  }
  float unit() { return float(next() >> 8) * 0x1p-24f; }
  std::uint32_t below(std::uint32_t n) { return std::uint32_t(std::uint64_t(next()) * n >> 32); }
};
std::uint32_t hashed(std::uint32_t a, std::uint32_t b, std::uint32_t c) { return Random{std::uint64_t(a) << 40 ^ std::uint64_t(b) << 20 ^ c}.next(); }
std::uint32_t bits(float v) { return std::bit_cast<std::uint32_t>(v); }
float real(std::uint32_t v) { return std::bit_cast<float>(v); }

std::string shown(double v) {
  char s[32];
  std::snprintf(s, sizeof s, "%.4g", v);
  return s;
}

using Bits = std::array<std::uint32_t, 4>;

/// A colour of a frame: black, white, clear, brighter than white, outside sRGB (a negative part), and all between.
Bits frame_colour(std::uint32_t x, std::uint32_t y, std::uint32_t kind) {
  static const float fixed[][4] = {{0, 0, 0, 1}, {1, 1, 1, 1}, {0, 0, 0, 0}, {12, 9, 4, 1}, {-0.05f, 0.8f, 0.2f, 1}, {0.2f, 0.1f, 0, 0.25f}};
  Bits o;
  if (kind < std::size(fixed)) {
    for (int k = 0; k < 4; ++k) o[std::size_t(k)] = bits(fixed[kind][k]);
    return o;
  }
  Random r{hashed(x, y, kind)};
  const float alpha = r.below(4) ? 1.0f : r.unit();
  for (std::size_t k = 0; k < 3; ++k) o[k] = bits(r.unit() * alpha);
  o[3] = bits(alpha);
  return o;
}
constexpr std::uint32_t kColours = 6;

class Shader {
 public:
  explicit Shader(const wire::CheckT& q) : q_(q), block_(block_of(q.fields)) {
    std::vector<std::uint32_t> words(q.examined.size() / 4);
    std::memcpy(words.data(), q.examined.data(), words.size() * 4);
    Fault why;
    module_ = parse(words, why);
    if (!module_) return;
    given_ = {block_.handles_from(), block_.leaves(), {}, {}};
    for (const EngineModule& m : modules()) given_.engine_files.emplace_back(m.path);
    runner_ = std::make_unique<Runner>(*module_, given_);
    // Its resources, by its handles, then the frame.
    frame_ = block_.handles;
    resources_.resize(frame_);
    resources_.push_back({RunTexture{q.width, q.height, 1,
                                     [this](std::uint32_t, std::uint32_t x, std::uint32_t y) {
                                       far_x_ = std::max(far_x_, std::abs(std::int64_t(x) - at_[0]));
                                       far_y_ = std::max(far_y_, std::abs(std::int64_t(y) - at_[1]));
                                       return frame_colour(x, y, colour_);
                                     }},
                          {}});
  }
  explicit operator bool() const { return runner_ != nullptr; }
  bool effect() const { return q_.point != kDataTexel; }

  /// The textures and samplers of one moment, for what runs after.
  void give(const wire::CheckValuesT& moment) {
    if (&moment == given_from_ || !runner_) return;
    given_from_ = &moment;
    std::size_t texture = 0, sampler = 0, k = 0;
    for (const auto& f : q_.fields) {
      if (f->type <= kBool) continue;
      RunResource r;
      if (f->type == kSampler) {
        if (sampler < moment.samplers.size()) r.sampler = {moment.samplers[sampler]->smooth, moment.samplers[sampler]->wrap_u, moment.samplers[sampler]->wrap_v};
        ++sampler;
      } else {
        const wire::CheckT* maker = texture < moment.textures.size() ? moment.textures[texture]->maker.get() : nullptr;
        r.texture = maker ? made(*maker) : image(std::uint32_t(texture));
        ++texture;
      }
      resources_[k++] = std::move(r);
    }
  }

  /// Its steps are with those of the textures it had made.
  Outcome at(const std::vector<std::uint32_t>& words, std::uint32_t reach, std::uint32_t x, std::uint32_t y, std::uint32_t colour) {
    std::vector<std::uint32_t> push(block_.leaves());
    push[2] = q_.width;  // the region: the whole
    push[3] = q_.height;
    push[4] = q_.width;
    push[5] = q_.height;
    push[6] = q_.seed;
    push[7] = reach;
    std::copy_n(words.begin(), std::min<std::size_t>(words.size(), block_.words), push.begin() + kWrapperWords);
    for (std::uint32_t k = 0; k < block_.handles; ++k) push[block_.handles_from() + 2 * k] = k;
    push[block_.handles_to()] = 0xffffu;
    push[block_.handles_to() + 2] = frame_;
    at_ = {x, y};
    colour_ = colour;
    far_x_ = far_y_ = 0;
    Outcome o = runner_->run(push, {x, y, 0}, resources_, kMostSteps);
    o.steps += std::exchange(*making_, 0);
    return o;
  }
  std::int64_t farthest() const { return std::max(far_x_, far_y_); }

 private:
  // An image: 8 bits a number, whatever the scene's holds.
  static RunTexture image(std::uint32_t which) {
    return {64, 64, 7, [which](std::uint32_t level, std::uint32_t x, std::uint32_t y) {
              Bits o;
              Random r{hashed(x, y, which * 8 + level)};
              for (std::size_t k = 0; k < 4; ++k) o[k] = bits(float(k == 3 && r.below(4) ? 255u : r.below(256)) / 255.0f);
              return o;
            }};
  }
  // A texture another shader makes: that shader, where it is read, once for each texel. What its format lacks reads as 0,
  // and as 1 in alpha.
  RunTexture made(const wire::CheckT& q) {
    auto from = std::make_shared<Shader>(q);
    if (!*from || q.scene.empty()) return {q.width, q.height, 1, [](std::uint32_t, std::uint32_t, std::uint32_t) { return Bits{}; }};
    from->give(*q.scene[0]);
    auto had = std::make_shared<std::unordered_map<std::uint64_t, Bits>>();
    const std::size_t parts = std::size_t(1) << q.format % 3;
    const std::uint32_t one = q.format >= 6 ? 1u : bits(1.0f);
    return {q.width, q.height, 1, [from, &q, had, parts, one, making = making_](std::uint32_t, std::uint32_t x, std::uint32_t y) {
              const auto [t, fresh] = had->try_emplace(std::uint64_t(y) << 32 | x);
              if (fresh) {
                const Outcome o = from->at(q.scene[0]->words, 0, x, y, 0);
                *making += o.steps;
                t->second = o.bits;
                for (std::size_t k = parts; k < 4; ++k) t->second[k] = k == 3 ? one : 0;
              }
              return t->second;
            }};
  }

  const wire::CheckT& q_;
  Block block_;
  std::optional<Module> module_;
  Given given_;
  std::unique_ptr<Runner> runner_;
  std::vector<RunResource> resources_;
  const wire::CheckValuesT* given_from_ = nullptr;
  std::shared_ptr<std::uint64_t> making_ = std::make_shared<std::uint64_t>(0);  // the steps of textures made for this run
  std::uint32_t frame_ = 0, colour_ = 0;
  std::array<std::int64_t, 2> at_{};
  std::int64_t far_x_ = 0, far_y_ = 0;
};

class Check {
 public:
  explicit Check(const wire::CheckT& q) : q_(q), shader_(q), out_(std::make_unique<wire::CheckedT>()), random_{q.seed} {}

  std::unique_ptr<wire::CheckedT> run() {
    if (!shader_ || q_.scene.empty()) {
      say({{}, "the check could not read its code"}, "");
      return std::move(out_);
    }
    // The corners and the middle, then anywhere; each on another colour.
    std::vector<std::array<std::uint32_t, 2>> places = {{q_.width / 2, q_.height / 2}, {0, 0}, {q_.width - 1, q_.height - 1}, {q_.width - 1, 0}, {0, q_.height - 1}};
    while (places.size() < 40) places.push_back({random_.below(q_.width), random_.below(q_.height)});
    const bool any = std::any_of(q_.fields.begin(), q_.fields.end(), [](const auto& f) { return f->ranged; });
    // Every moment at a few places before any at more, and the ranges have a part of the steps for themselves.
    most_ = any ? kAllSteps / 4 * 3 : kAllSteps;
    constexpr std::uint32_t kFirst = 5;
    for (const std::uint32_t from : {0u, kFirst})
      for (const auto& moment : q_.scene) {
        shader_.give(*moment);
        for (std::uint32_t k = from; k < (from ? places.size() : kFirst); ++k) one(moment->words, moment->reach, places[k], shader_.effect() ? k % 10 : 0, "");
        if (!from && q_.point == kFrameFilter) reach(*moment);
      }
    most_ = kAllSteps;
    std::vector<std::uint32_t> words;
    for (std::uint32_t round = 0; any && round < 64; ++round) {
      const auto& moment = *q_.scene[round % q_.scene.size()];
      shader_.give(moment);
      words = moment.words;
      const std::string with = ranged(words, round);
      for (std::uint32_t k = 0; k < 6; ++k) {
        const std::uint32_t p = round * 6 + k;
        one(words, moment.reach, places[p % places.size()], shader_.effect() ? p % 10 : 0, with);
      }
    }
    return std::move(out_);
  }

 private:
  // Every ranged field somewhere in its range: all at the low end, all at the high, then each at either or between.
  std::string ranged(std::vector<std::uint32_t>& words, std::uint32_t round) {
    std::string with;
    std::uint32_t at = 0;
    for (const auto& f : q_.fields) {
      if (f->type > kBool) continue;
      const std::uint32_t n = std::uint32_t(f->size) * f->elements;
      for (std::uint32_t k = 0; f->ranged && k < n; ++k) {
        const std::uint32_t pick = round < 2 ? round : random_.below(4);
        const double v = pick == 0 ? f->low : pick == 1 ? f->high : f->low + (f->high - f->low) * double(random_.unit());
        const double whole = std::nearbyint(std::clamp(v, std::ceil(f->low), std::max(std::ceil(f->low), std::floor(f->high))));
        words[at + k] = f->type == kFloat ? bits(float(v)) : f->type == kInt ? std::uint32_t(std::int32_t(whole)) : std::uint32_t(whole);
        if (k < 4) with += (with.empty() ? "" : ", ") + f->name + (n > 1 ? "[" + std::to_string(k) + "]" : "") + " = " + shown(f->type == kFloat ? v : whole);
      }
      at += n;
    }
    return with;
  }

  void one(const std::vector<std::uint32_t>& words, std::uint32_t reach, std::array<std::uint32_t, 2> p, std::uint32_t colour, const std::string& with) {
    if (out_->steps > most_ || out_->messages.size() >= 8) return;
    const Outcome o = shader_.at(words, reach, p[0], p[1], colour);
    out_->steps += o.steps;
    ++out_->runs;
    const std::string where = "at " + std::string(shader_.effect() ? "pixel " : "texel ") + std::to_string(p[0]) + ", " + std::to_string(p[1]) + " of " + std::to_string(q_.width) + " x " +
                              std::to_string(q_.height) + (shader_.effect() && colour < kColours ? ", on the colour " + colour_text(p, colour) : "") + (with.empty() ? "" : ", with " + with);
    if (o.fault) return say(*o.fault, where);
    for (const auto& odd : o.odd)
      if (odd) return say({odd->at, "returns what is no finite number, from " + odd->what}, where);
    if (!o.stored) return say({{}, "returns nothing"}, where);
    if (const float alpha = real(o.bits[3]); shader_.effect() && !(alpha >= -0.002f && alpha <= 1.002f))
      say({{}, "returns an alpha of " + shown(alpha) + "; it is 0 to 1"}, where);
  }
  static std::string colour_text(std::array<std::uint32_t, 2> p, std::uint32_t colour) {
    std::string s = "(";
    for (const std::uint32_t b : frame_colour(p[0], p[1], colour)) s += (s.size() > 1 ? ", " : "") + shown(real(b));
    return s + ")";
  }

  // From the middle of the frame with nothing to stop it: how far it reads.
  void reach(const wire::CheckValuesT& moment) {
    const std::array<std::uint32_t, 2> middle = {q_.width / 2, q_.height / 2};
    const Outcome o = shader_.at(moment.words, 1u << 20, middle[0], middle[1], kColours);
    out_->steps += o.steps;
    if (!o.fault && shader_.farthest() > moment.reach)
      say({{}, "reads a pixel " + std::to_string(shader_.farthest()) + " away, and its reach there is " + std::to_string(moment.reach) + ": what lies further is not read"},
          "in a frame of " + std::to_string(q_.width) + " x " + std::to_string(q_.height));
  }

  void say(const Fault& f, const std::string& where) {
    for (const auto& m : out_->messages)
      if (m->line == (f.at.line ? f.at.line : q_.type_line) && m->text.starts_with(f.what.substr(0, f.what.find_first_of("0123456789")))) return;  // the first example of each
    auto m = std::make_unique<wire::MessageT>();
    m->error = true;
    m->file = f.at.line ? f.at.file : q_.type_file;
    m->line = f.at.line ? f.at.line : q_.type_line;
    m->text = f.what + (where.empty() ? "" : " (" + where + ")");
    out_->messages.push_back(std::move(m));
  }

  const wire::CheckT& q_;
  Shader shader_;
  std::unique_ptr<wire::CheckedT> out_;
  std::uint64_t most_ = kAllSteps;
  Random random_;
};

}  // namespace

std::unique_ptr<wire::CheckedT> check(const wire::CheckT& q) { return Check(q).run(); }

}  // namespace palladion::shaderc
