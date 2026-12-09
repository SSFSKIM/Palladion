#include "palladion/render/delegate/frame_cache.h"

#include <fcntl.h>
#include <unistd.h>

#include <cerrno>
#include <cstring>
#include <memory>
#include <random>
#include <stdexcept>

#include <zstd.h>

namespace palladion::render::delegate {

namespace {

constexpr char kMagic[8] = {'P', 'L', 'D', 'F', 'R', 'A', 'M', 'E'};
constexpr std::uint32_t kVersion = 1, kLayoutRgba8 = 1, kCodecZstd = 1;

void put32(std::uint8_t* p, std::uint32_t v) {
  for (int i = 0; i < 4; ++i) p[i] = std::uint8_t(v >> (8 * i));
}
void put64(std::uint8_t* p, std::uint64_t v) {
  for (int i = 0; i < 8; ++i) p[i] = std::uint8_t(v >> (8 * i));
}
std::uint32_t get32(const std::uint8_t* p) {
  std::uint32_t v = 0;
  for (int i = 0; i < 4; ++i) v |= std::uint32_t(p[i]) << (8 * i);
  return v;
}
std::uint64_t get64(const std::uint8_t* p) {
  std::uint64_t v = 0;
  for (int i = 0; i < 8; ++i) v |= std::uint64_t(p[i]) << (8 * i);
  return v;
}

std::string random_hex() {
  thread_local std::mt19937_64 rng{std::random_device{}()};
  char b[17];
  std::snprintf(b, sizeof b, "%016llx", static_cast<unsigned long long>(rng()));
  return b;
}

bool read_all(const std::filesystem::path& path, std::vector<std::uint8_t>& out) {
  const int fd = ::open(path.c_str(), O_RDONLY | O_CLOEXEC);
  if (fd < 0) return false;
  bool ok = true;
  const off_t size = ::lseek(fd, 0, SEEK_END);
  if (size < 0 || ::lseek(fd, 0, SEEK_SET) != 0) ok = false;
  if (ok) {
    out.resize(std::size_t(size));
    std::size_t got = 0;
    while (got < out.size()) {
      const ssize_t n = ::read(fd, out.data() + got, out.size() - got);
      if (n < 0 && errno == EINTR) continue;
      if (n <= 0) {
        ok = false;
        break;
      }
      got += std::size_t(n);
    }
  }
  ::close(fd);
  return ok;
}

}  // namespace

FrameCache::FrameCache(const std::filesystem::path& frames, const ir::Hash& epoch, int level)
    : dir_(frames / epoch.hex().substr(0, 16)), level_(level) {}

std::filesystem::path FrameCache::path_of(const ir::Hash& key) const {
  const std::string hex = key.hex();
  return dir_ / hex.substr(0, 2) / (hex + ".frame");
}

std::vector<std::uint8_t> FrameCache::encode(const ir::Hash& key, std::uint32_t width, std::uint32_t height,
                                             std::span<const std::uint8_t> rgba8) const {
  const std::size_t bound = ZSTD_compressBound(rgba8.size());
  std::vector<std::uint8_t> out(kHeaderBytes + bound, 0);
  thread_local std::unique_ptr<ZSTD_CCtx, decltype(&ZSTD_freeCCtx)> cctx(ZSTD_createCCtx(), &ZSTD_freeCCtx);
  if (!cctx) throw std::runtime_error("zstd: no compression context");
  ZSTD_CCtx_reset(cctx.get(), ZSTD_reset_session_and_parameters);
  ZSTD_CCtx_setParameter(cctx.get(), ZSTD_c_compressionLevel, level_);
  ZSTD_CCtx_setParameter(cctx.get(), ZSTD_c_checksumFlag, 1);
  ZSTD_CCtx_setParameter(cctx.get(), ZSTD_c_contentSizeFlag, 1);
  const std::size_t n = ZSTD_compress2(cctx.get(), out.data() + kHeaderBytes, bound, rgba8.data(), rgba8.size());
  if (ZSTD_isError(n)) throw std::runtime_error(std::string("zstd: ") + ZSTD_getErrorName(n));
  out.resize(kHeaderBytes + n);
  std::uint8_t* h = out.data();
  std::memcpy(h, kMagic, 8);
  put32(h + 8, kVersion);
  put32(h + 12, kLayoutRgba8);
  put32(h + 16, width);
  put32(h + 20, height);
  put32(h + 24, kCodecZstd);
  std::memcpy(h + 32, key.bytes.data(), 32);
  std::memcpy(h + 64, ir::blake3(rgba8).bytes.data(), 32);
  put64(h + 96, rgba8.size());
  put64(h + 104, n);
  return out;
}

std::optional<std::vector<std::uint8_t>> FrameCache::decode(std::span<const std::uint8_t> e, const ir::Hash& key,
                                                            std::uint32_t width, std::uint32_t height,
                                                            bool verify_digest) {
  if (e.size() < kHeaderBytes) return std::nullopt;
  const std::uint8_t* h = e.data();
  const std::uint64_t raw = std::uint64_t(width) * height * 4;
  if (std::memcmp(h, kMagic, 8) != 0 || get32(h + 8) != kVersion || get32(h + 12) != kLayoutRgba8 ||
      get32(h + 16) != width || get32(h + 20) != height || get32(h + 24) != kCodecZstd || get32(h + 28) != 0 ||
      std::memcmp(h + 32, key.bytes.data(), 32) != 0 || get64(h + 96) != raw ||
      get64(h + 104) != e.size() - kHeaderBytes)
    return std::nullopt;
  for (std::size_t i = 112; i < kHeaderBytes; ++i)
    if (h[i] != 0) return std::nullopt;
  const std::span<const std::uint8_t> body = e.subspan(kHeaderBytes);
  // The frame must state its content size, and state this one: a stream that would expand
  // further is refused before any output is allocated beyond it.
  if (ZSTD_getFrameContentSize(body.data(), body.size()) != raw) return std::nullopt;
  std::vector<std::uint8_t> out(raw);
  const std::size_t n = ZSTD_decompress(out.data(), out.size(), body.data(), body.size());
  // ZSTD_decompress checks the frame's content checksum and fails on a mismatch.
  if (ZSTD_isError(n) || n != raw) return std::nullopt;
  if (verify_digest && std::memcmp(ir::blake3(out).bytes.data(), h + 64, 32) != 0) return std::nullopt;
  return out;
}

std::optional<ir::Hash> FrameCache::digest(std::span<const std::uint8_t> e) {
  if (e.size() < kHeaderBytes || std::memcmp(e.data(), kMagic, 8) != 0) return std::nullopt;
  ir::Hash d;
  std::memcpy(d.bytes.data(), e.data() + 64, 32);
  return d;
}

std::optional<FrameCache::Entry> FrameCache::load(const ir::Hash& key, std::uint32_t width,
                                                  std::uint32_t height) const {
  std::vector<std::uint8_t> bytes;
  if (!read_all(path_of(key), bytes)) return std::nullopt;
  std::optional<std::vector<std::uint8_t>> raw = decode(bytes, key, width, height, verify_digest);
  if (!raw) return std::nullopt;
  return Entry{std::move(*raw), *digest(bytes)};
}

bool FrameCache::store(const ir::Hash& key, std::uint32_t width, std::uint32_t height,
                       std::span<const std::uint8_t> rgba8, std::string* error) const {
  auto fail = [&](std::string why) {
    if (error) *error = std::move(why);
    return false;
  };
  if (rgba8.size() != std::size_t(width) * height * 4) return fail("the frame's bytes do not match its size");
  std::vector<std::uint8_t> bytes;
  try {
    bytes = encode(key, width, height, rgba8);
  } catch (const std::exception& e) {
    return fail(e.what());
  }
  const std::filesystem::path final_path = path_of(key);
  std::error_code ec;
  std::filesystem::create_directories(final_path.parent_path(), ec);
  if (ec) return fail("cannot create " + final_path.parent_path().string() + ": " + ec.message());
  // A fresh name each time, created exclusively: another writer of the same key (a thread, or
  // a second daemon sharing the root) never writes through this one's temporary.
  std::filesystem::path tmp;
  int fd = -1;
  for (int attempt = 0; fd < 0; ++attempt) {
    tmp = final_path.parent_path() / ("." + final_path.filename().string() + "." + random_hex() + ".tmp");
    fd = ::open(tmp.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0644);
    if (fd < 0 && (errno != EEXIST || attempt == 8)) return fail("cannot create " + tmp.string() + ": " + std::strerror(errno));
  }
  const std::uint8_t* p = bytes.data();
  std::size_t left = bytes.size();
  int err = 0;
  while (left > 0) {
    const ssize_t n = ::write(fd, p, left);
    if (n < 0 && errno == EINTR) continue;
    if (n <= 0) {
      err = n < 0 ? errno : EIO;
      break;
    }
    p += n;
    left -= std::size_t(n);
  }
  if (::close(fd) != 0 && err == 0) err = errno;
  if (err == 0 && ::rename(tmp.c_str(), final_path.c_str()) != 0) err = errno;
  if (err != 0) {
    ::unlink(tmp.c_str());
    return fail("cannot write " + final_path.string() + ": " + std::strerror(err));
  }
  return true;
}

}  // namespace palladion::render::delegate
