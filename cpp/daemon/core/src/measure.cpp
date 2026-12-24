#include "palladion/daemon/core/measure.h"

#include <blake3.h>
#include <fcntl.h>
#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <bit>
#include <cerrno>
#include <cmath>
#include <cstring>
#include <memory>
#include <random>
#include <system_error>
#include <unordered_map>
#include <utility>

#include "palladion/daemon/core/build_id.h"
#include "palladion/daemon/core/font_files.h"
#include "palladion/daemon/core/item_outline.h"
#include "palladion/ir/container.h"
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

// The reply's budget: a message frame less what the Result around the payload takes
// (its table, request id, status, an empty message, the payload's length and padding,
// the Message and its identifier: under 200 bytes), with room to spare. A reply past it
// is refused here, naming the item, rather than replaced by the server's anonymous
// "larger than a frame" error.
constexpr std::size_t kReplyBudget = ipc::kMaxMessageBytes - 1024;

// What is built so far of a reply of `n` results, and the vector of their offsets still to
// come, against the budget; refused naming request item `i`, whose result `v` was built last.
void check_reply_budget(const flatbuffers::FlatBufferBuilder& fbb, std::size_t n, std::size_t i, const MeasureValue& v) {
  if (fbb.GetSize() + 4 * (n + 1) <= kReplyBudget) return;
  throw JobError("measure: the reply passes what one message can carry (" + std::to_string(ipc::kMaxMessageBytes) +
                 " bytes) at request item " + std::to_string(i) +
                 (v.structure ? " (its structure holds " + std::to_string(v.structure->items.size()) +
                                    " items); ask for fewer items, or for the structure of fewer"
                              : "; ask for fewer items, or for the structure of fewer"));
}

flatbuffers::Offset<wire::MeasureResult> build_result(flatbuffers::FlatBufferBuilder& fbb, const MeasureValue& v) {
  const wire::Ink ink(v.ink[0], v.ink[1], v.ink[2], v.ink[3]);
  flatbuffers::Offset<wire::MeasureStructure> structure;
  if (v.structure) {
    const MeasureStructure& st = *v.structure;
    std::vector<flatbuffers::Offset<flatbuffers::String>> kinds;
    kinds.reserve(st.kinds.size());
    for (const std::string& k : st.kinds) kinds.push_back(fbb.CreateString(k.data(), k.size()));
    const auto kinds_vec = fbb.CreateVector(kinds);
    const auto nodes_vec = fbb.CreateVectorOfStructs(st.nodes.data(), st.nodes.size());
    const auto items_vec = fbb.CreateVectorOfStructs(st.items.data(), st.items.size());
    structure = wire::CreateMeasureStructure(fbb, kinds_vec, nodes_vec, items_vec);
  }
  const auto message = fbb.CreateString(v.message.data(), v.message.size());  // may hold U+0000
  // A null `structure` adds no field: a result without one is the bytes it was before
  // the field existed.
  return wire::CreateMeasureResult(fbb, v.status, message, v.width, v.height, v.depth, &ink, structure);
}

// The value an entry holds, or nullopt when its kind table could not have been written by
// the daemon: each kind is a string of its own, so their lengths sum to less than the
// entry's size (checked before any is copied, as a verified buffer may point many
// entries at one string).
std::optional<MeasureValue> read_result(const wire::MeasureResult& r, std::size_t entry_size) {
  MeasureValue v;
  v.status = r.status();
  v.message = r.message() ? r.message()->str() : std::string();
  v.width = r.width();
  v.height = r.height();
  v.depth = r.depth();
  if (const wire::Ink* ink = r.ink()) v.ink = {ink->x0(), ink->y0(), ink->x1(), ink->y1()};
  if (const wire::MeasureStructure* st = r.structure()) {
    MeasureStructure& out = v.structure.emplace();
    if (st->kinds()) {
      std::size_t total = 0;
      for (const flatbuffers::String* k : *st->kinds()) {
        total += k->size();
        if (total >= entry_size) return std::nullopt;
      }
      for (const flatbuffers::String* k : *st->kinds()) out.kinds.push_back(k->str());
    }
    if (st->nodes()) {
      for (const wire::SyntaxNode* n : *st->nodes()) out.nodes.push_back(*n);
    }
    if (st->items()) {
      for (const wire::MeasuredItem* it : *st->items()) out.items.push_back(*it);
    }
  }
  return v;
}

