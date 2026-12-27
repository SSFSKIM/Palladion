// A cloth and stiff bodies in one run (together.h). The cloth meets a body by the body's own faces, as it meets anything, where the
// body is in that small step; and gives it back all that the body does to it. Every partner's pushes come first and then every
// partner's ways, so neither is ahead of the other.
#include "palladion/sim/together.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <map>
#include <stdexcept>
#include <string>
#include <utility>

#include "palladion/sim/solver_text.h"
#include "partner.h"

namespace palladion::sim {
namespace {

/// The faces of what has no mesh, some `fine` metres long.
void faced(StiffShape& s, double fine) {
  constexpr double kPi = 3.14159265358979;
  const auto [a, b, c] = s.size;
  if (s.kind == StiffShape::Kind::Box) {
    for (int k = 0; k < 8; ++k) s.points.push_back({k & 1 ? a : -a, k & 2 ? b : -b, k & 4 ? c : -c});
    s.faces = {{0, 2, 3}, {0, 3, 1}, {4, 5, 7}, {4, 7, 6}, {0, 1, 5}, {0, 5, 4}, {2, 6, 7}, {2, 7, 3}, {0, 4, 6}, {0, 6, 2}, {1, 3, 7}, {1, 7, 5}};
  } else if (s.kind == StiffShape::Kind::Can) {
    const std::uint32_t n = std::clamp(std::uint32_t(std::ceil(2 * kPi * a / fine)), 24u, 96u);
    for (const float z : {-b, b})
      for (std::uint32_t k = 0; k < n; ++k) s.points.push_back({float(a * std::cos(2 * kPi * k / n)), float(a * std::sin(2 * kPi * k / n)), z});
    s.points.push_back({0, 0, -b}), s.points.push_back({0, 0, b});
    for (std::uint32_t k = 0; k < n; ++k) {
      const std::uint32_t l = (k + 1) % n;
      s.faces.push_back({k, l, n + l}), s.faces.push_back({k, n + l, n + k}), s.faces.push_back({2 * n, l, k}), s.faces.push_back({2 * n + 1, n + k, n + l});
    }
  } else if (s.kind == StiffShape::Kind::Rod) {
    const std::uint32_t n = std::clamp(std::uint32_t(std::ceil(2 * kPi * a / fine)), 12u, 48u) / 4 * 4, rings = n / 2;  // an even number of rings: the halves of both ends
    const double lacks = 1 / std::cos(kPi / n);  // the faces' middles lie inside, so the corners go out by half of what they lack
    for (std::uint32_t r = 0; r < rings; ++r)
      for (std::uint32_t k = 0; k < n; ++k) {
        const double up = kPi * (r + .5) / rings, wide = a * (1 + lacks) / 2 * std::sin(up);
        s.points.push_back({float(wide * std::cos(2 * kPi * k / n)), float(wide * std::sin(2 * kPi * k / n)), float((2 * r < rings ? -b : b) - a * std::cos(up))});
      }
    s.points.push_back({0, 0, -a - b}), s.points.push_back({0, 0, a + b});
    for (std::uint32_t k = 0; k < n; ++k) {
      const std::uint32_t l = (k + 1) % n, top = n * (rings - 1);
      s.faces.push_back({n * rings, l, k}), s.faces.push_back({n * rings + 1, top + k, top + l});
      for (std::uint32_t r = 0; r + 1 < rings; ++r) s.faces.push_back({n * r + k, n * r + l, n * (r + 1) + l}), s.faces.push_back({n * r + k, n * (r + 1) + l, n * (r + 1) + k});
    }
  } else if (s.kind == StiffShape::Kind::Ball) {
    // Twenty faces, each cut in four until they are fine enough. Their middles lie inside of the ball, so it is made larger by half of what they lack.
    const double g = (1 + std::sqrt(5.)) / 2;
    std::vector<std::array<double, 3>> p;
    for (const auto& q : std::initializer_list<std::array<double, 3>>{{-1, g, 0}, {1, g, 0}, {-1, -g, 0}, {1, -g, 0}, {0, -1, g}, {0, 1, g}, {0, -1, -g}, {0, 1, -g}, {g, 0, -1}, {g, 0, 1}, {-g, 0, -1}, {-g, 0, 1}}) p.push_back(q);
    s.faces = {{0, 11, 5}, {0, 5, 1}, {0, 1, 7}, {0, 7, 10}, {0, 10, 11}, {1, 5, 9}, {5, 11, 4}, {11, 10, 2}, {10, 7, 6}, {7, 1, 8}, {3, 9, 4}, {3, 4, 2}, {3, 2, 6}, {3, 6, 8}, {3, 8, 9}, {4, 9, 5}, {2, 4, 11}, {6, 2, 10}, {8, 6, 7}, {9, 8, 1}};
    double side = 1.05 * a;
    for (int level = 0; level < 5 && (level < 2 || side > fine); ++level, side /= 2) {
      std::map<std::pair<std::uint32_t, std::uint32_t>, std::uint32_t> half;
      const auto between = [&](std::uint32_t i, std::uint32_t j) {
        const auto [at, fresh] = half.try_emplace(std::minmax(i, j), std::uint32_t(p.size()));
        if (fresh) p.push_back({p[i][0] + p[j][0], p[i][1] + p[j][1], p[i][2] + p[j][2]});
        const double l = std::hypot(p[at->second][0], p[at->second][1], p[at->second][2]);
        if (fresh)
          for (double& x : p[at->second]) x /= l / std::hypot(1, g);
        return at->second;
      };
      std::vector<std::array<std::uint32_t, 3>> finer;
      for (const auto& f : s.faces) {
        const std::uint32_t u = between(f[0], f[1]), v = between(f[1], f[2]), w = between(f[2], f[0]);
        finer.push_back({f[0], u, w}), finer.push_back({f[1], v, u}), finer.push_back({f[2], w, v}), finer.push_back({u, v, w});
      }
      s.faces = std::move(finer);
    }
    const double lacks = side * side / (6 * a), r = (a + lacks / 2) / std::hypot(1, g);
    for (const auto& q : p) s.points.push_back({float(r * q[0]), float(r * q[1]), float(r * q[2])});
  }
}

struct Kept {
  char magic[16];
  std::uint32_t at, none;
  std::uint64_t cloth, stiff;  // bytes
};
constexpr char kMagic[16] = "pld.together/1";

struct Pair {
  std::unique_ptr<Plan> cloth, stiff;
};
Bytes joined(const Bytes& a, const Bytes& b) {
  const std::uint64_t n = a.size();
  Bytes out(sizeof n + a.size() + b.size());
  std::memcpy(out.data(), &n, sizeof n);
  std::copy(a.begin(), a.end(), out.begin() + sizeof n), std::copy(b.begin(), b.end(), out.begin() + std::ptrdiff_t(sizeof n + a.size()));
  return out;
}

class TogetherSolver final : public Solver {
 public:
  TogetherSolver(const Pair& plans, gpu::Device& d) : plans_(plans), d_(d) {
    // What never changes of both lies in one place, as a card takes one.
    stiff_ = stiff_partner(*plans.stiff, d, cloth_straight(*plans.cloth), [this] { grow(); });
    cloth_ = cloth_partner(*plans.cloth, d, [this] { grow(); });
    record_ = whole_bytes(cloth_->sizes().record);
    Bytes all = cloth_->constant();
    all.resize(constant_ = whole_bytes(all.size()));
    all.insert(all.end(), stiff_->constant().begin(), stiff_->constant().end());
    range_ = resident(d, all, "the cloth and the bodies");
    make_card();
  }
  ~TogetherSolver() override {
    card_.reset();
    range_->retire();
  }

