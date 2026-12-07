#include "palladion/daemon/core/measure.h"

#include <blake3.h>
#include <fcntl.h>
#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <bit>
#include <cerrno>
#include <cstring>
#include <fstream>
#include <memory>
#include <iterator>
#include <random>
#include <system_error>

#include "palladion/daemon/core/build_id.h"
#include "palladion_typeset.h"

namespace palladion::daemon {
namespace {

namespace wire = palladion::daemon::wire;

// Library calls per chunk: entries of a long request reach the cache as it goes, so a
// kill keeps what was finished.
constexpr std::size_t kChunk = 64;

void put_u32(blake3_hasher& h, std::uint32_t v) {
  const std::uint8_t b[4] = {static_cast<std::uint8_t>(v), static_cast<std::uint8_t>(v >> 8),
                             static_cast<std::uint8_t>(v >> 16), static_cast<std::uint8_t>(v >> 24)};
  blake3_hasher_update(&h, b, 4);
}

void put_bytes(blake3_hasher& h, std::string_view s) {
  put_u32(h, static_cast<std::uint32_t>(s.size()));
  blake3_hasher_update(&h, s.data(), s.size());
}

flatbuffers::Offset<wire::MeasureResult> build_result(flatbuffers::FlatBufferBuilder& fbb, const MeasureValue& v) {
  const wire::Ink ink(v.ink[0], v.ink[1], v.ink[2], v.ink[3]);
  const auto message = fbb.CreateString(v.message.data(), v.message.size());  // may hold U+0000
  return wire::CreateMeasureResult(fbb, v.status, message, v.width, v.height, v.depth, &ink);
}

MeasureValue read_result(const wire::MeasureResult& r) {
  MeasureValue v;
  v.status = r.status();
  v.message = r.message() ? r.message()->str() : std::string();
  v.width = r.width();
  v.height = r.height();
  v.depth = r.depth();
  if (const wire::Ink* ink = r.ink()) v.ink = {ink->x0(), ink->y0(), ink->x1(), ink->y1()};
  return v;
}

std::string_view view(const flatbuffers::String* s) { return s ? s->string_view() : std::string_view(); }

std::atomic<StoreHook> g_store_hook{nullptr};

std::string random_hex() {
  thread_local std::mt19937_64 rng(std::random_device{}() ^ (static_cast<std::uint64_t>(::getpid()) << 32));
  const std::uint64_t v = rng();
  return to_hex(std::span(reinterpret_cast<const std::uint8_t*>(&v), sizeof v));
}

}  // namespace

TypesetCache::TypesetCache(std::filesystem::path dir, std::string_view build_id_hex)
    : dir_(std::move(dir)), build_id_(build_id_hex) {}

CacheKey TypesetCache::key(const MeasureInput& in) const {
  blake3_hasher h;
  blake3_hasher_init(&h);
  put_bytes(h, "palladion.typeset-cache/1");
  put_bytes(h, build_id_);
  put_u32(h, in.kind);
  put_u32(h, in.flags);
  put_u32(h, in.weight);
  put_u32(h, std::bit_cast<std::uint32_t>(in.wrap_width));
  put_bytes(h, in.font);
  put_bytes(h, in.source);
  CacheKey key;
  blake3_hasher_finalize(&h, key.data(), key.size());
  return key;
}

std::filesystem::path TypesetCache::path_of(const CacheKey& key) const {
  const std::string hex = to_hex(key);
  return dir_ / hex.substr(0, 2) / hex;
}

std::optional<MeasureValue> TypesetCache::load(const CacheKey& key) const {
  std::ifstream in(path_of(key), std::ios::binary);
  if (!in) return std::nullopt;
  const std::vector<std::uint8_t> bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
  if (!ipc::verify_root<wire::TypesetCacheEntry>(bytes)) return std::nullopt;
  const auto* entry = flatbuffers::GetRoot<wire::TypesetCacheEntry>(bytes.data());
  if (!entry->key() || entry->key()->size() != key.size() ||
      !std::equal(key.begin(), key.end(), entry->key()->begin()) || !entry->result()) {
    return std::nullopt;
  }
  return read_result(*entry->result());
}

void TypesetCache::store(const CacheKey& key, const MeasureValue& value) const {
  flatbuffers::FlatBufferBuilder fbb;
  const auto key_vec = fbb.CreateVector(key.data(), key.size());
  const auto result = build_result(fbb, value);
  fbb.Finish(wire::CreateTypesetCacheEntry(fbb, key_vec, result));

  const std::filesystem::path final_path = path_of(key);
  std::error_code ec;
  std::filesystem::create_directories(final_path.parent_path(), ec);
  if (ec) throw JobError("cannot create " + final_path.parent_path().native() + ": " + ec.message());
  const StoreHook hook = g_store_hook.load();
  if (hook) hook(StoreStage::BeforeWrite, final_path);

  // A fresh name each time, created exclusively: a temporary a killed daemon left (even
  // one of an earlier process with this pid) is never reused or written through.
  std::filesystem::path tmp;
  int fd = -1;
  for (int attempt = 0; fd < 0; ++attempt) {
    tmp = final_path.parent_path() / ("." + final_path.filename().native() + "." + random_hex() + ".tmp");
    fd = ::open(tmp.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0644);
    if (fd < 0 && (errno != EEXIST || attempt == 8)) {
      throw JobError("cannot create " + tmp.native() + ": " + std::strerror(errno));
    }
  }
  const std::uint8_t* p = fbb.GetBufferPointer();
  std::size_t left = fbb.GetSize();
  int error = 0;
  while (left > 0 && error == 0) {
    const ssize_t n = ::write(fd, p, left);
    if (n < 0 && errno == EINTR) continue;
    if (n <= 0) {
      error = n < 0 ? errno : EIO;
      break;
    }
    p += n;
    left -= static_cast<std::size_t>(n);
  }
  if (::close(fd) != 0 && error == 0) error = errno;
  if (error != 0) {
    ::unlink(tmp.c_str());
    throw JobError("cannot write " + tmp.native() + ": " + std::strerror(error));
  }
  if (hook) hook(StoreStage::Written, final_path);
  if (::rename(tmp.c_str(), final_path.c_str()) != 0) {
    const int e = errno;
    ::unlink(tmp.c_str());
    throw JobError("cannot rename " + tmp.native() + ": " + std::strerror(e));
  }
  if (hook) hook(StoreStage::Renamed, final_path);
}

void set_store_hook(StoreHook hook) noexcept { g_store_hook.store(hook); }

std::vector<MeasureValue> measure_uncached(std::span<const MeasureInput> inputs) {
  std::vector<PldTsRequest> requests(inputs.size());
  for (std::size_t i = 0; i < inputs.size(); ++i) {
    const MeasureInput& in = inputs[i];
    PldTsRequest& r = requests[i];
    std::memset(&r, 0, sizeof r);
    r.kind = in.kind;
    r.flags = in.flags;
    r.source = {in.source.data(), in.source.size()};
    r.font = {in.font.data(), in.font.size()};
    r.weight = in.weight;
    r.wrap_width = in.wrap_width;
  }
  PldTsResults* raw = nullptr;
  const std::int32_t status = pld_typeset(requests.data(), requests.size(), &raw);
  // Owned from here, so nothing below that throws leaks the arena (Y6's deleter).
  const std::unique_ptr<PldTsResults, decltype(&pld_typeset_free)> results(raw, &pld_typeset_free);
  if (status != PLD_TS_OK || results == nullptr) {
    throw JobError("the typesetting library refused the batch (status " + std::to_string(status) + ")");
  }
  std::vector<MeasureValue> out(inputs.size());
  for (std::size_t i = 0; i < inputs.size(); ++i) {
    const PldTsResult& r = results->results[i];
    MeasureValue& v = out[i];
    v.status = r.status;
    v.message.assign(r.message.ptr ? r.message.ptr : "", r.message.len);
    if (r.status == PLD_TS_OK) {
      v.width = r.content.width;
      v.height = r.content.height;
      v.depth = r.content.depth;
      v.ink = {r.content.ink[0], r.content.ink[1], r.content.ink[2], r.content.ink[3]};
    }
  }
  return out;
}

void register_measure_job(JobRegistry& registry) {
  registry.add_flatbuffer<wire::MeasureRequest>("measure", Replay::Yes, [](const JobRequest& q) {
    if (q.roots.cache.empty()) throw JobError("measure needs a cache root (Roots.cache)");
    const TypesetCache cache(q.roots.cache / "typeset", q.build_id);
    const auto* request = flatbuffers::GetRoot<wire::MeasureRequest>(q.payload.data());
    const std::size_t n = request->items() ? request->items()->size() : 0;

    std::vector<MeasureInput> inputs(n);
    std::vector<CacheKey> keys(n);
    std::vector<std::optional<MeasureValue>> values(n);
    std::vector<std::size_t> misses;
    for (std::size_t i = 0; i < n; ++i) {
      const wire::MeasureItem* item = request->items()->Get(i);
      MeasureInput& in = inputs[i];
      in.kind = static_cast<std::uint32_t>(item->kind());
      in.flags = item->italic() ? PLD_TS_TEXT_ITALIC : 0u;
      in.weight = item->weight();
      in.wrap_width = item->wrap_width();
      in.font = view(item->font());
      in.source = view(item->source());
      if (in.kind != PLD_TS_MATH && in.kind != PLD_TS_TEXT) {
        values[i] = MeasureValue{PLD_TS_ERR_INVALID, "measure takes Math and Text items", 0, 0, 0, {}};
        continue;
      }
      keys[i] = cache.key(in);
      values[i] = cache.load(keys[i]);
      if (!values[i]) misses.push_back(i);
    }
    for (std::size_t start = 0; start < misses.size(); start += kChunk) {
      const std::size_t count = std::min(kChunk, misses.size() - start);
      std::vector<MeasureInput> batch(count);
      for (std::size_t k = 0; k < count; ++k) batch[k] = inputs[misses[start + k]];
      std::vector<MeasureValue> measured = measure_uncached(batch);
      for (std::size_t k = 0; k < count; ++k) {
        const std::size_t i = misses[start + k];
        // A caught library bug is not a property of the input: measure it again next time.
        if (measured[k].status != PLD_TS_ERR_INTERNAL) cache.store(keys[i], measured[k]);
        values[i] = std::move(measured[k]);
      }
    }

    flatbuffers::FlatBufferBuilder fbb;
    std::vector<flatbuffers::Offset<wire::MeasureResult>> results;
    results.reserve(n);
    for (const auto& v : values) results.push_back(build_result(fbb, *v));
    fbb.Finish(wire::CreateMeasureReplyDirect(fbb, &results));
    JobReply reply;
    reply.payload.assign(fbb.GetBufferPointer(), fbb.GetBufferPointer() + fbb.GetSize());
    return reply;
  });
}

}  // namespace palladion::daemon
