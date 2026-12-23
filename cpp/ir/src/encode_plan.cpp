// The canonical encoding by plan (encode_plan.h). The plan is compiled once from
// the binary schema, so it follows the schema by construction: a field added to any
// table a snapshot or a package reaches is in the plan with no code here, and encode_plan_test
// checks every planned table's field list and bytes against the reflective encoder
// (hash.cpp), which stays the definition of the encoding.
//
// What the plan saves over the reflective walk, per table: the lookup of its fields
// in id order, the attribute strings of every field (non_semantic, the union type
// rule), the union's type field and member, the default bytes of absent scalars,
// and the type name's prefix, all of which are fixed by the schema; a struct is one
// precomputed run of literal and copied bytes. Output is written into a buffer that
// grows by doubling, or streamed to BLAKE3 in 64 KiB pieces when only the hash is
// wanted.
#include "encode_plan.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <unordered_map>

#include <blake3.h>

#include "walk.h"

namespace palladion::ir::detail {

namespace {

/// A struct's whole encoding ('S', its name, then its fields in id order, nested
/// structs and arrays inline) as runs of literal bytes and bytes copied from the
/// struct; adjacent runs of either kind are merged.
struct StructPlan {
  struct Run {
    bool literal;
    std::uint32_t offset;  // into `literals`, or into the struct
    std::uint32_t length;
  };
  std::vector<std::uint8_t> literals;
  std::vector<Run> runs;
  std::size_t encoded_size = 0;
  std::size_t bytesize = 0;
};

enum class Kind : std::uint8_t {
  Scalar,
  OptionalScalar,
  String,
  Struct,
  Table,
  Union,
  VectorOfScalars,
  VectorOfStrings,
  VectorOfStructs,
  VectorOfTables,
  VectorUnsupported,  // the reflective encoder aborts if such a vector is present
  Unsupported,        // the reflective encoder aborts on such a field
};

struct Op {
  Kind kind;
  std::uint16_t id = 0;
  flatbuffers::voffset_t offset = 0;
  std::uint8_t size = 0;  // a scalar's, or a vector's scalar element's
  std::uint8_t default_bytes[8] = {};
  flatbuffers::voffset_t type_offset = 0;  // a union's type field; 0 when it has none
  int base_type = 0;                       // for the abort message of an unsupported type
  const StructPlan* structure = nullptr;
  const TablePlan* table = nullptr;
  std::vector<const TablePlan*> members;  // a union's, by type value (null: NONE or unknown)
};

}  // namespace

struct TablePlan {
  std::vector<std::uint8_t> header;  // 'T', then the type name length-prefixed
  std::vector<Op> ops;
};

namespace {

void put_u64(std::vector<std::uint8_t>& out, std::uint64_t v) {
  for (int i = 0; i < 8; ++i) out.push_back(std::uint8_t(v >> (8 * i)));
}

void put_name(std::vector<std::uint8_t>& out, const reflection::Object& o) {
  put_u64(out, o.name()->size());
  out.insert(out.end(), o.name()->begin(), o.name()->end());
}

class Compiler {
 public:
  Compiler() : s_(schema()) {}

  /// Compiles every table reachable from `root`.
  void reach(const reflection::Object& root) { table(root); }

  std::unordered_map<const reflection::Object*, std::unique_ptr<TablePlan>> tables;

 private:
  const TablePlan* table(const reflection::Object& o) {
    if (auto it = tables.find(&o); it != tables.end()) return it->second.get();
    TablePlan* plan = tables.emplace(&o, std::make_unique<TablePlan>()).first->second.get();
    plan->header.push_back('T');
    put_name(plan->header, o);
    for (const reflection::Field* f : fields_by_id(o)) {
      if (skipped_by_canonical_encoding(o, *f)) continue;
      plan->ops.push_back(field(o, *f));
    }
    return plan;
  }

  const reflection::Object& object_at(std::int32_t index) const { return *s_.objects()->Get(index); }