  void begin() override {
    at_ = 0;
    on_stiff().begin(), on_cloth().begin();
  }
  bool step(std::span<const std::uint8_t> given, const Stop& stop) override {
    std::uint64_t n = 0;
    if (given.size() < sizeof n) throw std::runtime_error("a step was given nothing");
    std::memcpy(&n, given.data(), sizeof n);
    if (n > given.size() - sizeof n) throw std::runtime_error("a step was given something else");
    const auto cloth = given.subspan(sizeof n, n), stiff = given.subspan(sizeof n + n);
    if (at_ < plans_.stiff->settle) {
      measuring_ = stiff_.get();
      if (!on_stiff().step(stiff, stop)) return false;
    } else if (at_ < plans_.stiff->settle + plans_.cloth->settle) {
      measuring_ = cloth_.get();
      cloth_->waits(true);
      standing_.assign(stiff.begin(), stiff.end());
      on_stiff().stand(standing_);
      const bool gone = on_cloth().step(cloth, stop);
      standing_.clear();
      if (!gone) return false;
    } else {
      measuring_ = nullptr;
      cloth_->waits(false);
      if (!both(cloth, stiff, stop)) return false;
    }
    ++at_;
    return true;
  }
  std::vector<Block> samples() override {
    std::vector<Block> out = on_cloth().samples();
    for (Block& b : on_stiff().samples()) out.push_back(std::move(b));
    return out;
  }
  Bytes keep() override {
    const Bytes a = on_cloth().keep(), b = on_stiff().keep();
    Kept head{};
    std::memcpy(head.magic, kMagic, sizeof kMagic);
    head.at = at_, head.cloth = a.size(), head.stiff = b.size();
    Bytes out(sizeof head);
    std::memcpy(out.data(), &head, sizeof head);
    out.insert(out.end(), a.begin(), a.end()), out.insert(out.end(), b.begin(), b.end());
    return out;
  }
  void restore(std::span<const std::uint8_t> kept) override {
    Kept head{};
    if (kept.size() < sizeof head) throw std::runtime_error("no state of this cloth and these bodies");
    std::memcpy(&head, kept.data(), sizeof head);
    if (std::memcmp(head.magic, kMagic, sizeof kMagic) != 0 || kept.size() - sizeof head != head.cloth + head.stiff || head.cloth > kept.size()) throw std::runtime_error("no state of this cloth and these bodies");
    at_ = head.at;
    const auto cloth = kept.subspan(sizeof head, head.cloth), stiff = kept.subspan(sizeof head + head.cloth);
    const bool a = cloth_->longer_for(cloth), b = stiff_->longer_for(stiff);
    if (a || b) make_card();  // at once for both: what lies on the card now is no state of either
    on_stiff().restore(stiff);
    on_cloth().restore(cloth);
  }
  Measures measures() const override { return measuring_ ? measuring_->measures() : measures_; }

