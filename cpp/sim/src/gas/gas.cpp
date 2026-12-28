// A smoke's run: its name, and its steps on the card. How it is solved, and why so: the study's page (gas.h).
#include "palladion/sim/gas.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <limits>
#include <stdexcept>
#include <string>
#include <utility>

#include "../cloth/card.h"
#include "bricks.h"
#include "distances.h"
#include "palladion/ir/field_block.h"
#include "palladion/shaders/pld_sim_shaders.h"
#include "palladion/sim/solver_text.h"  // written by CMake: the hash of this directory's text
#include "record.h"

namespace palladion::sim {
namespace {

using namespace gas;

// The study's numbers. Each is said there with what it was tried against.
constexpr std::uint32_t kFirst = 1, kTop = 4, kCycle = 1u << (kTop - kFirst);  // the finest level with a flow; the coarsest; its step in the finest ones
constexpr double kPace = .22;       // cells that the fastest goes in a step: more is less viscous than it should be, fewer costs steps
constexpr double kLes = .1;         // Smagorinsky's
constexpr double kReach = 1.5;      // cells of the stuff that it goes between two carryings
constexpr float kSome = .004f, kDrawn = .002f;  // units: stuff below it needs no bricks of its own; is not in a sample
constexpr double kMostSteps = 4096;  // of the flow, in a step
constexpr std::uint64_t kMoments = 40 * 512, kStuff = 8 * 512, kWay = 12 * 512;  // bytes a brick
constexpr std::uint64_t kChunk = 8u << 20;
constexpr std::uint32_t kAtOnce = 8192, kWork = 16384;  // bricks in a dispatch, and steps of a flow's brick in a submission
constexpr std::uint32_t kMostSources = 32;     // that the kernels look at
constexpr std::uint32_t kMostBricks = 400000;  // there may be half as many slots again, and the kernels number a flow's moments, ten a cell, in 32 bits

struct Fixed {
  Gas gas;
  Bytes constant;
  struct {
    std::uint64_t shapes, sources, grids;
  } at{};
  std::vector<Shape> shapes;
  std::vector<Distances> grids;  // of each shape, empty where it is no mesh
  std::vector<std::array<V3, 2>> boxes;  // round each shape, in its own space
  std::uint32_t solids = 0;
};

template <class T>
std::uint64_t put(Bytes& out, const std::vector<T>& v) {
  out.resize((out.size() + 255) / 256 * 256);
  const std::uint64_t at = out.size();
  const auto* p = reinterpret_cast<const std::uint8_t*>(v.data());
  out.insert(out.end(), p, p + v.size() * sizeof(T));
  out.resize(std::max<std::uint64_t>(out.size(), at + 16));
  return at;
}

Fixed fixed_of(Gas g) {
  Fixed out;
  if (!(g.cell > 0) || !(g.step > 0) || !(g.unit > 0) || !(g.warm > 0) || !(g.viscosity >= 0) || !(g.rough > 0) || g.bricks < 1000) throw std::runtime_error("the smoke's cells, steps or air are none");
  if (g.shapes.size() > 32) throw std::runtime_error("the smoke has " + std::to_string(g.shapes.size()) + " things that it comes out of or goes round, and 32 at most fit");
  if (g.sources.empty()) throw std::runtime_error("the smoke comes out of nothing");
  if (g.sources.size() > kMostSources) throw std::runtime_error("the smoke comes out of " + std::to_string(g.sources.size()) + " places, and " + std::to_string(kMostSources) + " at most fit in one; make two smokes of it");
  if (g.bricks > kMostBricks) throw std::runtime_error("the smoke may have " + std::to_string(kMostBricks) + " bricks of 512 cells at most, not " + std::to_string(g.bricks));
  std::vector<float> grids;
  for (const GasShape& s : g.shapes) {
    Shape r{};
    r.kind = std::uint32_t(s.kind), r.open = s.open, r.size = s.size;
    Distances d;
    std::array<V3, 2> box{};
    switch (s.kind) {
      case GasShape::Kind::Ball: box[1] = {s.size[0], s.size[0], s.size[0]}; break;
      case GasShape::Kind::Disc: box[1] = {s.size[0], s.size[0], s.size[1]}; break;
      case GasShape::Kind::Box: box[1] = s.size; break;
      case GasShape::Kind::Mesh: {
        d = distances_of(s.points, s.faces, s.open, s.cell);
        r.cell = d.cell, r.low = d.low, std::ranges::copy(d.across, r.across);
        r.coarse = std::uint32_t(grids.size()), grids.insert(grids.end(), d.coarse.begin(), d.coarse.end());
        r.table = std::uint32_t(grids.size());
        for (const std::uint32_t k : d.table) grids.push_back(std::bit_cast<float>(k));
        r.fine = std::uint32_t(grids.size()), grids.insert(grids.end(), d.fine.begin(), d.fine.end());
        box = {V3{s.points[0]}, V3{s.points[0]}};
        for (const auto& p : s.points)
          for (std::size_t a = 0; a < 3; ++a) box[0][a] = std::min(box[0][a], p[a]), box[1][a] = std::max(box[1][a], p[a]);
        break;
      }
    }
    if (s.kind != GasShape::Kind::Mesh)
      for (std::size_t a = 0; a < 3; ++a) {
        if (!(box[1][a] > 0)) throw std::runtime_error("a thing that the smoke comes out of or goes round has no size");
        box[0][a] = -box[1][a];
      }
    out.shapes.push_back(r), out.grids.push_back(std::move(d)), out.boxes.push_back(box);
  }
  std::vector<Source> sources;
  for (const GasSource& s : g.sources) {
    if (s.shape >= g.shapes.size() || !(s.size > 0)) throw std::runtime_error("the smoke comes out of a thing that there is not, or that has no size");
    sources.push_back({s.shape, s.grow, s.size, s.unrest});
  }
  for (const std::uint32_t b : g.bodies) {
    if (b >= g.shapes.size()) throw std::runtime_error("the smoke goes round a thing that there is not");
    out.solids |= 1u << b;
  }
  out.at = {put(out.constant, out.shapes), put(out.constant, sources), put(out.constant, grids)};
  out.constant.resize((out.constant.size() + 15) / 16 * 16);
  out.gas = std::move(g);
  return out;
}

// ---- What a step is given, as bytes ---------------------------------------------------------------------------------

struct GivenHead {
  std::array<float, 3> gravity;
  std::uint32_t winds, poses, flows;
};
Bytes bytes_of(const GasGiven& g) {
  const GivenHead head{g.gravity, std::uint32_t(g.winds.size()), std::uint32_t(g.poses.size()), std::uint32_t(g.flows.size())};
  Bytes out(sizeof head);
  std::memcpy(out.data(), &head, sizeof head);
  const auto add = [&](const auto& v) {
    const auto* p = reinterpret_cast<const std::uint8_t*>(v.data());
    out.insert(out.end(), p, p + v.size() * sizeof v[0]);
  };
  add(g.winds), add(g.poses), add(g.flows);
  return out;
}
GasGiven given_of(std::span<const std::uint8_t> in) {
  GivenHead head{};
  if (in.size() < sizeof head) throw std::runtime_error("a smoke's step was given nothing");
  std::memcpy(&head, in.data(), sizeof head);
  GasGiven g{head.gravity, std::vector<GasWind>(head.winds), std::vector<GasPose>(head.poses), std::vector<GasFlow>(head.flows)};
  in = in.subspan(sizeof head);
  if (in.size() != head.winds * sizeof(GasWind) + head.poses * sizeof(GasPose) + head.flows * sizeof(GasFlow)) throw std::runtime_error("a smoke's step was given something else");
  const auto take = [&](auto& v) {
    const std::size_t bytes = v.size() * sizeof v[0];
    if (bytes) std::memcpy(v.data(), in.data(), bytes);
    in = in.subspan(bytes);
  };
  take(g.winds), take(g.poses), take(g.flows);
  return g;
}

// ---- Where a shape is -----------------------------------------------------------------------------------------------

using D3 = std::array<double, 3>;
struct Where {
  std::array<double, 12> to{}, own{}, rate{};  // to the scene; to its own space; from a place in the scene the speed of its point there, metres a second
  double scale = 0;                            // 0: it has no size now
};
D3 rows(const std::array<double, 12>& r, const D3& x) {
  D3 out;
  for (std::size_t a = 0; a < 3; ++a) out[a] = r[4 * a] * x[0] + r[4 * a + 1] * x[1] + r[4 * a + 2] * x[2] + r[4 * a + 3];
  return out;
}
Where where(const GasPose& p, double t, double step) {
  Where w;
  const double u = 1 - t, a0 = (1 + 2 * t) * u * u, b0 = t * u * u * step, a1 = t * t * (3 - 2 * t), b1 = -t * t * u * step;
  const double c = 6 * t * u / step, d0 = u * (1 - 3 * t), d1 = t * (3 * t - 2);
  std::array<double, 12> change;
  for (std::size_t i = 0; i < 12; ++i) {
    w.to[i] = a0 * p.at0[i] + b0 * p.rate0[i] + a1 * p.at1[i] + b1 * p.rate1[i];
    change[i] = c * (double(p.at1[i]) - p.at0[i]) + d0 * p.rate0[i] + d1 * p.rate1[i];
  }
  const auto m = [&](std::size_t i, std::size_t j) { return w.to[4 * i + j]; };
  const auto minor = [&](std::size_t i, std::size_t j) {
    const std::size_t a = (i + 1) % 3, b = (i + 2) % 3, e = (j + 1) % 3, f = (j + 2) % 3;
    return m(a, e) * m(b, f) - m(a, f) * m(b, e);
  };
  const double det = m(0, 0) * minor(0, 0) + m(0, 1) * minor(0, 1) + m(0, 2) * minor(0, 2);
  w.scale = std::cbrt(std::abs(det));
  if (!(w.scale > 1e-9)) {
    w.scale = 0;
    return w;
  }
  for (std::size_t i = 0; i < 3; ++i) {
    double shift = 0;
    for (std::size_t j = 0; j < 3; ++j) w.own[4 * i + j] = minor(j, i) / det, shift += w.own[4 * i + j] * m(j, 3);
    w.own[4 * i + 3] = -shift;
  }
  for (std::size_t i = 0; i < 3; ++i)
    for (std::size_t j = 0; j < 4; ++j) {
      double s = j == 3 ? change[4 * i + 3] : 0;
      for (std::size_t k = 0; k < 3; ++k) s += change[4 * i + k] * w.own[4 * k + j];
      w.rate[4 * i + j] = s;
    }
  return w;
}
/// As the kernels' farFrom, roughly: whether a source's skin comes into a brick.
double far_from(const Fixed& f, std::uint32_t k, const Where& w, const D3& x) {
  const D3 y = rows(w.own, x);
  const Shape& s = f.shapes[k];
  const auto length = [](double a, double b, double c) { return std::sqrt(a * a + b * b + c * c); };
  if (s.kind == 0) return (length(y[0], y[1], y[2]) - s.size[0]) * w.scale;
  if (s.kind != 3) {
    const D3 q = s.kind == 1 ? D3{std::hypot(y[0], y[1]) - s.size[0], std::abs(y[2]) - s.size[1], -1e9} : D3{std::abs(y[0]) - s.size[0], std::abs(y[1]) - s.size[1], std::abs(y[2]) - s.size[2]};
    return (length(std::max(q[0], 0.), std::max(q[1], 0.), std::max(q[2], 0.)) + std::min(std::max({q[0], q[1], q[2]}), 0.)) * w.scale;
  }
  // Between the corners of the pieces: two corners along each axis, none further off than the piece is long.
  const Distances& d = f.grids[k];
  D3 out{}, h{};
  std::array<std::uint32_t, 3> b{};
  for (std::size_t a = 0; a < 3; ++a) {
    const double q = (y[a] - d.low[a]) / (8 * d.cell);
    h[a] = std::clamp(q, 0., double(d.across[a])), out[a] = (q - h[a]) * 8 * d.cell;
    b[a] = std::min(std::uint32_t(h[a]), d.across[a] - 1), h[a] -= b[a];
  }
  double v = 0;
  for (std::uint32_t i = 0; i < 8; ++i) {
    const std::uint32_t o[3] = {i & 1, i >> 1 & 1, i >> 2 & 1};
    double share = 1;
    for (std::size_t a = 0; a < 3; ++a) share *= o[a] ? h[a] : 1 - h[a];
    v += share * d.coarse[(b[0] + o[0]) + std::size_t(d.across[0] + 1) * ((b[1] + o[1]) + std::size_t(d.across[1] + 1) * (b[2] + o[2]))];
  }
  return (v + length(out[0], out[1], out[2])) * w.scale;
}

// ---- On the card ----------------------------------------------------------------------------------------------------

struct Kernels {
  std::shared_ptr<gpu::Pipeline> flow, means, born, carry, pack;
};
Kernels kernels_on(gpu::Device& d) {
  const auto make = [&](std::shared_ptr<const gpu::ShaderModule> m, const char* entry) {
    auto p = d.computePipeline({std::move(m), entry, std::string("sim.") + entry});
    if (!p) throw std::runtime_error(std::string("the card made no pipeline of the smoke's kernel ") + entry);
    return p;
  };
  using namespace shaders;
  return {make(gas_flow(), "gasFlow"), make(gas_flow(), "gasMeans"), make(gas_flow(), "gasBorn"), make(gas_stuff(), "gasCarry"), make(gas_stuff(), "gasPack")};
}

struct Kept {  // a state's head; then of each brick its key and what is said of it, the flows' moments, the stuff
  char magic[16];
  std::uint32_t bricks, flows;
  double dt, fastest;  // seconds; metres a second
  float rough, none;
};
constexpr char kMagic[16] = "pld.gas/1";

class GasSolver final : public Solver {
 public:
  GasSolver(const Fixed& f, gpu::Device& d) : f_(f), d_(d), k_(kernels_on(d)), h_(f.gas.cell * (1u << kFirst)) {
    constant_ = d.allocate(d.residentBudget(), f.constant.size(), "a smoke's shapes", {});
    if (!constant_ || constant_->state() == gpu::RangeState::Refused) throw std::runtime_error("the card has no room for the smoke: " + (constant_ ? constant_->refusal() : std::string()));
    const auto staged = d.stage(constant_);
    if (!staged || staged->bytes().size() < f.constant.size()) throw std::runtime_error("the card has no room for the smoke: " + (staged ? staged->refusal() : std::string()));
    std::memcpy(staged->bytes().data(), f.constant.data(), f.constant.size());
    if (!staged->commit()) throw std::runtime_error("the smoke's shapes could not be brought to the card: " + staged->refusal());
    make_room(1024, 1024, 256);
  }
  ~GasSolver() override {
    card_.reset();
    constant_->retire();
  }

