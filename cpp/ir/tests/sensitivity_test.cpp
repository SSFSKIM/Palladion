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

class FullBuilder {
 public:
  FullBuilder() : s_(schema()) { fbb_.ForceDefaults(true); }

  /// A table of `o` with every field present, with `m` applied to one of its fields.
  std::vector<std::uint8_t> build(const reflection::Object& o, const Mutation& m) {
    fbb_.Clear();
    fbb_.Finish(flatbuffers::Offset<void>(table(o, m)));
    return {fbb_.GetBufferPointer(), fbb_.GetBufferPointer() + fbb_.GetSize()};
  }

 private:
  Offset empty_table() { return fbb_.EndTable(fbb_.StartTable()); }

  const reflection::Object* first_member(const reflection::Field& f, int skip) {
    const reflection::Enum* e = s_.enums()->Get(f.type()->index());
    for (const reflection::EnumVal* v : *e->values()) {
      if (v->value() == 0) continue;
      if (skip-- == 0) return s_.objects()->Get(v->union_type()->index());
    }
    return nullptr;
  }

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
      const reflection::Type& type = *f->type();
      switch (type.base_type()) {
        case reflection::String:
          offsets[f] = fbb_.CreateString(mutated ? "changed" : "text").o;
          break;
        case reflection::Vector:
          offsets[f] = vector(type, std::uint8_t(f->id()), mutated ? m.change : Change::None, m.byte);
          break;
        case reflection::Obj:
          if (!s_.objects()->Get(type.index())->is_struct() && !(mutated && m.change == Change::Absent))
            offsets[f] = empty_table();
          break;
        case reflection::Union: {
          if (mutated && m.change == Change::Absent) break;
          const reflection::Object* member = first_member(*f, mutated && m.change == Change::Member ? 1 : 0);
          members[f] = member;
          offsets[f] = empty_table();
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

  Offset vector(const reflection::Type& type, std::uint8_t seed, Change change, std::size_t byte) {
    const std::size_t n = change == Change::Length ? 2 : 1;
    const auto et = type.element();
    if (scalar(et) || (et == reflection::Obj && s_.objects()->Get(type.index())->is_struct())) {
      const reflection::Object* st = scalar(et) ? nullptr : s_.objects()->Get(type.index());
      const std::size_t elem = st ? st->bytesize() : flatbuffers::GetTypeSize(et);
      const std::size_t align = st ? std::size_t(st->minalign()) : elem;
      std::vector<std::uint8_t> b = pattern(n * elem, seed);
      if (change == Change::Value) b[byte] ^= 0x01;
      fbb_.StartVector(n, elem, align);
      fbb_.PushBytes(b.data(), b.size());
      return fbb_.EndVector(n);
    }
    std::vector<flatbuffers::Offset<void>> elems;
    for (std::size_t i = 0; i < n; ++i)
      elems.emplace_back(et == reflection::String ? fbb_.CreateString(change == Change::Value ? "x" : "e").o
                                                  : empty_table());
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

TEST(HashSensitivity, EveryFieldOfEveryTable) {
  const reflection::Schema& s = schema();
  FullBuilder b;
  std::size_t tables = 0, checks = 0;
  std::set<std::string> struct_members;
  for (const reflection::Object* o : *s.objects()) {
    if (o->is_struct()) continue;
    ++tables;
    const Hash base = hash_of(*o, b.build(*o, {}));
    EXPECT_EQ(base, hash_of(*o, b.build(*o, {}))) << o->name()->str() << ": the build is not deterministic";
    for (const reflection::Field* f : fields_by_id(*o)) {
      const reflection::Type& t = *f->type();
      if (t.base_type() == reflection::UType) continue;  // tested through its union
      const bool semantic = !has_attribute(*f, "non_semantic");
      const std::string where = o->name()->str() + "." + f->name()->str();
      auto expect = [&](const Mutation& m, const std::string& what) {
        ++checks;
        const Hash changed = hash_of(*o, b.build(*o, m));
        if (semantic) EXPECT_NE(base, changed) << where << " (" << what << ") does not change the hash";
        else EXPECT_EQ(base, changed) << where << " is non_semantic, yet " << what << " changes the hash";
      };
      switch (t.base_type()) {
        case reflection::String: expect({f, Change::Value}, "another value"); break;
        case reflection::Vector:
          expect({f, Change::Length}, "another length");
          if (t.element() == reflection::Obj && s.objects()->Get(t.index())->is_struct()) {
            const reflection::Object& sub = *s.objects()->Get(t.index());
            std::vector<std::pair<std::string, std::size_t>> members;
            leaves(sub, 0, sub.name()->str(), members);
            for (const auto& [name, byte] : members) {
              expect({f, Change::Value, byte}, "element member " + name);
              struct_members.insert(name);
            }
          } else if (t.element() != reflection::Obj) {
            expect({f, Change::Value}, "another element");
          }
          break;
        case reflection::Union:
          expect({f, Change::Absent}, "absent");
          if (s.enums()->Get(t.index())->values()->size() > 2) expect({f, Change::Member}, "another member");
          break;
        case reflection::Obj: {
          const reflection::Object& sub = *s.objects()->Get(t.index());
          expect({f, Change::Absent}, "absent");
          if (sub.is_struct()) {
            std::vector<std::pair<std::string, std::size_t>> members;
            leaves(sub, 0, sub.name()->str(), members);
            for (const auto& [name, byte] : members) {
              expect({f, Change::Value, byte}, "member " + name);
              struct_members.insert(name);
            }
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
