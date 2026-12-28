// A liquid and stiff bodies in one run (afloat.h). In each of the liquid's steps its pressure is found with the bodies as unknowns in it, as they would go
// by their weight and by what they lie on. How that would change their speeds is a push on them through the bodies' small steps, in which they
// knock and rub as ever; and where these bring them the liquid then goes round. So light things don't shake, whatever the step, and what hits the
// bottom does so by the bodies' own laws.
#include "palladion/sim/afloat.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <numbers>
#include <stdexcept>
#include <string>
#include <utility>

#include "../liquid/partner.h"
#include "palladion/sim/solver_text.h"
#include "partner.h"

namespace palladion::sim {
namespace {

using D3 = std::array<double, 3>;
using D9 = std::array<double, 9>;

struct GivenHead {
  std::uint64_t liquid = 0, stiff = 0;  // bytes; a try has none of the first
};
Bytes both(const Bytes& a, const Bytes& b) {
  const GivenHead head{a.size(), b.size()};
  Bytes out(sizeof head + a.size() + b.size());
  std::memcpy(out.data(), &head, sizeof head);
  if (!a.empty()) std::memcpy(out.data() + sizeof head, a.data(), a.size());
  if (!b.empty()) std::memcpy(out.data() + sizeof head + a.size(), b.data(), b.size());
  return out;
}
std::pair<std::span<const std::uint8_t>, std::span<const std::uint8_t>> parted(std::span<const std::uint8_t> in) {
  GivenHead head;
  if (in.size() < sizeof head) throw std::runtime_error("a step of a liquid and what it moves was given nothing");
  std::memcpy(&head, in.data(), sizeof head);
  if (head.liquid > in.size() || head.stiff > in.size() || in.size() != sizeof head + head.liquid + head.stiff) throw std::runtime_error("a step of a liquid and what it moves was given something else");
  return {in.subspan(sizeof head, head.liquid), in.subspan(sizeof head + head.liquid)};
}

/// What a body lies on or knocks into has done to its speed and its spin, a second: in the last of the liquid's steps, and the one before.
struct Held {
  D3 a{}, b{}, turn_a{}, turn_b{};
  /// What lasts: of the two as much as both say. A knock is over by the next step; the floor isn't.
  static double lasting(double x, double y) { return x * y <= 0 ? 0 : std::abs(x) < std::abs(y) ? x : y; }
  D3 push() const { return {lasting(a[0], b[0]), lasting(a[1], b[1]), lasting(a[2], b[2])}; }
  D3 twist() const { return {lasting(turn_a[0], turn_b[0]), lasting(turn_a[1], turn_b[1]), lasting(turn_a[2], turn_b[2])}; }
};
struct Kept {
  char magic[16];
  std::uint64_t at, liquid, stiff, held;
};
constexpr char kMagic[16] = "pld.afloat/1";

D3 by(const D9& m, const D3& v) { return {m[0] * v[0] + m[1] * v[1] + m[2] * v[2], m[3] * v[0] + m[4] * v[1] + m[5] * v[2], m[6] * v[0] + m[7] * v[1] + m[8] * v[2]}; }
D9 back(const D9& m) {  // of one that is the same along both diagonals
  const double a = m[4] * m[8] - m[5] * m[7], b = m[5] * m[6] - m[3] * m[8], c = m[3] * m[7] - m[4] * m[6], det = m[0] * a + m[1] * b + m[2] * c;
  if (!(std::abs(det) > 0)) return {};
  return {a / det, (m[2] * m[7] - m[1] * m[8]) / det, (m[1] * m[5] - m[2] * m[4]) / det, b / det, (m[0] * m[8] - m[2] * m[6]) / det, (m[2] * m[3] - m[0] * m[5]) / det, c / det, (m[1] * m[6] - m[0] * m[7]) / det, (m[0] * m[4] - m[1] * m[3]) / det};
}

/// Where the scene leads a body, `u` of the way through a step: stiff_move.slang's `led`, and how fast that goes.
void led(const StiffLed& l, double u, double seconds, StiffPose& at, StiffSpeed& goes) {
  const double u2 = u * u, u3 = u2 * u, a = 3 * u2 - 2 * u3, b = (u3 - 2 * u2 + u) * seconds, c = (u3 - u2) * seconds, da = 6 * (u - u2) / seconds, db = 3 * u2 - 4 * u + 1, dc = 3 * u2 - 2 * u;
  for (std::size_t k = 0; k < 3; ++k) {
    const double way = double(l.at1.place[k]) - l.at0.place[k];
    at.place[k] = float(l.at0.place[k] + way * a + l.going0.speed[k] * b + l.going1.speed[k] * c), goes.speed[k] = float(way * da + l.going0.speed[k] * db + l.going1.speed[k] * dc);
  }
  const auto rate = [](const StiffSpeed& s, const std::array<float, 4>& q) -> std::array<double, 4> {
    const double x = s.spin[0], y = s.spin[1], z = s.spin[2];
    return {(-x * q[1] - y * q[2] - z * q[3]) / 2, (x * q[0] + y * q[3] - z * q[2]) / 2, (y * q[0] + z * q[1] - x * q[3]) / 2, (z * q[0] + x * q[2] - y * q[1]) / 2};
  };
  const auto r0 = rate(l.going0, l.at0.turn), r1 = rate(l.going1, l.at1.turn);
  std::array<double, 4> q{}, d{};
  double all = 0;
  for (std::size_t k = 0; k < 4; ++k) q[k] = l.at0.turn[k] + (double(l.at1.turn[k]) - l.at0.turn[k]) * a + r0[k] * b + r1[k] * c, d[k] = (double(l.at1.turn[k]) - l.at0.turn[k]) * da + r0[k] * db + r1[k] * dc, all += q[k] * q[k];
  all = std::sqrt(std::max(all, 1e-20));
  for (std::size_t k = 0; k < 4; ++k) at.turn[k] = float(q[k] / all), d[k] /= all, q[k] /= all;
  // Twice its change by what it is, turned back: what lies along it is its length's and comes out of the first number alone.
  goes.spin = {float(2 * (d[1] * q[0] - d[0] * q[1] + d[3] * q[2] - d[2] * q[3])), float(2 * (d[2] * q[0] - d[0] * q[2] + d[1] * q[3] - d[3] * q[1])), float(2 * (d[3] * q[0] - d[0] * q[3] + d[2] * q[1] - d[1] * q[2]))};
}

class AfloatSolver final : public Solver, public LiquidState {
 public:
  AfloatSolver(std::unique_ptr<LiquidPartner> liquid, std::unique_ptr<StiffPartner> stiff, const std::vector<std::uint32_t>& floats, std::uint32_t tries, double step, Bytes first)
      : liquid_(std::move(liquid)), stiff_(std::move(stiff)), floats_(floats), tries_(tries), step_(step), first_(std::move(first)) {}

