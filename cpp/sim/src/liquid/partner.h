// What a liquid lets another do with it whose bodies it moves (cpp/sim/src/together/afloat.cpp). It goes in steps of its own within the run's: in each it is
// told where they are, says how fast the liquid would have them, and goes on once it is told where they came to.
#pragma once
#include <array>
#include <cstdint>
#include <memory>
#include <span>
#include <vector>

#include "palladion/sim/liquid.h"

namespace palladion::sim {

/// A thing that a liquid moves, at a moment: by its middle, in the scene.
struct LiquidAfloat {
  std::array<double, 3> at{}, v{}, w{};
  std::array<double, 4> turn{1, 0, 0, 0};  // of its shape's own space, w x y z
  std::array<double, 3> middle{};          // in that space
  std::array<double, 9> whirl{};           // what a twist does to its spin, by rows; 0: nothing does
  double light = 0;                        // one by its mass; 0: nothing moves it
  double there = 1;                        // 0: it isn't
};
/// How fast one goes once the liquid has pushed it through a step.
struct LiquidPushed {
  std::array<double, 3> v{}, w{};
};

class LiquidPartner : public Solver {
 public:
  /// Where they are as the story begins.
  virtual void lie(const std::vector<LiquidAfloat>& now) = 0;
  /// The run's step begins.
  virtual void open(std::span<const std::uint8_t> given, const std::vector<LiquidAfloat>& now) = 0;
  /// Seconds of the step that comes; 0: the run's is done.
  virtual double next() = 0;
  /// `now`: with the speeds that they would have at its end if there were no liquid.
  virtual std::vector<LiquidPushed> press(const std::vector<LiquidAfloat>& now) = 0;
  virtual void flow(const std::vector<LiquidAfloat>& then) = 0;
};
std::unique_ptr<LiquidPartner> liquid_partner(const Plan& plan, gpu::Device& d);

}  // namespace palladion::sim
