#include "palladion/ir/hash.h"

#include <algorithm>
#include <atomic>
#include <bit>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <system_error>
#include <thread>
#include <unordered_map>

#include <blake3.h>

#include "encode_plan.h"
#include "palladion/ir/self_check.h"
#include "walk.h"

static_assert(std::endian::native == std::endian::little, "the canonical encoding reads buffers in place");

namespace palladion::ir {

namespace generated {
extern const std::uint8_t kBinarySchema[];
extern const std::size_t kBinarySchemaSize;
}  // namespace generated

std::span<const std::uint8_t> binary_schema() {
  return {generated::kBinarySchema, generated::kBinarySchemaSize};
}

const reflection::Schema& schema() {
  static const reflection::Schema* s = [] {
    flatbuffers::Verifier verifier(generated::kBinarySchema, generated::kBinarySchemaSize);
    if (!reflection::VerifySchemaBuffer(verifier)) {
      std::fputs("palladion: the embedded binary schema does not verify\n", stderr);
      std::abort();
    }
    return reflection::GetSchema(generated::kBinarySchema);
  }();
  return *s;
}

const reflection::Object& object(std::string_view name) {
  const reflection::Object* o = schema().objects()->LookupByKey(std::string(name).c_str());
  if (o == nullptr) {
    std::fprintf(stderr, "palladion: no schema object %.*s\n", int(name.size()), name.data());
    std::abort();
  }
  return *o;
}

bool has_attribute(const reflection::Field& field, std::string_view name) {
  if (field.attributes() == nullptr) return false;
  for (const reflection::KeyValue* kv : *field.attributes())
    if (kv->key()->string_view() == name) return true;
  return false;
}

const std::vector<const reflection::Field*>& fields_by_id(const reflection::Object& object) {
  static const auto* cache = [] {
    auto* m = new std::unordered_map<const reflection::Object*, std::vector<const reflection::Field*>>();
    for (const reflection::Object* o : *schema().objects()) {
      std::vector<const reflection::Field*> fields(o->fields()->begin(), o->fields()->end());
      std::sort(fields.begin(), fields.end(), [](auto* a, auto* b) { return a->id() < b->id(); });
      m->emplace(o, std::move(fields));
    }
    return m;
  }();
  return cache->at(&object);
}

std::string Hash::hex() const {
  static constexpr char kDigits[] = "0123456789abcdef";
  std::string s(64, '0');
  for (std::size_t i = 0; i < 32; ++i) {
    s[2 * i] = kDigits[bytes[i] >> 4];
    s[2 * i + 1] = kDigits[bytes[i] & 15];
  }
  return s;
}

std::optional<Hash> Hash::from_hex(std::string_view hex) {
  if (hex.size() != 64) return std::nullopt;
  Hash h;
  for (std::size_t i = 0; i < 64; ++i) {
    const char c = hex[i];
    int v = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
    if (v < 0) return std::nullopt;
    h.bytes[i / 2] = std::uint8_t(h.bytes[i / 2] | (i % 2 == 0 ? v << 4 : v));
  }
  return h;
}

bool Hash::is_zero() const {
  return std::all_of(bytes.begin(), bytes.end(), [](std::uint8_t b) { return b == 0; });
}

Hash blake3(std::span<const std::uint8_t> bytes) {
  blake3_hasher h;
  blake3_hasher_init(&h);
  blake3_hasher_update(&h, bytes.data(), bytes.size());
  Hash out;
  blake3_hasher_finalize(&h, out.bytes.data(), out.bytes.size());
  return out;
}

std::vector<Hash> blake3_each(std::span<const std::span<const std::uint8_t>> parts) {
  std::vector<Hash> out(parts.size());
  std::size_t bytes = 0;
  for (const auto& p : parts) bytes += p.size();
  std::atomic<std::size_t> next{0};
  const auto work = [&] {
    for (std::size_t i; (i = next.fetch_add(1, std::memory_order_relaxed)) < parts.size();) out[i] = blake3(parts[i]);
  };
  constexpr std::size_t kEach = std::size_t(2) << 20;  // about a millisecond of hashing: what a thread is worth
  const std::size_t lanes = std::min({bytes / kEach, parts.size(), std::size_t(std::thread::hardware_concurrency()), std::size_t(16)});
  std::vector<std::thread> pool;
  for (std::size_t w = 1; w < lanes; ++w) {
    try {
      pool.emplace_back(work);
    } catch (const std::system_error&) {  // no thread to be had: those there are do it
      break;
    }
  }
  work();
  for (std::thread& t : pool) t.join();
  return out;
}

namespace detail {

bool skipped_by_canonical_encoding(const reflection::Object& o, const reflection::Field& f) {
  if (f.deprecated() || has_attribute(f, "non_semantic")) return true;
  if (f.type()->base_type() == reflection::UType) {  // follows its union value field
    for (const reflection::Field* v : *o.fields())
      if (v->id() == f.id() + 1) return has_attribute(*v, "non_semantic");
  }
  return false;
}

}  // namespace detail

namespace {

using detail::is_scalar;

/// The reflective encoder: walks the binary schema at every table it meets. The
/// oracle the encoding plan (encode_plan.cpp) is checked against, and the encoder of
/// every table the plan does not cover.
class Encoder {
 public:
  explicit Encoder(std::vector<std::uint8_t>& out) : s_(schema()), out_(out) {}

