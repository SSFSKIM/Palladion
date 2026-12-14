// Local-only stand-in, exactly the NX9 sketch at a5663c3d5.
#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <span>
#include <string>
#include "palladion/graph/exec.h"
#include "palladion/ir/hash.h"

namespace palladion::render::loop {

// What the bytes are. Equal keys mean equal bytes, on every device, in every job.
struct ResidentKey {
  ir::Hash content;      // the source's content hash (a package resource's hash)
  std::string layout;    // the client's layout id, e.g. "view3d.mesh.packed"
  std::uint32_t version; // a changed layout takes a new version, never a new meaning
};

// What a miss needs: the size and the metadata, then the bytes. Both are pure functions of the key.
// Called at most once per generation of the key, by the thread whose request missed, outside the
// store's locks. A concurrent request for the same key waits for that thread's write.
struct ResidentLayout {
  std::uint64_t bytes;                  // exact size of the one range
  std::array<std::byte, 64> metadata;   // the client's: index offset, counts, bounds (M3 may change the size)
};
struct ResidentRequest {
  ResidentKey key;
  std::string label;
  std::function<ResidentLayout()> measure;                // on a miss only
  std::function<void(std::span<std::byte> dst)> write;    // fills exactly `bytes`; never told where dst lives
};

// What a hit or a miss gives back: a handle, never an address. Immutable; held by the client's
// frame data for the frame context's life. While any holder holds it, the store never evicts it.
class ResidentEntry {
 public:
  virtual ~ResidentEntry() = default;
  virtual const ResidentKey& key() const = 0;
  virtual std::uint64_t generation() const = 0;
  virtual std::span<const std::byte> metadata() const = 0;
  // Pins the range for this recording through N3's RecordContext::pin, and records the pin against the
  // recording, which the loop maps to its attempt. The address is valid only inside that recording.
  virtual gpu::Pin pin(const graph::RecordContext&) const = 0;
};

struct ResidentAnswer {
  std::shared_ptr<const ResidentEntry> entry;  // null when refused
  std::string refusal;                         // by name: the label, and the budget or the rule that refused it
};

// One per device, shared by every job. Thread-safe. Reached from the frame context (M3 may change how).
class ResidentStore {
 public:
  virtual ~ResidentStore() = default;
  virtual ResidentAnswer request(const ResidentRequest&) = 0;
};

}  // namespace palladion::render::loop
