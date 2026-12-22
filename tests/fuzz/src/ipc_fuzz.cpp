// Raw bytes as one connection to palladiond: framing, in pieces the first byte sizes, and the
// verification of every message.
#include <algorithm>
#include <string>

#include "palladion/daemon/ipc/wire.h"

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
  using namespace palladion::daemon;
  if (size < 1) return 0;
  const std::size_t piece = 1 + data[0];
  ipc::FrameReader reader;
  for (std::size_t at = 1; at < size; at += piece) {
    reader.feed({data + at, std::min(piece, size - at)});
    ipc::Frame frame;
    std::string error;
    ipc::FrameReader::Status s;
    while ((s = reader.next(frame, error)) == ipc::FrameReader::Status::Frame)
      if (frame.type == ipc::FrameType::Message) (void)ipc::verify_message(frame.body, error);
    if (s == ipc::FrameReader::Status::Malformed) break;
  }
  return 0;
}
