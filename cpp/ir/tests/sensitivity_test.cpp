// The reflection-driven hash-sensitivity test (G2): for every table of the schema,
// a buffer with every field populated is built from the binary schema alone, and
// each field is then changed one at a time. A semantic field must change the
// canonical hash; a non_semantic one must not. A field added to the schema later is
// covered here with no new code.
#include <gtest/gtest.h>

#include <cstring>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "palladion/ir/hash.h"

namespace palladion::ir {
namespace {

using Offset = flatbuffers::uoffset_t;

bool scalar(reflection::BaseType t) { return t >= reflection::UType && t <= reflection::Double; }

enum class Change {
  None,
  Value,   // a scalar, string, struct member or vector element differs
  Absent,  // a sub-table, struct or union is absent
  Member,  // a union holds another member
  Length,  // a vector has another length
  Child,   // the content of a sub-table, of a vector's first table or of a union's
           // member differs, with presence, length and union tag unchanged
};

struct Mutation {
  const reflection::Field* field = nullptr;
  Change change = Change::None;
  std::size_t byte = 0;  // Value on a struct: which byte of the struct to flip
};

/// The deterministic contents of a struct, `size` bytes.
std::vector<std::uint8_t> pattern(std::size_t size, std::uint8_t seed) {
  std::vector<std::uint8_t> b(size);
  for (std::size_t i = 0; i < size; ++i) b[i] = std::uint8_t(seed + 7 * i + 1);
  return b;
}

constexpr int kMaxDepth = 6;

std::vector<const reflection::Object*> union_members(const reflection::Field& f) {
  const reflection::Schema& s = schema();
  std::vector<const reflection::Object*> out;
  for (const reflection::EnumVal* v : *s.enums()->Get(f.type()->index())->values())
    if (v->value() != 0) out.push_back(s.objects()->Get(v->union_type()->index()));
  return out;
}

/// Whether a table of `o` can hold content that the canonical hash must see: a
/// semantic field reaching a scalar, string, struct, or a table that can.
bool has_content(const reflection::Object& o, int depth = 0) {
  if (depth > kMaxDepth) return false;
  const reflection::Schema& s = schema();
  for (const reflection::Field* f : fields_by_id(o)) {
    if (has_attribute(*f, "non_semantic")) continue;
    const reflection::Type& t = *f->type();
    switch (t.base_type()) {
      case reflection::UType: break;
      case reflection::Obj:
        if (s.objects()->Get(t.index())->is_struct() || has_content(*s.objects()->Get(t.index()), depth + 1)) return true;
        break;
      case reflection::Vector:
        if (t.element() != reflection::Obj || s.objects()->Get(t.index())->is_struct() ||
            has_content(*s.objects()->Get(t.index()), depth + 1))
          return true;
        break;
      case reflection::Union:
        for (const reflection::Object* m : union_members(*f))
          if (has_content(*m, depth + 1)) return true;
        break;
      default: return true;
    }
  }
  return false;
}

/// The member a union holds in the base buffer: the first that can hold content.
const reflection::Object* base_member(const reflection::Field& f) {
  auto members = union_members(f);
  for (const reflection::Object* m : members)
    if (has_content(*m)) return m;
  return members.front();
}

class FullBuilder {
 public:
  FullBuilder() : s_(schema()) { fbb_.ForceDefaults(true); }

  /// A table of `o` with every field present, its sub-tables populated, with `m`
  /// applied to one of its fields.
  std::vector<std::uint8_t> build(const reflection::Object& o, const Mutation& m) {
    fbb_.Clear();
    fbb_.Finish(flatbuffers::Offset<void>(table(o, m)));
    return {fbb_.GetBufferPointer(), fbb_.GetBufferPointer() + fbb_.GetSize()};
  }

