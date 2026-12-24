// The resident store's client interface (C12 N4's third part; the plan
// docs/doperpowers/plans/2026-12-14-p1-c12-n4-frame-loop.md, "Residency and opened packages", NX9). A producer that keeps
// content on the device (view3d's meshes) asks the frame loop's one store per device through this header; it links
// pld_loop_residency, which links only pld_gpu, pld_graph and pld_ir, and never the loop.
//
// A client names what one frame reads and hands in what can load it. It gets back a set: the sizes and metadata, at
// once, and no memory. The loop holds the memory for the attempts that read it: before an attempt's instance is made,
// every range of its set is loaded and pinned, and it stays until the attempt's work is over. So a client never waits,
// is never refused for room, and holds nothing by keeping a set; what does not fit the device's resident budget ends the
// job by name. The loop alone evicts, and loads again what a later frame needs.
#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <functional>
#include <memory>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

#include "palladion/gpu/gpu.h"
#include "palladion/graph/exec.h"
#include "palladion/ir/hash.h"

namespace palladion::render::loop {

// What the bytes are and what they may serve. Equal keys mean equal bytes and equal capability, on every device, in
// every job. A key names one buffer range, or one texture.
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

// What a content takes on the device, and to load. Every field is a deterministic function of the key: none is measured.
struct ResidentLayout {
  std::uint64_t bytes = 0;                 // exact size of the one range; a texture's is gpu::textureBytes(texture)
  std::array<std::byte, 64> metadata{};    // the client's: index offset, counts, bounds
  gpu::TextureDesc texture{};              // with a format, what is there is this texture and no range of bytes
  // About how long write() takes on an idle core beyond copying the bytes: a picture's decode, say. It only decides how a
  // set is shared out among the loop's threads (Config::loadNs), so a rough figure serves, and 0 is right for a copy.
  std::uint64_t writeNs = 0;
};

// Loads a client's contents. A set keeps it for as long as anything may load that set again, so it owns what it reads
// (an opened package, not a reference to one). Thread-safe: contents are measured and written on several threads at
// once, outside the store's locks. What either throws ends the job by name.
class ResidentLoader {
 public:
  virtual ~ResidentLoader() = default;
  // Once for a content while the store knows it, on the thread that describes the first frame to name it.
  virtual ResidentLayout measure(const ir::Hash& content) const = 0;
  // Fills exactly layout.bytes, each time the content is loaded, on one of the loop's threads. It is never told where
  // `dst` lives: the range itself where the device maps it, a staging copy's memory where it does not, and for a texture
  // (whose bytes lie as gpu::Device::stage says).
  virtual void write(const ir::Hash& content, const ResidentLayout& layout, std::span<std::byte> dst) const = 0;
  virtual std::string name(const ir::Hash& content) const { return content.hex(); }  // for people
};

// What one frame reads in one layout. A frame of the same contents, in the same order, gets the same set.
struct ResidentRequest {
  std::string layout;  // these three as in ResidentKey, one for them all
  std::uint32_t version = 0;
  gpu::ResidentUsage usage = gpu::ResidentUsage::Bytes;
  std::vector<ir::Hash> contents;  // in the client's order; one may come more than once
  std::shared_ptr<const ResidentLoader> loader;
};

// Immutable; kept by the client's frame data, for the frame context's life.
class ResidentSet {
 public:
  virtual ~ResidentSet() = default;
  virtual std::size_t size() const = 0;                        // the distinct contents
  virtual std::uint32_t place(std::size_t i) const = 0;        // where the request's i-th content is among them
  virtual const ResidentKey& key(std::uint32_t place) const = 0;
  virtual const ResidentLayout& layout(std::uint32_t place) const = 0;
  // Pins every range of the set for this recording at once (N3's RecordContext::pin of a group), and gives by place the
  // address of each, a texture's handle; none where that is refused. They are valid only inside that recording.
  virtual std::span<const std::uint64_t> pin(const graph::RecordContext&) const = 0;
  virtual gpu::Pin pin(const graph::RecordContext&, std::uint32_t place) const = 0;  // of one alone
  // A texture's handle (gpu::ResidentRange::handle), for the CPU work of an instance of a frame that names this set, to
  // write into the instance's stream data: the frame's attempt has loaded the set by then. The recording that reads it
  // there pins the set.
  virtual std::uint64_t handle(std::uint32_t place) const = 0;
  virtual std::uint64_t address(std::uint32_t place) const = 0;  // likewise, of a range of bytes
};

// One per device, shared by every job. Thread-safe. Passed by reference to each producer's FrameData constructor,
// before the frame context is built; never a field of the frame context, and never seen by a record callback. The frame
// says which set it reads (engine.h, Described::residents).
class ResidentStore {
 public:
  virtual ~ResidentStore() = default;
  // The set of what one client reads. One that reads several layouts asks for them together: it reads all of them through
  // this set, whose places are counted through all the requests in their order. Throws what the loader does.
  virtual std::shared_ptr<const ResidentSet> request(std::span<const ResidentRequest>) = 0;
  std::shared_ptr<const ResidentSet> request(const ResidentRequest& one) { return request({&one, 1}); }
  // One set, for Described::residents, of all that a frame reads through several clients that asked each for its own. Each
  // still reads by its own set: its places, sizes and pin() hold in a frame that names the joined one. A content that two
  // parts name is one range. A null part is left out, a single one is given back as it is, and none at all is null. The
  // same parts in the same order give the same set for as long as somebody keeps it. (Not pure: a test's store may have
  // one client.)
  virtual std::shared_ptr<const ResidentSet> join(std::span<const std::shared_ptr<const ResidentSet>> parts) {
    (void)parts;
    throw std::logic_error("this resident store joins no sets");
  }
  // The most that one frame's sets may come to, with the staging of one range beside them. More ends the job, so a client
  // that can also do without asks for less.
  virtual std::uint64_t limit() const { return ~std::uint64_t{0}; }
  // The most that the products which frames share may come to on this device, as it was opened: what they hold now is in no
  // answer here, so that what a frame keeps by it is the same in every job.
  virtual std::uint64_t shared_limit() const { return ~std::uint64_t{0}; }
  virtual std::uint64_t sampler(const gpu::SamplerDesc&) const = 0;  // gpu::Device::samplerHandle
};

}  // namespace palladion::render::loop
