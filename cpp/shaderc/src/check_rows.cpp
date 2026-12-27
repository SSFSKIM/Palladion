// The checker's run of what gives rows (palladion.shader's IDataRow): calls of it on the points that the scene's meshes have at rest, or on
// a bent sheet of as many, seen by eyes round them. A row holds what the last `put` of it gave.
#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "check.h"
#include "shader_run.h"
#include "tries.h"

namespace palladion::shaderc {
namespace {

using V = std::array<double, 3>;
double dot(const V& a, const V& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
V cross(const V& a, const V& b) { return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]}; }
V times(const V& a, double s) { return {a[0] * s, a[1] * s, a[2] * s}; }
V plus(const V& a, const V& b) { return {a[0] + b[0], a[1] + b[1], a[2] + b[2]}; }
V unit(const V& a) {
  const double l = std::sqrt(dot(a, a));
  return l > 0 ? times(a, 1 / l) : V{0, 0, 1};
}

/// The points of one mesh.
class Points {
 public:
  explicit Points(const wire::CheckPointsT& q) : q_(q) {
    for (int r = 0; r < 3; ++r)
      for (int c = 0; c < 4; ++c) (c < 3 ? turn_[std::size_t(r)][std::size_t(c)] : moved_[std::size_t(r)]) = q.to.size() == 12 ? q.to[std::size_t(4 * r + c)] : r == c;
    // What takes a normal along is the turn's cofactors.
    for (std::size_t r = 0; r < 3; ++r) normal_[r] = cross(turn_[(r + 1) % 3], turn_[(r + 2) % 3]);
    if (dot(turn_[0], normal_[0]) < 0)
      for (V& row : normal_) row = times(row, -1);
    low_.fill(-0.5), high_.fill(0.5);
    if (at_rest())
      for (std::size_t c = 0; c < 3; ++c) {
        low_[c] = INFINITY, high_[c] = -INFINITY;
        for (std::size_t k = c; k < q.places.size(); k += 3) low_[c] = std::min(low_[c], double(q.places[k])), high_[c] = std::max(high_[c], double(q.places[k]));
      }
    else if (q.box.size() == 6)
      for (std::size_t c = 0; c < 3; ++c) low_[c] = q.box[c], high_[c] = q.box[3 + c];
    axes_ = {0, 1, 2};
    std::ranges::stable_sort(axes_, [&](std::size_t a, std::size_t b) { return high_[a] - low_[a] > high_[b] - low_[b]; });
    across_ = std::max(1u, std::uint32_t(std::ceil(std::sqrt(double(q.count)))));
  }
  std::uint32_t count() const { return q_.count; }
  bool at_rest() const { return q_.count && q_.places.size() == 3 * std::size_t(q_.count) && q_.normals.size() == q_.places.size(); }
  bool known() const { return !q_.count || at_rest() || q_.box.size() == 6; }

  /// One bend of them or another: 0 as they are, of a sheet too.
  std::pair<V, V> own(std::uint32_t k, std::uint32_t bend) const {
    const auto [a, b, c] = axes_;
    V place, normal;
    if (at_rest()) {
      for (std::size_t x = 0; x < 3; ++x) place[x] = q_.places[3 * std::size_t(k) + x], normal[x] = q_.normals[3 * std::size_t(k) + x];
      const double wide = high_[a] - low_[a];
      if (bend && wide > 0) place[c] += 0.05 * wide * std::sin(5 * (place[a] - low_[a]) / wide + bend);
      return {place, normal};
    }
    const double u = double(k % across_) / std::max(across_ - 1, 1u), v = double(k / across_) / std::max((q_.count + across_ - 1) / across_ - 1, 1u);
    const double wide = high_[a] - low_[a], high = high_[b] - low_[b], deep = (high_[c] - low_[c]) / 2, s = 3 * u + 1.7 * bend, t = 2.5 * v - 1;
    place[a] = low_[a] + wide * u, place[b] = low_[b] + high * v, place[c] = low_[c] + deep * (1 + std::sin(s) * std::cos(t));
    normal[a] = wide > 0 ? -deep * 3 * std::cos(s) * std::cos(t) / wide : 0, normal[b] = high > 0 ? deep * 2.5 * std::sin(s) * std::sin(t) / high : 0, normal[c] = 1;
    return {place, unit(normal)};
  }
  std::pair<V, V> taken(std::pair<V, V> p) const {
    V place = moved_, normal{};
    for (std::size_t r = 0; r < 3; ++r) place[r] += dot(turn_[r], p.first), normal[r] = dot(normal_[r], p.second);
    return {place, unit(normal)};
  }
  /// Their box in the space of the rows.
  void into(V& low, V& high) const {
    for (int corner = 0; corner < 8; ++corner) {
      V at;
      for (std::size_t c = 0; c < 3; ++c) at[c] = (corner >> c & 1 ? high_ : low_)[c];
      at = taken({at, {0, 0, 1}}).first;
      for (std::size_t c = 0; c < 3; ++c) low[c] = std::min(low[c], at[c]), high[c] = std::max(high[c], at[c]);
    }
  }
  RunTexture sheet(std::uint32_t bend) const {
    return {std::max(q_.count, 1u), kPointsRows, 1, [this, bend](std::uint32_t, std::uint32_t x, std::uint32_t y) -> Bits {
              const auto it = own(x, bend), at = y < kPointsOwnPlace ? taken(it) : it;
              const V& v = y % 2 ? at.second : at.first;
              return {bits(float(v[0])), bits(float(v[1])), bits(float(v[2])), bits(0)};
            }};
  }