  void begin() override {
    keys_.clear(), slots_.clear(), most_.clear();
    flip_ = {}, half_ = 0, dt_ = fastest_ = 0, rough_ = float(f_.gas.rough);
  }

  // It is never left in the middle: a step is short beside what bringing the state back would take.
  bool step(std::span<const std::uint8_t> bytes, const Stop&) override {
    given_ = given_of(bytes);
    const Gas& g = f_.gas;
    if (given_.winds.size() > 4 || given_.poses.size() != g.shapes.size() || given_.flows.size() != g.sources.size()) throw std::runtime_error("a smoke's step was given more than four winds, or not a pose for each shape and a flow for each source");
    measures_ = {};
    pace();
    bring();
    if (std::abs(rate_ - 1) > 1e-6)
      for (std::uint32_t l = kFirst; l <= kTop; ++l) run(k_.born, l, {.flip = flip_[l], .c = 4}, 1);
    turn(0);
    if (keys_.empty()) {
      fastest_ = 0;
      return true;
    }
    card_->fill(o_.count, 32, 0);
    since_ = 0, fastest_ = 0;
    const std::uint32_t often = std::max(kCycle, std::uint32_t(6. / (1u << kFirst) / (1.2 * kPace)) / kCycle * kCycle);
    for (std::uint32_t i = 0; i < steps_; i += kCycle) {
      cycle(kTop, i, 0);
      const std::uint32_t end = i + kCycle;
      if (end % often != 0 && end != steps_) continue;
      if (since_) carry(end);
      read_most();
      if (end == steps_) break;
      turn(end);
      if (keys_.empty()) {  // the last of it is gone, and nothing comes out until the step ends
        fastest_ = 0, since_ = 0;
        break;
      }
    }
    measures_.fastest = fastest_, measures_.shortest = dt_;
    return true;
  }

