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
//   112 reserved             16 bytes, 0
// then one zstd frame of the raw bytes, which states its content size and carries zstd's
// content checksum.
//
// An entry appears by rename of `.<key>.<random>.tmp`, created exclusively in the entry's
// directory, so a kill at any instant leaves the whole entry or none, and a temporary is never
// read. A load verifies the header (the magic and version, the key against the name, the size
// against the one asked for, both lengths) and decodes under zstd's content checksum, which is
// what catches a torn or damaged entry (no store is synced, so a power loss can tear one); the
// BLAKE3 is recomputed only when asked (`verify_digest`). Any failure is a miss, and the next
// store replaces the entry. A load never modifies an entry, and
// an entry is never rewritten in place: C7 may unlink one at any time (a vanished entry is a
// miss), and a temporary older than an hour is a killed writer's.
#pragma once
#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "palladion/ir/hash.h"

namespace palladion::render::delegate {

class FrameCache {
 public:
  /// The entries of `epoch` under `frames`, which is <cache root>/frames.
  FrameCache(const std::filesystem::path& frames, const ir::Hash& epoch, int level = 1);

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
  /// Writes the entry (replacing any). False, with the reason in `error`, when it cannot; a
  /// failed store leaves no entry and no temporary.
  bool store(const ir::Hash& render_key, std::uint32_t width, std::uint32_t height,
             std::span<const std::uint8_t> rgba8, std::string* error = nullptr) const;

  /// The entry's bytes (header and compressed frame), and their inverse (nothing when they do
  /// not verify against `render_key`, `width` and `height`), for tests.
  std::vector<std::uint8_t> encode(const ir::Hash& render_key, std::uint32_t width, std::uint32_t height,
                                   std::span<const std::uint8_t> rgba8) const;
  static std::optional<std::vector<std::uint8_t>> decode(std::span<const std::uint8_t> entry, const ir::Hash& render_key,
                                                         std::uint32_t width, std::uint32_t height,
                                                         bool verify_digest = false);
  /// The BLAKE3 of the raw bytes, as an entry's header states it (no decode).
  static std::optional<ir::Hash> digest(std::span<const std::uint8_t> entry);

  static constexpr std::size_t kHeaderBytes = 128;

 private:
  std::filesystem::path dir_;
  int level_;
};

}  // namespace palladion::render::delegate
