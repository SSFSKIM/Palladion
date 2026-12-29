// A simulation as the job sees it (docs/doperpowers/specs/2026-12-25-bakes.md, 2026-12-25-simulation-design.md "The job").
//
// The job owns names, the list, blobs, going on after a stop and taking turns; a solver owns its state. Nothing here knows
// what a solver moves: a cloth's points, a fluid's bricks and rows of stones come through the same door.
//
// Steps count from 1. Step n takes the state from moment n - 1 to moment n; moment 0 is the start. `settle` moments come
// before the first sample, so sample k is what there is at moment settle + k.
#pragma once
#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <span>
#include <string>
#include <vector>

#include "palladion/gpu/gpu.h"
#include "palladion/ir/hash.h"

namespace palladion::sim {

using Bytes = std::vector<std::uint8_t>;

/// What is drawn of one thing at a moment: a file in one of the common forms.
struct Block {
  bool same = false;  // it is the last one that this run gave, whole; the rest is then empty
  Bytes bytes;
  std::array<float, 3> low{}, high{}, fastest{};  // the box round it, and the most that anything in it moves along each axis, a second
};

/// Whether a step was sound, for whoever looks at a run.
struct Measures {
  double seconds = 0;  // the step took
  double fastest = 0;  // metres a second
  double shortest = 0;  // the shortest that the solver's own steps were, seconds
  std::uint32_t again = 0;  // how often it was begun anew because something strayed or a list ran over
  std::uint32_t touching = 0;  // pairs in contact, or near it
};

/// Asked between submissions: whether to leave off.
using Stop = std::function<bool()>;

class Solver {
 public:
  virtual ~Solver() = default;
  /// The state it starts from.
  virtual void begin() = 0;
  /// One step, given what `Plan::given` says for it. False: `stop` was true meanwhile, and the state is that before the step.
  /// Throws std::runtime_error where the state is no longer one, as numbers that aren't finite.
  virtual bool step(std::span<const std::uint8_t> given, const Stop& stop) = 0;
  /// What is drawn now, for each of the things that the run gives. Called once a moment that has a sample, as what rests is
  /// measured against the last.
  virtual std::vector<Block> samples() = 0;
  /// All that the next step hangs on, to the bit.
  virtual Bytes keep() = 0;
  /// Throws std::runtime_error where they are no state of this solver.
  virtual void restore(std::span<const std::uint8_t> kept) = 0;
  virtual Measures measures() const = 0;
};

/// A run before anything of it is worked out: what the build needs to name its steps, without a card.
class Plan {
 public:
  virtual ~Plan() = default;
  /// Of the solver's own text and its kernels', the numbers that hold for the whole run and the state it starts from.
  virtual ir::Hash start() const = 0;
  /// What step n reads: the solver takes these bytes, and the step's name is made of them, so nothing it takes is left out.
  virtual Bytes given(std::uint32_t n) const = 0;
  virtual std::unique_ptr<Solver> solver(gpu::Device* card) const = 0;
  std::uint32_t settle = 0;  // moments before the first sample
  std::uint32_t steps = 0;   // samples after it
  std::uint32_t a_second = 24;  // about how many steps go into a second of the scene
  bool rests = true;            // what has given the same for a second and is given the same does so for good; not so where drops gather at a tap
  std::uint32_t keeps = 0;      // after how many steps a state is kept, from which an edit goes on; 0: half a second's
  std::uint32_t moments() const { return settle + steps; }  // the last one
};

}  // namespace palladion::sim