  std::vector<Block> samples() override {
    const std::uint32_t n = std::uint32_t(keys_.size()), at_once = std::uint32_t(kChunk / (4 * kPackedWords));
    std::vector<std::uint32_t> words(std::size_t(n) * kPackedWords);
    for (std::uint32_t from = 0; from < n; from += at_once) {  // of as many as come back at once
      const std::uint32_t to = std::min(from + at_once, n);
      for (std::uint32_t l = 0; l <= kTop; ++l) {
        const std::uint32_t a = std::max(from, start_[l]), b = std::min(to, start_[l] + n_[l]);
        if (a >= b) continue;
        Push p;
        p.start = a, p.flip = flip_[l], p.up_old = flip_[std::min(l + 1, kTop)], p.b = half_, p.c = a - from;
        card_->run(k_.pack, p, {b - a}, false, true);
      }
      const Bytes back = card_->finish();
      std::memcpy(words.data() + std::size_t(from) * kPackedWords, back.data(), std::size_t(to - from) * kPackedWords * 4);
    }
    return {packed(words)};
  }

  Bytes keep() override {
    const std::uint32_t n = std::uint32_t(keys_.size()), flows = n == 0 ? 0 : n - n_[0];
    Kept head{};
    std::memcpy(head.magic, kMagic, sizeof kMagic);
    head.bricks = n, head.flows = flows, head.dt = dt_, head.fastest = fastest_, head.rough = rough_;
    Bytes out(sizeof head + n * (sizeof(Key) + sizeof(Most)) + flows * kMoments + n * kStuff);
    std::memcpy(out.data(), &head, sizeof head);
    std::uint8_t* at = out.data() + sizeof head;
    if (n == 0) return out;
    std::memcpy(at, keys_.data(), n * sizeof(Key)), at += n * sizeof(Key);
    std::memcpy(at, most_.data(), n * sizeof(Most)), at += n * sizeof(Most);
    for (std::uint32_t l = kFirst; l <= kTop; ++l) at = back(flip_[l] ? o_.m1 : o_.m0, kMoments, start_[l], n_[l], at);
    back(half_ ? o_.s1 : o_.s0, kStuff, 0, n, at);
    return out;
  }

