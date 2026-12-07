// palladiond's messages (schema/daemon.fbs and schema/measure.fbs; C1 FD14, contract
// Y8; owner K3): verification on receipt, and the protocol's identity.
#pragma once
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "palladion/daemon/ipc/frame.h"
#include "palladion/daemon/wire/daemon_generated.h"
#include "palladion/daemon/wire/measure_generated.h"

namespace palladion::daemon::ipc {

// SHA-256 of schema/daemon.fbs followed by schema/measure.fbs, as 64 lowercase hex
// digits: what Hello.protocol and Welcome.protocol carry. The Python client computes
// the same from the source tree, so a client whose schema differs from the binary's
// is refused by name rather than by a verification failure.
std::string_view protocol_id() noexcept;

// Verifies a MESSAGE frame's body: the file identifier, the buffer, and a body of a
// known type. Returns the message, or nullptr with `error` set.
const wire::Message* verify_message(std::span<const std::uint8_t> body, std::string& error);

// Verifies a buffer whose root is the table T, with no file identifier.
template <class T>
bool verify_root(std::span<const std::uint8_t> bytes) {
  if (bytes.empty()) return false;
  flatbuffers::Verifier::Options options;
  options.max_depth = 64;
  flatbuffers::Verifier verifier(bytes.data(), bytes.size(), options);
  return verifier.VerifyBuffer<T>(nullptr);
}

// The finished message in `fbb` as a whole MESSAGE frame.
std::vector<std::uint8_t> message_frame(const flatbuffers::FlatBufferBuilder& fbb);

}  // namespace palladion::daemon::ipc
