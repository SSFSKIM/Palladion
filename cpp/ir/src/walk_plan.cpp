// The planned walks (walk_plan.h). Both follow one compiled form: a table's fields that
// hold a value the walk visits, or lead to one, each with where it is; every other field
// is left out, and so is every table that leads nowhere. A struct's visited values are
// one flat list of offsets, its nested structs and arrays included.
#include "walk_plan.h"

#include <algorithm>
#include <array>
#include <bitset>
#include <memory>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

#include "palladion/ir/schema.h"
#include "walk.h"

namespace palladion::ir::detail {

namespace {

/// The values an enum declares.
class EnumValues {
 public:
  explicit EnumValues(const reflection::Enum& e) {
    if (e.attributes() != nullptr)
      for (const reflection::KeyValue* kv : *e.attributes()) flags_ = flags_ || kv->key()->string_view() == "bit_flags";
    for (const reflection::EnumVal* v : *e.values()) {
      const auto value = std::uint64_t(v->value());
      bits_ |= value;
      if (value < low_.size())
        low_.set(value);
      else
        rest_.push_back(value);
    }
    std::sort(rest_.begin(), rest_.end());
  }

  /// A bit_flags enum's values are its members' bits; any other's are its members.
  bool lists(std::uint64_t value) const {
    if (flags_) return (value & ~bits_) == 0;
    return value < low_.size() ? low_[value] : std::binary_search(rest_.begin(), rest_.end(), value);
  }

 private:
  bool flags_ = false;
  std::uint64_t bits_ = 0;
  std::bitset<256> low_;
  std::vector<std::uint64_t> rest_;
};

/// A value the walk visits: a stored enum value, or (`values` null) a ResourceRef.
struct Leaf {
  std::uint32_t offset = 0;  // from the field's, the struct's or the element's start
  reflection::BaseType type = reflection::None;
  const EnumValues* values = nullptr;
};

struct TableWalk;

struct Step {
  enum class Kind : std::uint8_t { Inline, VectorOfInline, Table, VectorOfTables, Union };
  Kind kind = Kind::Inline;
  flatbuffers::voffset_t offset = 0;
  flatbuffers::voffset_t type_offset = 0;  // a union's type field; 0 when it has none
  std::uint32_t stride = 0;                // a vector's element
  std::vector<Leaf> leaves;                // Inline, VectorOfInline
  const TableWalk* table = nullptr;
  std::bitset<256> listed;                 // a union's tags that name a member
  std::vector<const TableWalk*> members;   // by tag; null for one that leads nowhere
};

struct TableWalk {
  std::vector<Step> steps;
};

enum class Of { Enums, Refs };

/// The walks of every table of the schema that leads to a visited value.
template <Of kOf>
class Plan {
 public:
  Plan() : s_(schema()), ref_(&object("palladion.schema.ResourceRef")) {
    // Which types lead to a visited value, to a fixed point: the schema's tables are recursive.
    for (bool grew = true; grew;) {
      grew = false;
      for (const reflection::Object* o : *s_.objects())
        if (!leads_.contains(o) && finds(*o)) grew = leads_.emplace(o, nullptr).second;
    }
    for (auto& [o, walk] : leads_)
      if (!o->is_struct()) walk = std::make_unique<TableWalk>();
    for (auto& [o, walk] : leads_)
      if (walk)
        for (const reflection::Field* f : fields_by_id(*o)) add(*o, *f, walk->steps);
  }

  const TableWalk* find(const reflection::Object& o) const {
    const auto it = leads_.find(&o);
    return it == leads_.end() ? nullptr : it->second.get();
  }

 private:
  const reflection::Object& object_at(const reflection::Type& t) const { return *s_.objects()->Get(t.index()); }
  static bool is_enum(reflection::BaseType t, const reflection::Type& type) { return is_scalar(t) && type.index() >= 0; }

  /// Whether a field of `o` is a visited value or leads to one through the types known to so far.
  bool finds(const reflection::Object& o) const {
    if (kOf == Of::Refs && &o == ref_) return true;
    for (const reflection::Field* f : *o.fields()) {
      const reflection::Type& t = *f->type();
      const auto base = t.base_type();
      const auto of = base == reflection::Vector || base == reflection::Array ? t.element() : base;
      if (of == reflection::Obj && leads_.contains(&object_at(t))) return true;
      if (kOf == Of::Enums && (base == reflection::Union || (base != reflection::UType && is_enum(of, t)))) return true;
      if (kOf == Of::Refs && base == reflection::Union)
        for (int tag = 1; tag < 256; ++tag)
          if (const auto* m = union_member(s_, *f, std::uint8_t(tag)); m != nullptr && leads_.contains(m)) return true;
    }
    return false;
  }

