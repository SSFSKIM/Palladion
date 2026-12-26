// pipelines_ahead.h.
#include "palladion/render/loop/pipelines_ahead.h"

#include <algorithm>
#include <system_error>
#include <utility>

namespace palladion::render::loop {

std::vector<std::int64_t> places_to_look(std::int64_t count, std::int64_t closest) {
  std::vector<std::int64_t> out;
  if (count <= 0) return out;
  out.push_back(0);
  if (count > 1) out.push_back(count - 1);
  closest = std::max<std::int64_t>(closest, 1);
  std::int64_t step = closest;
  while (step < count) step *= 2;
  for (bool whole = true; step >= closest; step /= 2, whole = false)
    for (std::int64_t at = whole ? 0 : step; at < count - 1; at += whole ? step : 2 * step)
      if (at) out.push_back(at);
  return out;
}

PipelinesAhead::PipelinesAhead(const Engine& engine, EngineJob like, std::uint32_t positions, std::uint32_t threads,
                               std::function<void()> all)
    : engine_(engine), job_(std::move(like)), positions_(positions), all_(std::move(all)) {
  if (!job_.source || !job_.pipelines || job_.pipelines->complete()) return;
  try {
    while (threads_.size() < std::min(threads, positions)) threads_.emplace_back([this] { look(); });
  } catch (const std::system_error&) {  // those there are do it
  }
}

PipelinesAhead::~PipelinesAhead() {
  stop_ = true;
  for (std::thread& t : threads_) t.join();
}

void PipelinesAhead::look() {
  while (!stop_ && !job_.pipelines->complete()) {
    const std::uint32_t pos = next_++;
    if (pos >= positions_) return;
    job_.pipelines->later(engine_.unmade(job_, pos));
    if (++looked_ == positions_ && all_) all_();
  }
}

}  // namespace palladion::render::loop
