// The .pldn container (C1 FD4, binding): one file holding a versioned header, the
// canonical IR buffer (root ScenePackage) and a table of resources addressed by
// hash, aligned for mapping. The wire form the Python builder writes is the same
// container with flag `built` clear.
//
// Layout, little-endian:
//   0    char[4]  magic "PLDN"
//   4    u32      container version (1)
//   8    u32      flags: bit 0 `built` (a package pld-ir wrote); 0 in the wire form
//   12   u32      resource count
//   16   u64      IR offset (64-aligned)
//   24   u64      IR size
//   32   u64      resource table offset
//   40   u64      file size
//   48   u8[32]   package hash (zero in the wire form)
//   80   u8[48]   reserved, zero
//   128  resource table: per resource {u8[32] hash, u64 offset, u64 size}, 48 bytes;
//        entry i is ScenePackage.resources[i] (zero hashes in the wire form)
//   then the IR buffer and each resource, each starting on a 64-byte boundary.
#pragma once
#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "palladion/ir/diagnostics.h"
#include "palladion/ir/hash.h"
#include "palladion/ir/schema.h"

namespace palladion::ir {

inline constexpr char kContainerMagic[4] = {'P', 'L', 'D', 'N'};
inline constexpr std::uint32_t kContainerVersion = 1;
inline constexpr std::uint32_t kFlagBuilt = 1;
inline constexpr std::size_t kHeaderSize = 128;
inline constexpr std::size_t kResourceEntrySize = 48;
inline constexpr std::size_t kAlignment = 64;

struct ResourceSlot {
  Hash hash;
  std::uint64_t offset = 0;
  std::uint64_t size = 0;
  const std::uint8_t* apart = nullptr;  // its bytes, of a package that is no file yet (PackageBuild::standing); offset is then 0
};

enum class Verify {
  Structure,  // header, bounds, alignment, the IR buffer's FlatBuffers verification
  Full,       // also every resource's hash and the package hash (built packages)
};

/// A container parsed over bytes it does not own; or a package that a build has so far, which is laid out nowhere.
struct Container {
  std::span<const std::uint8_t> file;
  std::uint32_t flags = 0;
  std::span<const std::uint8_t> ir;
  std::vector<ResourceSlot> resources;
  Hash package_hash;
  /// What parse_container checked: Full only for a built package whose resources and
  /// package hash it verified.
  Verify verified = Verify::Structure;

  bool built() const { return (flags & kFlagBuilt) != 0; }
  std::span<const std::uint8_t> resource(std::size_t i) const {
    const ResourceSlot& r = resources[i];
    return r.apart ? std::span(r.apart, r.size) : file.subspan(r.offset, r.size);
  }
  const schema::ScenePackage* package() const { return schema::GetScenePackage(ir.data()); }
};

/// Parses and verifies; on failure adds PACKAGE_INVALID and returns nothing.
std::optional<Container> parse_container(std::span<const std::uint8_t> file, Verify verify,
                                         Diagnostics& diagnostics);

/// Lays out a container: `resource_hashes` is empty (wire form) or one per resource.
std::vector<std::uint8_t> serialize_container(std::span<const std::uint8_t> ir,
                                              std::span<const std::span<const std::uint8_t>> resources,
                                              std::span<const Hash> resource_hashes, std::uint32_t flags,
                                              const Hash& package_hash);

/// BLAKE3("palladion.package.v1", container version, canonical IR hash). The IR's
/// resource table holds every resource's hash, so this names the whole package.
Hash package_hash(const Hash& ir_hash);

std::optional<std::vector<std::uint8_t>> read_file(const std::filesystem::path& path, std::string& error);
/// Whether the file holds exactly these bytes, by reading it. False too where it cannot be read.
bool file_holds(const std::filesystem::path& path, std::span<const std::uint8_t> bytes);
/// Puts the file `from` at `to`, in one step for a reader of `to`, as rename does (false, errno its own). Where a file is
/// there already Linux exchanges the two and the old one is removed, because ext4 writes a file's data to the disk before
/// it is renamed over another: half a second for 200 MB. So this is for what can be made again: a power cut within
/// seconds may leave it short, as it may a file that had none before it.
bool move_over(const std::filesystem::path& from, const std::filesystem::path& to);
/// Writes beside the target and moves over it, so a reader never sees a partial file.
bool write_file_atomic(const std::filesystem::path& path, std::span<const std::uint8_t> bytes,
                       std::string& error);

}  // namespace palladion::ir