 private:
  // Which of the two the card listens to.
  ClothPartner& on_cloth() {
    card_->of({0, 0});
    return *cloth_;
  }
  StiffPartner& on_stiff() {
    card_->of({record_, 2});
    return *stiff_;
  }

  void make_card() {
    card_.reset();
    std::uint64_t at = 0;
    const Partner::Of of = [&](std::uint64_t bytes) { return std::exchange(at, whole_bytes(at + bytes)); };
    cloth_->lay(of, true), stiff_->lay(of, true);
    const std::uint64_t kept = at;
    cloth_->lay(of, false), stiff_->lay(of, false);
    const Card::Sizes a = cloth_->sizes(), b = stiff_->sizes();
    try {
      card_ = std::make_unique<Card>(d_, Card::Sizes{at, kept, record_ + b.record, std::max(a.back, b.back), std::max(a.from, b.from), std::min(a.at_once, b.at_once)}, range_);
    } catch (const std::runtime_error& e) {
      throw std::runtime_error("the cloth and the bodies that it meets take " + std::to_string((at + kept) >> 20) + " MB of the card, which it has not free. A larger spacing= takes less, or wait until others have done (" + e.what() + ")");
    }
    card_->record = [this](std::span<std::byte> to, const Card::Places& p) {
      cloth_->write_record(to.first(record_), p);
      Card::Places q = p;
      q.record += record_, q.constant += constant_, q.turns += 32;
      stiff_->write_record(to.subspan(record_), q);
    };
    cloth_->sit(card_.get()), stiff_->sit(card_.get());
  }
  // Longer lists for one take a new card for both. Whoever asked for them goes on where it was, and the bodies stand for the cloth as they did.
  void grow() {
    const Card::Side asks = card_->of();
    const Bytes a = on_cloth().keep(), b = on_stiff().keep();
    make_card();
    on_stiff().restore(b), on_cloth().restore(a);
    if (!standing_.empty()) on_stiff().stand(standing_);
    card_->of(asks);
  }