  Leaf enum_leaf(const reflection::Type& t, reflection::BaseType stored, std::uint32_t offset) {
    auto& values = values_[t.index()];
    if (!values) values = std::make_unique<EnumValues>(*s_.enums()->Get(t.index()));
    return {offset, stored, values.get()};
  }

  void struct_leaves(const reflection::Object& o, std::uint32_t at, std::vector<Leaf>& out) {
    if (kOf == Of::Refs && &o == ref_) {
      out.push_back({at, reflection::None, nullptr});
      return;
    }
    for (const reflection::Field* f : fields_by_id(o)) {
      const reflection::Type& t = *f->type();
      const bool array = t.base_type() == reflection::Array;
      const auto of = array ? t.element() : t.base_type();
      const std::uint32_t stride =
          of == reflection::Obj ? std::uint32_t(object_at(t).bytesize()) : std::uint32_t(flatbuffers::GetTypeSize(of));
      for (std::uint32_t i = 0; i < (array ? t.fixed_length() : 1u); ++i) {
        const std::uint32_t p = at + f->offset() + i * stride;
        if (of == reflection::Obj)
          struct_leaves(object_at(t), p, out);
        else if (kOf == Of::Enums && is_enum(of, t))
          out.push_back(enum_leaf(t, of, p));
      }
    }
  }

  void add(const reflection::Object& o, const reflection::Field& f, std::vector<Step>& steps) {
    const reflection::Type& t = *f.type();
    const auto base = t.base_type();
    if (kOf == Of::Enums && f.deprecated()) return;
    if (base == reflection::UType) return;  // with its union
    Step step;
    step.offset = f.offset();
    const bool vector = base == reflection::Vector;
    const auto of = vector ? t.element() : base;
    if (of == reflection::Obj) {
      const reflection::Object& sub = object_at(t);
      if (sub.is_struct()) {
        step.kind = vector ? Step::Kind::VectorOfInline : Step::Kind::Inline;
        step.stride = std::uint32_t(sub.bytesize());
        struct_leaves(sub, 0, step.leaves);
        if (step.leaves.empty()) return;
      } else {
        step.kind = vector ? Step::Kind::VectorOfTables : Step::Kind::Table;
        step.table = find(sub);
        if (step.table == nullptr) return;
      }
    } else if (kOf == Of::Enums && is_enum(of, t)) {
      step.kind = vector ? Step::Kind::VectorOfInline : Step::Kind::Inline;
      step.stride = std::uint32_t(flatbuffers::GetTypeSize(of));
      step.leaves.push_back(enum_leaf(t, of, 0));
    } else if (base == reflection::Union) {
      step.kind = Step::Kind::Union;
      if (const reflection::Field* tf = union_type_field(o, f)) step.type_offset = tf->offset();
      step.members.assign(256, nullptr);
      bool leads = kOf == Of::Enums;  // every union's tag is checked
      for (int tag = 1; tag < 256; ++tag)
        if (const reflection::Object* m = union_member(s_, f, std::uint8_t(tag))) {
          step.listed.set(std::size_t(tag));
          step.members[std::size_t(tag)] = find(*m);
          leads = leads || step.members[std::size_t(tag)] != nullptr;
        }
      if (!leads) return;
    } else {
      return;
    }
    steps.push_back(std::move(step));
  }

  const reflection::Schema& s_;
  const reflection::Object* ref_;
  std::unordered_map<std::int32_t, std::unique_ptr<EnumValues>> values_;
  std::unordered_map<const reflection::Object*, std::unique_ptr<TableWalk>> leads_;  // null for a struct
};

template <Of kOf>
const Plan<kOf>& plan() {
  static const Plan<kOf>* const p = new Plan<kOf>();
  return *p;
}

const std::uint8_t* deref(const std::uint8_t* p) { return p + flatbuffers::ReadScalar<flatbuffers::uoffset_t>(p); }

/// A stored integer, sign-extended by its type.
std::uint64_t stored(reflection::BaseType t, const std::uint8_t* p) {
  switch (t) {
    case reflection::Byte: return std::uint64_t(std::int64_t(flatbuffers::ReadScalar<std::int8_t>(p)));
    case reflection::Short: return std::uint64_t(std::int64_t(flatbuffers::ReadScalar<std::int16_t>(p)));
    case reflection::Int: return std::uint64_t(std::int64_t(flatbuffers::ReadScalar<std::int32_t>(p)));
    case reflection::UShort: return flatbuffers::ReadScalar<std::uint16_t>(p);
    case reflection::UInt: return flatbuffers::ReadScalar<std::uint32_t>(p);
    case reflection::Long:
    case reflection::ULong: return flatbuffers::ReadScalar<std::uint64_t>(p);
    default: return *p;  // UType, Bool, UByte
  }
}

/// Follows a plan. `leaf(Leaf, address)` and, for a union, `tag(Step, tag, value present)`
/// return true to end the walk, which then returns true.
template <class LeafFn, class TagFn>
class Walk {
 public:
  Walk(LeafFn leaf, TagFn tag) : leaf_(std::move(leaf)), tag_(std::move(tag)) {}