// The item's ink box as the library reports it (PldTsItem.ink), or nullopt when it is
// NaN in all four, the library's mark of an item that draws nothing.
std::optional<wire::Ink> item_ink(const PldTsItem& item) {
  const float* k = item.ink;
  const int nans = std::isnan(k[0]) + std::isnan(k[1]) + std::isnan(k[2]) + std::isnan(k[3]);
  if (nans == 4) return std::nullopt;
  if (nans != 0) throw JobError("the typesetting library returned an item whose ink box is NaN in part");
  return wire::Ink(k[0], k[1], k[2], k[3]);
}

using Signature = std::array<std::uint8_t, 32>;

// What the reply says of an item's outline, read from its outline resource as the build
// writes it (item_outline): its shape signature, BLAKE3-256 of those bytes, and whether
// those bytes are a plain rectangle.
struct OutlineFacts {
  Signature signature;
  bool rectangle;
};

OutlineFacts outline_facts(const PldTsResults& results, const PldTsItem& item) {
  const std::vector<std::uint8_t> bytes = item_outline(results, item);
  blake3_hasher h;
  blake3_hasher_init(&h);
  blake3_hasher_update(&h, bytes.data(), bytes.size());
  OutlineFacts facts;
  blake3_hasher_finalize(&h, facts.signature.data(), facts.signature.size());
  facts.rectangle = outline_is_rectangle(bytes);
  return facts;
}

// One successful item's structure, read from the library's result.
MeasureStructure structure_of(const PldTsResults& results, const PldTsContent& content) {
  MeasureStructure st;
  std::unordered_map<std::string_view, std::uint32_t> kind_index;
  st.nodes.reserve(content.syntax_count);
  for (std::size_t i = 0; i < content.syntax_count; ++i) {
    const PldTsSyntaxNode& n = content.syntax[i];
    const std::string_view kind(n.kind.ptr ? n.kind.ptr : "", n.kind.len);
    auto [it, fresh] = kind_index.try_emplace(kind, static_cast<std::uint32_t>(st.kinds.size()));
    if (fresh) st.kinds.emplace_back(kind);
    st.nodes.emplace_back(n.parent, n.source_start, n.source_end, it->second);
  }
  // Many items share an outline (one glyph used again): each is written and read once.
  std::unordered_map<std::uint32_t, OutlineFacts> outlines;
  st.items.reserve(content.item_count);
  for (std::size_t i = 0; i < content.item_count; ++i) {
    const PldTsItem& item = content.items[i];
    if (item.outline >= results.outline_count) {
      throw JobError("the typesetting library returned an item whose outline " + std::to_string(item.outline) +
                     " is not in its table of " + std::to_string(results.outline_count));
    }
    auto facts = outlines.find(item.outline);
    if (facts == outlines.end()) facts = outlines.emplace(item.outline, outline_facts(results, item)).first;
    const std::optional<wire::Ink> ink = item_ink(item);
    st.items.emplace_back(item.node, item.source_start, item.source_end, item.transform[4], item.transform[5],
                          (item.flags & PLD_TS_ITEM_RULE) != 0, facts->second.rectangle, ink.has_value(),
                          ink.value_or(wire::Ink()),
                          flatbuffers::span<const std::uint8_t, 32>(facts->second.signature), item.line);
  }
  return st;
}

std::string_view view(const flatbuffers::String* s) { return s ? s->string_view() : std::string_view(); }

std::atomic<StoreHook> g_store_hook{nullptr};

