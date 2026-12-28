// A compiled shader of a question (wire.fbs Check) run on numbers and textures: on ones that try it, for the checker (check.cpp), or
// on those that a scene gives it, for who wants to know what it answers (answers.h).
#pragma once
#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <unordered_map>
#include <utility>
#include <vector>

#include "modules.h"
#include "palladion/shaderc/answers.h"
#include "palladion/shaderc/passes.h"
#include "palladion/shaderc/spirv.h"
#include "wrapper.h"

namespace palladion::shaderc {

// An invocation this long could be drawn by no GPU: at 1920 x 1080 it is 8e12 steps a frame. And all of a check's, with
// those of the textures it reads: a shader that takes them all is tried at fewer places and on less of its ranges.
constexpr std::uint64_t kMostSteps = 4'000'000, kAllSteps = 40'000'000;
// Of a shader with several passes, whose last stands on all before it, the same; and of a texture such a shader makes, for one that reads it.
constexpr std::uint64_t kPassesSteps = 15'000'000, kMakerSteps = 2'000'000;
// Of one point of a scene's own, for its answer, with all that is made for it: about what the compiler advises against (Work::kAdvised).
constexpr std::uint64_t kSceneSteps = 1'000'000;
constexpr std::uint32_t kDeepest = 100;  // passes that stand on one another in one try, each a run inside the next's

/// The steps a pixel of a late pass may take, with all it stands on, are spent, or it stands on too many: it is not tried.
struct Enough {};
/// An earlier pass went wrong where a later one reads it.
struct Below {
  Fault fault;
  std::uint32_t pass, x, y;
};
/// Of a run with a scene's own textures: a texel that nobody here can tell, a clip's or one of a shader that went wrong, or one that takes
/// more than is left of the point's allowance.
struct Unknown {};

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
inline std::uint32_t hashed(std::uint32_t a, std::uint32_t b, std::uint32_t c) { return Random{std::uint64_t(a) << 40 ^ std::uint64_t(b) << 20 ^ c}.next(); }
inline std::uint32_t bits(float v) { return std::bit_cast<std::uint32_t>(v); }
inline float real(std::uint32_t v) { return std::bit_cast<float>(v); }

using Bits = std::array<std::uint32_t, 4>;

/// A colour of a frame: black, white, clear, brighter than white, outside sRGB (a negative part), and all between.
inline Bits frame_colour(std::uint32_t x, std::uint32_t y, std::uint32_t kind) {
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

/// A texel that was worked out, and whether from a number that the question does not hold.
struct Texel {
  Bits bits{};
  bool absent = false;
  // Of a scene's own: whether nobody can tell it, the steps that it took itself, what it was made of, and the last point that paid for it.
  bool unknown = false;
  std::uint64_t steps = 0, point = 0;
  std::vector<Texel*> of;
};
using Texels = std::unordered_map<std::uint64_t, Texel>;
/// What all that runs for one point of a scene's own takes its steps from.
struct Allowance {
  std::uint64_t left = 0;  // and one more: 0 once it is out of them
  std::uint64_t made = 0;  // those that went into texels
  std::uint64_t point = 0;
  std::vector<Texel*>* reads = nullptr;  // where the texel that is being made keeps what it is made of
};

class ShaderRun {
 public:
  /// `whole`: the question it is part of, which has the tables. `scene`: its textures and its code, taken apart, in place of those that
  /// try it; what it reads and is not there throws Unknown. Everything that runs then takes its steps from one allowance (allow).
  explicit ShaderRun(const wire::CheckT& q, const SceneGives* scene = nullptr, const wire::CheckT* whole = nullptr, std::shared_ptr<bool> absent = std::make_shared<bool>(false),
                     std::shared_ptr<Allowance> allowance = std::make_shared<Allowance>())
      : q_(q), whole_(whole ? *whole : q), scene_(scene), absent_(std::move(absent)), allowance_(std::move(allowance)), block_(block_of(q.fields, !q.passes.empty(), q.point)) {
    Fault why;
    if (scene_) {
      if (const auto at = scene_->modules.find(&q); at != scene_->modules.end()) module_ = at->second;
    } else {
      std::vector<std::uint32_t> words(q.examined.size() / 4);
      std::memcpy(words.data(), q.examined.data(), words.size() * 4);
      if (auto m = parse(words, why)) module_ = std::make_shared<const Module>(std::move(*m));
    }
    if (!module_) return;
    given_ = {block_.handles_from(), block_.leaves(), {}, {}};
    for (const EngineModule& m : modules()) given_.engine_files.emplace_back(m.path);
    runner_ = std::make_unique<Runner>(*module_, given_);
    if (block_.repeats) {
      std::vector<std::uint32_t> rule(q.passes.size() / 4);
      std::memcpy(rule.data(), q.passes.data(), rule.size() * 4);
      rule_ = PassRule::open(rule, block_.words, given_, why);
      if (!rule_) runner_ = nullptr;
    }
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
  /// With a scene's own: a new point, and the steps that all that runs for it may take together; and what is left of them.
  void allow(std::uint64_t steps) { *allowance_ = {steps + 1, 0, allowance_->point + 1, nullptr}; }
  std::uint64_t left() const { return allowance_->left ? allowance_->left - 1 : 0; }
  bool effect() const { return q_.point == kFrameEffect || q_.point == kFrameFilter; }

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
      } else if (grid_axes(f->type)) {
        for (std::uint32_t t = 0; t < kGridTextures; ++t, ++texture)
          resources_[k++].texture = scene_ ? of_scene(texture < moment.textures.size() ? moment.textures[texture].get() : nullptr) : texture < moment.textures.size() ? grid(*moment.textures[texture], std::uint32_t(texture)) : image(std::uint32_t(texture));
        continue;
      } else {
        const wire::CheckTextureT* t = texture < moment.textures.size() ? moment.textures[texture].get() : nullptr;
        r.texture = t && t->maker ? made(*t->maker) : scene_ ? of_scene(t) : t && t->table && t->table <= whole_.tables.size() ? table(*whole_.tables[t->table - 1]) : image(std::uint32_t(texture));
        ++texture;
      }
      resources_[k++] = std::move(r);
    }
    passes_.clear();
  }