  void restore(std::span<const std::uint8_t> kept) override {
    Kept head{};
    if (kept.size() < sizeof head) throw std::runtime_error("no state of this smoke");
    std::memcpy(&head, kept.data(), sizeof head);
    const std::uint64_t n = head.bricks;
    if (std::memcmp(head.magic, kMagic, sizeof kMagic) != 0 || head.flows > n || kept.size() != sizeof head + n * (sizeof(Key) + sizeof(Most)) + head.flows * kMoments + n * kStuff) throw std::runtime_error("no state of this smoke");
    begin();
    dt_ = head.dt, fastest_ = head.fastest, rough_ = head.rough;
    if (n == 0) return;
    if (head.flows > flows_ || n - head.flows > pool_ - flows_) make_room(std::max<std::uint32_t>(flows_, head.flows * 5 / 4), std::max<std::uint32_t>(pool_ - flows_, (head.bricks - head.flows) * 5 / 4), most_steps_);
    const std::uint8_t* at = kept.data() + sizeof head;
    keys_.resize(n), most_.resize(n), slots_.resize(n);
    std::memcpy(keys_.data(), at, n * sizeof(Key)), at += n * sizeof(Key);
    std::memcpy(most_.data(), at, n * sizeof(Most)), at += n * sizeof(Most);
    count();
    if (n - n_[0] != head.flows) throw std::runtime_error("no state of this smoke");
    for (std::uint32_t i = 0; i < n; ++i) slots_[i] = i < n_[0] ? flows_ + i : i - n_[0];
    send(o_.m0, {at, head.flows * kMoments}), at += head.flows * kMoments;
    const std::uint64_t bare = n_[0] * kStuff;
    send(o_.s0 + flows_ * kStuff, {at, bare}), send(o_.s0, {at + bare, head.flows * kStuff});
    list({});
    bring();
    card_->finish();
  }

  Measures measures() const override { return measures_; }

 private:
  // How long the flow's steps are, by what is the fastest now; and all that hangs on the time in them.
  void pace() {
    const Gas& g = f_.gas;
    const double T = g.step;
    const auto length = [](const auto& v) { return std::sqrt(double(v[0]) * v[0] + double(v[1]) * v[1] + double(v[2]) * v[2]); };
    double wind = 0, need = 1.2 * fastest_;
    for (const GasWind& w : given_.winds) wind += std::max(length(w.v0) * (1 + w.gust0), length(w.v1) * (1 + w.gust1));
    need = std::max(need, 1.2 * wind);
    const auto fastest_of = [&](std::uint32_t k) {
      double most = 0;
      for (const double t : {0., .5, 1.}) {
        const Where w = where(given_.poses[k], t, T);
        if (w.scale == 0) continue;
        for (std::size_t c = 0; c < 8; ++c) {
          const auto& b = f_.boxes[k];
          most = std::max(most, length(rows(w.rate, rows(w.to, {b[c & 1][0], b[c >> 1 & 1][1], b[c >> 2 & 1][2]}))));
        }
      }
      return most;
    };
    for (std::size_t k = 0; k < g.sources.size(); ++k) {
      const GasFlow& f = given_.flows[k];
      if (!(f.amount0 > 0 || f.amount1 > 0)) continue;
      const double v = std::max(length(f.v0) + std::abs(f.out0), length(f.v1) + std::abs(f.out1));
      if (v > 0) need = std::max(need, 1.6 * v + 1.2 * fastest_of(g.sources[k].shape));
    }
    for (const std::uint32_t b : g.bodies) need = std::max(need, 1.2 * fastest_of(b));
    need = std::max(need, .05 * h_ / T);
    double n = std::ceil(need * T / (kPace * h_) / kCycle) * kCycle;
    if (!(n <= kMostSteps)) throw std::runtime_error("the smoke is too fast for its cells: " + std::to_string(int(need)) + " m/s through cells of " + std::to_string(h_) + " m; make its cells longer");
    if (dt_ > 0 && T / n / dt_ > .7 && T / n / dt_ <= 1.001) n = std::round(T / dt_);
    steps_ = std::uint32_t(n);
    const double dt = T / n;
    rate_ = dt_ > 0 ? dt / dt_ : 1, dt_ = dt;
    each_ = std::clamp(std::uint32_t(kReach / (1u << kFirst) / std::max(need * dt / h_, .02)), 1u, 12u);
    if (steps_ > most_steps_) more_room(flows_, pool_ - flows_, steps_ + steps_ / 2);

    const double to_cells = dt / h_;
    const auto mix = [](double a, double b, double t) { return a + (b - a) * t; };
    const std::size_t shapes = g.shapes.size(), sources = g.sources.size();
    air_.assign(steps_ + 1, {}), poses_.assign((steps_ + 1) * shapes, {}), pours_.assign((steps_ + 1) * sources, {});
    // Round each shape in the scene, over the step.
    around_.assign(shapes, {{1e300, 1e300, 1e300, -1e300, -1e300, -1e300}});
    for (std::uint32_t i = 0; i <= steps_; ++i) {
      const double t = double(i) / steps_;
      Air& a = air_[i];
      D3 all{};
      a.gusts = 0;
      for (std::uint32_t w = 0; w < given_.winds.size(); ++w) {
        const GasWind& q = given_.winds[w];
        D3 v, way;
        for (std::size_t c = 0; c < 3; ++c) v[c] = mix(q.v0[c], q.v1[c], t), way[c] = mix(q.way0[c], q.way1[c], t), all[c] += v[c];
        way[2] -= .37 * mix(q.stir0, q.stir1, t);
        const double far = .5 * mix(q.gust0, q.gust1, t) * length(v);
        if (far > 1e-6) a.gust[a.gusts++] = {{float(way[0]), float(way[1]), float(way[2])}, float(far), q.size, w};
      }
      for (std::size_t c = 0; c < 3; ++c) a.wind[c] = float(all[c] * to_cells);
      for (std::uint32_t k = 0; k < shapes; ++k) {
        const Where w = where(given_.poses[k], t, T);
        Pose& p = poses_[i * shapes + k];
        if (w.scale == 0) {
          p.scale = 1, p.own[3] = p.own[7] = p.own[11] = 1e6f;
          continue;
        }
        for (std::size_t j = 0; j < 12; ++j) p.own[j] = float(w.own[j]), p.rate[j] = float(w.rate[j] * to_cells);
        p.scale = float(w.scale);
        for (std::size_t c = 0; c < 8; ++c) {
          const auto& b = f_.boxes[k];
          const D3 x = rows(w.to, {b[c & 1][0], b[c >> 1 & 1][1], b[c >> 2 & 1][2]});
          for (std::size_t j = 0; j < 3; ++j) around_[k][j] = std::min(around_[k][j], x[j]), around_[k][3 + j] = std::max(around_[k][3 + j], x[j]);
        }
      }
      for (std::uint32_t k = 0; k < sources; ++k) {
        const GasFlow& q = given_.flows[k];
        Flow& o = pours_[i * sources + k];
        for (std::size_t c = 0; c < 3; ++c) o.v[c] = float(mix(q.v0[c], q.v1[c], t) * to_cells);
        o.out = float(mix(q.out0, q.out1, t) * to_cells), o.amount = float(mix(q.amount0, q.amount1, t)), o.heat = float(mix(q.heat0, q.heat1, t)), o.way = float(mix(q.way0, q.way1, t));
      }
    }
  }
  void bring() {
    send(o_.air, raw(air_)), send(o_.poses, raw(poses_)), send(o_.pours, raw(pours_));
  }