std::string random_hex() {
  thread_local std::mt19937_64 rng(std::random_device{}() ^ (static_cast<std::uint64_t>(::getpid()) << 32));
  const std::uint64_t v = rng();
  return to_hex(std::span(reinterpret_cast<const std::uint8_t*>(&v), sizeof v));
}

bool range_ok(std::uint32_t start, std::uint32_t end, std::size_t source_size) {
  if (start == PLD_TS_NONE || end == PLD_TS_NONE) return start == end;
  return start <= end && end <= source_size;
}

}  // namespace

bool operator==(const MeasureStructure& a, const MeasureStructure& b) {
  auto same = [](const auto& x, const auto& y) {
    return x.size() == y.size() && (x.empty() || std::memcmp(x.data(), y.data(), x.size() * sizeof x[0]) == 0);
  };
  return a.kinds == b.kinds && same(a.nodes, b.nodes) && same(a.items, b.items);
}

std::string check_value(const MeasureInput& in, const MeasureValue& v) {
  const bool expected = in.structure && v.status == PLD_TS_OK;
  if (v.structure.has_value() != expected) {
    return expected ? "no structure where one was asked for" : "a structure where none was asked for";
  }
  if (!v.structure) return {};
  const MeasureStructure& st = *v.structure;
  if (st.nodes.size() >= PLD_TS_NONE || st.items.size() >= PLD_TS_NONE || st.kinds.size() >= PLD_TS_NONE) {
    return "more nodes, items or kinds than the library can index";
  }
  if (in.kind == PLD_TS_TEXT && !st.nodes.empty()) return "syntax nodes in a text result";
  if (in.kind == PLD_TS_TEX && !st.items.empty() && st.nodes.empty()) return "a Tex paragraph's items with no tree";
  for (std::size_t i = 0; i < st.nodes.size(); ++i) {
    const wire::SyntaxNode& n = st.nodes[i];
    const std::string at = "syntax node " + std::to_string(i);
    if (i == 0 ? n.parent() != PLD_TS_NONE : n.parent() >= i) return at + " does not name an earlier node as its parent";
    if (n.kind() >= st.kinds.size()) return at + " names no kind";
    if (!range_ok(n.source_start(), n.source_end(), in.source.size())) return at + " has a range outside its source";
  }
  for (std::size_t i = 0; i < st.items.size(); ++i) {
    const wire::MeasuredItem& it = st.items[i];
    const std::string at = "item " + std::to_string(i);
    if (it.node() != PLD_TS_NONE && it.node() >= st.nodes.size()) return at + " names no syntax node";
    if (!range_ok(it.source_start(), it.source_end(), in.source.size())) return at + " has a range outside its source";
    if (in.kind == PLD_TS_TEX) {
      // Display order: line by line from the top.
      if (it.line() == PLD_TS_NONE) return at + " of a Tex paragraph has no line";
      if (i > 0 && it.line() < st.items[i - 1].line()) return at + " is on a line above the item before it";
    } else if (it.line() != PLD_TS_NONE) {
      return at + " has a line outside a Tex paragraph";
    }
    const wire::Ink& k = it.ink();
    if (!it.inked() && (k.x0() != 0 || k.y0() != 0 || k.x1() != 0 || k.y1() != 0)) return at + " is uninked with an ink box";
    if (it.rectangle() && !it.inked()) return at + " is a rectangle with no ink";
    if (it.inked() && !(std::isfinite(k.x0()) && std::isfinite(k.y0()) && std::isfinite(k.x1()) &&
                        std::isfinite(k.y1()) && k.x0() <= k.x1() && k.y0() <= k.y1())) {
      return at + " has an ink box that is not finite or not ordered";
    }
  }
  return {};
}

TypesetCache::TypesetCache(std::filesystem::path dir, std::string_view build_id_hex)
    : dir_(std::move(dir)), build_id_(build_id_hex) {}

