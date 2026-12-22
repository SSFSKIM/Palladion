// The frame cache by render key (C1 FD6, FD14; gate K9.c): one losslessly compressed raw frame
// per render key under <cache root>/frames/. A frame is a pure function of its render key
// (FD6: H(frame key, preset key, render epoch)), so an entry is served for that key with no
// render, and is bit-identical to the frame rendering it would give.
//
// Layout (`palladion.frame-cache/1`, an interface C7 consumes): one file per render key,
//   <cache root>/frames/<epoch>/<hh>/<64 hex digits of the key>.frame
// where <epoch> is the first 16 hex digits of the render epoch the key was made under (so every
// entry a rebuilt engine can no longer hit is under a directory of an older epoch, removed whole)
// and <hh> the key's first two hex digits.
// holding a 128-byte header, little-endian:
//   0   "PLDFRAME"           8 bytes
//   8   version              u32, 1
//   12  layout               u32, 1: RGBA8 sRGB-encoded values, the top row first, rows tightly packed
//                            (the bytes of the render job's frames/<frame>.rgba)
//   16  width, height        u32 each
//   24  codec                u32, 1: zstd
//   28  reserved             u32, 0
//   32  render key           32 bytes
//   64  BLAKE3-256 of the raw bytes, 32 bytes
//   96  raw length           u64 (width x height x 4)
//   104 compressed length    u64, the bytes after the header
//   112 header check         the first 16 bytes of the BLAKE3-256 of bytes 0 to 111
// then one zstd frame of the raw bytes, which states its content size and carries zstd's
// content checksum.
//
// An entry appears by rename of `.<key>.frame.<random>.tmp`, created exclusively in the entry's
// directory, so a kill at any instant leaves the whole entry or none, and a temporary is never
// read. A writer may keep its temporaries staged (stage()) and rename them only once the frames
// they hold are known good (publish(); EntryWriter below): an entry staged from a frame that is
// not known good is unlinked, never published. A load first bounds the file by the size asked for (a file
// longer than the header and zstd's bound for that frame is not read), then verifies the header
// (its check, the magic and version, the key against the name, the size against the one asked
// for, both lengths) and decodes under zstd's content checksum, which is what catches a torn or
// damaged entry (no store is synced, so a power loss can tear one); the BLAKE3 of the pixels is
// recomputed only when asked (`verify_digest`). Any failure is a miss, and the next store
// replaces the entry. A load never changes an entry's bytes, and sets its modification time, at
// most once an hour, to say it was served; an entry is never rewritten in place. The cache is
// bounded (frame_bound.h): one may be unlinked at any time (a vanished entry is a miss), and a
// temporary older than an hour is a killed writer's (a staged one lives until its frame is published or discarded; one swept from
// under it is a failed publish, a later miss).
#pragma once
#include <cstdint>
#include <condition_variable>
#include <memory>
#include <deque>
#include <filesystem>
#include <functional>
#include <mutex>
#include <optional>
#include <span>
#include <string>
#include <thread>
#include <vector>

#include "palladion/ir/hash.h"

namespace palladion::render::delegate {

class FrameCache {
 public:
  /// The entries of `epoch` under `frames`, which is <cache root>/frames.
  /// zstd level 3 by default (C1's ruling on the cost table: as fast as 1 on both hosts, smaller).
  FrameCache(const std::filesystem::path& frames, const ir::Hash& epoch, int level = 3);

  /// Where an entry's write spends its time (for the cost table).
  struct WriteCost {
    double hash_ms = 0;   // the raw pixels' BLAKE3, for the header
    double zstd_ms = 0;   // compression
    double write_ms = 0;  // the temporary's create and write
  };

  /// <cache root>/frames/<epoch>.
  const std::filesystem::path& dir() const { return dir_; }
  /// Also recompute each loaded frame's BLAKE3 against its header (off by default).
  bool verify_digest = false;
  std::filesystem::path path_of(const ir::Hash& render_key) const;

