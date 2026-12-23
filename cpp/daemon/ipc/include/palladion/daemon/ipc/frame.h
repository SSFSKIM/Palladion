// The framing of palladiond's protocol (C1 FD14, contract Y8; owner K3).
//
// A connection is a Unix-domain stream socket carrying frames. A frame is an 8-byte
// header and a body:
//
//   offset 0  uint32, little-endian  body length in bytes
//   offset 4  uint8                  type: 1 MESSAGE, 2 RESOURCE
//   offset 5  3 bytes                zero
//
// A MESSAGE body is one FlatBuffers `palladion.daemon.wire.Message` (schema/daemon.fbs,
// file identifier "PLDD") of at most kMaxMessageBytes; the receiver verifies it before
// reading a field. A RESOURCE body is raw bytes: a message announces how many follow it
// and the length of each (Submit.resources, Result.resources), and they follow it
// directly, in order, with nothing between them. Anything else (another type, non-zero
// reserved bytes, an oversized message, a resource nobody announced, a length that
// differs from the announced one) is malformed: the daemon answers with a
// ProtocolError message and closes that connection, and serves everyone else.
#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <span>
#include <string>
#include <vector>

namespace palladion::daemon::ipc {

inline constexpr std::size_t kHeaderSize = 8;
inline constexpr std::uint32_t kMaxMessageBytes = 64u << 20;
inline constexpr std::uint64_t kMaxResourceBytes = 0xFFFFFFFFu;  // a frame's length field

enum class FrameType : std::uint8_t { Message = 1, Resource = 2 };

std::array<std::uint8_t, kHeaderSize> encode_header(FrameType type, std::uint32_t length);

// A whole frame (header and body) ready to write.
std::vector<std::uint8_t> encode_frame(FrameType type, std::span<const std::uint8_t> body);

struct Frame {
  FrameType type = FrameType::Message;
  std::vector<std::uint8_t> body;
};

// Splits a byte stream into frames. Feed it what the socket gave; take frames out
// with next(). A malformed header is reported once, and the stream is then unusable.
class FrameReader {
 public:
  enum class Status { NeedMore, Frame, Malformed };
  // Judges a well-formed header before any of its body is taken, once: returns an empty
  // string to accept it, or why it is refused (the stream is then malformed).
  using HeaderCheck = std::function<std::string(FrameType type, std::uint32_t length)>;

  void feed(std::span<const std::uint8_t> bytes);
  Status next(Frame& out, std::string& error, const HeaderCheck& check = {});
  // Bytes received but not yet returned as a frame.
  std::size_t buffered() const noexcept { return buf_.size() - pos_ + (filling_ ? kHeaderSize + partial_.body.size() : 0); }

 private:
  std::vector<std::uint8_t> buf_;
  std::size_t pos_ = 0;
  // A frame whose header was accepted and whose body is still coming: what feed() is given goes straight into it, at its
  // announced length, so that a resource of hundreds of megabytes is written once. `buf_` is empty meanwhile.
  bool filling_ = false;
  Frame partial_;
  std::size_t length_ = 0;
  bool broken_ = false;
};

}  // namespace palladion::daemon::ipc