  // The places in the finest bricks where something may come out until the step ends.
  std::vector<Place> poured() const {
    const Gas& g = f_.gas;
    const double e = 8 * g.cell;
    std::vector<Place> out;
    for (std::size_t k = 0; k < g.sources.size(); ++k) {
      const GasFlow& q = given_.flows[k];
      if (!(q.amount0 > 0 || q.amount1 > 0)) continue;
      const auto& a = around_[g.sources[k].shape];
      if (!(a[0] <= a[3])) continue;
      const double more = std::max(0.f, g.sources[k].grow) + g.cell;
      Place low, high;
      double all = 1;
      for (std::size_t c = 0; c < 3; ++c) low[c] = std::int32_t(std::floor((a[c] - more) / e)), high[c] = std::int32_t(std::floor((a[3 + c] + more) / e)), all *= high[c] - low[c] + 1.;
      if (all > 3e6) throw std::runtime_error("the smoke's cells of " + std::to_string(g.cell) + " m are too fine for what it comes out of; make them longer");
      std::vector<Where> at;
      for (std::uint32_t i = 0; i <= steps_; i += kCycle) at.push_back(where(given_.poses[g.sources[k].shape], double(i) / steps_, g.step));
      Place p;
      for (p[2] = low[2]; p[2] <= high[2]; ++p[2])
        for (p[1] = low[1]; p[1] <= high[1]; ++p[1])
          for (p[0] = low[0]; p[0] <= high[0]; ++p[0]) {
            const D3 x{(p[0] + .5) * e, (p[1] + .5) * e, (p[2] + .5) * e};
            if (all <= 64 || std::ranges::any_of(at, [&](const Where& w) {
                  if (w.scale == 0) return false;
                  const double d = far_from(f_, g.sources[k].shape, w, x);
                  return (g.shapes[g.sources[k].shape].open ? std::abs(d) : d) < more + 1.8 * e;
                }))
              out.push_back(p);
          }
    }
    return out;
  }

