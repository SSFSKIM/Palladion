// The resident store's client interface (C12 N4's third part; the plan
// docs/doperpowers/plans/2026-12-14-p1-c12-n4-frame-loop.md, "Residency and opened packages", NX9). A producer that keeps
// content on the device (view3d's meshes) asks the frame loop's one store per device through this header; it links
// pld_loop_residency, which links only pld_gpu, pld_graph and pld_ir, and never the loop.
//
// Settled: what a client hands in (a description, never an address), what it gets back (a handle), who decides on trust
// (the loop), what a refusal and an eviction look like to a client, who counts what, that the store reaches a client by
// reference in its FrameData constructor, and 64 bytes of metadata.
// M3 MAY STILL CHANGE (each marked where it shows): (1) how a refusal reaches the loop; (2) the upload thresholds (when
// the store writes through a mapping or a staged copy); (3) the eviction order; (4) texture entries (today a key names
// one buffer range).
#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <functional>
#include <memory>
#include <span>
#include <string>

#include "palladion/gpu/gpu.h"
#include "palladion/graph/exec.h"
#include "palladion/ir/hash.h"

namespace palladion::render::loop {

// What the bytes are and what they may serve. Equal keys mean equal bytes and equal capability, on every device, in
// every job. (4) M3 may add texture entries; today a key names one buffer range.
struct ResidentKey {
  ir::Hash content;            // the source's content hash (a package resource's hash)
  std::string layout;          // the client's layout id, e.g. "view3d.mesh.packed"
  std::uint32_t version;       // a changed layout takes a new version, never a new meaning
  // What the range may serve: an Index range is allocated index-capable, so an indexed draw may read indices from it
  // (gpu.h, Device::allocate); a Bytes range is allocated as every other range. It is part of the key because a hit
  // skips measure: the same bytes requested both ways are two entries, and a hit never hands a pulled range to an
  // indexed draw or an index range to a request for bytes.
  gpu::ResidentUsage usage = gpu::ResidentUsage::Bytes;
  friend bool operator==(const ResidentKey&, const ResidentKey&) = default;
};

// The hash every store keys entries by: all four fields. The content is a BLAKE3 hash already, so its first eight
// bytes stand for it.
struct ResidentKeyHash {
  std::size_t operator()(const ResidentKey& k) const noexcept {
    std::uint64_t content = 0;
    std::memcpy(&content, k.content.bytes.data(), sizeof content);
    std::size_t h = std::hash<std::string>{}(k.layout);
    for (const std::uint64_t v : {content, std::uint64_t(k.version), std::uint64_t(k.usage)})
      h ^= std::hash<std::uint64_t>{}(v) + 0x9e3779b97f4a7c15ull + (h << 6) + (h >> 2);
    return h;
  }
};

// What a miss needs: the size and the metadata, then the bytes. Both are deterministic functions of the key; measure may
// compute the metadata on a walk the client makes anyway (a mesh's bounds on its validation walk). Called at most once
// per generation of the key, by the thread whose request missed, outside the store's locks. A concurrent request for
// the same key waits for that thread's write.
struct ResidentLayout {
  std::uint64_t bytes;                  // exact size of the one range
  std::array<std::byte, 64> metadata;   // the client's: index offset, counts, bounds
};
struct ResidentRequest {
  ResidentKey key;
  std::string label;
  std::function<ResidentLayout()> measure;              // on a miss only
  std::function<void(std::span<std::byte> dst)> write;  // fills exactly `bytes`; never told where dst lives
  // (2) Which upload route writes `dst` (a mapped write, a staged copy) is the store's, by thresholds M3 may change.
};

// What a hit or a miss gives back: a handle, never an address. Immutable; held by the client's frame data for the frame
// context's life. While any holder holds it, the store never evicts it.
class ResidentEntry {
 public:
  virtual ~ResidentEntry() = default;
  virtual const ResidentKey& key() const = 0;
  // What the range may serve: its key's usage, which its allocation was made with.
  gpu::ResidentUsage usage() const { return key().usage; }
  virtual std::uint64_t generation() const = 0;
  virtual std::span<const std::byte> metadata() const = 0;
  // Pins the range for this recording through N3's RecordContext::pin, and records the pin against the recording,
  // which the loop maps to its attempt. The address is valid only inside that recording.
  virtual gpu::Pin pin(const graph::RecordContext&) const = 0;
};

// A refusal is a null entry with a refusal by name: the client refuses its preparation by name, never waits and never
// retries; the loop decides what follows. (1) How the loop learns of it, and its room, M3 may change; the client's side
// stays as stated.
struct ResidentAnswer {
  std::shared_ptr<const ResidentEntry> entry;  // null when refused
  std::string refusal;                         // by name: the label, and the budget or the rule that refused it
};

// One per device, shared by every job. Thread-safe. Passed by reference to each producer's FrameData constructor,
// before the frame context is built; never a field of the frame context, and never seen by a record callback.
// The store is the cache: a client keeps entries only inside one frame's data, never across frames. An eviction is
// invisible to a holder; (3) the order among entries no frame context holds M3 may change.
class ResidentStore {
 public:
  virtual ~ResidentStore() = default;
  virtual ResidentAnswer request(const ResidentRequest&) = 0;
};

}  // namespace palladion::render::loop