  bool both(std::span<const std::uint8_t> cloth, std::span<const std::uint8_t> stiff, const Stop& stop) {
    on_cloth().take(cloth), on_stiff().take(stiff);
    card_->save();
    measures_ = {};
    const auto undo = [&](bool all) {
      card_->load();
      on_stiff().undo(all), on_cloth().undo(all);
    };
    for (;; ++measures_.again) {
      const std::uint32_t periods = cloth_->periods(), subs = (std::max(cloth_->small(), stiff_->small()) + periods - 1) / periods;
      on_stiff().cut(periods, subs), on_cloth().cut(periods, subs);
      const auto gone = [&] {
        if (!on_cloth().first(stop)) return false;
        for (std::uint32_t j = 0; j < periods; ++j) {
          if (stop && stop()) return false;
          on_stiff().open(j), on_cloth().open(j);
          for (std::uint32_t i = 0; i < subs; ++i) {
            on_cloth().touch(j, i), on_stiff().touch(j, i);
            on_cloth().move(j, i), on_stiff().move(j, i);
            if (cloth_->leave(stop) || stiff_->leave(stop)) return false;
          }
          on_stiff().close(j), on_cloth().close(j);
        }
        return true;
      };
      if (!gone()) {
        card_->finish();
        undo(true);
        card_->finish();
        return false;
      }
      // Both are asked: where a list ran over, nothing else that came of the step counts.
      const Partner::Verdict b = on_stiff().told(false), a = on_cloth().told(!b.good());
      if (a.good() && b.good()) break;
      const bool longer = a.longer || b.longer;
      undo(longer);
      if (longer) {  // how long the lists are is no part of the state, and so the step is begun as though they had been so long before
        const Bytes c = on_cloth().keep(), s = on_stiff().keep();
        cloth_->lengthen(), stiff_->lengthen();
        make_card();
        on_stiff().restore(s), on_cloth().restore(c);
        on_cloth().take(cloth), on_stiff().take(stiff);
        card_->save();
      } else {
        if (a.shorter || b.shorter) cloth_->halved();
        if (b.finer) stiff_->halved();
      }
    }
    cloth_->went(), on_stiff().went();
    const std::uint32_t again = measures_.again;
    const Measures a = cloth_->measures(), b = stiff_->measures();
    measures_ = a, measures_.again = again, measures_.touching += b.touching, measures_.fastest = std::max(a.fastest, b.fastest);
    return true;
  }

  const Pair& plans_;
  gpu::Device& d_;
  std::unique_ptr<ClothPartner> cloth_;
  std::unique_ptr<StiffPartner> stiff_;
  std::shared_ptr<gpu::ResidentRange> range_;
  std::unique_ptr<Card> card_;
  std::uint64_t record_ = 0, constant_ = 0;  // where the bodies' part of the record begins, and of what never changes
  std::uint32_t at_ = 0;
  const Solver* measuring_ = nullptr;        // who alone did the last step
  Bytes standing_;                           // while the cloth comes to rest among them: how the bodies stand
  Measures measures_;
};

class TogetherPlan final : public Plan {
 public:
  explicit TogetherPlan(Pair plans) : plans_(std::move(plans)), standing_(plans_.cloth->settle ? stiff_standing(*plans_.stiff) : Bytes{}) {
    settle = plans_.stiff->settle + plans_.cloth->settle, steps = plans_.cloth->steps, a_second = plans_.cloth->a_second;
  }
  ir::Hash start() const override {
    Bytes all;
    const std::string_view text = kTogetherText;
    all.insert(all.end(), text.begin(), text.end());
    for (const ir::Hash& h : {plans_.cloth->start(), plans_.stiff->start()}) all.insert(all.end(), h.bytes.begin(), h.bytes.end());
    return ir::blake3(all);
  }
  Bytes given(std::uint32_t n) const override {
    const std::uint32_t tries = plans_.stiff->settle, rests = plans_.cloth->settle;
    if (n <= tries) return joined({}, plans_.stiff->given(n));
    // While the cloth comes to rest all bodies stand as the story begins with them. What the scene leads stands there still.
    if (n <= tries + rests) return joined(plans_.cloth->given(n - tries), standing_);
    return joined(plans_.cloth->given(n - tries), plans_.stiff->given(n - rests));
  }
  std::unique_ptr<Solver> solver(gpu::Device* card) const override {
    if (!card) throw std::runtime_error("cloth and stiff bodies are worked out on a card, and there is none");
    return std::make_unique<TogetherSolver>(plans_, *card);
  }