  /// The one that is given, or null.
  const wire::CheckValuesT* moment() const { return given_from_; }

  /// How the passes stand for these numbers at this size, by the author's own rule.
  std::optional<PassExtents> passes_of(const std::vector<std::uint32_t>& words, std::uint32_t width, std::uint32_t height, Fault& why) const {
    return rule_->run(words, width, height, effect() ? float(q_.frame_height / height) : 0.0f, why, scene_ ? &allowance_->left : nullptr);
  }

  /// Of a shader with several passes: the numbers it is tried on next, and the picture under it. Null with `why`.
  const std::vector<std::array<std::uint32_t, 2>>* begin(const std::vector<std::uint32_t>& words, std::uint32_t colour, Fault& why) {
    if (scene_ && ruled_) return pay(rule_took_), passes_.empty() ? nullptr : &extents_.each;
    if (!passes_.empty() && words == words_ && colour == colour_) return &extents_.each;
    std::optional<PassExtents> all;
    if (scene_) first(rule_took_, [&] { all = passes_of(words, wide_, high_, why); }), ruled_ = true;
    else all = passes_of(words, wide_, high_, why);
    if (!all) return nullptr;
    words_ = words, colour_ = colour, extents_ = std::move(*all);
    passes_.assign(extents_.each.size(), {});
    return &extents_.each;
  }
  /// Of a frame shader with several passes: the size of the frame it is tried on, the question's until then.
  void sized(std::uint32_t width, std::uint32_t height) {
    if (width == wide_ && height == high_) return;
    wide_ = width, high_ = height;
    resources_[frame_].texture->width = width, resources_[frame_].texture->height = height;
    passes_.clear();
  }
  /// One texel of a pass, and of those before it what it reads, each once. Throws Enough past `most` steps in all, and Below.
  Outcome pass(std::uint32_t k, std::uint32_t x, std::uint32_t y, std::uint64_t most) {
    most_ = most;
    spent_ = 0;
    Outcome o = one_of(k, x, y);
    o.steps = spent_;
    return o;
  }
  std::uint64_t spent() const { return spent_; }