 private:
  /// A table of `o` whose first content-bearing field is populated; `alt` changes
  /// that content (and only that) deep down.
  Offset child(const reflection::Object& o, bool alt, int depth = 0) {
    const reflection::Field* f = nullptr;
    if (depth <= kMaxDepth) {
      for (const reflection::Field* g : fields_by_id(o)) {
        if (g->type()->base_type() == reflection::UType || has_attribute(*g, "non_semantic")) continue;
        const reflection::Type& t = *g->type();
        const bool table_like = t.base_type() == reflection::Union ||
                                (t.base_type() == reflection::Obj && !s_.objects()->Get(t.index())->is_struct()) ||
                                (t.base_type() == reflection::Vector && t.element() == reflection::Obj &&
                                 !s_.objects()->Get(t.index())->is_struct());
        if (table_like) {
          const reflection::Object* sub = t.base_type() == reflection::Union ? base_member(*g)
                                                                             : s_.objects()->Get(t.index());
          if (!has_content(*sub, depth + 1)) continue;
        }
        f = g;
        break;
      }
    }
    if (f == nullptr) return empty_table();
    const reflection::Type& t = *f->type();
    const auto bt = t.base_type();
    Offset off = 0;
    const reflection::Object* member = nullptr;
    if (bt == reflection::String) {
      off = fbb_.CreateString(alt ? "B" : "A").o;
    } else if (bt == reflection::Vector) {
      off = vector(t, std::uint8_t(f->id() + 3), alt ? Change::Child : Change::None, 0, depth + 1);
    } else if (bt == reflection::Union) {
      member = base_member(*f);
      off = child(*member, alt, depth + 1);
    } else if (bt == reflection::Obj && !s_.objects()->Get(t.index())->is_struct()) {
      off = child(*s_.objects()->Get(t.index()), alt, depth + 1);
    }
    const Offset start = fbb_.StartTable();
    if (scalar(bt)) {
      const std::size_t size = flatbuffers::GetTypeSize(bt);
      std::vector<std::uint8_t> b = pattern(size, std::uint8_t(f->id() + 3));
      if (bt == reflection::Bool) b[0] = alt ? 0 : 1;
      else if (alt) b[0] ^= 0x5a;
      push(*f, b.data(), size, size);
    } else if (bt == reflection::Obj && s_.objects()->Get(t.index())->is_struct()) {
      const reflection::Object& st = *s_.objects()->Get(t.index());
      std::vector<std::uint8_t> b = pattern(st.bytesize(), std::uint8_t(f->id() + 3));
      if (alt) b[0] ^= 0x01;
      push(*f, b.data(), b.size(), std::size_t(st.minalign()));
    } else {
      if (member != nullptr) {
        const std::uint8_t tag = member_value(*f, member);
        push(*detail_type_field(o, *f), &tag, 1, 1);
      }
      fbb_.AddOffset(f->offset(), flatbuffers::Offset<void>(off));
    }
    return fbb_.EndTable(start);
  }

  static const reflection::Field* detail_type_field(const reflection::Object& o, const reflection::Field& value) {
    for (const reflection::Field* g : *o.fields())
      if (g->id() + 1 == value.id() && g->type()->base_type() == reflection::UType) return g;
    return nullptr;
  }

  Offset empty_table() { return fbb_.EndTable(fbb_.StartTable()); }

  std::uint8_t member_value(const reflection::Field& f, const reflection::Object* member) {
    const reflection::Enum* e = s_.enums()->Get(f.type()->index());
    for (const reflection::EnumVal* v : *e->values())
      if (v->value() != 0 && s_.objects()->Get(v->union_type()->index()) == member) return std::uint8_t(v->value());
    return 0;
  }