CacheKey TypesetCache::key(const MeasureInput& in) const {
  blake3_hasher h;
  blake3_hasher_init(&h);
  if (in.kind == PLD_TS_TEX) {
    // What a Tex paragraph's result depends on, and nothing else (the text fields are not
    // read for it): its markers are an input, so Tex("fi") and Tex("f", "i") never share
    // an entry, and its plain and structured answers never share a key.
    put_bytes(h, in.structure ? "palladion.typeset-cache/tex/structure/1" : "palladion.typeset-cache/tex/1");
    put_bytes(h, build_id_);
    put_bytes(h, in.source);
    put_bytes(h, in.environment);
    put_u32(h, static_cast<std::uint32_t>(in.markers.size()));
    for (const std::uint32_t m : in.markers) put_u32(h, m);
    CacheKey key;
    blake3_hasher_finalize(&h, key.data(), key.size());
    return key;
  }
  // An answer with the structure has a key of its own; one without keeps the key it had
  // before the structure existed, so its entries are those it always read.
  put_bytes(h, in.structure ? "palladion.typeset-cache/structure/1" : "palladion.typeset-cache/1");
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

std::optional<MeasureValue> TypesetCache::load(const CacheKey& key, const MeasureInput& input) const {
  std::string error;
  const std::optional<std::vector<std::uint8_t>> read = ir::read_file(path_of(key), error);
  if (!read) return std::nullopt;
  const std::vector<std::uint8_t>& bytes = *read;
  if (!ipc::verify_root<wire::TypesetCacheEntry>(bytes)) return std::nullopt;
  const auto* entry = flatbuffers::GetRoot<wire::TypesetCacheEntry>(bytes.data());
  if (!entry->key() || entry->key()->size() != key.size() ||
      !std::equal(key.begin(), key.end(), entry->key()->begin()) || !entry->result()) {
    return std::nullopt;
  }
  std::optional<MeasureValue> v = read_result(*entry->result(), bytes.size());
  if (!v || !check_value(input, *v).empty()) return std::nullopt;
  return v;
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

std::string typeset_abi_mismatch() {
  const std::uint32_t linked = pld_typeset_abi_version();
  if (linked == PLD_TS_ABI_VERSION) return {};
  return "the typesetting library linked is ABI version " + std::to_string(linked) +
         ", and this program was built against version " + std::to_string(PLD_TS_ABI_VERSION);
}

std::vector<MeasureValue> measure_uncached(std::span<const MeasureInput> inputs,
                                           std::vector<std::vector<ItemFace>>* faces, bool outlines) {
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
    if (in.kind == PLD_TS_TEX) {
      r.environment = {in.environment.data(), in.environment.size()};
      r.markers = in.markers.data();
      r.marker_count = in.markers.size();
    }
  }
  if (requests.empty()) return {};
  PldTsResults* raw = nullptr;
  const std::int32_t status = pld_typeset_batch(requests.data(), requests.size(), &raw);
  // Owned from here, so nothing below that throws leaks the arena (Y6's deleter).
  const std::unique_ptr<PldTsResults, decltype(&pld_typeset_free)> results(raw, &pld_typeset_free);
  if (status == PLD_TS_ERR_VERSION) {
    // the version, else the request's size: the library takes neither but its own
    std::string why = typeset_abi_mismatch();
    if (why.empty()) {
      why = "this program's PldTsRequest is " + std::to_string(sizeof(PldTsRequest)) +
            " bytes under ABI version " + std::to_string(PLD_TS_ABI_VERSION) +
            ", the version the linked library reports, so the library's request is another size";
    }
    throw JobError("the typesetting library refused the batch (PLD_TS_ERR_VERSION): " + why);
  }
  if (status != PLD_TS_OK || results == nullptr) {
    throw JobError("the typesetting library refused the batch (status " + std::to_string(status) + ")");
  }
  std::vector<MeasureValue> out(inputs.size());
  if (faces) faces->assign(inputs.size(), {});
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
      if (inputs[i].structure) {
        v.structure = structure_of(*results, r.content);
        if (faces) {
          std::vector<ItemFace>& f = (*faces)[i];
          f.reserve(r.content.item_count);
          for (std::size_t k = 0; k < r.content.item_count; ++k) {
            const PldTsItem& item = r.content.items[k];
            const PldTsOutline& o = results->outlines[item.outline];  // checked by structure_of
            ItemFace& face = f.emplace_back();
            face.glyph = o.glyph;
            face.font.assign(o.font.ptr ? o.font.ptr : "", o.font.len);
            if (outlines) {
              face.outline = item_outline(*results, item);
              std::copy(std::begin(item.transform), std::end(item.transform), face.transform.begin());
            }
          }
        }
      }
    }
    // The library's own output passes the check a cached entry does, or nothing is kept.
    if (const std::string why = check_value(inputs[i], v); !why.empty()) {
      throw JobError("the typesetting library returned a malformed structure for item " + std::to_string(i) +
                     " of its batch: " + why);
    }
  }
  return out;
}

