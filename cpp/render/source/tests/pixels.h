// The same video's pixels from two programs. One writes every delivered frame into a pipe, the other compares them
// with its own. Untimed runs only. The argument is write:FD or compare:FD, an open descriptor video.py passes on.
#pragma once

#include <algorithm>
#include <array>
#include <cerrno>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

#include <unistd.h>

namespace palladion::render::source::rate {

class Pixels {
 public:
  explicit Pixels(const std::string& spec)
      : compare_(spec.starts_with("compare:")), fd_(std::atoi(spec.substr(spec.find(':') + 1).c_str())) {
    if ((!compare_ && !spec.starts_with("write:")) || fd_ < 3)
      throw std::invalid_argument("expected write:FD or compare:FD, not " + spec);
  }
  Pixels(const Pixels&) = delete;
  Pixels& operator=(const Pixels&) = delete;
  ~Pixels() { ::close(fd_); }

  // False: the other program ended early. Never throws, for the sinks' callbacks.
  bool frame(std::span<const std::uint8_t> bytes) noexcept {
    if (!compare_) return whole(const_cast<std::uint8_t*>(bytes.data()), bytes.size(), ::write);
    other_.resize(bytes.size());
    if (!whole(other_.data(), other_.size(), ::read)) return false;
    std::uint64_t here = 0;
    if (std::memcmp(other_.data(), bytes.data(), bytes.size()) != 0)
      for (std::size_t i = 0; i < bytes.size(); i += 4) {
        if (std::memcmp(&other_[i], &bytes[i], 4) == 0) continue;
        int most = 0;
        for (std::size_t c = 0; c < 4; ++c) most = std::max(most, std::abs(int(other_[i + c]) - int(bytes[i + c])));
        ++here, ++by_size_[std::size_t(most)];
        if (most >= kNamed && named_.size() < 64) {
          named_.push_back({seen_, i / 4, {}, {}});
          std::memcpy(named_.back().here.data(), &bytes[i], 4), std::memcpy(named_.back().other.data(), &other_[i], 4);
        }
        if (most > largest_) {
          largest_ = most, largest_frame_ = seen_, largest_pixel_ = i / 4;
          std::memcpy(largest_here_.data(), &bytes[i], 4), std::memcpy(largest_other_.data(), &other_[i], 4);
        }
      }
    if (here) ++frames_;
    if (here > worst_) worst_ = here, worst_frame_ = seen_;
    total_ += here, ++seen_;
    return true;
  }
  // Pixels whose largest channel difference is at least each of these.
  std::string json() const {
    if (!compare_) return {};
    std::string out = ",\"difference\":{\"compared\":" + std::to_string(seen_) + ",\"frames\":" + std::to_string(frames_) +
                      ",\"pixels\":" + std::to_string(total_) + ",\"worst_frame\":" + std::to_string(worst_frame_) +
                      ",\"worst_frame_pixels\":" + std::to_string(worst_);
    for (int least : {2, 5, kNamed, 17}) {
      std::uint64_t n = 0;
      for (int d = least; d < 256; ++d) n += by_size_[std::size_t(d)];
      out += ",\"pixels_by_" + std::to_string(least) + "_or_more\":" + std::to_string(n);
    }
    out += ",\"largest\":" + std::to_string(largest_);
    if (!largest_) return out + "}";
    const auto rgb = [](const std::array<std::uint8_t, 4>& c) {
      return "[" + std::to_string(c[0]) + "," + std::to_string(c[1]) + "," + std::to_string(c[2]) + "]";
    };
    // The first 64 pixels that differ by kNamed or more: frame, pixel, the colour this program drew and the other's.
    // Then the first pixel with the largest difference, in reading order, in the same way.
    out += ",\"named\":[";
    for (const auto& n : named_)
      out += (&n == named_.data() ? "[" : ",[") + std::to_string(n.frame) + "," + std::to_string(n.pixel) + "," + rgb(n.here) + "," +
             rgb(n.other) + "]";
    return out + "],\"largest_frame\":" + std::to_string(largest_frame_) + ",\"largest_pixel\":" + std::to_string(largest_pixel_) +
           ",\"largest_rgb\":" + rgb(largest_here_) + ",\"other_rgb\":" + rgb(largest_other_) + "}";
  }

 private:
  static constexpr int kNamed = 15;  // video.py's MOST_CODES and one
  struct Named {
    std::uint64_t frame, pixel;
    std::array<std::uint8_t, 4> here, other;
  };

  template <class Call>
  bool whole(std::uint8_t* at, std::size_t left, Call call) const noexcept {
    while (left) {
      const auto n = call(fd_, at, left);
      if (n < 0 && errno == EINTR) continue;
      if (n <= 0) return false;
      at += n, left -= std::size_t(n);
    }
    return true;
  }

  const bool compare_;
  const int fd_;
  std::vector<std::uint8_t> other_;
  std::array<std::uint64_t, 256> by_size_{};
  int largest_ = 0;
  std::uint64_t largest_frame_ = 0, largest_pixel_ = 0;
  std::vector<Named> named_;
  std::array<std::uint8_t, 4> largest_here_{}, largest_other_{};
  std::uint64_t seen_ = 0, frames_ = 0, total_ = 0, worst_ = 0, worst_frame_ = 0;
};

}  // namespace palladion::render::source::rate
