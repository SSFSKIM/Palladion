#include "palladion/ir/reflect.h"

#include <cinttypes>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <string>
#include <unordered_set>
#include <vector>

#include "palladion/ir/self_check.h"
#include "walk.h"
#include "walk_plan.h"

namespace palladion::ir {

namespace {

using detail::is_scalar;

void json_string(std::string& out, const char* data, std::size_t n) {
  out += '"';
  for (std::size_t i = 0; i < n; ++i) {
    const unsigned char c = static_cast<unsigned char>(data[i]);
    if (c == '"' || c == '\\') {
      out += '\\';
      out += char(c);
    } else if (c < 0x20) {
      char buf[8];
      std::snprintf(buf, sizeof buf, "\\u%04x", c);
      out += buf;
    } else {
      out += char(c);
    }
  }
  out += '"';
}

/// An object's name without its namespace ("palladion.schema.Node" -> "Node").
std::string_view short_name(const reflection::Object& o) {
  const std::string_view n = o.name()->string_view();
  const auto dot = n.rfind('.');
  return dot == std::string_view::npos ? n : n.substr(dot + 1);
}

void json_scalar(std::string& out, reflection::BaseType t, const std::uint8_t* p) {
  char buf[40];
  switch (t) {
    case reflection::Bool: out += *p ? "true" : "false"; return;
    case reflection::Float: {
      std::uint32_t bits;
      std::memcpy(&bits, p, 4);
      std::snprintf(buf, sizeof buf, "\"f32:%08" PRIx32 "\"", bits);
      out += buf;
      return;
    }
    case reflection::Double: {
      std::uint64_t bits;
      std::memcpy(&bits, p, 8);
      std::snprintf(buf, sizeof buf, "\"f64:%016" PRIx64 "\"", bits);
      out += buf;
      return;
    }
    default: break;
  }
  const std::size_t size = flatbuffers::GetTypeSize(t);
  const bool is_signed = t == reflection::Byte || t == reflection::Short || t == reflection::Int || t == reflection::Long;
  if (is_signed) {
    std::int64_t v = 0;
    std::memcpy(&v, p, size);
    if (size < 8 && (v >> (8 * size - 1)) & 1) v |= ~((std::int64_t(1) << (8 * size)) - 1);  // sign-extend
    std::snprintf(buf, sizeof buf, "%" PRId64, v);
  } else {
    std::uint64_t v = 0;
    std::memcpy(&v, p, size);
    std::snprintf(buf, sizeof buf, "%" PRIu64, v);
  }
  out += buf;
}

class Dumper {
 public:
  explicit Dumper(std::string& out) : s_(schema()), out_(out) {}

  void table(const reflection::Object& o, const flatbuffers::Table& t) {
    out_ += "{\"_type\":";
    json_string(out_, short_name(o).data(), short_name(o).size());
    for (const reflection::Field* f : fields_by_id(o)) {
      const reflection::Type& type = *f->type();
      const auto bt = type.base_type();
      if (bt == reflection::UType) continue;  // printed with its union
      if (is_scalar(bt)) {
        const std::uint8_t* p = t.GetAddressOf(f->offset());
        if (p == nullptr) continue;
        key(*f);
        json_scalar(out_, bt, p);
      } else if (bt == reflection::String) {
        const auto* str = t.GetPointer<const flatbuffers::String*>(f->offset());
        if (str == nullptr || str->size() == 0) continue;  // absent is empty
        key(*f);
        json_string(out_, str->data(), str->size());
      } else if (bt == reflection::Vector) {
        const auto* v = t.GetPointer<const flatbuffers::VectorOfAny*>(f->offset());
        if (v == nullptr || v->size() == 0) continue;  // absent is empty
        key(*f);
        vector(type, *v);
      } else if (bt == reflection::Obj) {
        const reflection::Object& sub = *s_.objects()->Get(type.index());
        if (sub.is_struct()) {
          const std::uint8_t* p = t.GetAddressOf(f->offset());
          if (p == nullptr) continue;
          key(*f);
          structure(sub, p);
        } else {
          const auto* st = t.GetPointer<const flatbuffers::Table*>(f->offset());
          if (st == nullptr) continue;
          key(*f);
          table(sub, *st);
        }
      } else if (bt == reflection::Union) {
        const reflection::Field* tf = detail::union_type_field(o, *f);
        const std::uint8_t utype = tf ? t.GetField<std::uint8_t>(tf->offset(), 0) : 0;
        const auto* st = t.GetPointer<const flatbuffers::Table*>(f->offset());
        const reflection::Object* member = detail::union_member(s_, *f, utype);
        if (st == nullptr || member == nullptr) continue;
        key(*f);
        out_ += "{\"type\":";
        json_string(out_, short_name(*member).data(), short_name(*member).size());
        out_ += ",\"value\":";
        table(*member, *st);
        out_ += '}';
      }
    }
    out_ += '}';
  }