  /// One texel or pixel. Its steps are with those of the textures it had made.
  Outcome texel(const std::vector<std::uint32_t>& words, std::uint32_t reach, std::uint32_t x, std::uint32_t y, std::uint32_t colour) {
    // The region, which is the whole; then the whole again.
    const std::array<std::uint32_t, 8> front{0, 0, q_.width, q_.height, q_.width, q_.height, q_.seed, reach};
    return on(front, words, x, y, colour);
  }
  /// `front`: what is pushed before the numbers, of what is on a surface its point's words.
  Outcome on(std::span<const std::uint32_t> front, const std::vector<std::uint32_t>& words, std::uint32_t x = 0, std::uint32_t y = 0, std::uint32_t colour = 0) {
    std::vector<std::uint32_t> push(block_.leaves());
    std::copy_n(front.begin(), std::min<std::size_t>(front.size(), block_.wrapper_words()), push.begin());
    std::copy_n(words.begin(), std::min<std::size_t>(words.size(), block_.words), push.begin() + block_.wrapper_words());
    for (std::uint32_t k = 0; k < block_.handles; ++k) push[block_.handles_from() + 2 * k] = k;
    push[block_.handles_to()] = 0xffffu;
    push[block_.handles_to() + 2] = frame_;
    at_ = {x, y};
    colour_ = colour;
    far_x_ = far_y_ = 0;
    if (scene_) return runner_->within(allowance_->left, push, {x, y, 0}, resources_);
    Outcome o = runner_->run(push, {x, y, 0}, resources_, kMostSteps);
    o.steps += std::exchange(*making_, 0);
    return o;
  }
  /// Whether what ran since the last asking read a number of a table that the question does not hold.
  bool absent() const { return std::exchange(*absent_, false); }
  std::int64_t farthest() const { return std::max(far_x_, far_y_); }
  const Block& block() const { return block_; }

