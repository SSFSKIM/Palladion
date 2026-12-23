#include "palladion/daemon/ipc/frame.h"

#include <algorithm>
#include <utility>

namespace palladion::daemon::ipc {

namespace {
constexpr std::size_t kReserve = 256u << 20;  // of a body before it comes: a longer one grows as it does
}

std::array<std::uint8_t, kHeaderSize> encode_header(FrameType type, std::uint32_t length) {
  return {static_cast<std::uint8_t>(length), static_cast<std::uint8_t>(length >> 8),
          static_cast<std::uint8_t>(length >> 16), static_cast<std::uint8_t>(length >> 24),
          static_cast<std::uint8_t>(type), 0, 0, 0};
}

std::vector<std::uint8_t> encode_frame(FrameType type, std::span<const std::uint8_t> body) {
  const auto header = encode_header(type, static_cast<std::uint32_t>(body.size()));
  std::vector<std::uint8_t> out;
  out.reserve(kHeaderSize + body.size());
  out.insert(out.end(), header.begin(), header.end());
  out.insert(out.end(), body.begin(), body.end());
  return out;
}

void FrameReader::feed(std::span<const std::uint8_t> bytes) {
  if (filling_) {
    const auto mine = bytes.first(std::min(bytes.size(), length_ - partial_.body.size()));
    partial_.body.insert(partial_.body.end(), mine.begin(), mine.end());
    bytes = bytes.subspan(mine.size());
  }
  // Drop what has been consumed before growing, so a long connection's buffer stays
  // the size of the frames in flight.
  if (pos_ > 0 && (pos_ == buf_.size() || pos_ >= (1u << 20))) {
    buf_.erase(buf_.begin(), buf_.begin() + static_cast<std::ptrdiff_t>(pos_));
    pos_ = 0;
  }
  buf_.insert(buf_.end(), bytes.begin(), bytes.end());
}

FrameReader::Status FrameReader::next(Frame& out, std::string& error, const HeaderCheck& check) {
  if (broken_) {
    error = "the stream already broke the framing";
    return Status::Malformed;
  }
  if (filling_) {
    if (partial_.body.size() < length_) return Status::NeedMore;
    filling_ = false;
    out = std::exchange(partial_, {});
    return Status::Frame;
  }
  if (buffered() < kHeaderSize) return Status::NeedMore;
  const std::uint8_t* h = buf_.data() + pos_;
  const std::uint32_t length = static_cast<std::uint32_t>(h[0]) | static_cast<std::uint32_t>(h[1]) << 8 |
                               static_cast<std::uint32_t>(h[2]) << 16 | static_cast<std::uint32_t>(h[3]) << 24;
  const std::uint8_t type = h[4];
  if (type != static_cast<std::uint8_t>(FrameType::Message) && type != static_cast<std::uint8_t>(FrameType::Resource)) {
    broken_ = true;
    error = "frame type " + std::to_string(type) + " is neither MESSAGE (1) nor RESOURCE (2)";
    return Status::Malformed;
  }
  if (h[5] != 0 || h[6] != 0 || h[7] != 0) {
    broken_ = true;
    error = "a frame header's reserved bytes are not zero";
    return Status::Malformed;
  }
  if (type == static_cast<std::uint8_t>(FrameType::Message) && length > kMaxMessageBytes) {
    broken_ = true;
    error = "a message frame of " + std::to_string(length) + " bytes is over the limit of " +
            std::to_string(kMaxMessageBytes);
    return Status::Malformed;
  }
  if (check) {
    if (std::string why = check(static_cast<FrameType>(type), length); !why.empty()) {
      broken_ = true;
      error = std::move(why);
      return Status::Malformed;
    }
  }
  const std::uint8_t* body = h + kHeaderSize;
  if (const std::size_t here = buffered() - kHeaderSize; here < length) {
    partial_.type = static_cast<FrameType>(type);
    partial_.body.reserve(std::min<std::size_t>(length, kReserve));
    partial_.body.assign(body, body + here);
    length_ = length;
    buf_.clear();
    pos_ = 0;
    filling_ = true;
    return Status::NeedMore;
  }
  out.type = static_cast<FrameType>(type);
  out.body.assign(body, body + length);
  pos_ += kHeaderSize + length;
  return Status::Frame;
}

}  // namespace palladion::daemon::ipc
