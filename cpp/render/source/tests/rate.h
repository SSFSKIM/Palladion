// Common end of both raw sinks. Copy to pre-touched memory during
// delivery; digest the complete ordered stream only after the interval.
#pragma once

#include <chrono>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>
#include <time.h>

#include "palladion/ir/hash.h"

namespace palladion::render::source::rate {

class Capture {
  using Clock = std::chrono::steady_clock;
  static std::uint64_t cpu() {
    timespec t{};
    if (clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &t) != 0) throw std::runtime_error("process clock unavailable");
    return std::uint64_t(t.tv_sec) * 1'000'000'000 + t.tv_nsec;
  }
  std::uint64_t elapsed() const {
    return std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now() - start_).count();
  }

 public:
  Capture(std::uint32_t count, std::uint32_t width, std::uint32_t height, bool measure)
      : width_(width), height_(height), measure_(measure), times_(count) {
    if (!count || !width || !height || std::uint64_t(width) * height > bytes_.max_size() / 4 / count)
      throw std::invalid_argument("bad capture size");
    stride_ = std::size_t(width) * height * 4;
    bytes_.resize(stride_ * count);
  }

  void start() {
    if (!measure_) return;
    cpu_ = cpu();
    start_ = Clock::now();
  }
  bool deliver(std::uint64_t pos, std::span<const std::uint8_t> bytes) noexcept {
    if (pos != next_ || pos >= times_.size() || bytes.size() != stride_) return false;
    std::memcpy(bytes_.data() + pos * stride_, bytes.data(), stride_);
    if (measure_) times_[pos] = elapsed();
    ++next_;
    return true;
  }
  // Clocks only. noexcept: the loop calls this before its engine has settled, when unwinding would be unsafe.
  void stop() noexcept {
    if (!measure_) return;
    wall_ = elapsed();
    cpu_ = cpu() - cpu_;
  }
  void check() const {
    if (next_ != times_.size()) throw std::runtime_error("incomplete raw stream");
  }
  void write(const std::filesystem::path& path, std::string_view mode, std::string_view arm,
             std::string_view package, const std::string& adapter, std::uint32_t slots,
             std::uint32_t workers, std::uint64_t gpuNs, std::uint32_t retries, std::string_view facts = {}) const {
    if (next_ != times_.size() || measure_ != (mode != "verify") || (mode == "profile") != (gpuNs != 0))
      throw std::runtime_error("incomplete measurement");
    if (std::filesystem::exists(std::filesystem::symlink_status(path)))
      throw std::runtime_error("result file already exists");
    std::ofstream f;
    f.exceptions(std::ios::failbit | std::ios::badbit);
    f.open(path);
    f << "{\"mode\":" << std::quoted(mode) << ",\"arm\":" << std::quoted(arm)
      << ",\"package\":" << std::quoted(package) << ",\"adapter\":" << std::quoted(adapter)
      << ",\"slots\":" << slots << ",\"workers\":" << workers << ",\"width\":" << width_
      << ",\"height\":" << height_ << ",\"count\":" << next_ << ",\"hash\":\"" << ir::blake3(bytes_).hex()
      << "\",\"elapsed_ns\":" << wall_ << ",\"cpu_ns\":" << cpu_ << ",\"gpu_ns\":" << gpuNs
      << ",\"retries\":" << retries << facts << ",\"delivered_ns\":[";
    for (std::size_t i = 0; i < next_; ++i) f << (i ? "," : "") << times_[i];
    f << "]}\n";
    f.close();
  }

 private:
  std::uint32_t width_, height_;
  bool measure_;
  std::size_t stride_ = 0, next_ = 0;
  std::vector<std::uint64_t> times_;
  std::vector<std::uint8_t> bytes_;
  Clock::time_point start_{};
  std::uint64_t wall_ = 0, cpu_ = 0;
};

}  // namespace palladion::render::source::rate