  bool table(const TableWalk& walk, const std::uint8_t* t) {
    // The table's vtable, read once: a field's place in the table, or null when absent.
    const std::uint8_t* vtable = t - flatbuffers::ReadScalar<flatbuffers::soffset_t>(t);
    const auto vsize = flatbuffers::ReadScalar<flatbuffers::voffset_t>(vtable);
    const auto at = [&](flatbuffers::voffset_t field) -> const std::uint8_t* {
      if (field >= vsize) return nullptr;
      const auto o = flatbuffers::ReadScalar<flatbuffers::voffset_t>(vtable + field);
      return o != 0 ? t + o : nullptr;
    };
    for (const Step& step : walk.steps) {
      const std::uint8_t* p = at(step.offset);
      if (step.kind == Step::Kind::Union) {
        const std::uint8_t* tp = step.type_offset != 0 ? at(step.type_offset) : nullptr;
        const std::uint8_t tag = tp != nullptr ? *tp : std::uint8_t(0);
        if (tag_(step, tag, p != nullptr)) return true;
        const TableWalk* member = step.members[tag];
        if (p != nullptr && member != nullptr && table(*member, deref(p))) return true;
        continue;
      }
      if (p == nullptr) continue;
      switch (step.kind) {
        case Step::Kind::Inline:
          if (leaves(step, p)) return true;
          break;
        case Step::Kind::Table:
          if (table(*step.table, deref(p))) return true;
          break;
        case Step::Kind::VectorOfInline: {
          const std::uint8_t* v = deref(p);
          const auto n = flatbuffers::ReadScalar<flatbuffers::uoffset_t>(v);
          const std::uint8_t* e = v + sizeof(flatbuffers::uoffset_t);
          for (std::uint32_t i = 0; i < n; ++i, e += step.stride)
            if (leaves(step, e)) return true;
          break;
        }
        case Step::Kind::VectorOfTables: {
          const std::uint8_t* v = deref(p);
          const auto n = flatbuffers::ReadScalar<flatbuffers::uoffset_t>(v);
          const std::uint8_t* e = v + sizeof(flatbuffers::uoffset_t);
          for (std::uint32_t i = 0; i < n; ++i, e += sizeof(flatbuffers::uoffset_t))
            if (table(*step.table, deref(e))) return true;
          break;
        }
        case Step::Kind::Union: break;  // above
      }
    }
    return false;
  }

 private:
  bool leaves(const Step& step, const std::uint8_t* p) {
    for (const Leaf& leaf : step.leaves)
      if (leaf_(leaf, p + leaf.offset)) return true;
    return false;
  }

  LeafFn leaf_;
  TagFn tag_;
};

}  // namespace

bool planned_has_invalid_enum_or_union(const reflection::Object& type, const flatbuffers::Table& table) {
  const TableWalk* walk = plan<Of::Enums>().find(type);
  if (walk == nullptr) return false;
  // As EnumWalker: a tag that names no member, a tag without its value, a value under NONE.
  return Walk([](const Leaf& leaf, const std::uint8_t* p) { return !leaf.values->lists(stored(leaf.type, p)); },
              [](const Step& step, std::uint8_t tag, bool value) {
                return (tag != 0 && !step.listed[tag]) || (tag != 0) != value;
              })
      .table(*walk, reinterpret_cast<const std::uint8_t*>(&table));
}

void planned_resource_refs(const reflection::Object& type, flatbuffers::Table& table,
                           const std::function<void(std::uint8_t*)>& visit) {
  const TableWalk* walk = plan<Of::Refs>().find(type);
  if (walk == nullptr) return;
  Walk([&](const Leaf&, const std::uint8_t* p) { return visit(const_cast<std::uint8_t*>(p)), false; },
       [](const Step&, std::uint8_t, bool) { return false; })
      .table(*walk, reinterpret_cast<const std::uint8_t*>(&table));
}

}  // namespace palladion::ir::detail