  void begin() override { liquid_->begin(), stiff_->begin(), at_ = 0, held_.assign(floats_.size(), {}); }

  bool step(std::span<const std::uint8_t> bytes, const Stop& stop) override {
    const auto [of_liquid, of_stiff] = parted(bytes);
    if (at_ < tries_) {
      stiff_->lasts(step_);
      if (!stiff_->step(of_stiff, stop)) return false;
      ++at_, measures_ = stiff_->measures();
      return true;
    }
    if (stop && stop()) return false;
    measures_ = {}, measures_.shortest = 1e9;
    const StiffGiven given = stiff_told(of_stiff);
    std::vector<const StiffLed*> led_by;
    std::vector<StiffNow> now = begins(given, led_by);
    for (std::size_t i = 0; i < floats_.size(); ++i)
      if (const StiffLed* l = led_by[floats_[i]]; l && l->how != StiffLed::How::Loose) held_[i] = {};
    liquid_->open(of_liquid, afloat(now, led_by));
    double t = 0;
    for (double dt = liquid_->next(); dt > 0; dt = liquid_->next()) {
      // As they would go without it: by their weight and by what they lie on.
      std::vector<LiquidAfloat> free = afloat(now, led_by);
      for (std::size_t i = 0; i < free.size(); ++i) {
        LiquidAfloat& a = free[i];
        if (a.light == 0 || a.there == 0) continue;
        D3 lies = held_[i].push();
        const D3 twist = held_[i].twist();
        if (const StiffLed* l = led_by[floats_[i]])  // what the scene pushes it with
          for (std::size_t k = 0; k < 3; ++k) lies[k] += l->push[k] * a.light;
        for (std::size_t k = 0; k < 3; ++k) a.v[k] += dt * (given.gravity[k] + lies[k]), a.w[k] += dt * twist[k];
      }
      const std::vector<LiquidPushed> goes = liquid_->press(free);
      // That as pushes on the bodies, through as long a step of theirs.
      StiffGiven part{given.gravity, {}};
      std::vector<char> named(now.size(), 0);
      for (StiffLed l : given.led) {
        named[l.body] = 1;
        if (l.how == StiffLed::How::Led) {
          const StiffLed all = l;
          led(all, t / step_, step_, l.at0, l.going0), led(all, std::min((t + dt) / step_, 1.), step_, l.at1, l.going1);
          double side = 0;
          for (std::size_t k = 0; k < 4; ++k) side += double(l.at0.turn[k]) * l.at1.turn[k];
          if (side < 0)
            for (float& q : l.at1.turn) q = -q;
        } else if (l.how == StiffLed::How::Thrown && t > 0) l.how = StiffLed::How::Loose;
        part.led.push_back(l);
      }
      std::vector<D3> pushed(floats_.size()), twisted(floats_.size());  // what the liquid does to each one's speed and spin, a second
      for (std::size_t i = 0; i < floats_.size(); ++i) {
        if (free[i].light == 0 || free[i].there == 0) continue;
        for (std::size_t k = 0; k < 3; ++k) pushed[i][k] = (goes[i].v[k] - free[i].v[k]) / dt, twisted[i][k] = (goes[i].w[k] - free[i].w[k]) / dt;
        const D3 twist = by(back(free[i].whirl), twisted[i]);
        StiffLed l;
        l.body = floats_[i];
        for (std::size_t k = 0; k < 3; ++k) l.push[k] = float(pushed[i][k] / free[i].light), l.twist[k] = float(twist[k]);
        if (!named[l.body]) {
          part.led.push_back(l);
          continue;
        }
        StiffLed& its = *std::ranges::find_if(part.led, [&](const StiffLed& q) { return q.body == l.body; });
        for (std::size_t k = 0; k < 3; ++k) its.push[k] += l.push[k], its.twist[k] += l.twist[k];
      }
      stiff_->lasts(dt);
      stiff_->step(stiff_bytes(part), {});
      measures_.again += stiff_->measures().again;
      std::vector<StiffNow> then = stiff_->now();
      for (std::size_t i = 0; i < floats_.size(); ++i) {
        const StiffNow &a = now[floats_[i]], &b = then[floats_[i]];
        Held& h = held_[i];
        if (free[i].light == 0 || free[i].there == 0) {
          h = {};
          continue;
        }
        h.b = h.a, h.turn_b = h.turn_a;
        for (std::size_t k = 0; k < 3; ++k) h.a[k] = (b.v[k] - a.v[k]) / dt - given.gravity[k] - pushed[i][k] - (led_by[floats_[i]] ? led_by[floats_[i]]->push[k] * free[i].light : 0), h.turn_a[k] = (b.w[k] - a.w[k]) / dt - twisted[i][k];
      }
      now = std::move(then), t += dt;
      liquid_->flow(afloat(now, led_by));
    }
    const Measures m = liquid_->measures(), s = stiff_->measures();
    measures_.fastest = std::max(m.fastest, s.fastest), measures_.shortest = m.shortest, measures_.touching = m.touching;
    ++at_;
    return true;
  }

