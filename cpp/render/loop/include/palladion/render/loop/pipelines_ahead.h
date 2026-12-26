// What a film will draw with, found before its frames ask. A frame asks for its pipelines when its turn comes
// (graph::Pipelines::first), so a film whose set is not made yet stops at each kind of picture that is new in it, one after
// another: a film of 58 s stood 33 s so on an L4, at eight places. Here threads beside it look at some of its frames, what
// each would draw with (Engine::unmade), and have all of that made at once (graph::Pipelines::later).
// It decides nothing: what it misses is asked for as ever, and what it asks for in vain is compiled for nothing.
#pragma once
#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <thread>
#include <vector>

#include "palladion/render/loop/engine.h"

namespace palladion::render::loop {

// The frames of a stretch of `count` worth a look, by their place in it, in the order to look at them: its first and last,
// then ones between them, twice as close each time, until no `closest` frames in a row are passed over.
std::vector<std::int64_t> places_to_look(std::int64_t count, std::int64_t closest);

class PipelinesAhead {
 public:
  // `like`: the film's job, but for its source, whose `positions` are the frames to look at, in order, and nothing else's.
  // The engine outlives this. Nothing starts where the set is complete. `all`: called on one of its threads once every
  // position has been looked at, and never where that doesn't happen.
  PipelinesAhead(const Engine& engine, EngineJob like, std::uint32_t positions, std::uint32_t threads, std::function<void()> all = {});
  ~PipelinesAhead();  // stops: waits for the frames being looked at

 private:
  void look();
  const Engine& engine_;
  const EngineJob job_;
  const std::uint32_t positions_;
  const std::function<void()> all_;
  std::atomic<std::uint32_t> next_{0}, looked_{0};
  std::atomic<bool> stop_{false};
  std::vector<std::thread> threads_;
};

}  // namespace palladion::render::loop