 private:
  const wire::CheckPointsT& q_;
  std::array<V, 3> turn_{}, normal_{};
  V moved_{}, low_{}, high_{};
  std::array<std::size_t, 3> axes_{};  // the longest side of the box first
  std::uint32_t across_ = 1;
};

/// The rows of an eye's projection and its place (rows.h EyeInput): the first sees the whole box from before, the others are to its side,
/// close by with much of it behind them, and one that sees without perspective.
std::array<std::uint32_t, 4 * kEyeRows> eye(std::uint32_t k, const V& low, const V& high) {
  static constexpr V kFrom[] = {{0.2, -1, 0.15}, {-1, 0.1, 0.3}, {0.3, -0.5, 0.4}, {0.4, -1, 0.5}, {0.6, 0.8, 1}};
  const V middle = times(plus(low, high), 0.5);
  const double size = std::max(std::sqrt(dot(plus(high, times(low, -1)), plus(high, times(low, -1)))) / 2, 1e-3), wide = 2.75;
  const V from = plus(middle, times(unit(kFrom[k % 5]), size * (k % 5 == 2 ? 0.5 : 3.4))), way = unit(plus(middle, times(from, -1)));
  const V x = unit(cross(way, {0, 0, 1})), y = cross(x, way);
  const bool parallel = k % 5 == 3;
  std::array<std::uint32_t, 4 * kEyeRows> out{};
  const auto put = [&](std::uint32_t row, const V& v, double by, double more) {
    for (std::uint32_t c = 0; c < 3; ++c) out[4 * row + c] = bits(float(by * v[c]));
    out[4 * row + 3] = bits(float(more - by * dot(v, from)));
  };
  put(0, x, parallel ? 0.8 / size : wide, 0), put(1, y, parallel ? 0.8 / size : wide, 0), put(2, way, 1, 0), put(3, way, parallel ? 0 : 1, parallel ? 1 : 0);
  for (std::uint32_t c = 0; c < 3; ++c) out[16 + c] = bits(float(parallel ? way[c] : from[c]));
  out[19] = bits(parallel ? 0.0f : 1.0f);
  return out;
}

class RowsCheck {
 public:
  explicit RowsCheck(const wire::CheckT& q) : q_(q), out_(std::make_unique<wire::CheckedT>()), random_{q.seed}, block_(block_of(q.fields, false, q.point)) {}

  std::unique_ptr<wire::CheckedT> run() {
    std::vector<std::uint32_t> code(q_.examined.size() / 4);
    std::memcpy(code.data(), q_.examined.data(), code.size() * 4);
    Fault why;
    const auto module = parse(code, why);
    if (!module || q_.scene.empty() || q_.stands.empty()) {
      tell(*out_, q_, {{}, "the check could not read its code"}, "", true);
      return std::move(out_);
    }
    Given given{block_.handles_from(), block_.leaves(), {}, {}};
    for (const EngineModule& m : modules()) given.engine_files.emplace_back(m.path);
    given.call = true;
    for (std::size_t o = 0; o < q_.outputs.size(); ++o)
      if (q_.outputs[o]->name == kThere) there_ = std::int32_t(o);
    Runner runner(*module, given);
    runner_ = &runner;
    for (const auto& s : q_.stands) stands_.emplace_back(*s);

    const bool any = std::any_of(q_.fields.begin(), q_.fields.end(), [](const auto& f) { return f->ranged; });
    const std::uint32_t moments = std::uint32_t(q_.scene.size());
    // The first call, the last and the middle one at each moment before any at more.
    constexpr std::uint32_t kFirst = 3, kTries = 240;
    const std::uint32_t each = std::clamp(kTries / moments, kFirst, 60u);
    most_ = any ? kAllSteps / 4 * 3 : kAllSteps;
    for (const std::uint32_t from : {0u, kFirst})
      for (std::uint32_t m = 0; m < moments; ++m)
        for (std::uint32_t k = from; k < (from ? each : kFirst); ++k) one(*q_.scene[m], q_.scene[m]->words, k, m, "");
    most_ = kAllSteps;
    std::vector<std::uint32_t> words;
    for (std::uint32_t round = 0; any && round < 40; ++round) {
      const auto& moment = *q_.scene[round % moments];
      words = moment.words;
      const std::string with = ranged(q_, words, round, random_);
      for (std::uint32_t k = 0; k < 3; ++k) one(moment, words, round + k, round, with);
    }
    whole();
    return std::move(out_);
  }