  std::vector<Block> samples() override {
    if (at_ <= tries_) {
      std::vector<const StiffLed*> led_by;
      const StiffGiven given = stiff_told(first_);
      const std::vector<StiffNow> now = begins(given, led_by);
      liquid_->lie(afloat(now, led_by));
    }
    std::vector<Block> out = liquid_->samples(), more = stiff_->samples();
    for (Block& b : more) out.push_back(std::move(b));
    return out;
  }
  Bytes keep() override {
    const Bytes l = at_ > tries_ ? liquid_->keep() : Bytes{}, s = stiff_->keep();
    Kept head{};
    std::memcpy(head.magic, kMagic, sizeof kMagic);
    head.at = at_, head.liquid = l.size(), head.stiff = s.size(), head.held = held_.size() * sizeof(Held);
    Bytes out(sizeof head + head.held + l.size() + s.size());
    std::uint8_t* at = out.data();
    for (const auto& [from, n] : {std::pair<const void*, std::size_t>{&head, sizeof head}, {held_.data(), head.held}, {l.data(), l.size()}, {s.data(), s.size()}})
      if (n) std::memcpy(at, from, n), at += n;
    return out;
  }
  void restore(std::span<const std::uint8_t> kept) override {
    Kept head{};
    if (kept.size() >= sizeof head) std::memcpy(&head, kept.data(), sizeof head);
    if (std::memcmp(head.magic, kMagic, sizeof kMagic) != 0 || head.held != floats_.size() * sizeof(Held) || head.liquid > kept.size() || head.stiff > kept.size() || kept.size() != sizeof head + head.held + head.liquid + head.stiff) throw std::runtime_error("no state of this liquid and what it moves");
    held_.assign(floats_.size(), {}), at_ = head.at;
    const std::uint8_t* at = kept.data() + sizeof head;
    if (head.held) std::memcpy(held_.data(), at, head.held);
    liquid_->begin();
    if (head.liquid) liquid_->restore({at + head.held, head.liquid});
    stiff_->restore({at + head.held + head.liquid, head.stiff});
  }
  Measures measures() const override { return measures_; }
  LiquidSeen seen() override { return dynamic_cast<LiquidState&>(*liquid_).seen(); }