 private:
  void key(const reflection::Field& f) {
    out_ += ',';
    json_string(out_, f.name()->data(), f.name()->size());
    out_ += ':';
  }

  void vector(const reflection::Type& type, const flatbuffers::VectorOfAny& v) {
    const auto et = type.element();
    out_ += '[';
    for (std::size_t i = 0; i < v.size(); ++i) {
      if (i) out_ += ',';
      if (is_scalar(et)) {
        json_scalar(out_, et, v.Data() + i * flatbuffers::GetTypeSize(et));
      } else if (et == reflection::String) {
        const auto* str = flatbuffers::GetAnyVectorElemPointer<const flatbuffers::String>(&v, i);
        json_string(out_, str->data(), str->size());
      } else {
        const reflection::Object& sub = *s_.objects()->Get(type.index());
        if (sub.is_struct())
          structure(sub, v.Data() + i * sub.bytesize());
        else
          table(sub, *flatbuffers::GetAnyVectorElemPointer<const flatbuffers::Table>(&v, i));
      }
    }
    out_ += ']';
  }

  void structure(const reflection::Object& o, const std::uint8_t* p) {
    out_ += '{';
    bool first = true;
    for (const reflection::Field* f : fields_by_id(o)) {
      if (!first) out_ += ',';
      first = false;
      json_string(out_, f->name()->data(), f->name()->size());
      out_ += ':';
      const reflection::Type& type = *f->type();
      const std::uint8_t* fp = p + f->offset();
      if (is_scalar(type.base_type())) {
        json_scalar(out_, type.base_type(), fp);
      } else if (type.base_type() == reflection::Obj) {
        structure(*s_.objects()->Get(type.index()), fp);
      } else if (type.base_type() == reflection::Array) {
        out_ += '[';
        for (std::size_t i = 0; i < type.fixed_length(); ++i) {
          if (i) out_ += ',';
          if (is_scalar(type.element())) {
            json_scalar(out_, type.element(), fp + i * flatbuffers::GetTypeSize(type.element()));
          } else {
            const reflection::Object& sub = *s_.objects()->Get(type.index());
            structure(sub, fp + i * sub.bytesize());
          }
        }
        out_ += ']';
      }
    }
    out_ += '}';
  }

  const reflection::Schema& s_;
  std::string& out_;
};

class RefWalker {
 public:
  explicit RefWalker(const std::function<void(std::uint8_t*)>& visit)
      : s_(schema()), ref_(&object("palladion.schema.ResourceRef")), visit_(visit) {}

