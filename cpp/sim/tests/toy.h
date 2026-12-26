// A second solver behind the same door, so that the job is held to know nothing of cloth: balls on springs, on the
// processor, whose samples are bytes of its own.
#pragma once
#include <cmath>
#include <cstring>
#include <stdexcept>

#include "palladion/sim/solver.h"

namespace palladion::sim::toy {

struct State {
  double at[2] = {1, 0}, speed[2] = {0, 2}, last[2] = {1e30, 1e30};
};

class Springs final : public Solver {
 public:
  void begin() override { s_ = {}; }
  bool step(std::span<const std::uint8_t> given, const Stop& stop) override {
    double pull;
    std::memcpy(&pull, given.data(), sizeof pull);
    const State before = s_;
    for (int k = 0; k < 64; ++k) {
      if (stop && k % 16 == 0 && stop()) {
        s_ = before;
        return false;
      }
      for (int i = 0; i < 2; ++i) s_.speed[i] += ((i ? pull : 0) - 40 * s_.at[i] - 6 * s_.speed[i]) / 1536, s_.at[i] += s_.speed[i] / 1536;
    }
    ++steps;
    return true;
  }
  std::vector<Block> samples() override {
    Block b;
    if (std::hypot(s_.at[0] - s_.last[0], s_.at[1] - s_.last[1]) < 2e-5) {
      b.same = true;
    } else {
      b.bytes.resize(16);
      std::memcpy(b.bytes.data(), s_.at, 16), std::memcpy(s_.last, s_.at, 16);
    }
    return {b};
  }
  Bytes keep() override {
    Bytes out(sizeof s_);
    std::memcpy(out.data(), &s_, sizeof s_);
    return out;
  }
  void restore(std::span<const std::uint8_t> kept) override {
    if (kept.size() != sizeof s_) throw std::runtime_error("no state of the toy's");
    std::memcpy(&s_, kept.data(), sizeof s_);
  }
  Measures measures() const override { return {}; }
  static inline int steps = 0;  // of all of them

 private:
  State s_;
};

struct SpringsPlan final : Plan {
  std::vector<double> pull;  // of each step
  explicit SpringsPlan(std::uint32_t settling, std::vector<double> p) : pull(std::move(p)) { settle = settling, steps = std::uint32_t(pull.size()) - settling, a_second = 24; }
  ir::Hash start() const override { return ir::blake3(std::vector<std::uint8_t>{'t', 'o', 'y', std::uint8_t(settle)}); }
  Bytes given(std::uint32_t n) const override {
    Bytes out(sizeof(double));
    std::memcpy(out.data(), &pull[n - 1], sizeof(double));
    return out;
  }
  std::unique_ptr<Solver> solver(gpu::Device*) const override { return std::make_unique<Springs>(); }
};

}  // namespace palladion::sim::toy