 private:
  // Where all are as such a step begins, and what leads each. What the scene throws goes from where that has it; what it leads, as it says.
  std::vector<StiffNow> begins(const StiffGiven& given, std::vector<const StiffLed*>& led_by) {
    std::vector<StiffNow> now = stiff_->now();
    led_by.assign(now.size(), nullptr);
    for (const StiffLed& l : given.led)
      if (l.body >= now.size()) throw std::runtime_error("a stiff body is led that there is not");
      else led_by[l.body] = &l;
    for (const std::uint32_t b : floats_)
      if (const StiffLed* l = led_by[b]; l && (l->how == StiffLed::How::Thrown || l->how == StiffLed::How::Led)) put(now[b], *l, 0);
    return now;
  }
  // Where the scene has one, `u` of the way through the step.
  void put(StiffNow& a, const StiffLed& l, double u) const {
    StiffPose at = l.at0;
    StiffSpeed goes = l.going0;
    if (l.how == StiffLed::How::Led) led(l, u, step_, at, goes);
    a.turn = {at.turn[0], at.turn[1], at.turn[2], at.turn[3]};
    const D3 m = a.middle;
    const auto [w, x, y, z] = a.turn;
    const D3 arm{(1 - 2 * (y * y + z * z)) * m[0] + 2 * (x * y - w * z) * m[1] + 2 * (x * z + w * y) * m[2], 2 * (x * y + w * z) * m[0] + (1 - 2 * (x * x + z * z)) * m[1] + 2 * (y * z - w * x) * m[2], 2 * (x * z - w * y) * m[0] + 2 * (y * z + w * x) * m[1] + (1 - 2 * (x * x + y * y)) * m[2]};
    const D3 s{goes.spin[0], goes.spin[1], goes.spin[2]}, c{s[1] * arm[2] - s[2] * arm[1], s[2] * arm[0] - s[0] * arm[2], s[0] * arm[1] - s[1] * arm[0]};
    for (std::size_t k = 0; k < 3; ++k) a.at[k] = at.place[k] + arm[k], a.v[k] = goes.speed[k] + c[k], a.w[k] = s[k];
  }
  std::vector<LiquidAfloat> afloat(const std::vector<StiffNow>& now, const std::vector<const StiffLed*>& led_by) const {
    std::vector<LiquidAfloat> out;
    for (const std::uint32_t b : floats_) {
      const StiffNow& n = now[b];
      const StiffLed* const l = led_by[b];
      LiquidAfloat a{n.at, n.v, n.w, n.turn, n.middle, n.whirl, n.light};
      if (l && l->how == StiffLed::How::Led) a.light = 0, a.whirl = {};  // a hand has it
      if (l && l->how == StiffLed::How::Away) a.light = 0, a.whirl = {}, a.there = 0;
      out.push_back(a);
    }
    return out;
  }

