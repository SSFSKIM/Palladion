#include "palladion/render/view3d/gas.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <map>
#include <stdexcept>

namespace palladion::render::view3d {
namespace {
using U = std::uint32_t;
constexpr U kSide = GasForm::kSide, kFar = GasForm::kFar, kGroup = GasForm::kGroup, kInGroup = GasForm::kInGroup, kNone = 0xffffffff;
// Of a brick: what goes no farther at the moment has none of its own on its way; or not from one sample to the next, for then they stand
// beside each other; and what is left out of those that it has.
constexpr double kStays = 7. / 16, kBeside = 3. / 4, kSliver = 1. / 16;
constexpr double kMostGroups = 4 << 20;

class SampleLoader final : public loop::ResidentLoader {
 public:
  explicit SampleLoader(std::shared_ptr<const ir::Blobs> blobs) : blobs_(std::move(blobs)) {}
  loop::ResidentLayout measure(const ir::Hash& id) const override {
    const auto held = blobs_->open(id, false);
    std::string why;
    const auto head = ir::field_head(held.bytes, held.bytes.size(), why);
    if (head && head->bytes >> 32) why = "has " + std::to_string(head->bytes) + " bytes, over 4 GiB";
    if (!why.empty()) throw std::runtime_error("GAS_INVALID: the sample sha256:" + id.hex() + " " + why);
    loop::ResidentLayout out;
    out.bytes = head->bytes, out.writeNs = head->bytes / 4;
    return out;
  }
  void write(const ir::Hash& id, const loop::ResidentLayout& layout, std::span<std::byte> to) const override {
    // Its digest isn't looked at: a film reads another sample for each frame, and that took longer than all else of the frame. What the
    // device goes by, `measure` has been over: where its streams lie, and each number in its table.
    const auto held = blobs_->open(id, false);
    if (to.size() != layout.bytes || held.bytes.size() != layout.bytes) throw std::runtime_error("GAS_INVALID: the sample sha256:" + id.hex() + " has changed its size");
    std::memcpy(to.data(), held.bytes.data(), to.size());
  }
  std::string name(const ir::Hash& id) const override { return "view3d.gas sha256:" + id.hex(); }