  Op field(const reflection::Object& o, const reflection::Field& f) {
    Op op;
    op.id = f.id();
    op.offset = f.offset();
    const reflection::Type& type = *f.type();
    const auto bt = type.base_type();
    op.base_type = int(bt);
    if (is_scalar(bt)) {
      op.kind = f.optional() ? Kind::OptionalScalar : Kind::Scalar;
      op.size = std::uint8_t(flatbuffers::GetTypeSize(bt));
      default_bytes(f, op.default_bytes);
      return op;
    }
    switch (bt) {
      case reflection::String:
        op.kind = Kind::String;
        return op;
      case reflection::Vector: {
        const auto et = type.element();
        op.base_type = int(et);
        if (is_scalar(et)) {
          op.kind = Kind::VectorOfScalars;
          op.size = std::uint8_t(flatbuffers::GetTypeSize(et));
        } else if (et == reflection::String) {
          op.kind = Kind::VectorOfStrings;
        } else if (et == reflection::Obj) {
          const reflection::Object& sub = object_at(type.index());
          if (sub.is_struct()) {
            op.kind = Kind::VectorOfStructs;
            op.structure = structure(sub);
          } else {
            op.kind = Kind::VectorOfTables;
            op.table = table(sub);
          }
        } else {
          op.kind = Kind::VectorUnsupported;
        }
        return op;
      }
      case reflection::Obj: {
        const reflection::Object& sub = object_at(type.index());
        if (sub.is_struct()) {
          op.kind = Kind::Struct;
          op.structure = structure(sub);
        } else {
          op.kind = Kind::Table;
          op.table = table(sub);
        }
        return op;
      }
      case reflection::Union: {
        op.kind = Kind::Union;
        if (const reflection::Field* tf = union_type_field(o, f)) op.type_offset = tf->offset();
        op.members.assign(256, nullptr);
        for (int t = 1; t < 256; ++t)
          if (const reflection::Object* m = union_member(s_, f, std::uint8_t(t))) op.members[t] = table(*m);
        return op;
      }
      default:
        op.kind = Kind::Unsupported;
        return op;
    }
  }

  const StructPlan* structure(const reflection::Object& o) {
    if (auto it = structs_.find(&o); it != structs_.end()) return it->second.get();
    auto plan = std::make_unique<StructPlan>();
    plan->bytesize = o.bytesize();
    append_struct(*plan, o, 0);
    for (const StructPlan::Run& r : plan->runs) plan->encoded_size += r.length;
    return structs_.emplace(&o, std::move(plan)).first->second.get();
  }

  static void literal(StructPlan& p, const std::vector<std::uint8_t>& bytes) {
    if (p.runs.empty() || !p.runs.back().literal)
      p.runs.push_back({true, std::uint32_t(p.literals.size()), 0});
    p.literals.insert(p.literals.end(), bytes.begin(), bytes.end());
    p.runs.back().length += std::uint32_t(bytes.size());
  }

  static void copy(StructPlan& p, std::size_t offset, std::size_t length) {
    if (!p.runs.empty() && !p.runs.back().literal && p.runs.back().offset + p.runs.back().length == offset) {
      p.runs.back().length += std::uint32_t(length);
      return;
    }
    p.runs.push_back({false, std::uint32_t(offset), std::uint32_t(length)});
  }

  /// hash.cpp's Encoder::structure, unrolled at `base`.
  void append_struct(StructPlan& p, const reflection::Object& o, std::size_t base) {
    std::vector<std::uint8_t> head{'S'};
    put_name(head, o);
    literal(p, head);
    for (const reflection::Field* f : fields_by_id(o)) {
      const reflection::Type& type = *f->type();
      const std::size_t at = base + f->offset();
      if (is_scalar(type.base_type())) {
        copy(p, at, flatbuffers::GetTypeSize(type.base_type()));
      } else if (type.base_type() == reflection::Obj) {
        append_struct(p, object_at(type.index()), at);
      } else if (type.base_type() == reflection::Array) {
        if (is_scalar(type.element())) {
          copy(p, at, std::size_t(type.fixed_length()) * flatbuffers::GetTypeSize(type.element()));
        } else {
          const reflection::Object& sub = object_at(type.index());
          for (std::size_t i = 0; i < type.fixed_length(); ++i) append_struct(p, sub, at + i * sub.bytesize());
        }
      }
    }
  }

  const reflection::Schema& s_;
  std::unordered_map<const reflection::Object*, std::unique_ptr<StructPlan>> structs_;
};

const Compiler& compiled() {
  static const Compiler* c = [] {
    auto* out = new Compiler();
    out->reach(object("palladion.schema.FrameSnapshot"));
    out->reach(object("palladion.schema.ScenePackage"));
    return out;
  }();
  return *c;
}

constexpr std::size_t kHashBuffer = 64 * 1024;
/// The most a struct writes through Sink::reserve; a larger one goes run by run.
constexpr std::size_t kContiguous = 4096;

/// Where the encoding goes: a growing vector, or BLAKE3 through a fixed buffer.
class Sink {
 public:
  explicit Sink(std::vector<std::uint8_t>& out) : vector_(&out) {
    out.resize(std::max<std::size_t>(out.capacity(), 4096));
    p_ = out.data();
    end_ = p_ + out.size();
  }
  Sink(blake3_hasher& hasher, std::uint8_t* buffer, std::size_t size)
      : hasher_(&hasher), base_(buffer), p_(buffer), end_(buffer + size) {}

