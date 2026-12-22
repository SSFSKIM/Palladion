#include "palladion/render/delegate/frame_cache.h"

#include "palladion/render/delegate/frame_bound.h"

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <cstring>
#include <ctime>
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

// The file's bytes, when it is a regular file holding at least `min` and at most `max` (checked
// before anything is allocated for it). Opened non-blocking, so a FIFO or device under the name
// does not block the open; anything but a regular file is refused once opened.
bool read_bounded(const std::filesystem::path& path, std::size_t min, std::size_t max, std::vector<std::uint8_t>& out) {
  struct Fd {
    int fd;
    ~Fd() {
      if (fd >= 0) ::close(fd);
    }
  } f{::open(path.c_str(), O_RDONLY | O_NONBLOCK | O_CLOEXEC)};
  if (f.fd < 0) return false;
  struct stat st;
  if (::fstat(f.fd, &st) != 0 || !S_ISREG(st.st_mode)) return false;
  if (st.st_size < 0 || std::uint64_t(st.st_size) < min || std::uint64_t(st.st_size) > max) return false;
  out.resize(std::size_t(st.st_size));
  std::size_t got = 0;
  while (got < out.size()) {  // O_NONBLOCK does not apply to a regular file's reads
    const ssize_t n = ::pread(f.fd, out.data() + got, out.size() - got, off_t(got));
    if (n < 0 && errno == EINTR) continue;
    if (n <= 0) return false;
    got += std::size_t(n);
  }
  // When it was last served, for the cache's bound (frame_bound.h): through the open file, so one unlinked meanwhile is
  // served all the same, and once an hour, so a warm run does not write an inode for every frame. Failing is harmless.
  if (std::time(nullptr) - st.st_mtime > 3600) (void)::futimens(f.fd, nullptr);
  return true;
}

constexpr std::size_t kCheckAt = 112, kCheckBytes = 16;

void header_check(const std::uint8_t* h, std::uint8_t* out) {
  const ir::Hash c = ir::blake3(std::span<const std::uint8_t>(h, kCheckAt));
  std::memcpy(out, c.bytes.data(), kCheckBytes);
}

}  // namespace

FrameCache::FrameCache(const std::filesystem::path& frames, const ir::Hash& epoch, int level)
    : dir_(frames / epoch.hex().substr(0, 16)), level_(level) {}

std::filesystem::path FrameCache::path_of(const ir::Hash& key) const {
  const std::string hex = key.hex();
  return dir_ / hex.substr(0, 2) / (hex + ".frame");
}

std::vector<std::uint8_t> FrameCache::encode(const ir::Hash& key, std::uint32_t width, std::uint32_t height,
                                             std::span<const std::uint8_t> rgba8, WriteCost* cost) const {
  const std::span<const std::uint8_t> e = encode_scratch(key, width, height, rgba8, cost);
  return {e.begin(), e.end()};
}

std::span<const std::uint8_t> FrameCache::encode_scratch(const ir::Hash& key, std::uint32_t width, std::uint32_t height,
                                                         std::span<const std::uint8_t> rgba8, WriteCost* cost) const {
  using Clock = std::chrono::steady_clock;
  const auto ms = [](Clock::duration d) { return std::chrono::duration<double, std::milli>(d).count(); };
  const std::size_t bound = ZSTD_compressBound(rgba8.size());
  // The whole entry is made in this thread's scratch (the header, then the frame compressed
  // straight after it): no buffer of the bound's size is allocated or copied per entry.
  thread_local std::vector<std::uint8_t> scratch;
  if (scratch.size() < kHeaderBytes + bound) scratch.resize(kHeaderBytes + bound);
  const auto t0 = Clock::now();
  thread_local std::unique_ptr<ZSTD_CCtx, decltype(&ZSTD_freeCCtx)> cctx(ZSTD_createCCtx(), &ZSTD_freeCCtx);
  if (!cctx) throw std::runtime_error("zstd: no compression context");
  ZSTD_CCtx_reset(cctx.get(), ZSTD_reset_session_and_parameters);
  ZSTD_CCtx_setParameter(cctx.get(), ZSTD_c_compressionLevel, level_);
  ZSTD_CCtx_setParameter(cctx.get(), ZSTD_c_checksumFlag, 1);
  ZSTD_CCtx_setParameter(cctx.get(), ZSTD_c_contentSizeFlag, 1);
  const std::size_t n = ZSTD_compress2(cctx.get(), scratch.data() + kHeaderBytes, bound, rgba8.data(), rgba8.size());
  if (ZSTD_isError(n)) throw std::runtime_error(std::string("zstd: ") + ZSTD_getErrorName(n));
  const auto t1 = Clock::now();
  std::uint8_t* h = scratch.data();
  std::memset(h, 0, kHeaderBytes);
  std::memcpy(h, kMagic, 8);
  put32(h + 8, kVersion);
  put32(h + 12, kLayoutRgba8);
  put32(h + 16, width);
  put32(h + 20, height);
  put32(h + 24, kCodecZstd);
  std::memcpy(h + 32, key.bytes.data(), 32);
  const auto t2 = Clock::now();
  std::memcpy(h + 64, ir::blake3(rgba8).bytes.data(), 32);
  if (cost) {
    cost->zstd_ms += ms(t1 - t0);
    cost->hash_ms += ms(Clock::now() - t2);
  }
  put64(h + 96, rgba8.size());
  put64(h + 104, n);
  header_check(h, h + kCheckAt);
  return {scratch.data(), kHeaderBytes + n};
}

