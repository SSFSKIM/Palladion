// The `measure` job (C1 FD3, FD14; owner K3): intrinsic sizes of equations and text,
// answered through the typesetting library (contract Y6) and cached by content under
// <cache root>/typeset/; on request, a result's structure too (K3.g). Payload
// wire::MeasureRequest, reply wire::MeasureReply (schema/measure.fbs in cpp/daemon/ipc/).
#pragma once
#include <array>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "palladion/daemon/core/jobs.h"
#include "palladion/daemon/wire/measure_generated.h"

namespace palladion::daemon {

// One item as the library takes it (PldTsRequest's fields for PLD_TS_MATH, PLD_TS_TEXT and
// PLD_TS_TEX).
struct MeasureInput {
  std::uint32_t kind = 1;  // PLD_TS_MATH, PLD_TS_TEXT or PLD_TS_TEX; 0 for a wire kind the job does not take
  std::uint32_t flags = 0; // PLD_TS_TEXT_ITALIC
  std::uint32_t weight = 0;
  float wrap_width = 0.0f;
  std::string_view font;
  std::string_view source;
  bool structure = false;  // also return the result's structure (wire::MeasureItem.structure)
  std::string_view environment;            // PLD_TS_TEX: the environment as Manim writes it
  std::span<const std::uint32_t> markers;  // PLD_TS_TEX: sorted byte offsets of Manim's group markers
  std::uint32_t wire_kind = 0;             // the request's wire kind, named when it maps to no library kind
};

// The library kind a wire kind is measured as, by an explicit table (Math -> PLD_TS_MATH,
// Text -> PLD_TS_TEXT, TexParagraph -> PLD_TS_TEX; the wire's and the library's numbers
// differ: the library's 3 is PLD_TS_LAYOUT); nullopt for a wire kind it does not list.
std::optional<std::uint32_t> library_kind(wire::MeasureKind kind);

// A result's structure, as wire::MeasureStructure holds it (its comments are the
// contract): the syntax nodes and the items in the library's order, kinds interned.
struct MeasureStructure {
  std::vector<std::string> kinds;
  std::vector<wire::SyntaxNode> nodes;
  std::vector<wire::MeasuredItem> items;
  // Bit for bit: the wire structs' bytes (their padding is zeroed by construction).
  friend bool operator==(const MeasureStructure& a, const MeasureStructure& b);
};

struct MeasureValue {
  std::int32_t status = 0;  // PLD_TS_*
  std::string message;
  float width = 0, height = 0, depth = 0;
  std::array<float, 4> ink{};
  std::optional<MeasureStructure> structure;  // on success, when the input asked for it
  friend bool operator==(const MeasureValue&, const MeasureValue&) = default;
};

// Why `v` cannot be the answer to `in` (empty when it can): a structure present exactly
// when `in` asked for it and `v` succeeded; counts within the library's index space;
// every parent an earlier node (the root, node 0, has none); every kind, item node and
// source range inside its table or source, or unknown in the header's form (0xFFFFFFFF;
// in both ends, for a range); an uninked item's ink zero, an inked one's finite and
// ordered (x0 <= x1, y0 <= y1); a rectangle inked; a Tex paragraph's items each on a line,
// in display order (lines never go up), with a tree, and every other kind's on none. A cached
// entry that fails it
// is a miss; a library result that fails it fails the job.
std::string check_value(const MeasureInput& in, const MeasureValue& v);

using CacheKey = std::array<std::uint8_t, 32>;

// The entries of <cache root>/typeset/, one file per measured item and kind of answer:
// typeset/<first two hex digits>/<64 hex digits of the key>, a wire::TypesetCacheEntry.
// The key is BLAKE3-256 of the engine build id and the item's every field, so an entry
// is never read by another build. A Tex paragraph (PLD_TS_TEX) is keyed in domains of its
// own over what its result depends on: the build id, its source, environment and markers
// (Tex("fi") and Tex("f", "i") share a source and differ in a marker, and set different
// glyphs); its plain and structured answers are two domains again, so neither entry is
// ever written under the other's key. An item without the structure flag has the key it
// had before the flag existed, and its entry holds no structure; with the flag it has a
// key of its own (another domain string over the same fields) whose entry holds the
// structure. Two keys rather than one entry for both, so that an answer without the
// structure reads, verifies and computes no more than it did before: the structure is
// most of an entry's bytes, and its signatures and ink boxes cost work of their own. An entry appears by rename of a finished temporary
// file in the same directory, so a kill at any instant leaves either the whole entry
// or none; an entry that does not verify or names another key is a miss and is
// replaced. Temporary files a kill leaves behind (".<key>.<random>.tmp", created
// exclusively) are never read.
class TypesetCache {
 public:
  TypesetCache(std::filesystem::path dir, std::string_view build_id_hex);

  CacheKey key(const MeasureInput& input) const;
  std::filesystem::path path_of(const CacheKey& key) const;
  // The entry under `key`, when it verifies, names `key` and answers `input`
  // (check_value); nullopt otherwise.
  std::optional<MeasureValue> load(const CacheKey& key, const MeasureInput& input) const;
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

// What the library's own tool reports of an item beside its structure, which the reply does
// not carry: its outline's glyph id (PLD_TS_NONE for a shape or an assembly) and font
// (PostScript name; empty for a shape or an assembly), from PldTsOutline; and, when asked,
// its outline resource as item_outline writes it and the item's transform (PldTsItem), for
// evidence over a corpus.
struct ItemFace {
  std::uint32_t glyph = 0;
  std::string font;
  std::vector<std::uint8_t> outline;
  std::array<float, 6> transform{};
};

// Measures through the library, `inputs.size()` items in one call, with the structure
// of each successful item that asks for it; throws JobError if the library refuses the
// batch as a whole, or returns a structure check_value refuses. With `faces`, also each
// item's face (with its outline and transform when `outlines`), in the structure's item order, for
// every item given a structure (empty for the others).
std::vector<MeasureValue> measure_uncached(std::span<const MeasureInput> inputs,
                                           std::vector<std::vector<ItemFace>>* faces = nullptr,
                                           bool outlines = false);

// A request item as the job reads it; its views point into `item`.
MeasureInput measure_input(const wire::MeasureItem& item);

// The job's answer to an item of a kind it does not take (a wire kind library_kind does not
// list), which never reaches the library and is never cached, naming the wire kind; nullopt for
// the kinds it takes.
std::optional<MeasureValue> refused_kind(const MeasureInput& in);

// Gives the library the font files that `in` names, from the blob store at `blobs` (font_files.h), before it
// is measured: nullopt, or the answer to an item one of whose files is not to be had, naming it.
std::optional<MeasureValue> refused_font(const MeasureInput& in, const std::filesystem::path& blobs);

// A wire::MeasureReply of `values`, in order, each result built as the job builds it; when
// `structured` (some item of the request asked for its structure), refused with the job's
// JobError at the item where it passes what one message can carry, as the job refuses it
// (the job builds its reply as it measures; pld-measure, the job without the daemon, after).
std::vector<std::uint8_t> encode_reply(std::span<const MeasureValue> values, bool structured);

void register_measure_job(JobRegistry& registry);

/// The typesetting library's ABI version against the header this program was built with:
/// empty when they agree, else a message naming both. A program that links the library
/// (palladiond, pld-measure) refuses to start on a mismatch.
std::string typeset_abi_mismatch();

}  // namespace palladion::daemon