 private:
  const Pair plans_;
  const Bytes standing_;
};

}  // namespace

std::unique_ptr<Plan> together_plan(Together t, std::function<ClothGiven(std::uint32_t)> cloth, std::function<StiffGiven(std::uint32_t)> stiff,
                                    std::function<ClothPoints(std::uint32_t, const ir::Hash&)> points, std::vector<StiffOverlap>* overlaps) {
  if (t.cloth.step != t.stiff.step || t.cloth.steps != t.stiff.steps) throw std::runtime_error("a cloth and the bodies that it meets go in steps of other lengths, or not as many");
  if (!t.meets.empty() && t.meets.size() != t.stiff.bodies.size()) throw std::runtime_error("it is not said of each body whether the cloth meets it");
  if (std::ranges::any_of(t.cloth.bodies, [](const ClothBody& b) { return b.stiff >= 0; })) throw std::runtime_error("a cloth's own obstacle says that it is a stiff body; which of those it meets is said by itself");
  for (const ClothPin& p : t.cloth.pins)
    if (p.stiff >= std::int64_t(t.stiff.bodies.size())) throw std::runtime_error("a cloth is tied to stiff body " + std::to_string(p.stiff) + " of " + std::to_string(t.stiff.bodies.size()));
  const std::vector<StiffShape> shapes = t.stiff.shapes;
  const std::vector<StiffBody> bodies = t.stiff.bodies;
  Pair plans;
  plans.stiff = stiff_plan(std::move(t.stiff), stiff, overlaps);
  // How far apart the cloth's points are, by which what is round is cut into faces.
  double area = 0;
  for (std::size_t f = 0; f < t.cloth.mesh.faces.size(); ++f) {
    if (3 * f + 2 >= t.cloth.mesh.pattern.size()) break;
    const auto &a = t.cloth.mesh.pattern[3 * f], &b = t.cloth.mesh.pattern[3 * f + 1], &c = t.cloth.mesh.pattern[3 * f + 2];
    area += std::abs((b[0] - a[0]) * (c[1] - a[1]) - (b[1] - a[1]) * (c[0] - a[0])) / 2;
  }
  const double fine = std::sqrt(area / std::max(t.cloth.mesh.points, 1u));
  const std::size_t own = t.cloth.bodies.size();
  std::size_t met = 0;
  for (std::uint32_t i = 0; i < bodies.size(); ++i) {
    if (!t.meets.empty() && !t.meets[i]) continue;
    StiffShape s = shapes.at(bodies[i].shape);
    faced(s, fine / bodies[i].size);
    ClothBody b;
    b.points = stiff_places(*plans.stiff, i, std::move(s.points)), b.faces = std::move(s.faces), b.open = s.open, b.stiff = std::int32_t(i);
    t.cloth.bodies.push_back(std::move(b)), ++met;
  }
  for (ClothPin& p : t.cloth.pins)
    if (p.stiff >= 0) p.at = stiff_places(*plans.stiff, std::uint32_t(p.stiff), std::move(p.at));
  // A stiff body's place is the other solver's: its hold says nothing.
  const auto held = [cloth, met](std::uint32_t n) {
    ClothGiven g = cloth(n);
    ClothHold h;
    h.at0 = h.at1 = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0};
    g.holds.insert(g.holds.end(), met, h);
    return g;
  };
  // Who bends is asked for by number, the bodies first and then the pins that are led: without those that were put between them here.
  const auto asked = [points = std::move(points), own, met](std::uint32_t k, const ir::Hash& name) { return points(k < own ? k : std::uint32_t(k - met), name); };
  plans.cloth = cloth_beside(std::move(t.cloth), held, asked);
  return std::make_unique<TogetherPlan>(std::move(plans));
}

}  // namespace palladion::sim