std::optional<std::vector<std::uint8_t>> FrameCache::decode(std::span<const std::uint8_t> e, const ir::Hash& key,
                                                            std::uint32_t width, std::uint32_t height,
                                                            bool verify_digest) {
  if (e.size() < kHeaderBytes) return std::nullopt;
  const std::uint8_t* h = e.data();
  std::uint8_t check[kCheckBytes];
  header_check(h, check);
  if (std::memcmp(check, h + kCheckAt, kCheckBytes) != 0) return std::nullopt;
  const std::uint64_t raw = std::uint64_t(width) * height * 4;
  if (std::memcmp(h, kMagic, 8) != 0 || get32(h + 8) != kVersion || get32(h + 12) != kLayoutRgba8 ||
      get32(h + 16) != width || get32(h + 20) != height || get32(h + 24) != kCodecZstd || get32(h + 28) != 0 ||
      std::memcmp(h + 32, key.bytes.data(), 32) != 0 || get64(h + 96) != raw ||
      get64(h + 104) != e.size() - kHeaderBytes)
    return std::nullopt;
  const std::span<const std::uint8_t> body = e.subspan(kHeaderBytes);
  // The body is exactly one zstd frame that states this content size (a stream that would
  // expand further is refused before any output is allocated beyond it) and carries a content
  // checksum: ZSTD_decompress verifies the checksum only when the frame has one, so a frame
  // without it would decode unverified. Only zstd's stable API is used here: the frame's magic
  // and the Content_Checksum_flag (bit 2 of the descriptor byte after it, RFC 8878 3.1.1.1.1)
  // are read directly, because a host whose default include path carries an older zstd.h
  // ahead of the locked one (the mini's /usr/local/include) would not see ZSTD_getFrameHeader.
  if (body.size() < 5 || get32(body.data()) != ZSTD_MAGICNUMBER || (body[4] & 0x04u) == 0 ||
      ZSTD_findFrameCompressedSize(body.data(), body.size()) != body.size() ||
      ZSTD_getFrameContentSize(body.data(), body.size()) != raw)
    return std::nullopt;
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
  const std::size_t raw_bytes = std::size_t(width) * height * 4;
  std::vector<std::uint8_t> bytes;
  if (!read_bounded(path_of(key), kHeaderBytes, kHeaderBytes + ZSTD_compressBound(raw_bytes), bytes))
    return std::nullopt;
  std::optional<std::vector<std::uint8_t>> raw = decode(bytes, key, width, height, verify_digest);
  if (!raw) return std::nullopt;
  return Entry{std::move(*raw), *digest(bytes)};
}

bool FrameCache::store(const ir::Hash& key, std::uint32_t width, std::uint32_t height,
                       std::span<const std::uint8_t> rgba8, std::string* error) const {
  const std::optional<std::filesystem::path> staged = stage(key, width, height, rgba8, error);
  return staged && publish(key, *staged, error);
}

std::optional<std::filesystem::path> FrameCache::stage(const ir::Hash& key, std::uint32_t width, std::uint32_t height,
                                                       std::span<const std::uint8_t> rgba8, std::string* error,
                                                       WriteCost* cost) const {
  auto fail = [&](std::string why) -> std::optional<std::filesystem::path> {
    if (error) *error = std::move(why);
    return std::nullopt;
  };
  if (rgba8.size() != std::size_t(width) * height * 4) return fail("the frame's bytes do not match its size");
  std::span<const std::uint8_t> bytes;
  try {
    bytes = encode_scratch(key, width, height, rgba8, cost);
  } catch (const std::exception& e) {
    return fail(e.what());
  }
  const auto written_from = std::chrono::steady_clock::now();
  struct Timed {  // the temporary's create and write, into `cost`, however stage() returns
    FrameCache::WriteCost* cost;
    std::chrono::steady_clock::time_point t0;
    ~Timed() {
      if (cost)
        cost->write_ms += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    }
  } timed{cost, written_from};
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
  if (err != 0) {
    ::unlink(tmp.c_str());
    return fail("cannot write " + tmp.string() + ": " + std::strerror(err));
  }
  return tmp;
}