  Offset table(const reflection::Object& o, const Mutation& m) {
    const auto& fields = fields_by_id(o);
    std::map<const reflection::Field*, Offset> offsets;
    std::map<const reflection::Field*, const reflection::Object*> members;
    for (const reflection::Field* f : fields) {
      const bool mutated = m.field == f;
      const Change change = mutated ? m.change : Change::None;
      const reflection::Type& type = *f->type();
      switch (type.base_type()) {
        case reflection::String:
          offsets[f] = fbb_.CreateString(mutated ? "changed" : "text").o;
          break;
        case reflection::Vector:
          offsets[f] = vector(type, std::uint8_t(f->id()), change, m.byte, 0);
          break;
        case reflection::Obj:
          if (!s_.objects()->Get(type.index())->is_struct() && change != Change::Absent)
            offsets[f] = child(*s_.objects()->Get(type.index()), change == Change::Child);
          break;
        case reflection::Union: {
          if (change == Change::Absent) break;
          const reflection::Object* member = base_member(*f);
          if (change == Change::Member)
            for (const reflection::Object* other : union_members(*f))
              if (other != member) {
                member = other;
                break;
              }
          members[f] = member;
          offsets[f] = child(*member, change == Change::Child);
          break;
        }
        default: break;
      }
    }
    const Offset start = fbb_.StartTable();
    for (const reflection::Field* f : fields) {
      const bool mutated = m.field == f;
      const reflection::Type& type = *f->type();
      const auto bt = type.base_type();
      if (bt == reflection::UType) {
        const reflection::Field* value = nullptr;
        for (const reflection::Field* g : fields)
          if (g->id() == f->id() + 1) value = g;
        auto it = members.find(value);
        if (it == members.end()) continue;  // the union is absent
        const std::uint8_t v = member_value(*value, it->second);
        push(*f, &v, 1, 1);
      } else if (scalar(bt)) {
        const std::size_t size = flatbuffers::GetTypeSize(bt);
        std::vector<std::uint8_t> b = pattern(size, std::uint8_t(f->id()));
        if (bt == reflection::Bool) b[0] = 1;
        if (mutated) b[0] = bt == reflection::Bool ? 0 : std::uint8_t(b[0] ^ 0x5a);
        push(*f, b.data(), size, size);
      } else if (bt == reflection::Obj && s_.objects()->Get(type.index())->is_struct()) {
        if (mutated && m.change == Change::Absent) continue;
        const reflection::Object& st = *s_.objects()->Get(type.index());
        std::vector<std::uint8_t> b = pattern(st.bytesize(), std::uint8_t(f->id()));
        if (mutated && m.change == Change::Value) b[m.byte] ^= 0x01;
        push(*f, b.data(), b.size(), std::size_t(st.minalign()));
      } else if (auto it = offsets.find(f); it != offsets.end()) {
        fbb_.AddOffset(f->offset(), flatbuffers::Offset<void>(it->second));
      }
    }
    return fbb_.EndTable(start);
  }

  void push(const reflection::Field& f, const std::uint8_t* b, std::size_t size, std::size_t align) {
    fbb_.Align(align);
    fbb_.PushBytes(b, size);
    fbb_.TrackField(f.offset(), fbb_.GetSize());
  }

  /// One element (two for Length); Value flips `byte` of the first element; Child
  /// changes the first table element's content.
  Offset vector(const reflection::Type& type, std::uint8_t seed, Change change, std::size_t byte, int depth) {
    const std::size_t n = change == Change::Length ? 2 : 1;
    const auto et = type.element();
    if (scalar(et) || (et == reflection::Obj && s_.objects()->Get(type.index())->is_struct())) {
      const reflection::Object* st = scalar(et) ? nullptr : s_.objects()->Get(type.index());
      const std::size_t elem = st ? st->bytesize() : flatbuffers::GetTypeSize(et);
      const std::size_t align = st ? std::size_t(st->minalign()) : elem;
      std::vector<std::uint8_t> b = pattern(n * elem, seed);
      if (change == Change::Value || change == Change::Child) b[byte] ^= 0x01;
      fbb_.StartVector(n, elem, align);
      fbb_.PushBytes(b.data(), b.size());
      return fbb_.EndVector(n);
    }
    std::vector<flatbuffers::Offset<void>> elems;
    for (std::size_t i = 0; i < n; ++i) {
      const bool alt = i == 0 && (change == Change::Value || change == Change::Child);
      elems.emplace_back(et == reflection::String ? fbb_.CreateString(alt ? "x" : "e").o
                                                  : child(*s_.objects()->Get(type.index()), alt, depth));
    }
    return fbb_.CreateVector(elems).o;
  }