 private:
  struct Stand {
    explicit Stand(const wire::CheckStandT& s) : q(s) {
      low.fill(INFINITY), high.fill(-INFINITY);
      for (const auto& p : s.points) points.emplace_back(*p), points.back().into(low, high), known = known && points.back().known();
      if (points.empty()) low.fill(-1), high.fill(1);
    }
    const wire::CheckStandT& q;
    std::vector<Points> points;
    V low, high;
    bool known = true;
  };
  /// Of one output, how many of its values had to be held to what the scene says, and one that did.
  struct Held {
    std::uint64_t rows = 0, of = 0;
    double value = 0, bound = 0;
    std::uint32_t part = 0;
  };

  void one(const wire::CheckValuesT& moment, const std::vector<std::uint32_t>& words, std::uint32_t k, std::uint32_t turn, const std::string& with) {
    if (out_->steps > most_ || out_->messages.size() >= 8) return;
    const Stand& stand = stands_[std::min<std::size_t>(moment.stand, stands_.size() - 1)];
    const std::uint32_t calls = std::max(stand.q.calls, 1u), call = k == 0 ? 0 : k == 1 ? calls - 1 : k == 2 ? calls / 2 : random_.below(calls);
    // Every other try as the scene has it, the rest bent and seen otherwise.
    const std::uint32_t other = with.empty() && k % 2 == 0 ? 0 : 1 + (k + turn) % 5;
    std::vector<std::uint32_t> push(block_.leaves());
    push[kRowsCall] = call, push[kRowsCalls] = calls, push[kRowsSeed] = q_.seed;
    std::vector<RunResource> resources;
    for (std::size_t p = 0; p < stand.points.size(); ++p) {
      push[kRowsCounts + p] = stand.points[p].count();
      push[block_.handles_from() + 2 * p] = std::uint32_t(p);
      resources.push_back({stand.points[p].sheet(other), {}});
    }
    std::ranges::copy(eye(other, stand.low, stand.high), push.begin() + kRowsEye);
    std::copy_n(words.begin(), std::min<std::size_t>(words.size(), block_.words), push.begin() + block_.wrapper_words());
    constexpr std::uint64_t kCallSteps = 12'000'000;
    std::uint64_t left = kCallSteps;
    const Outcome o = runner_->within(left, push, {0, 0, 0}, resources);
    out_->steps += o.steps, ++out_->runs;
    if (!left) return;  // it is long, and no fault for that: what it takes at the most is counted elsewhere
    ++ended_;
    const std::string where = "in call " + std::to_string(call) + " of " + std::to_string(calls) + (with.empty() ? "" : ", with " + with);
    if (o.fault) return tell(*out_, q_, *o.fault, where, true);
    judge(o, stand, where, with.empty() && !other && stand.known);
  }