  /// Room for `n` more bytes at p(); n is bounded by a struct's or a field's size.
  std::uint8_t* reserve(std::size_t n) {
    if (std::size_t(end_ - p_) < n) make_room(n);
    return p_;
  }
  void advance(std::size_t n) { p_ += n; }

  void bytes(const void* data, std::size_t n) {
    if (std::size_t(end_ - p_) < n) {
      if (hasher_ != nullptr && n >= std::size_t(end_ - base_)) {  // too large to buffer: straight in
        flush();
        blake3_hasher_update(hasher_, data, n);
        return;
      }
      make_room(n);
    }
    std::memcpy(p_, data, n);
    p_ += n;
  }
  void u8(std::uint8_t v) {
    *reserve(1) = v;
    ++p_;
  }
  void u64(std::uint64_t v) { bytes(&v, 8); }

  /// The vector cut to what was written, or the buffer flushed into the hasher.
  void finish() {
    if (vector_ != nullptr)
      vector_->resize(std::size_t(p_ - vector_->data()));
    else
      flush();
  }

 private:
  void flush() {
    blake3_hasher_update(hasher_, base_, std::size_t(p_ - base_));
    p_ = base_;
  }
  void make_room(std::size_t n) {
    if (hasher_ != nullptr) {
      flush();
      if (std::size_t(end_ - p_) < n) std::abort();  // reserve() is only asked for small n
      return;
    }
    const std::size_t used = std::size_t(p_ - vector_->data());
    vector_->resize(std::max(vector_->size() * 2, used + n));
    p_ = vector_->data() + used;
    end_ = vector_->data() + vector_->size();
  }

  std::vector<std::uint8_t>* vector_ = nullptr;
  blake3_hasher* hasher_ = nullptr;
  std::uint8_t* base_ = nullptr;
  std::uint8_t* p_ = nullptr;
  std::uint8_t* end_ = nullptr;
};

[[noreturn]] void unsupported(const char* what, int type) {
  std::fprintf(stderr, "palladion: canonical hash: unsupported %s %d\n", what, type);
  std::abort();
}

class Encoder {
 public:
  explicit Encoder(Sink& sink) : out_(sink) {}

  void table(const TablePlan& plan, const flatbuffers::Table& t) {
    out_.bytes(plan.header.data(), plan.header.size());
    // The table's vtable, read once: a field's offset in the table, or 0 when absent.
    const std::uint8_t* vtable = reinterpret_cast<const std::uint8_t*>(&t) -
                                 flatbuffers::ReadScalar<flatbuffers::soffset_t>(&t);
    const flatbuffers::voffset_t vsize = flatbuffers::ReadScalar<flatbuffers::voffset_t>(vtable);
    auto at = [&](flatbuffers::voffset_t field) -> const std::uint8_t* {
      if (field >= vsize) return nullptr;
      const auto o = flatbuffers::ReadScalar<flatbuffers::voffset_t>(vtable + field);
      return o != 0 ? reinterpret_cast<const std::uint8_t*>(&t) + o : nullptr;
    };
    auto deref = [](const std::uint8_t* p) { return p + flatbuffers::ReadScalar<flatbuffers::uoffset_t>(p); };
    for (const Op& op : plan.ops) {
      std::uint8_t* w = out_.reserve(11);
      std::memcpy(w, &op.id, 2);
      const std::uint8_t* p = at(op.offset);
      switch (op.kind) {
        case Kind::Scalar:
          std::memcpy(w + 2, p != nullptr ? p : op.default_bytes, op.size);
          out_.advance(2 + op.size);
          break;
        case Kind::OptionalScalar:
          w[2] = p != nullptr;
          if (p != nullptr) std::memcpy(w + 3, p, op.size);
          out_.advance(3 + (p != nullptr ? op.size : 0));
          break;
        case Kind::String: {
          out_.advance(2);
          if (p == nullptr) {
            out_.u64(0);
            break;
          }
          const auto* s = reinterpret_cast<const flatbuffers::String*>(deref(p));
          out_.u64(s->size());
          out_.bytes(s->data(), s->size());
          break;
        }
        case Kind::Struct:
          w[2] = p != nullptr;
          out_.advance(3);
          if (p != nullptr) structure(*op.structure, p);
          break;
        case Kind::Table:
          w[2] = p != nullptr;
          out_.advance(3);
          if (p != nullptr) table(*op.table, *reinterpret_cast<const flatbuffers::Table*>(deref(p)));
          break;
        case Kind::Union: {
          const std::uint8_t* tp = op.type_offset != 0 ? at(op.type_offset) : nullptr;
          const TablePlan* member = op.members[tp != nullptr ? *tp : 0];
          const bool present = p != nullptr && member != nullptr;
          w[2] = present;
          out_.advance(3);
          if (present) table(*member, *reinterpret_cast<const flatbuffers::Table*>(deref(p)));
          break;
        }
        case Kind::VectorOfScalars:
        case Kind::VectorOfStrings:
        case Kind::VectorOfStructs:
        case Kind::VectorOfTables:
        case Kind::VectorUnsupported:
          out_.advance(2);
          if (p == nullptr)
            out_.u64(0);
          else
            vector(op, deref(p));
          break;
        case Kind::Unsupported:
          unsupported("field type", op.base_type);
      }
    }
    out_.u8('E');
  }