std::optional<std::uint32_t> library_kind(wire::MeasureKind kind) {
  // The wire's numbers are the protocol's, the library's are Y6's: they part at 3
  // (TexParagraph on the wire, PLD_TS_LAYOUT in the library), so no kind is cast across.
  static constexpr std::pair<wire::MeasureKind, std::uint32_t> kTable[] = {
      {wire::MeasureKind::Math, PLD_TS_MATH},
      {wire::MeasureKind::Text, PLD_TS_TEXT},
      {wire::MeasureKind::TexParagraph, PLD_TS_TEX},
  };
  for (const auto& [w, lib] : kTable)
    if (w == kind) return lib;
  return std::nullopt;
}

MeasureInput measure_input(const wire::MeasureItem& item) {
  MeasureInput in;
  in.wire_kind = static_cast<std::uint32_t>(item.kind());
  in.kind = library_kind(item.kind()).value_or(0u);
  in.flags = item.italic() ? PLD_TS_TEXT_ITALIC : 0u;
  in.weight = item.weight();
  in.wrap_width = item.wrap_width();
  in.font = view(item.font());
  in.source = view(item.source());
  in.structure = item.structure();
  if (in.kind == PLD_TS_TEX) {
    in.environment = view(item.environment());
    if (const flatbuffers::Vector<std::uint32_t>* m = item.markers()) in.markers = {m->data(), m->size()};
  }
  return in;
}

std::optional<MeasureValue> refused_kind(const MeasureInput& in) {
  if (in.kind == PLD_TS_MATH || in.kind == PLD_TS_TEXT || in.kind == PLD_TS_TEX) return std::nullopt;
  const char* name = wire::EnumNameMeasureKind(static_cast<wire::MeasureKind>(in.wire_kind));
  const std::string kind = std::to_string(in.wire_kind) + (name && *name ? std::string(" (") + name + ")" : "");
  return MeasureValue{PLD_TS_ERR_INVALID,
                      "measure takes Math, Text and TexParagraph items, not wire kind " + kind, 0, 0, 0, {}, {}};
}

std::optional<MeasureValue> refused_font(const MeasureInput& in, const std::filesystem::path& blobs) {
  FontFault fault;
  if (give_font_files(in.font, blobs, fault)) return std::nullopt;
  return MeasureValue{PLD_TS_ERR_INVALID, std::move(fault.message), 0, 0, 0, {}, {}};
}

std::vector<std::uint8_t> encode_reply(std::span<const MeasureValue> values, bool structured) {
  flatbuffers::FlatBufferBuilder fbb;
  std::vector<flatbuffers::Offset<wire::MeasureResult>> results;
  results.reserve(values.size());
  for (std::size_t i = 0; i < values.size(); ++i) {
    results.push_back(build_result(fbb, values[i]));
    if (structured) check_reply_budget(fbb, values.size(), i, values[i]);
  }
  fbb.Finish(wire::CreateMeasureReplyDirect(fbb, &results));
  return {fbb.GetBufferPointer(), fbb.GetBufferPointer() + fbb.GetSize()};
}

