#include "package_sites.h"

#include <map>
#include <set>

namespace palladion::fuzz {
namespace {

using reflection::BaseType;

class Walk {
 public:
  std::vector<FieldSites> take(std::uint8_t* package) {
    table(ir::object_of<schema::ScenePackage>(), flatbuffers::GetMutableRoot<flatbuffers::Table>(package));
    std::vector<FieldSites> out;
    for (auto& [field, sites] : found_) out.push_back(std::move(sites));
    return out;
  }

 private:
  void add(const reflection::Object& o, const reflection::Field& f, const Site& s) {
    FieldSites& to = found_[{&o, f.id()}];
    to.object = &o, to.field = &f;
    to.sites.push_back(s);
  }

  const reflection::Enum* enum_of(const reflection::Type& t) const {
    return t.index() >= 0 ? s_.enums()->Get(t.index()) : nullptr;
  }

  void structure(const reflection::Object& o, std::uint8_t* p) {
    for (const reflection::Field* f : ir::fields_by_id(o)) {
      const reflection::Type& t = *f->type();
      if (t.base_type() == reflection::Obj) structure(*s_.objects()->Get(t.index()), p + f->offset());
      else if (t.base_type() <= reflection::Double)
        add(o, *f, {Site::Kind::Scalar, t.base_type(), enum_of(t), p + f->offset(), 0});
    }
  }

  void table(const reflection::Object& o, flatbuffers::Table* t) {
    if (!t || !seen_.insert(t).second) return;
    for (const reflection::Field* f : ir::fields_by_id(o)) {
      std::uint8_t* const p = t->GetAddressOf(f->offset());
      if (!p) continue;
      const reflection::Type& type = *f->type();
      const BaseType bt = type.base_type();
      if (bt == reflection::UType) continue;  // another member's tag makes a corrupt buffer, not another script
      if (bt <= reflection::Double) {
        add(o, *f, {Site::Kind::Scalar, bt, enum_of(type), p, 0});
      } else if (bt == reflection::String) {
        add(o, *f, {Site::Kind::String, reflection::UByte, nullptr, follow(p), 1});
      } else if (bt == reflection::Vector) {
        vector(o, *f, follow(p));
      } else if (bt == reflection::Obj) {
        const reflection::Object& sub = *s_.objects()->Get(type.index());
        if (sub.is_struct()) structure(sub, p);
        else table(sub, reinterpret_cast<flatbuffers::Table*>(follow(p)));
      } else if (bt == reflection::Union) {
        const reflection::Object* member = nullptr;
        for (const reflection::Field* tag : ir::fields_by_id(o))
          if (tag->id() + 1 == f->id())
            if (const auto* v = s_.enums()->Get(type.index())->values()->LookupByKey(
                    t->GetField<std::uint8_t>(tag->offset(), 0));
                v && v->value() != 0)
              member = s_.objects()->Get(v->union_type()->index());
        if (member) table(*member, reinterpret_cast<flatbuffers::Table*>(follow(p)));
      }
    }
  }

  void vector(const reflection::Object& o, const reflection::Field& f, std::uint8_t* v) {
    const reflection::Type& type = *f.type();
    const std::uint32_t n = flatbuffers::ReadScalar<flatbuffers::uoffset_t>(v);
    std::uint8_t* const first = v + sizeof(flatbuffers::uoffset_t);
    if (type.element() <= reflection::Double) {
      const auto size = std::uint32_t(flatbuffers::GetTypeSize(type.element()));
      add(o, f, {Site::Kind::Scalars, type.element(), enum_of(type), v, size});
    } else if (type.element() == reflection::Obj) {
      const reflection::Object& sub = *s_.objects()->Get(type.index());
      if (sub.is_struct()) {
        add(o, f, {Site::Kind::Structs, reflection::Obj, nullptr, v, std::uint32_t(sub.bytesize())});
        for (std::uint32_t i = 0; i < n; ++i) structure(sub, first + std::size_t(i) * sub.bytesize());
      } else {
        add(o, f, {Site::Kind::Tables, reflection::Obj, nullptr, v, 4});
        for (std::uint32_t i = 0; i < n; ++i)
          table(sub, reinterpret_cast<flatbuffers::Table*>(follow(first + std::size_t(i) * 4)));
      }
    } else if (type.element() == reflection::String) {
      add(o, f, {Site::Kind::Tables, reflection::String, nullptr, v, 4});
      for (std::uint32_t i = 0; i < n; ++i)
        add(o, f, {Site::Kind::String, reflection::UByte, nullptr, follow(first + std::size_t(i) * 4), 1});
    }
  }

  static std::uint8_t* follow(std::uint8_t* p) { return p + flatbuffers::ReadScalar<flatbuffers::uoffset_t>(p); }

  const reflection::Schema& s_ = ir::schema();
  std::map<std::pair<const reflection::Object*, std::uint16_t>, FieldSites> found_;
  std::set<const flatbuffers::Table*> seen_;
};

}  // namespace

std::vector<FieldSites> sites_of(std::uint8_t* package) { return Walk().take(package); }

}  // namespace palladion::fuzz
