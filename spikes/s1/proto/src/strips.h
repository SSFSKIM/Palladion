// S1 prototype: CPU sparse-strip stage. Turns one frame of a PDL display list into the
// strip buffer (format.h) that the GPU resolve consumes.
#pragma once
#include <atomic>
#include <condition_variable>
#include <mutex>
#include <thread>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "../../common/pdl.h"
#include "format.h"

namespace s1 {

enum class Mode { Mask, Hybrid, Analytic };
struct Config {
  Mode mode = Mode::Mask;
  int samples = 64;      // 64 or 256 (Mask / Hybrid)
  float tolerance = 0.1f;   // flattening tolerance, device pixels (C2: rendered flattening error <= 0.1 px)
  int threads = 0;       // 0 = hardware concurrency
  int wide_w = 8;        // GPU wide-tile width in pixels (W x 4 tile per 32-thread slice, 64/W tiles per workgroup): 8, 16, 32, 64
};
const char* mode_name(Mode m);

struct Target {
  int parent = -1, depth = 0;
  int x0 = 0, y0 = 0, x1 = 0, y1 = 0;  // device px rect, aligned to wide tiles, inside the frame
  int tiles_x = 0, tiles_y = 0;
  uint32_t tile_base = 0;              // u32 index of the tile table inside cmds
  uint32_t out_offset = 0;             // u32 index inside the output pool of its depth (root: 0)
  uint32_t filter = 0;
  float sigma_px = 0, dx_px = 0, dy_px = 0;
  float shadow[4] = {0, 0, 0, 0};      // premultiplied
  bool has_content = false;
  // wide-tile lists (u32 indices ty*tiles_x+tx, stored in cmds): tiles where some 4x4 tile has edges
  // of two or more items ("complex": need per-sample fragments) and all the others ("simple")
  uint32_t simple_base = 0, n_simple = 0, complex_base = 0, n_complex = 0;
};

// One frame's strip buffer plus the dispatch schedule.
struct FrameBuffers {
  int width = 0, height = 0;
  int mw32 = 2;                        // u32 words per pixel mask (N/32); 0 in analytic mode
  int wide_w = 64;                     // wide-tile width (pixels); tiles are wide_w x 4
  Mode mode = Mode::Mask;
  int samples = 64;
  uint32_t msaa_bits = 0;
  float background[4] = {0, 0, 0, 1};  // premultiplied
  std::vector<uint32_t> cmds;          // tile tables (3 words per tile: start, count, data_base) + commands
  std::vector<uint32_t> data;          // masks / alpha
  std::vector<GpuPaint> paints;
  std::vector<uint32_t> ramps;         // 256 rgba8 premultiplied entries per gradient
  std::vector<Target> targets;         // [0] = root
  std::vector<int> order;              // resolve order (children before parents), root last
  uint32_t pool_words[3] = {0, 0, 0};  // output pool size per depth (u32 words); [0] = root output
  // statistics
  uint64_t n_segments = 0, n_cmds = 0, n_mask_px = 0, n_alpha_px = 0, n_fill_px = 0, n_complex_tiles = 0, n_tiles = 0, n_gap_violations = 0;
  double t_flatten_ms = 0, t_rows_ms = 0, t_assemble_ms = 0, t_total_ms = 0;
};

class ThreadPool {
 public:
  explicit ThreadPool(int n);
  ~ThreadPool();
  int size() const { return int(workers_.size()) + 1; }
  // Runs f(i) for i in [0, n) with dynamic scheduling; the calling thread participates.
  void parallel_for(int n, const std::function<void(int, int)>& f);  // f(index, thread_id)
 private:
  void loop(int id);
  std::vector<std::thread*> workers_;
  std::mutex m_;
  std::condition_variable cv_, done_cv_;
  const std::function<void(int, int)>* job_ = nullptr;
  int n_ = 0, gen_ = 0, active_ = 0;
  std::atomic<int> next_{0};
  bool stop_ = false;
};

class StripBuilder {
 public:
  StripBuilder(const pdl::DisplayList& dl, Config cfg);
  ~StripBuilder();
  // Build the strip buffer for `frame` at render scale `scale` (pixels per unit).
  void build(int frame, float scale, FrameBuffers& out);
  const Config& config() const { return cfg_; }
  ThreadPool& pool() { return *pool_; }
 private:
  struct Impl;
  Impl* impl_;
  Config cfg_;
  ThreadPool* pool_;
};

}  // namespace s1