  void judge(const Outcome& o, const Stand& stand, const std::string& where, bool scenes) {
    std::vector<const Outcome::Write*> last(std::size_t(q_.run) * q_.outputs.size());
    for (const Outcome::Write& w : o.writes) {
      const auto [row, output] = w.at;
      if (output == kPastPoints) {
        std::size_t field = 0, nth = 0;
        while (field < q_.fields.size() && !(q_.fields[field]->type == kPoints && nth++ == row)) ++field;
        const std::uint32_t count = stand.points[row].count();
        tell(*out_, q_, {runner_->place(w.instruction), "asks for point " + std::to_string(std::int32_t(w.bits[0])) + " of `" + q_.fields[field]->name + "`" +
                         (count ? ", whose last is " + std::to_string(count - 1) + ", and is given the " + (std::int32_t(w.bits[0]) < 0 ? "first" : "last") + " one: hold the number there yourself where that is meant" : ", which has none")},
             where, false);
        continue;
      }
      if (row >= q_.run) {
        tell(*out_, q_, {runner_->place(w.instruction), "puts row " + std::to_string(std::int32_t(row)) + " of a call, which gives rows 0 to " + std::to_string(q_.run - 1)}, where, true);
        return;
      }
      last[row * q_.outputs.size() + output] = &w;
    }
    std::uint32_t missing = 0, first = 0;
    for (std::uint32_t row = q_.run; row-- > 0;)  // of one that is said not to be there, that alone is written
      if (!last[row * q_.outputs.size() + std::size_t(std::max(there_, 0))]) ++missing, first = row;
    put_ += q_.run - missing;
    if (missing && there_ < 0) {
      tell(*out_, q_, {{}, "leaves out " + std::to_string(missing) + " of the " + std::to_string(q_.run) + " rows of a call, the first of them " + std::to_string(first) +
                           ", and its Row does not say which are there: give it a `uint there;`, which the engine sets, or put every row"},
           where, true);
      return;
    }
    if (held_.empty()) held_.resize(q_.outputs.size());
    for (std::size_t k = 0; k < last.size(); ++k) {
      if (!last[k]) continue;
      const std::size_t output = k % q_.outputs.size();
      const wire::FieldT& f = *q_.outputs[output];
      const wire::CheckBoundsT* bounds = output < stand.q.bounds.size() ? stand.q.bounds[output].get() : nullptr;
      if (std::int32_t(output) == there_ && !q_.says_there) continue;
      if (std::int32_t(output) == there_ && last[k]->bits[0]) ++shown_;
      bool held = false;
      for (std::uint32_t c = 0; c < f.size; ++c) {
        const std::uint32_t w = last[k]->bits[c];
        const double v = f.type == kFloat ? double(real(w)) : f.type == kInt ? double(std::int32_t(w)) : double(w);
        if (f.type != kFloat && std::fabs(v) > 0x1p24) {
          tell(*out_, q_, {runner_->place(last[k]->instruction), "gives `" + f.name + "` the whole number " + (f.type == kInt ? std::to_string(std::int32_t(w)) : std::to_string(w)) + "; a column holds whole numbers up to 16777216, 2^24"}, where, true);
          return;
        }
        if (!scenes || held || !bounds || c >= bounds->least.size() || c >= bounds->greatest.size()) continue;
        const double low = bounds->least[c], high = bounds->greatest[c], off = 1e-5 * std::max(high - low, 1e-30);
        if (v >= low - off && v <= high + off) continue;
        held = true;
        if (!held_[output].rows++) held_[output].value = v, held_[output].bound = v < low ? low : high, held_[output].part = c;
      }
      if (scenes) ++held_[output].of;
    }
  }

  /// What only all of the tries together say.
  void whole() {
    if (out_->messages.size() >= 8) return;
    if (!ended_ && out_->messages.empty()) return tell(*out_, q_, {{}, "takes so many steps in one call that it was not tried to its end"}, "", false);
    if (q_.says_there && there_ >= 0 && put_ && !shown_) tell(*out_, q_, {{}, "puts rows and says of none of them that it is there: `there` is 0 in all that were tried; leave it alone, and the engine sets it to 1 where a row is put"}, "", false);
    for (std::size_t o = 0; o < held_.size(); ++o) {
      const Held& h = held_[o];
      if (!h.rows) continue;
      const wire::FieldT& f = *q_.outputs[o];
      auto m = std::make_unique<wire::MessageT>();
      m->file = q_.type_file, m->line = q_.type_line;
      m->text = "gives `" + f.name + "` past what the script says it lies between in " + std::to_string(h.rows) + " of " + std::to_string(h.of) + " rows that were tried, and is held to it: " +
                (f.size > 1 ? std::string(".") + "xyzw"[h.part] + " is " : "it is ") + shown(h.value) + " where " + shown(h.bound) + " is its " + (h.value < h.bound ? "least" : "greatest");
      out_->messages.push_back(std::move(m));
    }
  }

  const wire::CheckT& q_;
  std::unique_ptr<wire::CheckedT> out_;
  Random random_;
  const Block block_;
  Runner* runner_ = nullptr;
  std::vector<Stand> stands_;
  std::vector<Held> held_;  // by output
  std::uint64_t most_ = kAllSteps, ended_ = 0, put_ = 0, shown_ = 0;
  std::int32_t there_ = -1;
};

}  // namespace

std::unique_ptr<wire::CheckedT> check_rows(const wire::CheckT& q) { return RowsCheck(q).run(); }

}  // namespace palladion::shaderc