void register_measure_job(JobRegistry& registry) {
  registry.add_flatbuffer<wire::MeasureRequest>("measure", Replay::Yes, [](const JobRequest& q) {
    if (q.roots.cache.empty()) throw JobError("measure needs a cache root (Roots.cache)");
    const TypesetCache cache(q.roots.cache / "typeset", q.build_id);
    const auto* request = flatbuffers::GetRoot<wire::MeasureRequest>(q.payload.data());
    const std::size_t n = request->items() ? request->items()->size() : 0;

    // Items are resolved in request order, and each result goes into the reply as soon as
    // every item before it has: a structured request holds no more than a chunk's values,
    // and a reply too large for a frame is refused at the item where it passes, before
    // anything far past it is measured.
    bool structured = false;
    for (std::size_t i = 0; i < n; ++i) structured = structured || request->items()->Get(i)->structure();
    flatbuffers::FlatBufferBuilder fbb;
    std::vector<flatbuffers::Offset<wire::MeasureResult>> results;
    results.reserve(n);
    std::vector<MeasureInput> inputs;
    std::vector<CacheKey> keys;
    std::vector<std::optional<MeasureValue>> values;
    std::vector<std::size_t> misses;  // indices into the pending vectors above
    std::size_t first = 0;            // the request index of pending entry 0
    auto flush = [&] {
      if (!misses.empty()) {
        std::vector<MeasureInput> batch(misses.size());
        for (std::size_t k = 0; k < misses.size(); ++k) batch[k] = inputs[misses[k]];
        std::vector<MeasureValue> measured = measure_uncached(batch);
        for (std::size_t k = 0; k < misses.size(); ++k) {
          const std::size_t j = misses[k];
          // A caught library bug is not a property of the input: measure it again next time.
          if (measured[k].status != PLD_TS_ERR_INTERNAL) {
            cache.store(keys[j], measured[k]);
            if (inputs[j].structure) {
              // The one library call answers the item without the structure too.
              MeasureInput plain = inputs[j];
              plain.structure = false;
              const MeasureValue& v = measured[k];
              cache.store(cache.key(plain), MeasureValue{v.status, v.message, v.width, v.height, v.depth, v.ink, {}});
            }
          }
          values[j] = std::move(measured[k]);
        }
        misses.clear();
      }
      for (std::size_t j = 0; j < values.size(); ++j) {
        const std::size_t i = first + j;
        results.push_back(build_result(fbb, *values[j]));
        // A request that asks for no structure is held to nothing it was not held to before.
        if (structured) check_reply_budget(fbb, n, i, *values[j]);
      }
      first += values.size();
      inputs.clear();
      keys.clear();
      values.clear();
    };
    for (std::size_t i = 0; i < n; ++i) {
      const wire::MeasureItem* item = request->items()->Get(i);
      const MeasureInput& in = inputs.emplace_back(measure_input(*item));
      keys.emplace_back();
      std::optional<MeasureValue>& value = values.emplace_back();
      if (std::optional<MeasureValue> refused = refused_kind(in)) {
        value = std::move(refused);
      } else {
        keys.back() = cache.key(in);
        value = cache.load(keys.back(), in);
        if (!value) value = refused_font(in, q.roots.blobs);  // not kept: the file may be there next time
      }
      if (!value) misses.push_back(values.size() - 1);
      // A run of answers known without the library goes out at once, and a chunk of
      // misses makes one library call, as before the structure existed. A structured
      // request also holds no more than a chunk of pending items, whose structures can be
      // megabytes each; a plain one keeps its batches whole.
      if (misses.empty() || misses.size() == kChunk || (structured && values.size() == kChunk)) flush();
    }
    flush();

    fbb.Finish(wire::CreateMeasureReplyDirect(fbb, &results));
    JobReply reply;
    reply.payload.assign(fbb.GetBufferPointer(), fbb.GetBufferPointer() + fbb.GetSize());
    return reply;
  }, Lane::Processor);
}

}  // namespace palladion::daemon