  void table(const reflection::Object& o, flatbuffers::Table& t) {
    for (const reflection::Field* f : fields_by_id(o)) {
      const reflection::Type& type = *f->type();
      switch (type.base_type()) {
        case reflection::Obj: {
          const reflection::Object& sub = *s_.objects()->Get(type.index());
          if (sub.is_struct()) {
            if (std::uint8_t* p = t.GetAddressOf(f->offset())) structure(sub, p);
          } else if (auto* st = t.GetPointer<flatbuffers::Table*>(f->offset())) {
            table(sub, *st);
          }
          break;
        }
        case reflection::Vector: {
          auto* v = t.GetPointer<flatbuffers::VectorOfAny*>(f->offset());
          if (v == nullptr || type.element() != reflection::Obj) break;
          const reflection::Object& sub = *s_.objects()->Get(type.index());
          for (std::size_t i = 0; i < v->size(); ++i) {
            if (sub.is_struct())
              structure(sub, const_cast<std::uint8_t*>(v->Data()) + i * sub.bytesize());
            else
              table(sub, *const_cast<flatbuffers::Table*>(
                             flatbuffers::GetAnyVectorElemPointer<const flatbuffers::Table>(v, i)));
          }
          break;
        }
        case reflection::Union: {
          const reflection::Field* tf = detail::union_type_field(o, *f);
          const std::uint8_t utype = tf ? t.GetField<std::uint8_t>(tf->offset(), 0) : 0;
          const reflection::Object* member = detail::union_member(s_, *f, utype);
          auto* st = t.GetPointer<flatbuffers::Table*>(f->offset());
          if (member != nullptr && st != nullptr) table(*member, *st);
          break;
        }
        default: break;
      }
    }
  }

 private:
  void structure(const reflection::Object& o, std::uint8_t* p) {
    if (&o == ref_) {
      visit_(p);
      return;
    }
    for (const reflection::Field* f : fields_by_id(o)) {
      const reflection::Type& type = *f->type();
      if (type.base_type() == reflection::Obj) {
        structure(*s_.objects()->Get(type.index()), p + f->offset());
      } else if (type.base_type() == reflection::Array && type.element() == reflection::Obj) {
        const reflection::Object& sub = *s_.objects()->Get(type.index());
        for (std::size_t i = 0; i < type.fixed_length(); ++i) structure(sub, p + f->offset() + i * sub.bytesize());
      }
    }
  }

  const reflection::Schema& s_;
  const reflection::Object* ref_;
  const std::function<void(std::uint8_t*)>& visit_;
};

}  // namespace

std::string dump_json(const reflection::Object& type, const flatbuffers::Table& table) {
  std::string out;
  Dumper(out).table(type, table);
  return out;
}

namespace {

/// An integer scalar's value, sign-extended by its type.
std::int64_t integer_at(reflection::BaseType t, const std::uint8_t* p) {
  switch (t) {
    case reflection::Byte: return flatbuffers::ReadScalar<std::int8_t>(p);
    case reflection::Short: return flatbuffers::ReadScalar<std::int16_t>(p);
    case reflection::Int: return flatbuffers::ReadScalar<std::int32_t>(p);
    case reflection::Long: return flatbuffers::ReadScalar<std::int64_t>(p);
    case reflection::UShort: return flatbuffers::ReadScalar<std::uint16_t>(p);
    case reflection::UInt: return flatbuffers::ReadScalar<std::uint32_t>(p);
    case reflection::ULong: return std::int64_t(flatbuffers::ReadScalar<std::uint64_t>(p));
    default: return flatbuffers::ReadScalar<std::uint8_t>(p);  // UType, Bool, UByte
  }
}

class EnumWalker {
 public:
  EnumWalker() : s_(schema()) {}