  void table(const reflection::Object& o, const flatbuffers::Table& t) {
    u8('T');
    name(o);
    for (const reflection::Field* f : fields_by_id(o)) {
      if (skipped(o, *f)) continue;
      u16(f->id());
      field(o, *f, t);
    }
    u8('E');
  }

 private:
  bool skipped(const reflection::Object& o, const reflection::Field& f) const {
    return detail::skipped_by_canonical_encoding(o, f);
  }

  void field(const reflection::Object& o, const reflection::Field& f, const flatbuffers::Table& t) {
    const reflection::Type& type = *f.type();
    const auto bt = type.base_type();
    if (is_scalar(bt)) {
      const std::size_t size = flatbuffers::GetTypeSize(bt);
      const std::uint8_t* p = t.GetAddressOf(f.offset());
      if (f.optional()) {
        u8(p != nullptr);
        if (p != nullptr) bytes(p, size);
      } else if (p != nullptr) {
        bytes(p, size);
      } else {
        std::uint8_t d[8];
        detail::default_bytes(f, d);
        bytes(d, size);
      }
      return;
    }
    switch (bt) {
      case reflection::String: {  // absent is empty (see hash.h)
        const auto* str = t.GetPointer<const flatbuffers::String*>(f.offset());
        if (str != nullptr) string(str->data(), str->size());
        else u64(0);
        return;
      }
      case reflection::Vector: {  // absent is empty
        const auto* v = t.GetPointer<const flatbuffers::VectorOfAny*>(f.offset());
        if (v != nullptr) vector(type, *v);
        else u64(0);
        return;
      }
      case reflection::Obj: {
        const reflection::Object& sub = *s_.objects()->Get(type.index());
        if (sub.is_struct()) {
          const std::uint8_t* p = t.GetAddressOf(f.offset());
          u8(p != nullptr);
          if (p != nullptr) structure(sub, p);
        } else {
          const auto* st = t.GetPointer<const flatbuffers::Table*>(f.offset());
          u8(st != nullptr);
          if (st != nullptr) table(sub, *st);
        }
        return;
      }
      case reflection::Union: {
        const reflection::Field* tf = detail::union_type_field(o, f);
        const std::uint8_t utype = tf ? t.GetField<std::uint8_t>(tf->offset(), 0) : 0;
        const auto* st = t.GetPointer<const flatbuffers::Table*>(f.offset());
        const reflection::Object* member = detail::union_member(s_, f, utype);
        u8(st != nullptr && member != nullptr);
        if (st != nullptr && member != nullptr) table(*member, *st);
        return;
      }
      default:
        std::fprintf(stderr, "palladion: canonical hash: unsupported field type %d\n", int(bt));
        std::abort();
    }
  }

  void vector(const reflection::Type& type, const flatbuffers::VectorOfAny& v) {
    const auto et = type.element();
    const std::size_t n = v.size();
    u64(n);
    if (is_scalar(et)) {
      bytes(v.Data(), n * flatbuffers::GetTypeSize(et));
    } else if (et == reflection::String) {
      for (std::size_t i = 0; i < n; ++i) {
        const auto* str = flatbuffers::GetAnyVectorElemPointer<const flatbuffers::String>(&v, i);
        string(str->data(), str->size());
      }
    } else if (et == reflection::Obj) {
      const reflection::Object& sub = *s_.objects()->Get(type.index());
      if (sub.is_struct()) {
        for (std::size_t i = 0; i < n; ++i) structure(sub, v.Data() + i * sub.bytesize());
      } else {
        for (std::size_t i = 0; i < n; ++i)
          table(sub, *flatbuffers::GetAnyVectorElemPointer<const flatbuffers::Table>(&v, i));
      }
    } else {
      std::fprintf(stderr, "palladion: canonical hash: unsupported vector element %d\n", int(et));
      std::abort();
    }
  }