  // Which bricks there are from here on. New ones are filled from the level above; nothing is to do for those that go.
  void turn(std::uint32_t when) {
    const Gas& g = f_.gas;
    Rules rules{kTop, kSome, rough_, g.ground};
    const std::vector<Place> sources = poured();
    std::vector<Key> now = bricks_of(keys_, most_, sources, rules);
    for (int i = 0; now.size() > g.bricks; ++i) {
      if (i == 60) throw std::runtime_error("the smoke needs " + std::to_string(now.size()) + " bricks of 512 cells however coarse it is where it is smooth; make its cells longer");
      rough_ = rules.rough *= 1.2f;
      now = bricks_of(keys_, most_, sources, rules);
    }
    if (rough_ > float(g.rough) && now.size() < g.bricks * 7 / 10) rough_ = std::max(float(g.rough), rough_ / 1.05f);
    const std::uint32_t n = std::uint32_t(now.size());
    const std::uint32_t bare = std::uint32_t(std::ranges::lower_bound(now, Key(kFirst) << 60) - now.begin()), flows = n - bare;
    if (flows > flows_ || bare > pool_ - flows_)  {
      more_room(flows > flows_ ? flows + flows / 2 : flows_, bare > pool_ - flows_ ? bare + bare / 2 : pool_ - flows_, most_steps_);
      bring();
    }
    // Who stays keeps the slot.
    std::vector<std::uint32_t> slots(n, kNone), fresh;
    std::vector<char> taken(pool_, 0);
    for (std::size_t i = 0, j = 0; i < n; ++i) {
      while (j < keys_.size() && keys_[j] < now[i]) ++j;
      if (j < keys_.size() && keys_[j] == now[i]) slots[i] = slots_[j], taken[slots_[j]] = 1;
    }
    std::uint32_t free[2] = {0, flows_};
    for (std::uint32_t i = 0; i < n; ++i) {
      if (slots[i] != kNone) continue;
      std::uint32_t& next = free[i < bare];
      while (taken[next]) ++next;
      slots[i] = next++, fresh.push_back(i);
    }
    keys_ = std::move(now), slots_ = std::move(slots), most_.assign(n, Most{});
    count();
    list(fresh);
    std::array<std::uint32_t, kTop + 2> of{};
    for (const std::uint32_t i : fresh) ++of[level_of(keys_[i])];
    std::uint32_t end = n + std::uint32_t(fresh.size());
    for (std::uint32_t l = kTop + 1; l-- > 0;) {
      end -= of[l];
      run(k_.born, end, of[l], {.flip = flip_[l], .up_old = flip_[std::min(l + 1, kTop)], .b = half_, .c = (l >= kFirst ? 1u : 0u) | 2u, .when = when}, 1);
    }
    card_->fill(o_.most, 36ull * pool_, 0);
  }
  void count() {
    n_ = {}, start_ = {};
    for (const Key k : keys_) ++n_[level_of(k)];
    for (std::uint32_t l = 0; l < kTop; ++l) start_[l + 1] = start_[l] + n_[l];
  }
  // The bricks as the kernels read them, and the list: all in the order of their keys, then those that are new.
  void list(const std::vector<std::uint32_t>& fresh) {
    const Beside beside = beside_of(keys_);
    std::vector<Brick> bricks(1 + (slots_.empty() ? 0 : *std::ranges::max_element(slots_)), Brick{});
    for (std::size_t i = 0; i < keys_.size(); ++i) {
      Brick& b = bricks[slots_[i]];
      const Place p = place_of(keys_[i]);
      std::ranges::copy(p, b.at);
      b.level = level_of(keys_[i]);
      b.up = beside.up[i] == kNone ? kNone : slots_[beside.up[i]];
      for (std::size_t j = 0; j < 27; ++j) b.beside[j] = beside.beside[i][j] == kNone ? kNone : slots_[beside.beside[i][j]];
      const double cell = f_.gas.cell * (1u << b.level);
      for (std::size_t k = 0; k < around_.size(); ++k) {
        bool meets = around_[k][0] <= around_[k][3];
        for (std::size_t a = 0; a < 3 && meets; ++a) meets = 8 * p[a] * cell <= around_[k][3 + a] + more_[k] + 2 * cell && 8 * (p[a] + 1) * cell >= around_[k][a] - more_[k] - 2 * cell;
        b.near |= meets ? 1u << k : 0;
      }
    }
    std::vector<std::uint32_t> all = slots_;
    for (const std::uint32_t i : fresh) all.push_back(slots_[i]);
    send(o_.bricks, raw(bricks)), send(o_.list, raw(all));
  }

  // One step of a level, with those of the finer ones in it; the finest is begun at `when`.
  void cycle(std::uint32_t l, std::uint32_t when, std::uint32_t mix) {
    const std::uint32_t up = std::min(l + 1, kTop);
    run(k_.flow, l, {.flip = flip_[l], .up_old = flip_[up] ^ 1, .mix = mix, .b = half_, .when = when}, 2, 1);
    flip_[l] ^= 1;
    if (l == kFirst) {
      if (++since_ >= each_) carry(when + 1);
      return;
    }
    cycle(l - 1, when, 0), cycle(l - 1, when + (1u << (l - 1 - kFirst)), 1);
    run(k_.means, l - 1, {.flip = flip_[l - 1], .up_old = flip_[l]}, 1);
  }
  void carry(std::uint32_t when) {
    const Gas& g = f_.gas;
    const double T = dt_ * since_;
    for (std::uint32_t l = 0; l <= kTop; ++l) {
      const std::uint32_t k = std::max(l, kFirst);
      Push p;
      p.flip = flip_[k], p.mix = l > kFirst ? std::bit_cast<std::uint32_t>(float(since_) / float(1u << (k - kFirst))) : 0, p.b = half_, p.c = l > kFirst, p.when = when;
      p.cool = float(std::pow(g.cools, T)), p.thin = g.lasts > 0 ? float(std::exp2(-T / g.lasts)) : 1, p.dry = float(g.dries * T);
      run(k_.carry, l, p, 2, 2);
    }
    half_ ^= 1;
    for (std::uint32_t l = 0; l < kTop; ++l) run(k_.means, l, {.b = half_, .c = 1}, 1);
    run(k_.born, kFirst, {.c = 8}, 1);
    since_ = 0;
  }
  // What the carryings since the bricks were last looked at said of each, and how fast the step went so far: `fastest_` goes up over
  // a step, as the card's own number begins anew where the bricks got more room in the middle of it.
  void read_most() {
    if (slots_.empty()) return;
    const std::uint32_t slots = 1 + *std::ranges::max_element(slots_);
    card_->read(o_.most, 36ull * slots), card_->read(o_.count, 8);
    const Bytes back = card_->finish();
    work_ = 0;
    for (std::size_t i = 0; i < slots_.size(); ++i) std::memcpy(&most_[i], back.data() + 36ull * slots_[i], 36);
    std::uint32_t count[2];
    std::memcpy(count, back.data() + 36ull * slots, 8);
    if (count[1]) throw std::runtime_error("the smoke blew up: " + std::to_string(count[1]) + " of its cells are no numbers");
    fastest_ = std::max(fastest_, count[0] / 1e6 * h_ / dt_);
  }

  // ---- The card's side ----