  const reflection::Schema& s_;
  flatbuffers::FlatBufferBuilder fbb_;
};

Hash hash_of(const reflection::Object& o, const std::vector<std::uint8_t>& buf) {
  return canonical_hash(o, *flatbuffers::GetRoot<flatbuffers::Table>(buf.data()));
}

/// The leaf members of a struct as byte ranges (offset of their first byte),
/// recursing through nested structs and every array element.
void leaves(const reflection::Object& st, std::size_t base, std::string prefix,
            std::vector<std::pair<std::string, std::size_t>>& out) {
  const reflection::Schema& s = schema();
  for (const reflection::Field* f : fields_by_id(st)) {
    const reflection::Type& t = *f->type();
    const std::string name = prefix + "." + f->name()->str();
    if (t.base_type() == reflection::Obj) {
      leaves(*s.objects()->Get(t.index()), base + f->offset(), name, out);
    } else if (t.base_type() == reflection::Array) {
      const std::size_t elem =
          scalar(t.element()) ? flatbuffers::GetTypeSize(t.element()) : s.objects()->Get(t.index())->bytesize();
      for (std::size_t i = 0; i < t.fixed_length(); ++i) {
        if (scalar(t.element())) out.emplace_back(name + "[" + std::to_string(i) + "]", base + f->offset() + i * elem);
        else leaves(*s.objects()->Get(t.index()), base + f->offset() + i * elem, name + "[" + std::to_string(i) + "]", out);
      }
    } else {
      out.emplace_back(name, base + f->offset());
    }
  }
}

/// The members of every struct nested in `st`, at any depth, named as that struct's own leaves
/// name them: a struct held only inside another (Affine2d in PathAlt) is reached through it, its
/// bytes among the outer struct's leaves.
void nested_leaves(const reflection::Object& st, std::set<std::string>& out) {
  const reflection::Schema& s = schema();
  for (const reflection::Field* f : fields_by_id(st)) {
    const reflection::Type& t = *f->type();
    if (t.base_type() != reflection::Obj && !(t.base_type() == reflection::Array && t.element() == reflection::Obj))
      continue;
    const reflection::Object& sub = *s.objects()->Get(t.index());
    std::vector<std::pair<std::string, std::size_t>> members;
    leaves(sub, 0, sub.name()->str(), members);
    for (const auto& [name, byte] : members) out.insert(name);
    nested_leaves(sub, out);
  }
}

TEST(HashSensitivity, EveryFieldOfEveryTable) {
  const reflection::Schema& s = schema();
  FullBuilder b;
  std::size_t tables = 0, checks = 0, child_checks = 0;
  std::set<std::string> struct_members;
  for (const reflection::Object* o : *s.objects()) {
    if (o->is_struct()) continue;
    ++tables;
    const Hash base = hash_of(*o, b.build(*o, {}));
    EXPECT_EQ(base, hash_of(*o, b.build(*o, {}))) << o->name()->str() << ": the build is not deterministic";
    for (const reflection::Field* f : fields_by_id(*o)) {
      const reflection::Type& t = *f->type();
      if (t.base_type() == reflection::UType) continue;  // tested through its union
      const bool semantic = !f->deprecated() && !has_attribute(*f, "non_semantic");
      const std::string where = o->name()->str() + "." + f->name()->str();
      auto expect = [&](const Mutation& m, const std::string& what) {
        ++checks;
        const Hash changed = hash_of(*o, b.build(*o, m));
        if (semantic) EXPECT_NE(base, changed) << where << " (" << what << ") does not change the hash";
        else EXPECT_EQ(base, changed) << where << " is deprecated or non_semantic, yet " << what << " changes the hash";
      };
      switch (t.base_type()) {
        case reflection::String: expect({f, Change::Value}, "another value"); break;
        case reflection::Vector:
          expect({f, Change::Length}, "another length");
          if (t.element() == reflection::Obj && !s.objects()->Get(t.index())->is_struct()) {
            if (has_content(*s.objects()->Get(t.index()))) {
              expect({f, Change::Child}, "the first element's content");
              ++child_checks;
            }
          } else if (t.element() == reflection::Obj) {
            const reflection::Object& sub = *s.objects()->Get(t.index());
            std::vector<std::pair<std::string, std::size_t>> members;
            leaves(sub, 0, sub.name()->str(), members);
            for (const auto& [name, byte] : members) {
              expect({f, Change::Value, byte}, "element member " + name);
              struct_members.insert(name);
            }
            nested_leaves(sub, struct_members);
          } else if (t.element() != reflection::Obj) {
            expect({f, Change::Value}, "another element");
          }
          break;
        case reflection::Union:
          expect({f, Change::Absent}, "absent");
          if (union_members(*f).size() > 1) expect({f, Change::Member}, "another member");
          if (has_content(*base_member(*f))) {
            expect({f, Change::Child}, "the member's content, same tag");
            ++child_checks;
          }
          break;
        case reflection::Obj: {
          const reflection::Object& sub = *s.objects()->Get(t.index());
          expect({f, Change::Absent}, "absent");
          if (!sub.is_struct() && has_content(sub)) {
            expect({f, Change::Child}, "the sub-table's content, still present");
            ++child_checks;
          }
          if (sub.is_struct()) {
            std::vector<std::pair<std::string, std::size_t>> members;
            leaves(sub, 0, sub.name()->str(), members);
            for (const auto& [name, byte] : members) {
              expect({f, Change::Value, byte}, "member " + name);
              struct_members.insert(name);
            }
            nested_leaves(sub, struct_members);
          }
          break;
        }
        default: expect({f, Change::Value}, "another value"); break;
      }
    }
  }
  // Every struct of the schema reached through some table, member by member.
  for (const reflection::Object* o : *s.objects()) {
    if (!o->is_struct()) continue;
    std::vector<std::pair<std::string, std::size_t>> members;
    leaves(*o, 0, o->name()->str(), members);
    for (const auto& [name, byte] : members)
      EXPECT_TRUE(struct_members.count(name)) << name << " is not reached by any table field";
  }
  EXPECT_GT(tables, 50u);
  EXPECT_GT(checks, 300u);
  EXPECT_GT(child_checks, 60u);
}

TEST(HashSensitivity, StructMembersCarryNoAttribute) {
  // Structs are hashed whole (common.fbs): an attribute on a member would be ignored.
  for (const reflection::Object* o : *schema().objects()) {
    if (!o->is_struct()) continue;
    for (const reflection::Field* f : *o->fields())
      for (const char* a : {"non_semantic", "baked_sink"})
        EXPECT_FALSE(has_attribute(*f, a)) << o->name()->str() << "." << f->name()->str() << " has " << a;
  }
}

TEST(HashSensitivity, FieldIdsAreContiguousFromZero) {
  for (const reflection::Object* o : *schema().objects()) {
    if (o->is_struct()) continue;
    const auto& fields = fields_by_id(*o);
    for (std::size_t i = 0; i < fields.size(); ++i)
      EXPECT_EQ(fields[i]->id(), i) << o->name()->str() << "." << fields[i]->name()->str();
  }
}

TEST(HashSensitivity, TablesAreTaggedByType) {
  // Two empty tables of different types hash differently.
  flatbuffers::FlatBufferBuilder fbb;
  fbb.Finish(flatbuffers::Offset<void>(fbb.EndTable(fbb.StartTable())));
  const auto& t = *flatbuffers::GetRoot<flatbuffers::Table>(fbb.GetBufferPointer());
  EXPECT_NE(canonical_hash(object("palladion.schema.Group"), t),
            canonical_hash(object("palladion.schema.FromCurrent"), t));
}

}  // namespace
}  // namespace palladion::ir
