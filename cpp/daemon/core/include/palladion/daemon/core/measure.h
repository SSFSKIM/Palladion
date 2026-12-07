// The `measure` job (C1 FD3, FD14; owner K3): intrinsic sizes of equations and text,
// answered through the typesetting library (contract Y6) and cached by content under
// <cache root>/typeset/. Payload wire::MeasureRequest, reply wire::MeasureReply
// (schema/measure.fbs in cpp/daemon/ipc/).
#pragma once
#include <array>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <string_view>

#include "palladion/daemon/core/jobs.h"

namespace palladion::daemon {

// One item as the library takes it (PldTsRequest's fields for PLD_TS_MATH and PLD_TS_TEXT).
struct MeasureInput {
  std::uint32_t kind = 1;  // PLD_TS_MATH or PLD_TS_TEXT
  std::uint32_t flags = 0; // PLD_TS_TEXT_ITALIC
  std::uint32_t weight = 0;
  float wrap_width = 0.0f;
  std::string_view font;
  std::string_view source;
};

struct MeasureValue {
  std::int32_t status = 0;  // PLD_TS_*
  std::string message;
  float width = 0, height = 0, depth = 0;
  std::array<float, 4> ink{};
  friend bool operator==(const MeasureValue&, const MeasureValue&) = default;
};

using CacheKey = std::array<std::uint8_t, 32>;

// The entries of <cache root>/typeset/, one file per measured item:
// typeset/<first two hex digits>/<64 hex digits of the key>, a wire::TypesetCacheEntry.
// The key is BLAKE3-256 of the engine build id and the item's every field, so an entry
// is never read by another build. An entry appears by rename of a finished temporary
// file in the same directory, so a kill at any instant leaves either the whole entry
// or none; an entry that does not verify or names another key is a miss and is
// replaced. Temporary files a kill leaves behind (".<key>.<random>.tmp", created
// exclusively) are never read.
class TypesetCache {
 public:
  TypesetCache(std::filesystem::path dir, std::string_view build_id_hex);

  CacheKey key(const MeasureInput& input) const;
  std::filesystem::path path_of(const CacheKey& key) const;
  std::optional<MeasureValue> load(const CacheKey& key) const;
  // Throws JobError when the entry cannot be written.
  void store(const CacheKey& key, const MeasureValue& value) const;

 private:
  std::filesystem::path dir_;
  std::string build_id_;
};

// Test-only (palladiond --test-jobs installs one): called at each stage of every
// TypesetCache::store, so a test can stop the daemon at a chosen point of publication.
enum class StoreStage { BeforeWrite, Written, Renamed };
using StoreHook = void (*)(StoreStage stage, const std::filesystem::path& entry);
void set_store_hook(StoreHook hook) noexcept;

// Measures through the library, `inputs.size()` items in one call; throws JobError if
// the library refuses the batch as a whole.
std::vector<MeasureValue> measure_uncached(std::span<const MeasureInput> inputs);

void register_measure_job(JobRegistry& registry);

}  // namespace palladion::daemon