 private:
  RunTexture of_scene(const wire::CheckTextureT* t) const {
    if (const auto at = scene_->textures.find(t); at != scene_->textures.end()) return at->second;
    return {1, 1, 1, [](std::uint32_t, std::uint32_t, std::uint32_t) -> Bits { throw Unknown{}; }};
  }
  /// Of a texture made for a shader that is run on a scene's own: it is a number, or nobody can tell.
  void sure(const Outcome& o) const {
    if (scene_ && (o.fault || !o.stored || std::ranges::any_of(o.odd, [](const auto& odd) { return odd.has_value(); }))) throw Unknown{};
  }
  /// Of a texel that is kept, and of all that it was made of: what each took, if this point has not paid for it yet.
  void pay(Texel& t) const {
    if (allowance_->reads) allowance_->reads->push_back(&t);
    std::vector<Texel*> due{&t};
    while (!due.empty()) {
      Texel& one = *due.back();
      due.pop_back();
      if (std::exchange(one.point, allowance_->point) == allowance_->point) continue;
      if (one.steps >= allowance_->left) allowance_->left = 0;
      if (!allowance_->left) throw Unknown{};
      allowance_->left -= one.steps, allowance_->made += one.steps;
      due.insert(due.end(), one.of.begin(), one.of.end());
    }
  }
  /// `t` as `make` makes it, for this point first: what that takes itself, and what it is made of.
  template <class Make>
  void first(Texel& t, Make&& make) const {
    Allowance& a = *allowance_;
    const std::uint64_t left = a.left, made = a.made;
    const auto outer = std::exchange(a.reads, &t.of);
    try {
      make();
    } catch (const Unknown&) {
      t.unknown = true;
    }
    a.reads = outer;
    if (!a.left) throw Unknown{};  // it takes more than there was: how much isn't known
    t.steps = left - a.left - (a.made - made), t.point = a.point;
    a.made = made + (left - a.left);
    if (a.reads) a.reads->push_back(&t);
  }
  /// A texel of a scene's own that a shader makes, made once. A point pays for what it reads as if it were the first that did, and
  /// once: what it answers would hang on who asked before, or be out of reach for a picture made in many passes.
  template <class Make>
  Bits paid(Texels& had, std::uint32_t x, std::uint32_t y, Make&& make) const {
    const std::uint64_t at = std::uint64_t(y) << 32 | x;
    const auto [place, fresh] = had.try_emplace(at);
    Texel& t = place->second;  // which stays where it is, however many come
    if (!fresh) {
      pay(t);
    } else {
      try {
        first(t, [&] {
          const Outcome o = make();
          sure(o);
          t.bits = stored(o.bits);
        });
      } catch (const Unknown&) {
        had.erase(at);
        throw;
      }
    }
    if (t.unknown) throw Unknown{};
    return t.bits;
  }
  Outcome one_of(std::uint32_t k, std::uint32_t x, std::uint32_t y) {
    std::vector<RunResource>& with = passes_[k].resources;
    if (with.empty()) {
      with = resources_;
      if (k)  // what the pass before wrote; what its texels lack reads as 0, and as 1 in alpha
        with.push_back({RunTexture{extents_.each[k - 1][0], extents_.each[k - 1][1], 1,
                                   [this, k](std::uint32_t, std::uint32_t u, std::uint32_t v) {
                                     if (scene_) return paid(passes_[k - 1].texels, u, v, [&] { return one_of(k - 1, u, v); });
                                     const std::uint64_t at = std::uint64_t(v) << 32 | u;
                                     auto& had = passes_[k - 1].texels;
                                     if (const auto t = had.find(at); t != had.end()) return known(t->second);
                                     const bool before = std::exchange(*absent_, false);
                                     Outcome o = one_of(k - 1, u, v);
                                     const Texel now{stored(o.bits), *absent_};
                                     *absent_ |= before;
                                     if (o.fault) throw Below{*o.fault, k - 1, u, v};
                                     for (const auto& odd : o.odd)
                                       if (odd) throw Below{{odd->at, "returns what is no finite number, from " + odd->what}, k - 1, u, v};
                                     return had.emplace(at, now).first->second.bits;
                                   }},
                        {}});
    }
    std::vector<std::uint32_t> push(block_.leaves());
    const auto both = [](const std::array<std::uint32_t, 2>& e) { return e[0] | e[1] << 16; };
    push[2] = extents_.each[k][0], push[3] = extents_.each[k][1];
    push[kOwnExtent] = both(extents_.each[k]);
    push[kResultExtent] = both({wide_, high_});
    push[kRepeatSeed] = q_.seed;
    push[kBeforeExtent] = k ? both(extents_.each[k - 1]) : effect() ? push[kResultExtent] : 0;
    push[kPassIndex] = k, push[kPassCount] = std::uint32_t(extents_.each.size());
    std::copy_n(words_.begin(), std::min<std::size_t>(words_.size(), block_.words), push.begin() + kRepeatWords);
    for (std::uint32_t h = 0; h < block_.handles; ++h) push[block_.handles_from() + 2 * h] = h;
    push[block_.handles_to()] = 0xffffu;
    push[block_.handles_to() + 2] = frame_;
    push[block_.handles_to() + 4] = k ? frame_ + 1 : frame_;
    if (scene_ && deep_ == kDeepest) throw Unknown{};
    if (!scene_ && (spent_ > most_ || deep_ == kDeepest)) throw Enough{};
    struct Deeper {
      std::uint32_t& n;
      ~Deeper() { --n; }
    } deeper{++deep_};
    if (scene_) return runner_->within(allowance_->left, push, {x, y, 0}, with);
    Outcome o = runner_->run(push, {x, y, 0}, with, kMostSteps);
    spent_ += o.steps + std::exchange(*making_, 0);
    return o;
  }
  Bits stored(Bits b) const {
    if (effect()) return b;
    for (std::size_t k = std::size_t(1) << q_.format % 3; k < 4; ++k) b[k] = k < 3 ? 0 : q_.format >= 6 ? 1u : bits(1.0f);
    return b;
  }