  struct Entry {
    std::vector<std::uint8_t> rgba8;  // the raw bytes
    ir::Hash digest;                  // their BLAKE3, as the header states it
  };
  /// The entry when it holds a frame of `width` x `height` under `render_key` and verifies;
  /// nothing otherwise.
  std::optional<Entry> load(const ir::Hash& render_key, std::uint32_t width, std::uint32_t height) const;
  /// Writes the entry (replacing any): stage() then publish(). False, with the reason in
  /// `error`, when it cannot; a failed store leaves no entry and no temporary.
  bool store(const ir::Hash& render_key, std::uint32_t width, std::uint32_t height,
             std::span<const std::uint8_t> rgba8, std::string* error = nullptr) const;
  /// Writes the entry under a fresh temporary name in its directory, which no load reads, and
  /// returns that name; nothing, with the reason in `error` and no temporary left, when it cannot.
  std::optional<std::filesystem::path> stage(const ir::Hash& render_key, std::uint32_t width, std::uint32_t height,
                                             std::span<const std::uint8_t> rgba8, std::string* error = nullptr,
                                             WriteCost* cost = nullptr) const;
  /// Renames a staged entry to `render_key`'s entry (replacing any). False, with the reason in
  /// `error` and the temporary removed, when it cannot.
  bool publish(const ir::Hash& render_key, const std::filesystem::path& staged, std::string* error = nullptr) const;

  /// The entry's bytes (header and compressed frame), and their inverse (nothing when they do
  /// not verify against `render_key`, `width` and `height`), for tests.
  std::vector<std::uint8_t> encode(const ir::Hash& render_key, std::uint32_t width, std::uint32_t height,
                                   std::span<const std::uint8_t> rgba8, WriteCost* cost = nullptr) const;
  static std::optional<std::vector<std::uint8_t>> decode(std::span<const std::uint8_t> entry, const ir::Hash& render_key,
                                                         std::uint32_t width, std::uint32_t height,
                                                         bool verify_digest = false);
  /// The BLAKE3 of the raw bytes, as an entry's header states it (no decode).
  static std::optional<ir::Hash> digest(std::span<const std::uint8_t> entry);

  static constexpr std::size_t kHeaderBytes = 128;

 private:
  // The entry in this thread's scratch, valid until the thread's next encode.
  std::span<const std::uint8_t> encode_scratch(const ir::Hash& render_key, std::uint32_t width, std::uint32_t height,
                                               std::span<const std::uint8_t> rgba8, WriteCost* cost) const;
  std::filesystem::path dir_;
  int level_;
};

/// Writes a sequence of frames' entries on background threads (compression and the file write
/// stay off the recording thread; push() waits while the writers are behind, so a slow disk slows
/// the render rather than holding unbounded frames) and publishes them in the order pushed. An entry is published when every entry before it is settled, it is fully staged, and
/// `good(frame)` holds when its turn comes. Publication stops for good at the first entry whose
/// `good` is false, or at a frame marked not good (end_before): that entry and every one after it
/// are unlinked as staged temporaries, never published; every entry published before stays. An
/// entry that could not be written is counted and skipped. `good` is asked on the thread that
/// calls publish_ready() and finish(), never on a writer thread.
///
/// A frame is known good when it was delivered by the renderer, whose gate covers every submission
/// since it was made (frame.h), and the job's backend-error count is still at its baseline (in the
/// daemon, RenderOptions::may_store, passed as `good` and asked when the frame's turn comes). The
/// render delegate pushes a frame's entry only once the renderer delivered it, so frames are
/// published in frame order as each is known good, and nothing past the first that is not. At most
/// `2 x depth` entries are outstanding (queued, being written or staged): at that cap push()
/// waits for the oldest and publishes it before queuing more.
class EntryWriter {
 public:
  /// `threads` 0: min(4, hardware threads / 2), at least 1.
  EntryWriter(const FrameCache& cache, std::uint32_t width, std::uint32_t height,
              std::function<bool(std::int64_t frame)> good, unsigned threads = 0);
  ~EntryWriter();  // finish(false)
  EntryWriter(const EntryWriter&) = delete;
  EntryWriter& operator=(const EntryWriter&) = delete;