bool FrameCache::publish(const ir::Hash& key, const std::filesystem::path& staged, std::string* error) const {
  const std::filesystem::path final_path = path_of(key);
  if (::rename(staged.c_str(), final_path.c_str()) != 0) {
    const int err = errno;
    ::unlink(staged.c_str());
    if (error) *error = "cannot publish " + final_path.string() + ": " + std::strerror(err);
    return false;
  }
  return true;
}

EntryWriter::EntryWriter(const FrameCache& cache, std::uint32_t width, std::uint32_t height,
                         std::function<bool(std::int64_t)> good, unsigned threads)
    : cache_(cache), width_(width), height_(height), good_(std::move(good)) {
  if (threads == 0) threads = std::max(1u, std::min(4u, std::max(1u, std::thread::hardware_concurrency()) / 2));
  depth_ = 2 * threads;
  cap_ = 2 * depth_;
  counts_.threads = threads;
  try {
    for (unsigned i = 0; i < threads; ++i) threads_.emplace_back([this] { work(); });
  } catch (...) {  // the ones started are stopped and joined before the error leaves
    {
      std::lock_guard<std::mutex> l(m_);
      closing_ = true;
    }
    ready_.notify_all();
    for (std::thread& t : threads_) t.join();
    throw;
  }
}

EntryWriter::~EntryWriter() { finish(false); }

void EntryWriter::push(std::int64_t frame, const ir::Hash& key, std::shared_ptr<const std::vector<std::uint8_t>> rgba8) {
  const std::size_t bytes = rgba8 ? rgba8->size() : 0;
  const std::uint8_t* first = rgba8 ? rgba8->data() : nullptr;
  push_item(frame, key, std::shared_ptr<const std::uint8_t>(std::move(rgba8), first), bytes, std::size_t(width_) * 4);
}

void EntryWriter::push(std::int64_t frame, const ir::Hash& key, std::shared_ptr<const std::uint8_t> top_row,
                       std::size_t row_bytes) {
  if (row_bytes < std::size_t(width_) * 4) throw std::invalid_argument("EntryWriter::push: rows shorter than the frame");
  const std::size_t bytes = height_ ? row_bytes * (height_ - 1) + std::size_t(width_) * 4 : 0;
  push_item(frame, key, std::move(top_row), bytes, row_bytes);
}

void EntryWriter::push_item(std::int64_t frame, const ir::Hash& key, std::shared_ptr<const std::uint8_t> data,
                            std::size_t bytes, std::size_t row_bytes) {
  // Only the waits on the writers count as push_wait (publication at the cap is publish_ms).
  const auto waited = [this](auto&& wait) {  // called with m_ held
    const auto t0 = std::chrono::steady_clock::now();
    wait();
    counts_.push_wait_ms += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
  };
  // Staged entries are bounded as well as queued ones (a stalled oldest entry would otherwise let
  // the other writers stage without limit): at the cap, the oldest is waited for and published or
  // dropped here, on the thread that asks good_.
  for (;;) {
    {
      std::unique_lock<std::mutex> l(m_);
      if (ended_ || stopped_ || closing_) return;
      if (slots_.size() < cap_) break;
      waited([&] { settled_.wait(l, [&] { return stopped_ || slots_.empty() || slots_.front().state != State::Writing; }); });
    }
    publish_ready();
  }
  std::unique_lock<std::mutex> l(m_);
  waited([&] { room_.wait(l, [&] { return ended_ || stopped_ || closing_ || queue_.size() < depth_; }); });
  if (ended_ || stopped_ || closing_) return;
  const std::uint64_t seq = next_++;
  slots_.push_back({frame, key, State::Writing, {}});
  queue_.push_back({seq, key, std::move(data), bytes, row_bytes});
  ready_.notify_one();
}

void EntryWriter::end_before(std::int64_t frame) {
  std::lock_guard<std::mutex> l(m_);
  if (ended_ || stopped_) return;
  ended_ = true;
  ++next_;
  slots_.push_back({frame, {}, State::End, {}});
  room_.notify_all();
}

bool EntryWriter::accepting() const {
  std::lock_guard<std::mutex> l(m_);
  return !ended_ && !stopped_;
}