  void run(const std::shared_ptr<gpu::Pipeline>& kernel, std::uint32_t level, const Push& p, std::uint32_t groups, std::uint32_t work = 1) { run(kernel, start_[level], n_[level], p, groups, work); }
  void run(const std::shared_ptr<gpu::Pipeline>& kernel, std::uint32_t start, std::uint32_t n, Push p, std::uint32_t groups, std::uint32_t work = 1) {
    for (std::uint32_t i = 0; i < n; i += kAtOnce) {
      const std::uint32_t m = std::min(n - i, kAtOnce);
      p.start = start + i;
      card_->run(kernel, p, {groups * m});
      if ((work_ += m * work) >= kWork || card_->full()) card_->flush(), work_ = 0;
    }
  }
  template <class T>
  static std::span<const std::uint8_t> raw(const std::vector<T>& v) { return {reinterpret_cast<const std::uint8_t*>(v.data()), v.size() * sizeof(T)}; }
  void send(std::uint64_t at, std::span<const std::uint8_t> bytes) { card_->write(at, bytes); }
  // Bricks as they stand in the list, from what lies by slots.
  std::uint8_t* back(std::uint64_t from, std::uint64_t each, std::uint32_t start, std::uint32_t n, std::uint8_t* to) {
    if (n == 0) return to;
    const auto [low, high] = std::ranges::minmax_element(slots_.begin() + start, slots_.begin() + start + n);
    const std::uint32_t first = *low, end = *high + 1, at_once = std::uint32_t(kChunk / each);
    std::vector<std::uint32_t> of(end - first, kNone);
    for (std::uint32_t i = 0; i < n; ++i) of[slots_[start + i] - first] = i;
    for (std::uint32_t s = first; s < end; s += at_once) {
      const std::uint32_t m = std::min(end - s, at_once);
      card_->read(from + s * each, m * each);
      const Bytes bytes = card_->finish();
      for (std::uint32_t i = 0; i < m; ++i)
        if (const std::uint32_t k = of[s - first + i]; k != kNone) std::memcpy(to + k * each, bytes.data() + i * each, each);
    }
    return to + n * each;
  }

  void more_room(std::uint32_t flows, std::uint32_t bare, std::uint32_t steps) {
    const Bytes state = keep();
    const float rough = rough_;
    const double dt = dt_, fastest = fastest_;
    make_room(flows, bare, steps);
    restore(state);
    rough_ = rough, dt_ = dt, fastest_ = fastest;
  }
  void make_room(std::uint32_t flows, std::uint32_t bare, std::uint32_t steps) {
    card_.reset();
    flows_ = flows, pool_ = flows + bare, most_steps_ = steps, work_ = 0;
    std::uint64_t at = 0;
    const auto of = [&](std::uint64_t bytes) {
      const std::uint64_t here = at;
      at = (at + bytes + 255) / 256 * 256;
      return here;
    };
    const std::uint64_t all = pool_, times = steps + 1ull, shapes = std::max<std::size_t>(f_.gas.shapes.size(), 1), sources = std::max<std::size_t>(f_.gas.sources.size(), 1);
    o_ = {of(flows * kMoments), of(flows * kMoments), of(all * kStuff), of(all * kStuff), of(all * 36), of(flows * kWay), of(all * sizeof(Brick)), of(all * 8), of(32), of(times * sizeof(Air)), of(times * shapes * sizeof(Pose)), of(times * sources * sizeof(Flow))};
    Card::Sizes s;
    s.state = at, s.record = sizeof(Scene), s.back = std::max<std::uint64_t>(kChunk, 36 * all + 64), s.at_once = 160, s.from = kChunk;
    card_ = std::make_unique<Card>(d_, s, constant_);
    card_->record = [this](std::span<std::byte> to, const Card::Places& p) { write_record(to, p); };
    more_.assign(f_.gas.shapes.size(), 0);
    for (const GasSource& q : f_.gas.sources) more_[q.shape] = std::max(more_[q.shape], double(q.grow));
  }
  void write_record(std::span<std::byte> to, const Card::Places& p) const {
    const Gas& g = f_.gas;
    Scene s{};
    const auto state = [&](std::uint64_t at) { return p.state + at; };
    s.m0 = state(o_.m0), s.m1 = state(o_.m1), s.s0 = state(o_.s0), s.s1 = state(o_.s1), s.most = state(o_.most), s.flow = state(o_.flow), s.bricks = state(o_.bricks), s.list = state(o_.list);
    s.count = state(o_.count), s.air = state(o_.air), s.poses = state(o_.poses), s.pours = state(o_.pours);
    s.shapes = p.constant + f_.at.shapes, s.sources = p.constant + f_.at.sources, s.grids = p.constant + f_.at.grids, s.out = p.back;
    s.pool = pool_, s.flows = flows_, s.first = kFirst, s.ground = g.ground, s.shape_n = std::uint32_t(g.shapes.size()), s.source_n = std::uint32_t(g.sources.size()), s.solids = f_.solids, s.steps = steps_;
    const auto& down = given_.gravity;
    const double strong = std::hypot(double(down[0]), double(down[1]), double(down[2])), pull = strong * dt_ * dt_ / h_;
    for (std::size_t a = 0; strong > 0 && a < 3; ++a) s.up[a] = float(-down[a] / strong);
    s.cell = float(g.cell), s.lift = float(pull / g.warm), s.weight = float(pull * g.heavy), s.les = float(kLes), s.nu = float(g.viscosity * dt_ / (h_ * h_)), s.rate = float(rate_), s.to_cells = float(dt_ / h_), s.soft = float(1 / (3 * g.warm));
    std::memcpy(to.data(), &s, sizeof s);
  }

