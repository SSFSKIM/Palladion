#include "palladion/daemon/ipc/wire.h"

#include "palladion/daemon/ipc/protocol_id.h"  // generated: kProtocolId

namespace palladion::daemon::ipc {

std::string_view protocol_id() noexcept { return kProtocolId; }

const wire::Message* verify_message(std::span<const std::uint8_t> body, std::string& error) {
  if (body.size() < 8 || !flatbuffers::BufferHasIdentifier(body.data(), wire::MessageIdentifier())) {
    error = "a message without the file identifier PLDD";
    return nullptr;
  }
  flatbuffers::Verifier::Options options;
  options.max_depth = 64;
  flatbuffers::Verifier verifier(body.data(), body.size(), options);
  if (!wire::VerifyMessageBuffer(verifier)) {
    error = "a message that fails FlatBuffers verification";
    return nullptr;
  }
  const wire::Message* m = wire::GetMessage(body.data());
  const auto type = m->body_type();
  if (type == wire::Body::NONE || type > wire::Body::MAX || m->body() == nullptr) {
    error = "a message with no body or a body of unknown type " + std::to_string(static_cast<int>(type));
    return nullptr;
  }
  return m;
}

std::vector<std::uint8_t> message_frame(const flatbuffers::FlatBufferBuilder& fbb) {
  return encode_frame(FrameType::Message, std::span<const std::uint8_t>(fbb.GetBufferPointer(), fbb.GetSize()));
}

}  // namespace palladion::daemon::ipc
