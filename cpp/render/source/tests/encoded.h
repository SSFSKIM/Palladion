// One finished file from either renderer: encoded.py's rows. The encoder is each renderer's own hardware sink, at the
// same settings, and both write through the pinned ffmpeg. Three spans, so that neither is charged for what the other
// hides: opening the encoder, the stream (from the first frame asked for to the closed file), and closing the encoder.
// Today's sink opens and closes a session with every file; the loop's encoder outlives its files. A cold row opens the
// encoder inside the stream's span, and its open_ns is zero.
#pragma once

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <stdexcept>
#include <string>
#include <string_view>
#include <time.h>

namespace palladion::render::source::rate {

class Encoded {
  using Clock = std::chrono::steady_clock;
  static std::uint64_t since(Clock::time_point t) {
    return std::uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now() - t).count());
  }
  static std::uint64_t cpu() {
    timespec t{};
    if (clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &t) != 0) throw std::runtime_error("process clock unavailable");
    return std::uint64_t(t.tv_sec) * 1'000'000'000 + std::uint64_t(t.tv_nsec);
  }

 public:
  // Runs `body` and adds its time to `into`.
  template <class F>
  static auto span(std::uint64_t& into, F&& body) {
    struct Timed {
      std::uint64_t& into;
      Clock::time_point began = Clock::now();
      ~Timed() { into += since(began); }
    } timed{into};
    return body();
  }
  void start() { cpu_ = cpu(), began_ = Clock::now(); }
  // `after`: how much of the span came after the file was closed. It counts as closing the encoder.
  void stop(std::uint64_t after = 0) { elapsed_ = since(began_) - after, close += after, cpu_ = cpu() - cpu_; }

  struct Row {
    std::string_view mode, arm, row;
    std::string package, adapter;
    std::uint32_t count, width, height, drawn;
    std::uint64_t bitstream;
  };
  void write(const std::filesystem::path& path, const std::filesystem::path& file, const Row& r,
             std::string_view extra) const {
    if (std::filesystem::exists(std::filesystem::symlink_status(path)))
      throw std::runtime_error("result file already exists");
    std::ofstream f;
    f.exceptions(std::ios::failbit | std::ios::badbit);
    f.open(path);
    f << "{\"mode\":" << std::quoted(r.mode) << ",\"arm\":" << std::quoted(r.arm) << ",\"row\":" << std::quoted(r.row)
      << ",\"package\":" << std::quoted(r.package) << ",\"adapter\":" << std::quoted(r.adapter)
      << ",\"count\":" << r.count << ",\"width\":" << r.width << ",\"height\":" << r.height << ",\"drawn\":" << r.drawn
      << ",\"open_ns\":" << open << ",\"elapsed_ns\":" << elapsed_ << ",\"close_ns\":" << close
      << ",\"cpu_ns\":" << cpu_
      << ",\"began_ns\":" << std::chrono::nanoseconds(began_.time_since_epoch()).count()  // the clock of rate.Clocks
      << ",\"bitstream_bytes\":" << r.bitstream << ",\"file_bytes\":" << std::filesystem::file_size(file) << extra
      << "}\n";
    f.close();
  }

  std::uint64_t open = 0, close = 0;

 private:
  Clock::time_point began_{};
  std::uint64_t elapsed_ = 0, cpu_ = 0;
};

// The file beside a result, and the warm-up's, which is removed.
inline std::filesystem::path movie_of(std::filesystem::path result) { return result.replace_extension(".mp4"); }
inline std::filesystem::path warm_of(std::filesystem::path result) { return result.replace_extension(".warm.mp4"); }

}  // namespace palladion::render::source::rate