  // A file of what the card has packed: those bricks that hold something.
  Block packed(const std::vector<std::uint32_t>& words) const {
    const Gas& g = f_.gas;
    std::vector<ir::FieldPlace> places, empty;
    std::vector<std::uint32_t> which;
    const auto word = [&](std::size_t i, std::size_t k) { return std::bit_cast<float>(words[i * kPackedWords + k]); };
    float most = 0, fastest = 0;
    for (std::uint32_t i = 0; i < keys_.size(); ++i) {
      const float high = word(i, 0) + 255 * word(i, 1);
      if (!(high > kDrawn)) {
        empty.push_back({place_of(keys_[i]), level_of(keys_[i])});
        continue;
      }
      places.push_back({place_of(keys_[i]), level_of(keys_[i])}), which.push_back(i);
      most = std::max(most, high);
      for (std::size_t k = 0; k < 24; ++k) fastest = std::max(fastest, std::abs(word(i, 2 + k)));
    }
    ir::FieldFrame f = ir::field_frame(places, float(g.cell / g.unit), 1, fastest > 0, empty);
    ir::FieldHead& h = f.head;
    const double drawn = dt_ > 0 ? h_ / dt_ / g.unit : 0;
    h.factor[0] = float(g.dark * g.unit), h.most[0] = most, h.fastest = float(fastest * drawn);
    Block out;
    out.bytes.assign(h.bytes, 0);
    if (!f.table.empty()) std::memcpy(out.bytes.data() + h.table_at, f.table.data(), 4 * f.table.size());
    constexpr float inf = std::numeric_limits<float>::infinity();
    if (!places.empty()) out.low = {inf, inf, inf}, out.high = {-inf, -inf, -inf};
    for (std::size_t n = 0; n < f.order.size(); ++n) {
      const std::uint32_t i = which[f.order[n]];
      const ir::FieldPlace& p = places[f.order[n]];
      std::memcpy(out.bytes.data() + h.ranges_at + 8 * n, &words[std::size_t(i) * kPackedWords], 8);
      std::memcpy(out.bytes.data() + h.cells_at + 512 * n, &words[std::size_t(i) * kPackedWords + 26], 512);
      std::array<std::int16_t, 24> flow{};
      for (std::size_t k = 0; k < 24 && fastest > 0; ++k) {
        const float v = word(i, 2 + k);
        flow[k] = std::int16_t(std::lround(v / fastest * 32767)), out.fastest[k % 3] = std::max(out.fastest[k % 3], float(std::abs(v) * drawn));
      }
      if (h.flow_at) std::memcpy(out.bytes.data() + h.flow_at + 48 * n, flow.data(), 48);
      const float wide = 8 * h.cell * float(1u << p.level);
      for (std::size_t a = 0; a < 3; ++a) out.low[a] = std::min(out.low[a], float(p.at[a]) * wide), out.high[a] = std::max(out.high[a], float(p.at[a] + 1) * wide);
    }
    std::memcpy(out.bytes.data(), &h, sizeof h);
    return out;
  }

  const Fixed& f_;
  gpu::Device& d_;
  const Kernels k_;
  const double h_;  // metres: a cell of the finest flow
  std::shared_ptr<gpu::ResidentRange> constant_;
  std::unique_ptr<Card> card_;
  struct {
    std::uint64_t m0, m1, s0, s1, most, flow, bricks, list, count, air, poses, pours;
  } o_{};
  std::uint32_t flows_ = 0, pool_ = 0, most_steps_ = 0;  // slots with a flow come first, then those with stuff alone
  std::uint32_t work_ = 0;

  // The state: the bricks in the order of their keys, what the last carryings said of them, the step's length, the fastest.
  std::vector<Key> keys_;
  std::vector<std::uint32_t> slots_;
  std::vector<Most> most_;
  double dt_ = 0, fastest_ = 0;
  float rough_ = 0;
  // Which halves hold it.
  std::array<std::uint32_t, kTop + 1> flip_{}, n_{}, start_{};
  std::uint32_t half_ = 0;

  // Of the step under way.
  GasGiven given_;
  std::uint32_t steps_ = 0, each_ = 1, since_ = 0;
  double rate_ = 1;
  std::vector<Air> air_;
  std::vector<Pose> poses_;
  std::vector<Flow> pours_;
  std::vector<std::array<double, 6>> around_;
  std::vector<double> more_;  // metres that each shape is grown by as a source
  Measures measures_;
};

// ---- The plan -------------------------------------------------------------------------------------------------------

class GasPlan final : public Plan {
 public:
  GasPlan(Gas gas, std::function<GasGiven(std::uint32_t)> given) : f_(fixed_of(std::move(gas))), given_(std::move(given)) {
    settle = f_.gas.settle, steps = f_.gas.steps, a_second = keeps = std::uint32_t(std::lround(1 / f_.gas.step));  // a state is some 30 to 300 MB
  }
  ir::Hash start() const override {
    Bytes all;
    const auto add = [&](const void* p, std::size_t n) { all.insert(all.end(), static_cast<const std::uint8_t*>(p), static_cast<const std::uint8_t*>(p) + n); };
    const std::string_view text = kGasText;  // this solver's own, and its kernels as they were compiled for every backend
    add(text.data(), text.size());
    for (const auto& m : {shaders::gas_flow(), shaders::gas_stuff()}) {
      const ir::Hash spirv = ir::blake3(m->spirv), msl = ir::blake3({reinterpret_cast<const std::uint8_t*>(m->msl.data()), m->msl.size()});
      add(spirv.bytes.data(), 32), add(msl.bytes.data(), 32);
    }
    const Gas& g = f_.gas;
    for (const double v : {g.cell, g.warm, g.viscosity, g.dark, g.heavy, g.lasts, g.dries, g.cools, g.rough, double(g.bricks), double(g.ground), g.step, double(g.settle), g.unit, double(g.shapes.size()), double(g.sources.size()), double(f_.solids)}) add(&v, sizeof v);
    add(f_.constant.data(), f_.constant.size());
    return ir::blake3(all);
  }
  Bytes given(std::uint32_t n) const override { return bytes_of(given_(n)); }
  std::unique_ptr<Solver> solver(gpu::Device* card) const override {
    if (!card) throw std::runtime_error("smoke is worked out on a card, and there is none");
    return std::make_unique<GasSolver>(f_, *card);
  }

 private:
  const Fixed f_;
  const std::function<GasGiven(std::uint32_t)> given_;
};

}  // namespace

std::unique_ptr<Plan> gas_plan(Gas gas, std::function<GasGiven(std::uint32_t)> given) { return std::make_unique<GasPlan>(std::move(gas), std::move(given)); }

}  // namespace palladion::sim