  // An image: 8 bits a number, whatever the scene's holds.
  static RunTexture image(std::uint32_t which) {
    return {64, 64, 7, [which](std::uint32_t level, std::uint32_t x, std::uint32_t y) {
              Bits o;
              Random r{hashed(x, y, which * 8 + level)};
              for (std::size_t k = 0; k < 4; ++k) o[k] = bits(float(k == 3 && r.below(4) ? 255u : r.below(256)) / 255.0f);
              return o;
            }};
  }
  // A sample of numbers on a grid: any that its least and its greatest leave, and often those themselves.
  static RunTexture grid(const wire::CheckTextureT& t, std::uint32_t which) {
    return {t.width, t.height, 1, [&t, which](std::uint32_t, std::uint32_t x, std::uint32_t y) {
              Bits o{0, 0, 0, bits(1.0f)};
              Random r{hashed(x, y, which + 500)};
              for (std::size_t k = 0; k < std::min<std::size_t>(t.least.size(), 4); ++k) {
                const std::uint32_t pick = r.below(8);
                o[k] = bits(pick == 0 ? t.least[k] : pick == 1 ? t.greatest[k] : t.least[k] + (t.greatest[k] - t.least[k]) * r.unit());
              }
              return o;
            }};
  }
  // A table of the scene's, with its own numbers; past the rows that are here, others of them, and that is told (absent).
  RunTexture table(const wire::CheckTableT& t) const {
    RunTexture r = {t.width, t.height, 1, nullptr};
    r.single = t.single;
    r.texel = [&t, absent = absent_](std::uint32_t, std::uint32_t x, std::uint32_t y) {
      const std::size_t band = std::size_t(std::ranges::upper_bound(t.bands, y) - t.bands.begin()) - 1;
      std::uint32_t row = y - t.bands[band];
      if (row >= t.deep) *absent = true, row = t.deep - 1;
      Bits o{0, 0, 0, bits(1.0f)};
      for (std::size_t k = 0; k < t.parts; ++k) o[k] = bits(t.numbers[((band * t.deep + row) * t.width + x) * t.parts + k]);
      return o;
    };
    return r;
  }
  // A texture another shader makes: that shader, where it is read, once for each texel. What its format lacks reads as 0,
  // and as 1 in alpha.
  RunTexture made(const wire::CheckT& q) {
    auto from = std::make_shared<ShaderRun>(q, scene_, &whole_, absent_, allowance_);
    if (scene_ && (!*from || q.scene.empty())) return of_scene(nullptr);
    if (!*from || q.scene.empty()) return {q.width, q.height, 1, [](std::uint32_t, std::uint32_t, std::uint32_t) { return Bits{}; }};
    from->give(*q.scene[0]);
    if (scene_)
      return {q.width, q.height, 1, [from, &q, had = std::make_shared<Texels>()](std::uint32_t, std::uint32_t x, std::uint32_t y) {
                return from->paid(*had, x, y, [&] {
                  if (!from->rule_) return from->texel(q.scene[0]->words, 0, x, y, 0);
                  Fault why;
                  const auto* all = from->begin(q.scene[0]->words, 0, why);
                  if (!all) throw Unknown{};
                  return from->one_of(std::uint32_t(all->size()) - 1, x, y);
                });
              }};
    if (from->rule_) return made_in_passes(q, from);
    auto had = std::make_shared<Texels>();
    const std::size_t parts = std::size_t(1) << q.format % 3;
    const std::uint32_t one = q.format >= 6 ? 1u : bits(1.0f);
    return {q.width, q.height, 1, [from, &q, had, parts, one, making = making_, absent = absent_](std::uint32_t, std::uint32_t x, std::uint32_t y) {
              auto t = had->find(std::uint64_t(y) << 32 | x);
              if (t == had->end()) {
                const bool before = std::exchange(*absent, false);
                const Outcome o = from->texel(q.scene[0]->words, 0, x, y, 0);
                *making += o.steps;
                t = had->emplace(std::uint64_t(y) << 32 | x, Texel{o.bits, *absent}).first;
                *absent = before;
                for (std::size_t k = parts; k < 4; ++k) t->second.bits[k] = k == 3 ? one : 0;
              }
              return from->known(t->second);
            }};
  }