  void structure(const reflection::Object& o, const std::uint8_t* p) {
    u8('S');
    name(o);
    for (const reflection::Field* f : fields_by_id(o)) {
      const reflection::Type& type = *f->type();
      const std::uint8_t* fp = p + f->offset();
      if (is_scalar(type.base_type())) {
        bytes(fp, flatbuffers::GetTypeSize(type.base_type()));
      } else if (type.base_type() == reflection::Obj) {
        structure(*s_.objects()->Get(type.index()), fp);
      } else if (type.base_type() == reflection::Array) {
        if (is_scalar(type.element())) {
          bytes(fp, std::size_t(type.fixed_length()) * flatbuffers::GetTypeSize(type.element()));
        } else {
          const reflection::Object& sub = *s_.objects()->Get(type.index());
          for (std::size_t i = 0; i < type.fixed_length(); ++i) structure(sub, fp + i * sub.bytesize());
        }
      }
    }
  }

  void name(const reflection::Object& o) { string(o.name()->data(), o.name()->size()); }
  void string(const char* data, std::size_t n) {
    u64(n);
    bytes(reinterpret_cast<const std::uint8_t*>(data), n);
  }
  void u8(std::uint8_t v) { out_.push_back(v); }
  void u16(std::uint16_t v) { bytes(reinterpret_cast<const std::uint8_t*>(&v), 2); }
  void u64(std::uint64_t v) { bytes(reinterpret_cast<const std::uint8_t*>(&v), 8); }
  void bytes(const std::uint8_t* p, std::size_t n) { out_.insert(out_.end(), p, p + n); }

  const reflection::Schema& s_;
  std::vector<std::uint8_t>& out_;
};

}  // namespace

std::vector<std::uint8_t> reflective_canonical_encoding(const reflection::Object& type,
                                                        const flatbuffers::Table& table) {
  std::vector<std::uint8_t> out;
  Encoder(out).table(type, table);
  return out;
}

namespace {

// The domain string with its terminating NUL, as the hash has always taken it.
constexpr std::string_view kDomain{"palladion.canonical.v1", sizeof("palladion.canonical.v1")};

/// Under self_check(): the plan's bytes must be the reflective encoder's.
void check_plan(const reflection::Object& type, const flatbuffers::Table& table,
                const std::vector<std::uint8_t>& planned) {
  if (planned == reflective_canonical_encoding(type, table)) return;
  std::fprintf(stderr, "palladion: the canonical encoding plan of %s differs from the reflective encoder's\n",
               type.name()->c_str());
  std::abort();
}

}  // namespace

std::vector<std::uint8_t> canonical_encoding(const reflection::Object& type, const flatbuffers::Table& table) {
  const detail::TablePlan* plan = detail::table_plan(type);
  if (plan == nullptr) return reflective_canonical_encoding(type, table);
  std::vector<std::uint8_t> out;
  detail::plan_encode(*plan, table, out);
  if (self_check()) check_plan(type, table, out);
  return out;
}

Hash canonical_hash(const reflection::Object& type, const flatbuffers::Table& table) {
  const auto domain = std::span(reinterpret_cast<const std::uint8_t*>(kDomain.data()), kDomain.size());
  const detail::TablePlan* plan = detail::table_plan(type);
  if (plan != nullptr && !self_check()) return detail::plan_hash(*plan, table, domain);
  const std::vector<std::uint8_t> enc = reflective_canonical_encoding(type, table);
  blake3_hasher h;
  blake3_hasher_init(&h);
  blake3_hasher_update(&h, domain.data(), domain.size());
  blake3_hasher_update(&h, enc.data(), enc.size());
  Hash out;
  blake3_hasher_finalize(&h, out.bytes.data(), out.bytes.size());
  if (plan != nullptr && detail::plan_hash(*plan, table, domain) != out) {  // under self_check()
    std::fprintf(stderr, "palladion: the canonical hash by plan of %s differs from the reflective encoder's\n",
                 type.name()->c_str());
    std::abort();
  }
  return out;
}

std::optional<std::vector<std::uint16_t>> planned_field_ids(const reflection::Object& type) {
  const detail::TablePlan* plan = detail::table_plan(type);
  if (plan == nullptr) return std::nullopt;
  return detail::plan_field_ids(*plan);
}

namespace {

/// 1 on, 0 off, -1 not yet read from the build and the environment.
std::atomic<int> g_self_check{-1};

}  // namespace

bool self_check() {
  int v = g_self_check.load(std::memory_order_relaxed);
  if (v < 0) {
#ifdef NDEBUG
    const char* env = std::getenv("PALLADION_SELF_CHECK");
    v = env != nullptr && std::string_view(env) == "1";
#else
    v = 1;
#endif
    int expected = -1;
    if (!g_self_check.compare_exchange_strong(expected, v)) v = expected;
  }
  return v == 1;
}

void set_self_check(bool on) { g_self_check.store(on ? 1 : 0, std::memory_order_relaxed); }

}  // namespace palladion::ir