  const std::unique_ptr<LiquidPartner> liquid_;
  const std::unique_ptr<StiffPartner> stiff_;
  const std::vector<std::uint32_t> floats_;
  const std::uint32_t tries_;
  const double step_;
  const Bytes first_;  // of the story's first step, the bodies' part
  std::uint64_t at_ = 0;
  std::vector<Held> held_;
  Measures measures_;
};

class AfloatPlan final : public Plan {
 public:
  AfloatPlan(Afloat a, std::function<LiquidGiven(std::uint32_t)> liquid, std::function<StiffGiven(std::uint32_t)> stiff, std::vector<StiffOverlap>* overlaps) : floats_(a.floats), step_(a.liquid.step) {
    if (a.liquid.step != a.stiff.step || a.liquid.steps != a.stiff.steps) throw std::runtime_error("a liquid and what it moves don't go in the same steps");
    if (a.liquid.settle || !a.liquid.floats.empty()) throw std::runtime_error("a liquid with what it moves has no steps before the story");
    if (a.liquid.shapes.size() + floats_.size() > 32) throw std::runtime_error("the liquid meets " + std::to_string(a.liquid.shapes.size() + floats_.size()) + " things, and 32 at most fit");
    for (const std::uint32_t b : floats_) {
      if (b >= a.stiff.bodies.size()) throw std::runtime_error("the liquid meets a body that there is not");
      const auto k = std::uint32_t(a.liquid.shapes.size());
      a.liquid.shapes.push_back(afloat_shape(a.stiff.shapes.at(a.stiff.bodies[b].shape), a.stiff.bodies[b].size, a.liquid.cell / 2)), a.liquid.bodies.push_back(k), a.liquid.floats.push_back(k);
    }
    stiff_ = stiff_plan(std::move(a.stiff), std::move(stiff), overlaps);
    liquid_ = liquid_plan(std::move(a.liquid), std::move(liquid));
    settle = stiff_->settle, steps = liquid_->steps, a_second = liquid_->a_second, keeps = liquid_->keeps, rests = false;
  }
  ir::Hash start() const override {
    Bytes all;
    const std::string_view text = kTogetherText;
    all.insert(all.end(), text.begin(), text.end());
    for (const ir::Hash h : {liquid_->start(), stiff_->start()}) all.insert(all.end(), h.bytes.begin(), h.bytes.end());
    for (const std::uint32_t b : floats_)
      for (int k = 0; k < 4; ++k) all.push_back(std::uint8_t(b >> 8 * k));
    const Bytes first = stiff_->given(settle + 1);  // where the scene has them as the story begins is where there is no liquid
    all.insert(all.end(), first.begin(), first.end());
    return ir::blake3(all);
  }
  Bytes given(std::uint32_t n) const override { return both(n > settle ? liquid_->given(n - settle) : Bytes{}, stiff_->given(n)); }
  std::unique_ptr<Solver> solver(gpu::Device* card) const override {
    if (!card) throw std::runtime_error("a liquid is worked out on a card, and there is none");
    return std::make_unique<AfloatSolver>(liquid_partner(*liquid_, *card), stiff_partner(*stiff_, *card, 0, {}), floats_, settle, step_, stiff_->given(settle + 1));
  }

