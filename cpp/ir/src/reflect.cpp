#include "palladion/ir/reflect.h"

#include <cinttypes>
#include <cstdio>
#include <cstring>
#include <functional>
#include <string>
#include <unordered_set>
#include <vector>

#include "walk.h"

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
  explicit RefWalker(const std::function<void(std::uint32_t&)>& visit)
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
      if (seen_.insert(p).second) {  // a shared sub-table is rewritten once
        std::uint32_t index;
        std::memcpy(&index, p, 4);
        visit_(index);
        std::memcpy(p, &index, 4);
      }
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
  const std::function<void(std::uint32_t&)>& visit_;
  std::unordered_set<const std::uint8_t*> seen_;
};

}  // namespace

std::string dump_json(const reflection::Object& type, const flatbuffers::Table& table) {
  std::string out;
  Dumper(out).table(type, table);
  return out;
}

std::optional<UnionMismatch> first_mismatched_union(const reflection::Object& type, const flatbuffers::Table& table) {
  const reflection::Schema& s = schema();
  std::vector<std::string> trail;  // the failing path, innermost first, built only on failure
  bool untagged = false;
  std::function<bool(const reflection::Object&, const flatbuffers::Table&)> walk =
      [&](const reflection::Object& o, const flatbuffers::Table& t) {
        for (const reflection::Field* f : *o.fields()) {
          const reflection::Type& ft = *f->type();
          const auto base = ft.base_type();
          if (base == reflection::Obj && !s.objects()->Get(ft.index())->is_struct()) {
            const auto* st = t.GetPointer<const flatbuffers::Table*>(f->offset());
            if (st && walk(*s.objects()->Get(ft.index()), *st)) return trail.push_back(f->name()->str()), true;
          } else if (base == reflection::Vector && ft.element() == reflection::Obj &&
                     !s.objects()->Get(ft.index())->is_struct()) {
            const auto* v = t.GetPointer<const flatbuffers::VectorOfAny*>(f->offset());
            for (std::size_t i = 0; v && i < v->size(); ++i)
              if (walk(*s.objects()->Get(ft.index()), *flatbuffers::GetAnyVectorElemPointer<const flatbuffers::Table>(v, i)))
                return trail.push_back(f->name()->str() + "[" + std::to_string(i) + "]"), true;
          } else if (base == reflection::Union) {
            const reflection::Field* tf = detail::union_type_field(o, *f);
            const std::uint8_t tag = tf ? t.GetField<std::uint8_t>(tf->offset(), 0) : 0;
            const auto* st = t.GetPointer<const flatbuffers::Table*>(f->offset());
            if ((tag != 0) != (st != nullptr)) {
              untagged = tag == 0;
              return trail.push_back(f->name()->str()), true;
            }
            const reflection::Object* member = detail::union_member(s, *f, tag);
            if (member && st && walk(*member, *st)) return trail.push_back(f->name()->str()), true;
          }
        }
        return false;
      };
  if (!walk(type, table)) return std::nullopt;
  std::string path;
  for (auto it = trail.rbegin(); it != trail.rend(); ++it) path += (path.empty() ? "" : ".") + *it;
  return UnionMismatch{std::move(path), untagged};
}

void for_each_resource_ref(const reflection::Object& type, flatbuffers::Table& table,
                           const std::function<void(std::uint32_t& index)>& visit) {
  RefWalker(visit).table(type, table);
}

}  // namespace palladion::ir
