// Resident contents a test makes up: each is a number and a size, its bytes a function of the two.
#pragma once
#include <atomic>
#include <cstdint>
#include <cstring>
#include <functional>
#include <memory>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "palladion/ir/hash.h"
#include "palladion/render/loop/residency.h"

namespace palladion::render::loop {

struct Made {
  std::uint64_t id = 0, bytes = 0;
};
inline ir::Hash hashOf(Made m) {
  ir::Hash h = ir::blake3({reinterpret_cast<const std::uint8_t*>(&m.id), sizeof m.id});
  std::memcpy(&h.bytes[16], &m, sizeof m);  // the store reads the first eight
  return h;
}
inline Made madeOf(const ir::Hash& h) {
  Made m;
  std::memcpy(&m, &h.bytes[16], sizeof m);
  return m;
}
inline std::byte madeByte(Made m, std::uint64_t at) { return std::byte(m.id * 31 + at * 7); }

class MadeLoader final : public ResidentLoader {
 public:
  explicit MadeLoader(std::string by = {}) : by_(std::move(by)) {}
  ResidentLayout measure(const ir::Hash& h) const override {
    ++measured;
    ResidentLayout l;
    l.bytes = madeOf(h).bytes;
    std::memcpy(l.metadata.data(), &h.bytes[16], sizeof(Made));
    l.writeNs = writeNs;
    l.texture = texture;
    return l;
  }
  void write(const ir::Hash& h, const ResidentLayout& l, std::span<std::byte> dst) const override {
    if (onWrite) onWrite(madeOf(h));
    if (dst.size() != l.bytes) throw std::logic_error("a destination of another size");
    for (std::size_t i = 0; i < dst.size(); ++i) dst[i] = madeByte(madeOf(h), i);
    ++written;
  }
  std::string name(const ir::Hash& h) const override { return by_ + "content " + std::to_string(madeOf(h).id); }
  std::function<void(Made)> onWrite;  // may throw
  std::uint64_t writeNs = 0;          // said of each content
  gpu::TextureDesc texture{};         // with a format, each is this texture
  mutable std::atomic<std::uint64_t> measured{0}, written{0};

 private:
  std::string by_;  // the client's name, before a content's
};

inline ResidentRequest madeRequest(const std::vector<Made>& of, std::shared_ptr<const ResidentLoader> loader = nullptr) {
  ResidentRequest r;
  r.layout = "test.made";
  r.version = 1;
  for (const Made& m : of) r.contents.push_back(hashOf(m));
  r.loader = loader ? std::move(loader) : std::make_shared<MadeLoader>();
  return r;
}

}  // namespace palladion::render::loop