  /// Queues `frame`'s entry (blocks while the writers are behind). Nothing once not accepting().
  /// The pixels are shared, not copied: the caller must not change them afterwards.
  void push(std::int64_t frame, const ir::Hash& render_key, std::shared_ptr<const std::vector<std::uint8_t>> rgba8);
  void push(std::int64_t frame, const ir::Hash& render_key, std::vector<std::uint8_t> rgba8) {
    push(frame, render_key, std::make_shared<const std::vector<std::uint8_t>>(std::move(rgba8)));
  }
  /// The same from the frame's rows `row_bytes` apart (at least width x 4) from `top_row`, each
  /// row's padding left out of the entry (by the writer thread): a GPU read buffer, held until the
  /// entry is written or dropped, and released on whichever thread lets it go.
  void push(std::int64_t frame, const ir::Hash& render_key, std::shared_ptr<const std::uint8_t> top_row,
            std::size_t row_bytes);
  /// `frame` is not known good: publication stops when it reaches this point, and nothing more is
  /// queued.
  void end_before(std::int64_t frame);
  /// Neither ended nor stopped.
  bool accepting() const;
  /// Publishes, in order, what is ready at the front (asking `good` before each); returns at the
  /// first entry still being written. Never blocks on a writer.
  void publish_ready();
  /// Waits for every write; then publishes what remains in order as publish_ready does
  /// (`publish`), or unlinks every entry not yet published (not `publish`: the staged tail of a
  /// call that threw is lost). Idempotent.
  void finish(bool publish);

  struct Counts {
    std::uint64_t published = 0;
    std::uint64_t errors = 0;  // entries that could not be written or published (each a later miss)
    std::string first_error;
    unsigned threads = 0;
    double push_wait_ms = 0;  // the caller's time in push() waiting on the writers (behind, or the cap)
    double publish_ms = 0;    // the caller's time in publish_ready() and finish()'s publication
    double finish_wait_ms = 0;  // the caller's time in finish() waiting for the last writes
    FrameCache::WriteCost writers;  // summed over every writer thread
  };
  Counts counts() const;

 private:
  struct Item {
    std::uint64_t seq;
    ir::Hash key;
    std::shared_ptr<const std::uint8_t> data;  // the top row
    std::size_t bytes = 0;                     // from `data`
    std::size_t row_bytes = 0;                 // between rows (width x 4: tightly packed)
  };
  void push_item(std::int64_t frame, const ir::Hash& render_key, std::shared_ptr<const std::uint8_t> data,
                 std::size_t bytes, std::size_t row_bytes);
  enum class State : std::uint8_t { Writing, Staged, Failed, End };
  struct Slot {
    std::int64_t frame = 0;
    ir::Hash key;
    State state = State::Writing;
    std::filesystem::path staged;
  };
  void work();
  void fail_locked(const std::string& why);
  void stop();  // publication over: every staged entry unlinked, the queue dropped

  const FrameCache& cache_;
  std::uint32_t width_, height_;
  std::function<bool(std::int64_t)> good_;
  std::size_t depth_ = 2;  // queued, not yet being written
  std::size_t cap_ = 4;    // every entry not yet published (queued, being written, staged)
  mutable std::mutex m_;
  std::condition_variable ready_, room_, settled_;
  std::deque<Item> queue_;
  std::deque<Slot> slots_;  // from seq base_, in push order, until published
  std::uint64_t base_ = 0, next_ = 0;
  bool ended_ = false, closing_ = false, stopped_ = false, finished_ = false;
  Counts counts_;
  std::vector<std::thread> threads_;
};

}  // namespace palladion::render::delegate