 private:
  const std::shared_ptr<const ir::Blobs> blobs_;
};

// Calls f with the level of each brick of a sample, with where it begins and its side, in metres, and with its number; also with those
// that hold nothing (ir::kEmptyBrick).
template <class F>
void each_brick(const Gases::Sample& s, F&& f) {
  const auto* table = reinterpret_cast<const U*>(s.held.bytes.data() + s.head.table_at);
  for (U l = 0; l < s.head.levels; ++l) {
    const ir::FieldLevel& level = s.head.level[l];
    const double side = double(kSide) * s.head.cell * double(1u << l);
    const U* word = table + level.table;
    for (U z = 0; z < level.across[2]; ++z)
      for (U y = 0; y < level.across[1]; ++y)
        for (U x = 0; x < level.across[0]; ++x)
          if (*word++ != ir::kNoBrick) {
            f(l, std::array<double, 3>{(level.first[0] + double(x)) * side, (level.first[1] + double(y)) * side, (level.first[2] + double(z)) * side}, side, word[-1]);
          }
  }
}
// How what is in a brick goes: the least, the greatest and the mean speed of its pieces, metres a second.
struct Goes {
  std::array<double, 3> least{INFINITY, INFINITY, INFINITY}, most{-INFINITY, -INFINITY, -INFINITY}, mean{};
};
Goes goes_of(const Gases::Sample& s, U brick) {
  constexpr U kPieces = 8;
  std::array<ir::FieldFlow, kPieces> flow;
  std::memcpy(flow.data(), s.held.bytes.data() + s.head.flow_at + brick * sizeof flow, sizeof flow);
  Goes out;
  for (const ir::FieldFlow& f : flow)
    for (std::size_t k = 0; k < 3; ++k) {
      const double v = f.speed[k] * (double(s.head.fastest) / 32767);
      out.least[k] = std::min(out.least[k], v), out.most[k] = std::max(out.most[k], v), out.mean[k] += v / kPieces;
    }
  return out;
}
U half(double v) {  // as the shader reads it, the nearest one; what is too small for one is 0
  const auto bits = std::bit_cast<U>(float(std::clamp(v, -65000., 65000.))) + (1u << 12);
  const U e = bits >> 23 & 255;
  return e < 113 ? 0 : (bits >> 16 & 0x8000) | (e - 112) << 10 | (bits >> 13 & 1023);
}
// What lies within one of what is marked, along an axis whose neighbours are `by` apart.
void widen(std::vector<std::uint8_t>& marks, std::vector<std::uint8_t>& were, const std::array<U, 3>& n, std::size_t axis) {
  were = marks;
  const std::size_t by = axis == 0 ? 1 : axis == 1 ? n[0] : std::size_t(n[0]) * n[1], run = by * n[axis];
  for (std::size_t first = 0; first < marks.size(); first += run) {
    for (std::size_t i = first + by; i < first + run; ++i) marks[i] |= were[i - by];
    for (std::size_t i = first; i + by < first + run; ++i) marks[i] |= were[i + by];
  }
}
bool fits(const GasForm& f, std::size_t most) { return f.bricks.size() <= most && f.rows(0).end <= kMostGasRows * most / kMostGasBricks + 64; }
}  // namespace

GasForm gas_form(const scene::Cloud::Gas& gas, const Gases::Sample& was, const Gases::Sample& is, std::size_t most) {
  struct Of {
    const Gases::Sample* sample;
    double from, to;  // seconds that it is carried on, or back, while the shutter is open
  };
  std::vector<Of> of;
  if (gas.opens < gas.step) of.push_back({&was, gas.opens, std::min(gas.closes, gas.step)});
  if (gas.closes > 0 && &is != &was) of.push_back({&is, std::max(gas.opens, 0.f) - gas.step, gas.closes - gas.step});
  if (of.empty()) of.push_back({&is, gas.opens - gas.step, gas.closes - gas.step});
  GasForm out;
  std::array<double, 3> lo{INFINITY, INFINITY, INFINITY}, hi{-INFINITY, -INFINITY, -INFINITY};
  U coarsest = 0;
  double fine = INFINITY;
  // Between the samples something fast is in places where neither has a brick, for they write none that is empty: so it has some on its way.
  // Slower things are always in one that a sample has, or by its edge.
  struct Way {
    std::array<double, 3> low, high, mean, middle;  // what a brick comes through; how it goes; and where its middle is then, on the mean
    U level;
  };
  std::vector<Way> ways;
  for (const Of& o : of) {
    if (o.sample->head.bricks) fine = std::min(fine, double(o.sample->head.cell));
    const auto flies = [&](double at_the_moment, double in_a_step, double side) { return at_the_moment > (in_a_step > kBeside * side ? kSliver : kStays) * side; };
    const double fastest = o.sample->head.flow_at ? o.sample->head.fastest : 0;
    const bool moves = flies(fastest * std::max(std::fabs(o.from), std::fabs(o.to)), fastest * gas.step, kSide * double(o.sample->head.cell));
    each_brick(*o.sample, [&](U level, const std::array<double, 3>& low, double side, U number) {
      if (number == ir::kEmptyBrick) return;
      coarsest = std::max(coarsest, level);
      for (std::size_t k = 0; k < 3; ++k) lo[k] = std::min(lo[k], low[k]), hi[k] = std::max(hi[k], low[k] + side);
      if (!moves) return;
      const Goes goes = goes_of(*o.sample, number);
      Way way{.mean = goes.mean, .level = level};
      double farthest = 0, leaps = 0;
      for (std::size_t k = 0; k < 3; ++k) {
        const std::array<double, 4> by{goes.least[k] * o.from, goes.least[k] * o.to, goes.most[k] * o.from, goes.most[k] * o.to};
        const auto [a, b] = std::ranges::minmax(by);
        farthest = std::max({farthest, -a, b}), leaps = std::max({leaps, -goes.least[k] * gas.step, goes.most[k] * gas.step});
        way.low[k] = low[k] + kSliver * side + a, way.high[k] = low[k] + (1 - kSliver) * side + b;
        way.middle[k] = low[k] + side / 2 + goes.mean[k] * (o.from + o.to) / 2;
      }
      if (flies(farthest, leaps, side)) ways.push_back(way);
    });
  }
  for (const Way& w : ways)
    for (std::size_t k = 0; k < 3; ++k) lo[k] = std::min(lo[k], w.low[k]), hi[k] = std::max(hi[k], w.high[k]);
  if (!(lo[0] <= hi[0])) {  // nothing is there: one group that says so
    out.cell = std::isfinite(fine) ? fine : 1, out.blocks = {2, 2, 2}, out.groups = {1, 1, 1}, out.tops = {GasForm::kEmpty | kFar};
    return out;
  }
  for (U skips = 0;; ++skips) {  // of the samples' finest levels
    out.finer = 1u << std::min(skips, 1u), out.cell = fine * double(1u << skips);
    const double block = kSide * out.cell;
    const U top = std::min(coarsest > skips ? coarsest - skips : 0, GasForm::kLevels - 1), whole = std::max(1u << top, 2u);
    double all = 1;
    for (std::size_t k = 0; k < 3; ++k) {
      const double first = 2 * std::floor(lo[k] / (2 * block) + 1e-6), last = 2 * std::ceil(hi[k] / (2 * block) - 1e-6);
      out.low[k] = first * block, out.before[k] = U(first - whole * std::floor(first / whole));
      out.blocks[k] = U(std::clamp(last - first, 2., 60'000.)), out.groups[k] = (out.blocks[k] + kGroup - 1) / kGroup;
      all *= std::max(last - first, 2.) > 60'000 ? INFINITY : out.groups[k];
    }
    if (all > kMostGroups) continue;
    const auto& n = out.blocks;
    out.tops.assign(std::size_t(all), kNone), out.words.clear(), out.bricks.clear();
    std::vector<std::array<U, 3>> stands;  // where each group that has some is
    // The finest level that may have come to each block; and that the one sample has there, which may say that nothing is there.
    std::vector<std::uint8_t> level, its, bare;
    const auto finest = [&](U l) { return std::uint8_t(std::min(l > skips ? l - skips : 0, top)); };
    const auto blocks_of = [&](const std::array<double, 3>& low, const std::array<double, 3>& high, auto&& f) {
      std::array<U, 3> from, to;
      for (std::size_t k = 0; k < 3; ++k) {
        from[k] = U(std::clamp(std::floor((low[k] - out.low[k]) / block + 1e-6), 0., double(n[k] - 1)));
        to[k] = U(std::clamp(std::ceil((high[k] - out.low[k]) / block - 1e-6), double(from[k] + 1), double(n[k])));
      }
      for (U z = from[2]; z < to[2]; ++z)
        for (U y = from[1]; y < to[1]; ++y)
          for (U x = from[0]; x < to[0]; ++x) {
            const std::array<U, 3> group{x / kGroup, y / kGroup, z / kGroup};
            U& which = out.tops[group[0] + out.groups[0] * (group[1] + out.groups[1] * std::size_t(group[2]))];
            if (which == kNone) which = U(stands.size()), stands.push_back(group), level.resize(level.size() + kInGroup, 0xff);
            f(std::size_t(which) * kInGroup + x % kGroup + kGroup * (y % kGroup + kGroup * (z % kGroup)), std::array<U, 3>{x, y, z});
          }
    };
    for (const Of& o : of) {
      its.assign(level.size(), 0xff), bare.assign(level.size(), 0);
      each_brick(*o.sample, [&](U l, const std::array<double, 3>& low, double side, U number) {
        // Where a block of the form holds more than one of the sample's bricks, one that holds something is enough.
        blocks_of(low, {low[0] + side, low[1] + side, low[2] + side}, [&, mine = finest(l), none = number == ir::kEmptyBrick](std::size_t i, const auto&) {
          if (its.size() < level.size()) its.resize(level.size(), 0xff), bare.resize(level.size(), 0);
          if (mine < its[i]) its[i] = mine, bare[i] = none;
          else if (mine == its[i] && !none) bare[i] = 0;
        });
      });
      for (std::size_t i = 0; i < its.size(); ++i)
        if (!bare[i]) level[i] = std::min(level[i], its[i]);
    }
    std::size_t some = 0;  // groups of which not all is known to be empty
    for (std::size_t g = 0; g < stands.size(); ++g) {
      const auto its_level = level.begin() + std::ptrdiff_t(g * kInGroup);
      U& which = out.tops[stands[g][0] + out.groups[0] * (stands[g][1] + out.groups[1] * std::size_t(stands[g][2]))];
      if (std::all_of(its_level, its_level + kInGroup, [](std::uint8_t l) { return l == 0xff; })) {
        which = kNone;
        continue;
      }
      std::copy(its_level, its_level + kInGroup, level.begin() + std::ptrdiff_t(some * kInGroup));
      stands[some] = stands[g], which = U(some++);
    }
    stands.resize(some), level.resize(some * kInGroup);
    // Of those that a sample has none in, what comes nearest says how it goes there.
    struct Passed {
      float off = INFINITY;  // blocks, squared
      U way = kNone;
    };
    std::vector<Passed> passed(ways.empty() ? 0 : level.size());
    for (U w = 0; w < ways.size(); ++w) {
      std::array<float, 3> middle;
      for (std::size_t k = 0; k < 3; ++k) middle[k] = float((ways[w].middle[k] - out.low[k]) / block - .5);
      blocks_of(ways[w].low, ways[w].high, [&, mine = finest(ways[w].level)](std::size_t i, const std::array<U, 3>& at) {
        if (passed.size() < level.size()) passed.resize(level.size());
        Passed& p = passed[i];
        if (level[i] == 0xff || p.way != kNone) {
          float off = 0;
          for (std::size_t k = 0; k < 3; ++k) off += (float(at[k]) - middle[k]) * (float(at[k]) - middle[k]);
          if (off < p.off) p = {off, w};
        }
        level[i] = std::min(level[i], mine);
      });
    }
    // Its bricks: a block of a coarser one's asks which of its others came first.
    out.words.assign(level.size(), 0);
    std::map<std::array<U, 2>, U> coarse;
    for (std::size_t i = 0; i < level.size(); ++i) {
      const U l = level[i];
      if (l == 0xff) continue;
      const auto& group = stands[i / kInGroup];
      const U in = U(i % kInGroup), mask = ~((1u << l) - 1);
      const auto from = [&](std::size_t k, U place) { return (group[k] * kGroup + place + out.before[k]) & mask; };
      const std::array<U, 2> at{from(0, in % kGroup) | from(1, in / kGroup % kGroup) << 16, from(2, in / kGroup / kGroup) | l << 16};
      U which = U(out.bricks.size());
      if (l) which = coarse.emplace(at, which).first->second;
      if (which == out.bricks.size()) out.bricks.push_back({{at[0], at[1]}, {}});
      if (!passed.empty() && passed[i].way != kNone) {
        const auto& v = ways[passed[i].way].mean;
        out.bricks[which].way[0] = half(v[0]) | half(v[1]) << 16, out.bricks[which].way[1] = half(v[2]);
      }
      out.words[i] = which << 3 | l;
    }
    if (!fits(out, most)) continue;
    // How far it is from an empty block to one that isn't, by the blocks of the groups round it; and from an empty group to another.
    constexpr U kReach = kFar - 1, kSeen = kGroup + 2 * kReach;
    for (std::size_t g = 0; g < stands.size(); ++g) {
      std::array<std::array<U, kSeen>, kSeen> rows{};  // a bit a block
      for (U m = 0; m < 27; ++m) {
        const std::array<int, 3> by{int(m % 3) - 1, int(m / 3 % 3) - 1, int(m / 9) - 1};
        std::array<int, 3> at;
        for (std::size_t k = 0; k < 3; ++k) at[k] = int(stands[g][k]) + by[k];
        if (at[0] < 0 || at[1] < 0 || at[2] < 0 || at[0] >= int(out.groups[0]) || at[1] >= int(out.groups[1]) || at[2] >= int(out.groups[2])) continue;
        const U other = out.tops[std::size_t(at[0]) + out.groups[0] * (std::size_t(at[1]) + out.groups[1] * std::size_t(at[2]))];
        if (other == kNone) continue;
        for (U z = 0; z < kGroup; ++z)
          for (U y = 0; y < kGroup; ++y)
            for (U x = 0; x < kGroup; ++x)
              if (level[std::size_t(other) * kInGroup + x + kGroup * (y + kGroup * z)] != 0xff) rows[std::size_t(by[2] * 4 + 4) + z][std::size_t(by[1] * 4 + 4) + y] |= 1u << (std::size_t(by[0] * 4 + 4) + x);
      }
      for (U away = 1; away <= kFar; ++away) {
        if (away < kFar) {
          auto were = rows;
          for (U z = 0; z < kSeen; ++z)
            for (U y = 0; y < kSeen; ++y) were[z][y] |= rows[z][y] << 1 | rows[z][y] >> 1;
          auto wide = were;
          for (U z = 0; z < kSeen; ++z)
            for (U y = 0; y < kSeen; ++y) wide[z][y] |= (y ? were[z][y - 1] : 0) | (y + 1 < kSeen ? were[z][y + 1] : 0);
          rows = wide;
          for (U z = 0; z < kSeen; ++z)
            for (U y = 0; y < kSeen; ++y) rows[z][y] |= (z ? wide[z - 1][y] : 0) | (z + 1 < kSeen ? wide[z + 1][y] : 0);
        }
        for (U k = 0; k < kInGroup; ++k)
          if (U& word = out.words[g * kInGroup + k]; level[g * kInGroup + k] == 0xff && !word && (away == kFar || rows[kReach + k / kGroup / kGroup][kReach + k / kGroup % kGroup] >> (kReach + k % kGroup) & 1)) word = GasForm::kEmpty | away;
      }
    }
    std::vector<std::uint8_t> near(out.tops.size()), were;
    std::ranges::transform(out.tops, near.begin(), [](U t) { return std::uint8_t(t != kNone); });
    for (U away = 1; away <= kFar; ++away) {
      if (away < kFar)
        for (std::size_t axis = 0; axis < 3; ++axis) widen(near, were, out.groups, axis);
      for (std::size_t k = 0; k < near.size(); ++k)
        if (out.tops[k] == kNone && (near[k] || away == kFar)) out.tops[k] = GasForm::kEmpty | away;
    }
    return out;
  }
}

std::shared_ptr<const Gases> Gases::of(loop::ResidentStore& store, std::span<const scene::Scene3* const> scenes, std::shared_ptr<const ir::Blobs> blobs) {
  std::vector<const scene::Cloud*> all;
  std::vector<ir::Hash> names;
  for (const scene::Scene3* s : scenes)
    for (const scene::Density& d : s->densities)
      if (d.cloud && d.cloud->gas) all.push_back(d.cloud.get()), names.push_back(d.cloud->gas->was), names.push_back(d.cloud->gas->is);
  if (all.empty()) return nullptr;
  if (!blobs) throw std::invalid_argument("the samples of a gas lie in the blob store, and none was given");
  std::ranges::sort(names), names.erase(std::ranges::unique(names).begin(), names.end());
  auto out = std::make_shared<Gases>();
  loop::ResidentRequest asked;
  asked.layout = "view3d.gas", asked.version = 1, asked.contents = names, asked.loader = std::make_shared<SampleLoader>(blobs);
  out->set_ = store.request(asked);
  for (std::size_t i = 0; i < names.size(); ++i) {
    Sample s{{}, blobs->open(names[i], false), out->set_->place(i)};
    if (s.held.bytes.size() < sizeof s.head) throw std::runtime_error("GAS_INVALID: the sample sha256:" + names[i].hex() + " has no head");
    std::memcpy(&s.head, s.held.bytes.data(), sizeof s.head);  // the loader has looked at it
    out->samples_.emplace(names[i], std::move(s));
  }
  // As many as are drawn at once have room together in one picture (bodies.cpp).
  std::map<ir::Hash, const scene::Cloud::Gas*> each;
  for (const scene::Cloud* c : all) each.emplace(c->hash, &*c->gas);
  for (std::size_t most = kMostGasBricks, sum = 0, rows = 0;; most /= 2, sum = rows = 0) {
    for (const auto& [hash, gas] : each) {
      GasForm& form = out->forms_[hash];
      if (form.tops.empty() || !fits(form, most)) form = gas_form(*gas, out->samples_.at(gas->was), out->samples_.at(gas->is), most);
      sum += form.bricks.size(), rows += form.rows(0).end + GasForm::kBrickHigh;
    }
    if ((sum <= kMostGasBricks && rows <= kMostGasRows) || most <= 64) return out;
  }
}

}  // namespace palladion::render::view3d