  /// Whether the tree holds an unlisted value; `trail` then names it, innermost first.
  bool table(const reflection::Object& o, const flatbuffers::Table& t) {
    for (const reflection::Field* f : *o.fields()) {
      if (f->deprecated()) continue;
      const reflection::Type& ft = *f->type();
      const auto base = ft.base_type();
      if (base == reflection::UType) continue;  // with its union, below
      if (detail::is_scalar(base) && ft.index() >= 0) {
        const std::uint8_t* p = t.GetAddressOf(f->offset());
        if (p != nullptr && unlisted(ft.index(), integer_at(base, p))) return found(*f);
      } else if (base == reflection::Obj) {
        const reflection::Object& sub = *s_.objects()->Get(ft.index());
        if (sub.is_struct()) {
          const std::uint8_t* p = t.GetAddressOf(f->offset());
          if (p != nullptr && structure(sub, p)) return found(*f);
        } else if (const auto* st = t.GetPointer<const flatbuffers::Table*>(f->offset()); st && table(sub, *st)) {
          return found(*f);
        }
      } else if (base == reflection::Vector) {
        const auto* v = t.GetPointer<const flatbuffers::VectorOfAny*>(f->offset());
        if (v == nullptr) continue;
        const auto et = ft.element();
        if (detail::is_scalar(et) && ft.index() >= 0) {
          const std::size_t size = flatbuffers::GetTypeSize(et);
          for (std::size_t i = 0; i < v->size(); ++i)
            if (unlisted(ft.index(), integer_at(et, v->Data() + i * size))) return found(*f, i);
        } else if (et == reflection::Obj) {
          const reflection::Object& sub = *s_.objects()->Get(ft.index());
          for (std::size_t i = 0; i < v->size(); ++i) {
            const bool hit = sub.is_struct()
                                 ? structure(sub, v->Data() + i * sub.bytesize())
                                 : table(sub, *flatbuffers::GetAnyVectorElemPointer<const flatbuffers::Table>(v, i));
            if (hit) return found(*f, i);
          }
        }
      } else if (base == reflection::Union) {
        const reflection::Field* tf = detail::union_type_field(o, *f);
        const std::uint8_t tag = tf ? t.GetField<std::uint8_t>(tf->offset(), 0) : 0;
        const reflection::Object* member = detail::union_member(s_, *f, tag);
        if (tag != 0 && member == nullptr) {
          message_ = std::to_string(tag) + ", not a member of " + short_name(*s_.enums()->Get(ft.index()));
          return found(*f);
        }
        const auto* st = t.GetPointer<const flatbuffers::Table*>(f->offset());
        if (tag != 0 && st == nullptr) {  // verifies, but every reader would dereference it
          message_ = "a union's tag names a member but its value is absent";
          return found(*f);
        }
        if (tag == 0 && st != nullptr) {  // verifies, but the object API drops the value on repack
          message_ = "a union holds a value but its tag is NONE";
          return found(*f);
        }
        if (member != nullptr && st != nullptr && table(*member, *st)) return found(*f);
      }
    }
    return false;
  }

  std::string path() const {
    std::string out;
    for (auto it = trail_.rbegin(); it != trail_.rend(); ++it) out += (out.empty() ? "" : ".") + *it;
    return out + ": " + message_;
  }

 private:
  static std::string short_name(const reflection::Enum& e) {
    const std::string_view n = e.name()->string_view();
    const auto dot = n.rfind('.');
    return std::string(dot == std::string_view::npos ? n : n.substr(dot + 1));
  }

  bool unlisted(std::int32_t index, std::int64_t value) {
    const reflection::Enum& e = *s_.enums()->Get(index);
    bool listed = false;
    bool flags = false;
    if (e.attributes() != nullptr)
      for (const reflection::KeyValue* kv : *e.attributes()) flags = flags || kv->key()->string_view() == "bit_flags";
    if (flags) {
      std::uint64_t all = 0;  // a bit_flags enum's values are its members' bits
      for (const reflection::EnumVal* v : *e.values()) all |= std::uint64_t(v->value());
      listed = (std::uint64_t(value) & ~all) == 0;
    } else if (e.underlying_type()->base_type() == reflection::ULong) {
      // Members are sorted as unsigned, which the signed key search would misread.
      for (const reflection::EnumVal* v : *e.values()) listed = listed || v->value() == value;
    } else {
      listed = e.values()->LookupByKey(value) != nullptr;
    }
    if (!listed)
      message_ = (e.underlying_type()->base_type() == reflection::ULong ? std::to_string(std::uint64_t(value))
                                                                         : std::to_string(value)) +
                 ", not a member of " + short_name(e);
    return !listed;
  }

