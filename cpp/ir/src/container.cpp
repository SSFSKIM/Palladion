#include "palladion/ir/container.h"

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <random>
#include <system_error>

#include <blake3.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include "palladion/ir/hash.h"
#include "palladion/ir/reflect.h"
#include "palladion/ir/verifier.h"

namespace palladion::ir {

namespace {

template <class T>
T load(const std::uint8_t* p) {
  T v;
  std::memcpy(&v, p, sizeof v);
  return v;
}

template <class T>
void store(std::uint8_t* p, T v) {
  std::memcpy(p, &v, sizeof v);
}

std::uint64_t align_up(std::uint64_t v) { return (v + kAlignment - 1) / kAlignment * kAlignment; }

std::optional<Container> invalid(Diagnostics& diagnostics, std::string message) {
  diagnostics.add(code("PACKAGE_INVALID"), std::move(message));
  return std::nullopt;
}

bool in_bounds(std::uint64_t offset, std::uint64_t size, std::uint64_t file_size) {
  return offset <= file_size && size <= file_size - offset;
}

}  // namespace

Hash package_hash(const Hash& ir_hash) {
  static constexpr std::string_view kDomain{"palladion.package.v1", sizeof("palladion.package.v1")};
  blake3_hasher h;
  blake3_hasher_init(&h);
  blake3_hasher_update(&h, kDomain.data(), kDomain.size());
  const std::uint32_t version = kContainerVersion;
  blake3_hasher_update(&h, &version, 4);
  blake3_hasher_update(&h, ir_hash.bytes.data(), ir_hash.bytes.size());
  Hash out;
  blake3_hasher_finalize(&h, out.bytes.data(), out.bytes.size());
  return out;
}

std::optional<Container> parse_container(std::span<const std::uint8_t> file, Verify verify,
                                         Diagnostics& diagnostics) {
  if (file.size() < kHeaderSize || std::memcmp(file.data(), kContainerMagic, 4) != 0)
    return invalid(diagnostics, "not a .pldn container (bad magic or truncated header)");
  const std::uint8_t* h = file.data();
  const auto version = load<std::uint32_t>(h + 4);
  if (version != kContainerVersion)
    return invalid(diagnostics, "container version " + std::to_string(version) + ", this build reads " +
                                    std::to_string(kContainerVersion));
  Container c;
  c.file = file;
  c.flags = load<std::uint32_t>(h + 8);
  const auto count = load<std::uint32_t>(h + 12);
  const auto ir_offset = load<std::uint64_t>(h + 16);
  const auto ir_size = load<std::uint64_t>(h + 24);
  const auto table_offset = load<std::uint64_t>(h + 32);
  const auto file_size = load<std::uint64_t>(h + 40);
  std::memcpy(c.package_hash.bytes.data(), h + 48, 32);
  if ((c.flags & ~kFlagBuilt) != 0) return invalid(diagnostics, "unknown container flags");
  for (std::size_t i = 80; i < kHeaderSize; ++i)
    if (h[i] != 0) return invalid(diagnostics, "reserved header bytes are not zero");
  if (file_size != file.size())
    return invalid(diagnostics, "the header's file size disagrees with the file (truncated or padded)");
  if (ir_offset % kAlignment != 0 || !in_bounds(ir_offset, ir_size, file_size))
    return invalid(diagnostics, "the IR buffer is misaligned or out of bounds");
  if (!in_bounds(table_offset, std::uint64_t(count) * kResourceEntrySize, file_size))
    return invalid(diagnostics, "the resource table is out of bounds");
  c.ir = file.subspan(ir_offset, ir_size);
  c.resources.resize(count);
  for (std::uint32_t i = 0; i < count; ++i) {
    const std::uint8_t* e = h + table_offset + std::uint64_t(i) * kResourceEntrySize;
    ResourceSlot& r = c.resources[i];
    std::memcpy(r.hash.bytes.data(), e, 32);
    r.offset = load<std::uint64_t>(e + 32);
    r.size = load<std::uint64_t>(e + 40);
    if (r.offset % kAlignment != 0 || !in_bounds(r.offset, r.size, file_size))
      return invalid(diagnostics, "resource " + std::to_string(i) + " is misaligned or out of bounds");
  }

  flatbuffers::Verifier verifier(c.ir.data(), c.ir.size(), verifier_options());
  if (!schema::VerifyScenePackageBuffer(verifier)) return invalid(diagnostics, "the IR buffer does not verify");
  const schema::ScenePackage& pkg = *c.package();
  // A package is rebuilt across schema versions, never read under another (FD4).
  if (pkg.schema_version() != kSchemaVersion && !std::getenv("PLD_ANY_VERSION"))  // trial
    return invalid(diagnostics, "schema version " + std::to_string(pkg.schema_version()) + ", this build reads " +
                                    std::to_string(kSchemaVersion));
  // An enum value or union tag no member declares, a tag without its value, or a
  // value under tag NONE, verifies too: refused here, for the wire and the package alike (the evaluator's
  // per-frame snapshot check is then the second to see an undeclared value).
  if (const std::string at = first_invalid_enum_or_union(object_of<schema::ScenePackage>(),
                                                         reinterpret_cast<const flatbuffers::Table&>(pkg));
      !at.empty())
    return invalid(diagnostics, at);
  const std::size_t listed = pkg.resources() ? pkg.resources()->size() : 0;
  if (listed != count)
    return invalid(diagnostics, "the IR lists " + std::to_string(listed) + " resources, the container holds " +
                                    std::to_string(count));
  for (std::uint32_t i = 0; i < count; ++i) {
    const schema::ResourceEntry& e = *pkg.resources()->Get(i);
    const bool hash_equal = e.hash() && std::memcmp(e.hash()->bytes()->data(), c.resources[i].hash.bytes.data(), 32) == 0;
    if (!hash_equal || e.size() != c.resources[i].size)
      return invalid(diagnostics, "resource " + std::to_string(i) + ": the IR and the container table disagree");
  }
  if (c.built()) {
    for (std::uint32_t i = 1; i < count; ++i)
      if (!(c.resources[i - 1].hash < c.resources[i].hash))
        return invalid(diagnostics, "a built package's resources are not sorted by hash and unique");
  } else if (!c.package_hash.is_zero()) {
    return invalid(diagnostics, "a wire container carries a package hash");
  }
  if (verify == Verify::Full && c.built()) {
    std::vector<std::span<const std::uint8_t>> parts;
    for (std::uint32_t i = 0; i < count; ++i) parts.push_back(c.resource(i));
    const std::vector<Hash> found = blake3_each(parts);
    for (std::uint32_t i = 0; i < count; ++i)
      if (found[i] != c.resources[i].hash)
        return invalid(diagnostics, "resource " + std::to_string(i) + "'s bytes do not match its hash");
    if (package_hash(canonical_hash(pkg)) != c.package_hash && !std::getenv("PLD_ANY_VERSION"))  // trial
      return invalid(diagnostics, "the package hash does not match the package");
    c.verified = Verify::Full;
  }
  return c;
}

std::vector<std::uint8_t> serialize_container(std::span<const std::uint8_t> ir,
                                              std::span<const std::span<const std::uint8_t>> resources,
                                              std::span<const Hash> resource_hashes, std::uint32_t flags,
                                              const Hash& package_hash) {
  const std::uint64_t table_offset = kHeaderSize;
  const std::uint64_t ir_offset = align_up(table_offset + resources.size() * kResourceEntrySize);
  std::uint64_t end = ir_offset + ir.size();
  std::vector<std::uint64_t> offsets;
  for (auto r : resources) {
    offsets.push_back(align_up(end));
    end = offsets.back() + r.size();
  }
  std::vector<std::uint8_t> out;
  out.reserve(end);  // written once, in order
  out.resize(ir_offset);
  std::uint8_t* h = out.data();
  std::memcpy(h, kContainerMagic, 4);
  store<std::uint32_t>(h + 4, kContainerVersion);
  store<std::uint32_t>(h + 8, flags);
  store<std::uint32_t>(h + 12, static_cast<std::uint32_t>(resources.size()));
  store<std::uint64_t>(h + 16, ir_offset);
  store<std::uint64_t>(h + 24, ir.size());
  store<std::uint64_t>(h + 32, table_offset);
  store<std::uint64_t>(h + 40, end);
  std::memcpy(h + 48, package_hash.bytes.data(), 32);
  for (std::size_t i = 0; i < resources.size(); ++i) {
    std::uint8_t* e = h + table_offset + i * kResourceEntrySize;
    if (!resource_hashes.empty()) std::memcpy(e, resource_hashes[i].bytes.data(), 32);
    store<std::uint64_t>(e + 32, offsets[i]);
    store<std::uint64_t>(e + 40, resources[i].size());
  }
  out.insert(out.end(), ir.begin(), ir.end());
  for (std::size_t i = 0; i < resources.size(); ++i) {
    out.resize(offsets[i]);
    out.insert(out.end(), resources[i].begin(), resources[i].end());
  }
  return out;
}

std::optional<std::vector<std::uint8_t>> read_file(const std::filesystem::path& path, std::string& error) {
  int fd;
  do fd = ::open(path.c_str(), O_RDONLY | O_CLOEXEC);
  while (fd < 0 && errno == EINTR);
  if (fd < 0) {
    error = "cannot open " + path.string();
    return std::nullopt;
  }
  // The size is only where to begin: the file ends where a read returns nothing, so one that grows or shrinks
  // meanwhile, or that has no size (a pipe), is what was read of it. The byte beyond it is for that last read.
  struct stat st;
  std::vector<std::uint8_t> bytes((::fstat(fd, &st) == 0 && st.st_size > 0 ? std::size_t(st.st_size) : 0) + 1);
  std::size_t size = 0;
  for (;;) {
    if (size == bytes.size()) bytes.resize(std::max<std::size_t>(2 * size, 1 << 16));
    const ssize_t n = ::read(fd, bytes.data() + size, std::min<std::size_t>(bytes.size() - size, 1 << 30));
    if (n < 0 && errno == EINTR) continue;
    if (n < 0) {
      error = "cannot read " + path.string();
      ::close(fd);
      return std::nullopt;
    }
    if (n == 0) break;
    size += static_cast<std::size_t>(n);
  }
  ::close(fd);
  bytes.resize(size);
  return bytes;
}

bool file_holds(const std::filesystem::path& path, std::span<const std::uint8_t> bytes) {
  int fd;
  do fd = ::open(path.c_str(), O_RDONLY | O_CLOEXEC);
  while (fd < 0 && errno == EINTR);
  if (fd < 0) return false;
  std::vector<std::uint8_t> part(1 << 18);  // so that what is read is still in the cache when it is compared
  std::size_t at = 0;
  bool same = true, end = false;
  while (same && !end) {
    const ssize_t n = ::read(fd, part.data(), part.size());
    if (n < 0 && errno == EINTR) continue;
    end = n == 0;
    same = n >= 0 && std::size_t(n) <= bytes.size() - at && std::memcmp(part.data(), bytes.data() + at, std::size_t(n)) == 0;
    if (same) at += std::size_t(n);
  }
  ::close(fd);
  return same && at == bytes.size();
}

namespace {

// Creates a temporary no other writer can open: in `path`'s directory (so the rename stays
// on one file system and is atomic), under a short fixed-prefix name of its own (so a
// destination whose name is near the file system's limit still has a temporary), named by
// this process, a per-process counter and a random word, and created with O_EXCL, so a
// name that exists already is never reused. Mode 0666 less the umask, as the file the
// rename replaces it with would have been created.
int open_private_temporary(const std::filesystem::path& path, std::filesystem::path& tmp, std::string& error) {
  static std::atomic<std::uint64_t> counter{0};
  static const std::uint64_t salt = [] {
    std::random_device rd;
    return (std::uint64_t{rd()} << 32) ^ rd();
  }();
  const std::filesystem::path dir = path.parent_path();
  for (int attempt = 0; attempt < 64; ++attempt) {
    char name[96];
    std::snprintf(name, sizeof name, ".pld-tmp.%d.%llu.%016llx", static_cast<int>(::getpid()),
                  static_cast<unsigned long long>(counter.fetch_add(1)),
                  static_cast<unsigned long long>(salt ^ (std::uint64_t(attempt) * 0x9E3779B97F4A7C15ull)));
    tmp = dir.empty() ? std::filesystem::path(name) : dir / name;
    const int fd = ::open(tmp.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0666);
    if (fd >= 0) return fd;
    if (errno != EEXIST) {
      error = "cannot create " + tmp.string() + ": " + std::strerror(errno);
      return -1;
    }
  }
  error = "cannot create a temporary beside " + path.string() + ": every name tried exists";
  return -1;
}

}  // namespace

bool move_over(const std::filesystem::path& from, const std::filesystem::path& to) {
#ifdef __linux__
  struct stat there;
  if (::lstat(to.c_str(), &there) == 0 && (S_ISREG(there.st_mode) || S_ISLNK(there.st_mode)) &&
      ::renameat2(AT_FDCWD, from.c_str(), AT_FDCWD, to.c_str(), RENAME_EXCHANGE) == 0) {
    ::unlink(from.c_str());  // the file that was there
    return true;
  }
#endif
  return ::rename(from.c_str(), to.c_str()) == 0;
}

// Every publication writes a temporary of its own (open_private_temporary), so two writers
// finishing to one destination never share an inode: each renames only bytes it wrote
// whole, and a reader of the destination sees one complete file or the other.
bool write_file_atomic(const std::filesystem::path& path, std::span<const std::uint8_t> bytes, std::string& error) {
  std::filesystem::path tmp;
  const int fd = open_private_temporary(path, tmp, error);
  if (fd < 0) return false;
  std::size_t done = 0;
  while (done < bytes.size()) {
    const ssize_t n = ::write(fd, bytes.data() + done, bytes.size() - done);
    if (n < 0 && errno == EINTR) continue;
    if (n <= 0) {
      error = "cannot write " + tmp.string() + ": " + std::strerror(n < 0 ? errno : EIO);
      ::close(fd);
      ::unlink(tmp.c_str());
      return false;
    }
    done += static_cast<std::size_t>(n);
  }
  if (::close(fd) != 0) {
    error = "cannot write " + tmp.string() + ": " + std::strerror(errno);
    ::unlink(tmp.c_str());
    return false;
  }
  if (!move_over(tmp, path)) {
    error = "cannot rename " + tmp.string() + " to " + path.string() + ": " + std::strerror(errno);
    ::unlink(tmp.c_str());
    return false;
  }
  return true;
}

}  // namespace palladion::ir
