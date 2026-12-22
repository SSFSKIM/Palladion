// Optional measurements, never inputs to a plan, a frame key or a producer.
// The loop attributes each invocation to the attempt that did the work, not
// to a reusable description or to everyone who later reads its results.
#pragma once
#include <cstdint>

namespace palladion::render::regions {

struct ProducerCounts {
  // Count actual preparation inside a once-cell, never a wait or a hit.
  // Durations are elapsed steady-clock ns, nested in the loop's CPU stages.
  std::uint64_t strip_builds = 0, fresh_builders = 0, path_parses = 0;
  std::uint64_t flat_segments = 0, strip_commands = 0, overlay_prepare_ns = 0;
  // Recorded surface evaluations, not dispatches (one evaluation may be cut).
  std::uint64_t tape_evaluations = 0, kernel_evaluations = 0, expr_prepare_ns = 0;
  std::uint64_t view_prepares = 0, view_prepare_ns = 0;
  // Bytes written, not allocation sizes or estimates of physical bandwidth.
  std::uint64_t mesh_upload_bytes = 0, view_stream_bytes = 0, overlay_stream_bytes = 0;
  std::uint64_t expr_stream_bytes = 0, composite_stream_bytes = 0;

  // Recorded draw commands and their input triangles, including cards.
  // Not submission counts or visible geometry: discarded attempts count too.
  std::uint64_t view_draws = 0, view_triangles = 0;
  // Raster area per recorded view, once across opaque and build, and the area its first resolve
  // visits, in whole groups, without the one group a chunk with nothing needed still dispatches.
  // Attachment clears stay full size even on a restricted view.
  std::uint64_t view_raster_pixels = 0, view_resolve_pixels = 0, restricted_views = 0;

  ProducerCounts& operator+=(const ProducerCounts& x) noexcept {
    strip_builds += x.strip_builds;
    fresh_builders += x.fresh_builders;
    path_parses += x.path_parses;
    flat_segments += x.flat_segments;
    strip_commands += x.strip_commands;
    overlay_prepare_ns += x.overlay_prepare_ns;
    tape_evaluations += x.tape_evaluations;
    kernel_evaluations += x.kernel_evaluations;
    expr_prepare_ns += x.expr_prepare_ns;
    view_prepares += x.view_prepares;
    view_prepare_ns += x.view_prepare_ns;
    mesh_upload_bytes += x.mesh_upload_bytes;
    view_stream_bytes += x.view_stream_bytes;
    overlay_stream_bytes += x.overlay_stream_bytes;
    expr_stream_bytes += x.expr_stream_bytes;
    composite_stream_bytes += x.composite_stream_bytes;
    view_draws += x.view_draws;
    view_triangles += x.view_triangles;
    view_raster_pixels += x.view_raster_pixels;
    view_resolve_pixels += x.view_resolve_pixels;
    restricted_views += x.restricted_views;
    return *this;
  }
};

// Stack scope on the executing thread. Give parallel tasks separate blocks
// and merge after they return, even when their attempt was discarded. A null
// block temporarily disables counting. Only sample clocks when enabled.
class CounterScope final {
 public:
  explicit CounterScope(ProducerCounts* counts) noexcept : previous_(active_) { active_ = counts; }
  ~CounterScope() { active_ = previous_; }
  CounterScope(const CounterScope&) = delete;
  CounterScope& operator=(const CounterScope&) = delete;
  static ProducerCounts* current() noexcept { return active_; }

 private:
  inline static thread_local ProducerCounts* active_ = nullptr;
  ProducerCounts* previous_;
};

}  // namespace palladion::render::regions
