// Common end of both raw sinks. Copy to pre-touched memory during
// delivery; digest the complete ordered stream only after the interval.
// A whole video does not fit in memory: with `ring`, keep only that many
// frames. A verify run then digests every frame as it arrives. A timed one
// samples a few KiB of each, and digests what is left once the clock stops.
// With PLD_CONSUME=in-place in the environment, a timed run copies only the
// frames it will keep and reads the samples of the others where they lie.
// With PLD_HASHES every frame of a run that is timed for something else than its rate, such as its nodes, is digested as
// it arrives, and the result lists them.
// The copy is both renderers' and neither one's work: a timed run reports its
// thread's CPU time on its own.
#pragma once

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>
#include <time.h>
#ifdef __linux__
#include <unistd.h>
#endif

#include "palladion/ir/hash.h"

namespace palladion::render::source::rate {

class Capture {
  using Clock = std::chrono::steady_clock;
  static std::uint64_t thread_cpu() noexcept {
    timespec t{};
    clock_gettime(CLOCK_THREAD_CPUTIME_ID, &t);
    return std::uint64_t(t.tv_sec) * 1'000'000'000 + std::uint64_t(t.tv_nsec);
  }
  static std::uint64_t cpu() {
    timespec t{};
    if (clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &t) != 0) throw std::runtime_error("process clock unavailable");
    return std::uint64_t(t.tv_sec) * 1'000'000'000 + t.tv_nsec;
  }
  std::uint64_t elapsed() const {
    return std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now() - start_).count();
  }

 public:
  Capture(std::uint32_t count, std::uint32_t width, std::uint32_t height, bool measure, std::uint32_t ring = 0)
      : width_(width), height_(height), measure_(measure), ring_(ring && ring < count),
        kept_(ring_ ? ring : count), times_(count) {
    const char* consume = std::getenv("PLD_CONSUME");
    in_place_ = consume && std::string_view(consume) == "in-place" && ring_ && measure_;
    if (!count || !width || !height || std::uint64_t(width) * height > bytes_.max_size() / 4 / kept_)
      throw std::invalid_argument("bad capture size");
    stride_ = std::size_t(width) * height * 4;
    bytes_.resize(stride_ * kept_);
    each_ = !measure_ || std::getenv("PLD_HASHES");
    if (ring_ && each_) frames_.reserve(count * sizeof(ir::Hash::bytes));
  }

  void start() {
    if (!measure_) return;
    cpu_ = cpu();
    start_ = Clock::now();
  }
  bool deliver(std::uint64_t pos, std::span<const std::uint8_t> bytes) noexcept {
    if (pos != next_ || pos >= times_.size() || bytes.size() != stride_) return false;
    const auto began = measure_ ? thread_cpu() : 0;
    const std::uint8_t* frame = bytes.data();
    if (!in_place_ || pos + kept_ >= times_.size()) {
      auto* mine = bytes_.data() + pos % kept_ * stride_;
      std::memcpy(mine, frame, stride_);
      frame = mine;
      ++copied_;
    }
    if (ring_) {
      sample(frame, pos);
      if (each_) {
        const auto hash = ir::blake3({frame, stride_});
        frames_.insert(frames_.end(), hash.bytes.begin(), hash.bytes.end());
      }
    }
    if (measure_) {
#ifdef __linux__
      if (!pos) copier_ = ::gettid();
#endif
      const auto now = thread_cpu();
      copy_ += now - began;
      copier_cpu_ = now;
      times_[pos] = elapsed();
    }
    ++next_;
    return true;
  }
  // A frame that stays on the device.
  void tick(std::uint64_t pos) noexcept {
    if (pos != next_ || pos >= times_.size()) return;
    if (measure_) times_[pos] = elapsed();
    ++next_;
  }
  std::uint64_t copy_cpu() const noexcept { return copy_; }  // so far; on the delivering thread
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
             std::uint32_t workers, std::uint64_t gpuNs, std::uint32_t retries, std::string_view extra = {}) const {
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
      << ",\"height\":" << height_ << ",\"count\":" << next_ << ",\"hash\":\"" << digest()
      << "\",\"elapsed_ns\":" << wall_ << ",\"cpu_ns\":" << cpu_ << ",\"copy_cpu_ns\":" << copy_
      << ",\"copy_thread\":" << copier_ << ",\"copy_thread_cpu_ns\":" << copier_cpu_ << ",\"copied_frames\":" << copied_
      << ",\"began_ns\":" << std::chrono::nanoseconds(start_.time_since_epoch()).count()  // the clock of perf -k mono
      << ",\"gpu_ns\":" << gpuNs
      << ",\"retries\":" << retries;
    if (ring_) f << ",\"kept\":" << kept_ << ",\"tail\":\"" << tail() << "\",\"sampled\":\"" << sampled_ << '"';
    if (measure_ && each_ && ring_) {
      f << ",\"hashes\":[";
      for (std::size_t i = 0; i < next_; ++i) {
        ir::Hash hash;
        std::copy_n(frames_.begin() + std::ptrdiff_t(i * hash.bytes.size()), hash.bytes.size(), hash.bytes.begin());
        f << (i ? ",\"" : "\"") << hash.hex() << '"';
      }
      f << ']';
    }
    f << extra << ",\"delivered_ns\":[";
    for (std::size_t i = 0; i < next_; ++i) f << (i ? "," : "") << times_[i];
    f << "]}\n";
    f.close();
    // PLD_PICTURES: the frames too, RGBA one after another, beside the result. Only of a job short enough to be kept whole.
    if (std::getenv("PLD_PICTURES") && !ring_) {
      f.open(path.string() + ".rgba", std::ios::binary);
      f.write(reinterpret_cast<const char*>(bytes_.data()), std::streamsize(stride_ * next_));
      f.close();
    }
  }

 private:
  // 512 words spread over the frame, starting elsewhere in each one.
  void sample(const std::uint8_t* frame, std::uint64_t pos) noexcept {
    constexpr std::size_t kWords = 512;
    const std::size_t words = stride_ / 8, step = std::max<std::size_t>(1, words / kWords);
    for (std::size_t i = pos * 7 % step; i < words; i += step) {
      std::uint64_t word;
      std::memcpy(&word, frame + i * 8, 8);
      sampled_ = (sampled_ ^ word) * 0x100000001b3ull;
      sampled_ ^= sampled_ >> 29;
    }
  }
  // The whole stream's digest, or nothing for a timed run that kept a tail.
  std::string digest() const {
    if (!ring_) return ir::blake3(bytes_).hex();
    return measure_ ? std::string() : ir::blake3(frames_).hex();
  }
  std::string tail() const {
    std::vector<std::uint8_t> hashes;
    for (std::size_t pos = next_ - kept_; pos < next_; ++pos) {
      const auto hash = ir::blake3({bytes_.data() + pos % kept_ * stride_, stride_});
      hashes.insert(hashes.end(), hash.bytes.begin(), hash.bytes.end());
    }
    return ir::blake3(hashes).hex();
  }

  std::uint32_t width_, height_;
  bool measure_, ring_, in_place_ = false, each_ = false;
  std::uint32_t kept_;
  std::uint64_t sampled_ = 0xcbf29ce484222325ull;
  std::vector<std::uint8_t> frames_;  // each frame's digest, in order (ring, verify)
  std::size_t stride_ = 0, next_ = 0;
  std::vector<std::uint64_t> times_;
  std::vector<std::uint8_t> bytes_;
  Clock::time_point start_{};
  std::uint64_t wall_ = 0, cpu_ = 0, copy_ = 0;
  std::uint64_t copier_cpu_ = 0;  // all of that thread's own, at its last delivery: a job's thread may end before stop()
  std::uint32_t copied_ = 0;
  int copier_ = 0;  // Linux: the delivering thread, as resources.h lists it
};

}  // namespace palladion::render::source::rate