 private:
  const std::vector<std::uint32_t> floats_;
  const double step_;
  std::unique_ptr<Plan> liquid_, stiff_;
};

}  // namespace

GasShape afloat_shape(const StiffShape& s, double size, double cell) {
  GasShape o;
  for (std::size_t k = 0; k < 3; ++k) o.size[k] = float(s.size[k] * size);
  switch (s.kind) {
    case StiffShape::Kind::Ball: o.kind = GasShape::Kind::Ball; return o;
    case StiffShape::Kind::Can: o.kind = GasShape::Kind::Disc; return o;
    case StiffShape::Kind::Box: o.kind = GasShape::Kind::Box; return o;
    case StiffShape::Kind::Rod: {  // a ball drawn along a line
      constexpr std::uint32_t kAcross = 24, kUp = 14;  // the halves of both ends, between its poles
      o.points.push_back({0, 0, -o.size[1] - o.size[0]});
      for (std::uint32_t j = 0; j < kUp; ++j) {
        const double a = std::numbers::pi * (j < kUp / 2 ? (j + 1.) / kUp : (j + 0.) / kUp) - std::numbers::pi / 2, z = j < kUp / 2 ? -o.size[1] : o.size[1];
        for (std::uint32_t i = 0; i < kAcross; ++i) {
          const double u = 2 * std::numbers::pi * i / kAcross;
          o.points.push_back({float(o.size[0] * std::cos(a) * std::cos(u)), float(o.size[0] * std::cos(a) * std::sin(u)), float(z + o.size[0] * std::sin(a))});
        }
      }
      o.points.push_back({0, 0, o.size[1] + o.size[0]});
      const std::uint32_t top = std::uint32_t(o.points.size()) - 1;
      for (std::uint32_t i = 0; i < kAcross; ++i) {
        const std::uint32_t n = (i + 1) % kAcross;
        o.faces.push_back({0, 1 + n, 1 + i}), o.faces.push_back({top, top - kAcross + i, top - kAcross + n});
        for (std::uint32_t j = 0; j + 1 < kUp; ++j) {
          const std::uint32_t a = 1 + j * kAcross + i, b = 1 + j * kAcross + n;
          o.faces.push_back({a, b, b + kAcross}), o.faces.push_back({a, b + kAcross, a + kAcross});
        }
      }
      break;
    }
    case StiffShape::Kind::Mesh:
      if (s.open) throw std::runtime_error("the liquid moves something that has no inside");
      o.points = s.points, o.faces = s.faces;
      for (auto& p : o.points)
        for (float& x : p) x = float(x * size);
      break;
  }
  o.kind = GasShape::Kind::Mesh, o.cell = float(cell);
  return o;
}

std::unique_ptr<Plan> afloat_plan(Afloat afloat, std::function<LiquidGiven(std::uint32_t)> liquid, std::function<StiffGiven(std::uint32_t)> stiff, std::vector<StiffOverlap>* overlaps) {
  return std::make_unique<AfloatPlan>(std::move(afloat), std::move(liquid), std::move(stiff), overlaps);
}

}  // namespace palladion::sim