void EntryWriter::work() {
  for (;;) {
    Item item;
    {
      std::unique_lock<std::mutex> l(m_);
      ready_.wait(l, [&] { return closing_ || stopped_ || !queue_.empty(); });
      if (queue_.empty()) return;  // closing or stopped, with nothing left to write
      item = std::move(queue_.front());
      queue_.pop_front();
      room_.notify_one();
    }
    std::string error;
    FrameCache::WriteCost cost;
    std::span<const std::uint8_t> rgba8(item.data.get(), item.bytes);
    const std::size_t tight = std::size_t(width_) * 4;
    std::optional<std::filesystem::path> tmp;
    try {
      if (item.row_bytes != tight) {
        // Rows of a GPU read buffer: the entry's are tightly packed (this thread's scratch, reused).
        thread_local std::vector<std::uint8_t> packed;
        packed.resize(tight * height_);
        for (std::uint32_t y = 0; y < height_; ++y)
          std::memcpy(packed.data() + y * tight, item.data.get() + y * item.row_bytes, tight);
        rgba8 = packed;
      }
      tmp = cache_.stage(item.key, width_, height_, rgba8, &error, &cost);
    } catch (const std::exception& e) {  // the scratch's allocation: a failed entry, as stage's own
      error = e.what();
    }
    item.data.reset();  // the pixels go back (a read buffer, to its renderer) as soon as they are encoded
    std::lock_guard<std::mutex> l(m_);
    counts_.writers.hash_ms += cost.hash_ms;
    counts_.writers.zstd_ms += cost.zstd_ms;
    counts_.writers.write_ms += cost.write_ms;
    if (stopped_) {  // its slot is gone: nothing of it is published
      if (tmp) ::unlink(tmp->c_str());
      continue;
    }
    Slot& slot = slots_[std::size_t(item.seq - base_)];
    if (tmp) {
      slot.state = State::Staged;
      slot.staged = std::move(*tmp);
    } else {
      slot.state = State::Failed;
      fail_locked(error);
    }
    settled_.notify_all();
  }
}

void EntryWriter::fail_locked(const std::string& why) {
  if (counts_.errors++ == 0) counts_.first_error = why;
}

void EntryWriter::stop() {
  std::lock_guard<std::mutex> l(m_);
  stopped_ = true;
  queue_.clear();
  for (const Slot& s : slots_)
    if (s.state == State::Staged) ::unlink(s.staged.c_str());
  base_ += slots_.size();
  slots_.clear();
  ready_.notify_all();
  room_.notify_all();
  settled_.notify_all();
}

void EntryWriter::publish_ready() {
  struct Timed {
    EntryWriter* w;
    std::chrono::steady_clock::time_point t0 = std::chrono::steady_clock::now();
    ~Timed() {
      const double d = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
      std::lock_guard<std::mutex> l(w->m_);
      w->counts_.publish_ms += d;
    }
  } timed{this};
  for (;;) {
    Slot slot;
    {
      std::lock_guard<std::mutex> l(m_);
      if (stopped_ || slots_.empty() || slots_.front().state == State::Writing) return;
      slot = std::move(slots_.front());
      slots_.pop_front();
      ++base_;
    }
    // The gate first, even for an entry that failed to stage: a frame not known good ends
    // publication whether or not its own entry exists.
    if (slot.state == State::End || (good_ && !good_(slot.frame))) {
      if (slot.state == State::Staged) ::unlink(slot.staged.c_str());
      stop();
      return;
    }
    if (slot.state == State::Failed) continue;  // counted when it failed; the next one still may go
    std::string error;
    std::error_code gone;
    const std::uint64_t bytes = std::filesystem::file_size(slot.staged, gone);
    const bool ok = cache_.publish(slot.key, slot.staged, &error);
    std::lock_guard<std::mutex> l(m_);
    if (ok) {
      ++counts_.published;
      frame_cache_grew(cache_.dir().parent_path(), gone ? 0 : bytes);
    } else {
      fail_locked(error);
    }
  }
}

void EntryWriter::finish(bool publish) {
  {
    std::lock_guard<std::mutex> l(m_);
    if (finished_) return;
    finished_ = true;
    closing_ = true;
  }
  ready_.notify_all();
  room_.notify_all();
  const auto t0 = std::chrono::steady_clock::now();
  for (std::thread& t : threads_) t.join();
  threads_.clear();
  {
    std::lock_guard<std::mutex> l(m_);
    counts_.finish_wait_ms += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
  }
  if (publish) publish_ready();
  stop();  // nothing of it is left staged
}

EntryWriter::Counts EntryWriter::counts() const {
  std::lock_guard<std::mutex> l(m_);
  return counts_;
}

}  // namespace palladion::render::delegate