 private:
  /// A vector at `v` (its length, then its elements).
  void vector(const Op& op, const std::uint8_t* v) {
    const std::uint32_t n = flatbuffers::ReadScalar<flatbuffers::uoffset_t>(v);
    const std::uint8_t* data = v + sizeof(flatbuffers::uoffset_t);
    out_.u64(n);
    switch (op.kind) {
      case Kind::VectorOfScalars:
        out_.bytes(data, std::size_t(n) * op.size);
        return;
      case Kind::VectorOfStrings:
        for (std::uint32_t i = 0; i < n; ++i) {
          const std::uint8_t* e = data + i * sizeof(flatbuffers::uoffset_t);
          const auto* s = reinterpret_cast<const flatbuffers::String*>(e + flatbuffers::ReadScalar<flatbuffers::uoffset_t>(e));
          out_.u64(s->size());
          out_.bytes(s->data(), s->size());
        }
        return;
      case Kind::VectorOfStructs:
        for (std::uint32_t i = 0; i < n; ++i) structure(*op.structure, data + i * op.structure->bytesize);
        return;
      case Kind::VectorOfTables:
        for (std::uint32_t i = 0; i < n; ++i) {
          const std::uint8_t* e = data + i * sizeof(flatbuffers::uoffset_t);
          table(*op.table, *reinterpret_cast<const flatbuffers::Table*>(e + flatbuffers::ReadScalar<flatbuffers::uoffset_t>(e)));
        }
        return;
      default:
        unsupported("vector element", op.base_type);
    }
  }

  void structure(const StructPlan& plan, const std::uint8_t* p) {
    if (plan.encoded_size > kContiguous) {  // a struct too large to write in one piece
      for (const StructPlan::Run& r : plan.runs) out_.bytes((r.literal ? plan.literals.data() : p) + r.offset, r.length);
      return;
    }
    std::uint8_t* w = out_.reserve(plan.encoded_size);
    for (const StructPlan::Run& r : plan.runs) {
      std::memcpy(w, (r.literal ? plan.literals.data() : p) + r.offset, r.length);
      w += r.length;
    }
    out_.advance(plan.encoded_size);
  }

  Sink& out_;
};

}  // namespace

const TablePlan* table_plan(const reflection::Object& type) {
  const auto& tables = compiled().tables;
  const auto it = tables.find(&type);
  return it == tables.end() ? nullptr : it->second.get();
}

void plan_encode(const TablePlan& plan, const flatbuffers::Table& table, std::vector<std::uint8_t>& out) {
  out.clear();
  Sink sink(out);
  Encoder(sink).table(plan, table);
  sink.finish();
}

Hash plan_hash(const TablePlan& plan, const flatbuffers::Table& table, std::span<const std::uint8_t> domain) {
  blake3_hasher h;
  blake3_hasher_init(&h);
  blake3_hasher_update(&h, domain.data(), domain.size());
  std::uint8_t buffer[kHashBuffer];
  Sink sink(h, buffer, sizeof buffer);
  Encoder(sink).table(plan, table);
  sink.finish();
  Hash out;
  blake3_hasher_finalize(&h, out.bytes.data(), out.bytes.size());
  return out;
}

std::vector<std::uint16_t> plan_field_ids(const TablePlan& plan) {
  std::vector<std::uint16_t> ids;
  for (const Op& op : plan.ops) ids.push_back(op.id);
  return ids;
}

}  // namespace palladion::ir::detail