  // By a shader with several passes: its own texels as far as they are not too dear, and any past that, as of an image.
  RunTexture made_in_passes(const wire::CheckT& q, std::shared_ptr<ShaderRun> from) {
    Fault why;
    const auto* all = from->begin(q.scene[0]->words, 0, why);
    const std::uint32_t last = all ? std::uint32_t(all->size()) - 1 : 0;
    const bool whole = q.format >= 6;
    struct Made {
      std::uint64_t left;
      Texels had;
    };
    const auto texels = std::make_shared<Made>(Made{all ? kMakerSteps : 0, {}});
    return {q.width, q.height, 1, [from, last, whole, texels, making = making_, absent = absent_](std::uint32_t, std::uint32_t x, std::uint32_t y) {
              std::uint64_t& left = texels->left;
              const auto [t, fresh] = texels->had.try_emplace(std::uint64_t(y) << 32 | x);
              if (!fresh) return from->known(t->second);
              Random r{hashed(x, y, 77)};
              Bits& now = t->second.bits;
              for (std::uint32_t& b : now) b = whole ? r.below(4) : bits(r.unit());
              now = from->stored(now);
              if (!left) return now;
              const bool before = std::exchange(*absent, false);
              try {
                const Outcome o = from->pass(last, x, y, left);
                *making += o.steps;
                left -= std::min(left, o.steps);
                if (!o.fault) now = from->stored(o.bits);
              } catch (const Enough&) {
                *making += std::exchange(left, 0);
              } catch (const Below&) {  // told where that shader is tried itself
              }
              t->second.absent = *absent, *absent |= before;
              return now;
            }};
  }

  Bits known(const Texel& t) const { return *absent_ |= t.absent, t.bits; }

  const wire::CheckT &q_, &whole_;
  const SceneGives* scene_;
  std::shared_ptr<bool> absent_;  // one for all that a try runs
  std::shared_ptr<Allowance> allowance_;
  Block block_;
  std::shared_ptr<const Module> module_;
  Given given_;
  std::unique_ptr<Runner> runner_;
  std::vector<RunResource> resources_;
  const wire::CheckValuesT* given_from_ = nullptr;
  std::shared_ptr<std::uint64_t> making_ = std::make_shared<std::uint64_t>(0);  // the steps of textures made for this run
  std::uint32_t frame_ = 0, colour_ = 0;
  std::array<std::int64_t, 2> at_{};
  std::int64_t far_x_ = 0, far_y_ = 0;
  // Of several passes, by the pass: what it is given, and the texels of it that were read.
  struct Pass {
    std::vector<RunResource> resources;
    Texels texels;
  };
  std::unique_ptr<PassRule> rule_;
  std::uint32_t wide_ = q_.width, high_ = q_.height;
  std::vector<std::uint32_t> words_;
  PassExtents extents_;
  Texel rule_took_;     // of a scene's own, whose numbers stay: what finding them took, in place of a texel
  bool ruled_ = false;  // and whether they were looked for
  std::vector<Pass> passes_;
  std::uint64_t most_ = 0, spent_ = 0;
  std::uint32_t deep_ = 0;
};

}  // namespace palladion::shaderc