  bool structure(const reflection::Object& o, const std::uint8_t* p) {
    for (const reflection::Field* f : *o.fields()) {
      const reflection::Type& ft = *f->type();
      const std::uint8_t* fp = p + f->offset();
      if (detail::is_scalar(ft.base_type()) && ft.index() >= 0) {
        if (unlisted(ft.index(), integer_at(ft.base_type(), fp))) return found(*f);
      } else if (ft.base_type() == reflection::Obj) {
        if (structure(*s_.objects()->Get(ft.index()), fp)) return found(*f);
      } else if (ft.base_type() == reflection::Array) {
        const auto et = ft.element();
        for (std::size_t i = 0; i < ft.fixed_length(); ++i) {
          bool hit = false;
          if (et == reflection::Obj) {
            const reflection::Object& sub = *s_.objects()->Get(ft.index());
            hit = structure(sub, fp + i * sub.bytesize());
          } else if (detail::is_scalar(et) && ft.index() >= 0) {
            hit = unlisted(ft.index(), integer_at(et, fp + i * flatbuffers::GetTypeSize(et)));
          }
          if (hit) return found(*f, i);
        }
      }
    }
    return false;
  }

  bool found(const reflection::Field& f) {
    trail_.push_back(f.name()->str());
    return true;
  }
  bool found(const reflection::Field& f, std::size_t i) {
    trail_.push_back(f.name()->str() + "[" + std::to_string(i) + "]");
    return true;
  }

  const reflection::Schema& s_;
  std::vector<std::string> trail_;  // innermost first, built only on a find
  std::string message_;
};

}  // namespace

std::string reflective_first_invalid_enum_or_union(const reflection::Object& type, const flatbuffers::Table& table) {
  EnumWalker w;
  return w.table(type, table) ? w.path() : std::string();
}

std::string first_invalid_enum_or_union(const reflection::Object& type, const flatbuffers::Table& table) {
  // The plan says whether there is one; only a table that has one is walked for its path.
  const bool invalid = detail::planned_has_invalid_enum_or_union(type, table);
  if (!invalid && !self_check()) return {};
  std::string at = reflective_first_invalid_enum_or_union(type, table);
  if (invalid == at.empty()) {
    std::fprintf(stderr, "palladion: the planned check of %s's enums differs from the reflective one (%s)\n",
                 type.name()->c_str(), invalid ? "it found a value that is not there" : at.c_str());
    std::abort();
  }
  return at;
}

std::vector<const std::uint8_t*> reflective_resource_refs(const reflection::Object& type,
                                                          const flatbuffers::Table& table) {
  std::vector<const std::uint8_t*> out;
  RefWalker([&](std::uint8_t* p) { out.push_back(p); }).table(type, const_cast<flatbuffers::Table&>(table));
  return out;
}

std::vector<const std::uint8_t*> resource_refs(const reflection::Object& type, const flatbuffers::Table& table) {
  std::vector<const std::uint8_t*> out;
  detail::planned_resource_refs(type, const_cast<flatbuffers::Table&>(table),
                                [&](std::uint8_t* p) { out.push_back(p); });
  return out;
}

void for_each_resource_ref(const reflection::Object& type, flatbuffers::Table& table,
                           const std::function<void(std::uint32_t& index)>& visit) {
  if (self_check() && resource_refs(type, table) != reflective_resource_refs(type, table)) {
    std::fprintf(stderr, "palladion: the planned walk of %s's resource references differs from the reflective one\n",
                 type.name()->c_str());
    std::abort();
  }
  std::unordered_set<const std::uint8_t*> seen;  // a shared sub-table is rewritten once
  detail::planned_resource_refs(type, table, [&](std::uint8_t* p) {
    if (!seen.insert(p).second) return;
    std::uint32_t index;
    std::memcpy(&index, p, 4);
    visit(index);
    std::memcpy(p, &index, 4);
  });
}

}  // namespace palladion::ir
