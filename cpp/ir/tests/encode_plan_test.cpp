// The canonical encoding plan against the reflective encoder (hash.h). Two
// snapshots that encode alike share a frame key and one is served the other's
// frame, so the plan must write the reflective encoder's bytes for every table it
// serves. Both the plan and this test's generator are driven by the binary schema:
// a field added to snapshot.fbs or scene.fbs is planned, generated and compared with
// no change here, and the field-list test fails if the plan ever leaves one out. The
// planned walks of reflect.h are compared with their reflective ones on the same tables.
#include <gtest/gtest.h>

#include <algorithm>
#include <cstring>
#include <limits>
#include <map>
#include <random>
#include <set>
#include <string>
#include <vector>

#include "palladion/ir/hash.h"
#include "palladion/ir/reflect.h"
#include "palladion/ir/schema.h"
#include "palladion/ir/self_check.h"

namespace palladion::ir {
namespace {

bool is_scalar(reflection::BaseType t) { return t >= reflection::UType && t <= reflection::Double; }

const reflection::Object& object_at(std::int32_t index) { return *schema().objects()->Get(index); }

bool non_semantic(const reflection::Field& f) {
  if (f.attributes() == nullptr) return false;
  for (const reflection::KeyValue* kv : *f.attributes())
    if (kv->key()->string_view() == "non_semantic") return true;
  return false;
}

/// Every table `root` reaches through fields, vector elements and union members,
/// found here independently of the plan; with `hashed`, not through a non_semantic field.
std::vector<const reflection::Object*> tables_of(const char* root, bool hashed) {
  std::vector<const reflection::Object*> out;
  std::set<const reflection::Object*> seen;
  std::vector<const reflection::Object*> todo{&object(root)};
  while (!todo.empty()) {
    const reflection::Object* o = todo.back();
    todo.pop_back();
    if (!seen.insert(o).second) continue;
    out.push_back(o);
    for (const reflection::Field* f : *o->fields()) {
      if (hashed && non_semantic(*f)) continue;
      const reflection::Type& t = *f->type();
      const bool obj = t.base_type() == reflection::Obj ||
                       (t.base_type() == reflection::Vector && t.element() == reflection::Obj);
      if (obj && !object_at(t.index()).is_struct()) todo.push_back(&object_at(t.index()));
      if (t.base_type() == reflection::Union)
        for (const reflection::EnumVal* v : *schema().enums()->Get(t.index())->values())
          if (v->value() != 0) todo.push_back(&object_at(v->union_type()->index()));
    }
  }
  return out;
}

std::vector<const reflection::Object*> snapshot_tables() { return tables_of("palladion.schema.FrameSnapshot", false); }

/// Those a ScenePackage reaches and a FrameSnapshot does not.
std::vector<const reflection::Object*> package_tables(bool hashed) {
  const auto drawn = snapshot_tables();
  auto out = tables_of("palladion.schema.ScenePackage", hashed);
  std::erase_if(out, [&](const auto* o) { return std::find(drawn.begin(), drawn.end(), o) != drawn.end(); });
  return out;
}

TEST(EncodingPlan, EncodesEveryFieldOfEveryTableASnapshotOrAPackageReaches) {
  auto tables = snapshot_tables();
  ASSERT_GE(tables.size(), 17u);  // FrameSnapshot, its sections, steps, draws, geometry, paint, ...
  const auto more = package_tables(true);
  ASSERT_GE(more.size(), 50u);  // ScenePackage, Composition, Node, its kinds, tracks, clips, timing, bakes, ...
  tables.insert(tables.end(), more.begin(), more.end());
  for (const reflection::Object* o : tables) {
    std::vector<std::uint16_t> want;
    std::map<std::uint16_t, const reflection::Field*> by_id;
    for (const reflection::Field* f : *o->fields()) by_id[f->id()] = f;
    for (const auto& [id, f] : by_id) {
      if (f->deprecated() || non_semantic(*f)) continue;
      // A union's type field goes with its value, the field after it.
      if (f->type()->base_type() == reflection::UType && by_id.count(id + 1) && non_semantic(*by_id[id + 1])) continue;
      want.push_back(id);
    }
    const auto planned = planned_field_ids(*o);
    ASSERT_TRUE(planned.has_value()) << o->name()->str() << " is reached and has no plan";
    EXPECT_EQ(*planned, want) << o->name()->str();
  }
  // Tables neither reaches keep the reflective encoder.
  EXPECT_FALSE(planned_field_ids(object("palladion.schema.ResolvedPreset")).has_value());
}

/// Random FlatBuffers of any table, built field by field from the binary schema,
/// and a record of which shapes of each field it has built: absent and present,
/// stored defaults, each union member and the union's broken forms, vectors of
/// length 0, 1 and several.
class Generator {
 public:
  /// With `fault_in`, enum values and union tags are ones the schema lists, but for one in
  /// `fault_in`; without, they are any bits.
  explicit Generator(std::uint64_t seed, std::uint64_t fault_in = 0) : fault_in_(fault_in), rng_(seed) {}

  /// `depth`: how far down the root counts as being, so how much is built below it.
  std::vector<std::uint8_t> build(const reflection::Object& root, int depth = 0) {
    flatbuffers::FlatBufferBuilder fbb;
    fbb.ForceDefaults(true);
    fbb.Finish(flatbuffers::Offset<void>(table(fbb, root, depth)));
    return {fbb.GetBufferPointer(), fbb.GetBufferPointer() + fbb.GetSize()};
  }

  std::set<std::string> seen;  // "<table>.<field>:<shape>"

 private:
  static constexpr int kMaxDepth = 7;

  std::uint64_t below(std::uint64_t n) { return std::uniform_int_distribution<std::uint64_t>(0, n - 1)(rng_); }
  void note(const reflection::Object& o, const reflection::Field& f, const std::string& shape) {
    seen.insert(o.name()->str() + "." + f.name()->str() + ":" + shape);
  }

  bool sound() { return fault_in_ != 0 && below(fault_in_) != 0; }

  /// A listed value over an enum's bytes, unless this one is to be a fault.
  void listed(const reflection::Type& type, reflection::BaseType t, std::uint8_t* out) {
    if (!is_scalar(t) || type.index() < 0 || !sound()) return;
    const auto& values = *schema().enums()->Get(type.index())->values();
    const std::int64_t v = values.Get(flatbuffers::uoffset_t(below(values.size())))->value();
    std::memcpy(out, &v, flatbuffers::GetTypeSize(t));
  }
  void listed(const reflection::Object& o, std::uint8_t* out) {
    for (const reflection::Field* f : *o.fields()) {
      const reflection::Type& t = *f->type();
      const bool array = t.base_type() == reflection::Array;
      const auto of = array ? t.element() : t.base_type();
      const std::size_t size = of == reflection::Obj ? object_at(t.index()).bytesize() : flatbuffers::GetTypeSize(of);
      for (std::size_t i = 0; i < (array ? t.fixed_length() : 1u); ++i) {
        if (of == reflection::Obj)
          listed(object_at(t.index()), out + f->offset() + i * size);
        else
          listed(t, of, out + f->offset() + i * size);
      }
    }
  }

  /// A scalar's bytes: its default, or random bits, or a float that hashes by its
  /// exact pattern (-0.0, a NaN with a payload, infinity, a denormal).
  void scalar_bytes(reflection::BaseType t, const reflection::Field* f, std::uint8_t* out) {
    const std::size_t size = flatbuffers::GetTypeSize(t);
    std::uint64_t r = rng_();
    if (t == reflection::Bool) r = below(5) == 0 ? 2 : r & 1;  // a stored 2 reads true and hashes apart
    std::memcpy(out, &r, size);
    if (t == reflection::Float || t == reflection::Double) {
      const std::uint64_t pick = below(6);
      const double d = pick == 0   ? -0.0
                       : pick == 1 ? std::numeric_limits<double>::infinity()
                       : pick == 2 ? std::numeric_limits<double>::denorm_min()
                       : pick == 3 && f != nullptr ? f->default_real()
                                   : 0.25 * double(below(64));
      if (t == reflection::Double) std::memcpy(out, &d, 8);
      else {
        const float v = static_cast<float>(d);
        std::memcpy(out, &v, 4);
      }
      if (pick == 5) {  // a NaN with a payload
        const std::uint32_t nan = 0x7fc01234u;
        const std::uint64_t nan64 = 0x7ff8000000001234ull;
        if (t == reflection::Double) std::memcpy(out, &nan64, 8);
        else std::memcpy(out, &nan, 4);
      }
    } else if (f != nullptr && below(4) == 0) {
      const std::int64_t d = f->default_integer();
      std::memcpy(out, &d, size);
    }
  }

  void add_scalar(flatbuffers::FlatBufferBuilder& fbb, reflection::BaseType t, flatbuffers::voffset_t field,
                  const std::uint8_t* bytes) {
    switch (flatbuffers::GetTypeSize(t)) {
      case 1: fbb.AddElement<std::uint8_t>(field, bytes[0], 0); break;
      case 2: { std::uint16_t v; std::memcpy(&v, bytes, 2); fbb.AddElement<std::uint16_t>(field, v, 0); break; }
      case 4: { std::uint32_t v; std::memcpy(&v, bytes, 4); fbb.AddElement<std::uint32_t>(field, v, 0); break; }
      case 8: { std::uint64_t v; std::memcpy(&v, bytes, 8); fbb.AddElement<std::uint64_t>(field, v, 0); break; }
    }
  }

  /// A struct's bytes, padding included: the encoders read only its fields.
  std::vector<std::uint8_t> struct_bytes(const reflection::Object& o) {
    std::vector<std::uint8_t> b(o.bytesize());
    for (std::uint8_t& x : b) x = std::uint8_t(rng_());
    if (below(4) == 0) {  // floats with special patterns
      for (const reflection::Field* f : *o.fields())
        if (f->type()->base_type() == reflection::Float) scalar_bytes(reflection::Float, nullptr, b.data() + f->offset());
    }
    listed(o, b.data());
    return b;
  }

  flatbuffers::uoffset_t vector(flatbuffers::FlatBufferBuilder& fbb, const reflection::Type& type, std::size_t n,
                                int depth) {
    const auto et = type.element();
    if (is_scalar(et)) {
      const std::size_t size = flatbuffers::GetTypeSize(et);
      std::vector<std::uint8_t> data(n * size);
      for (std::size_t i = 0; i < n; ++i) scalar_bytes(et, nullptr, data.data() + i * size);
      fbb.StartVector(n, size, size);
      fbb.PushBytes(data.data(), data.size());
      return fbb.EndVector(n);
    }
    if (et == reflection::String) {
      std::vector<flatbuffers::Offset<flatbuffers::String>> v;
      for (std::size_t i = 0; i < n; ++i) v.push_back(fbb.CreateString(std::string(below(5), char('a' + below(26)))));
      return fbb.CreateVector(v).o;
    }
    const reflection::Object& sub = object_at(type.index());
    if (sub.is_struct()) {
      std::vector<std::uint8_t> data;
      for (std::size_t i = 0; i < n; ++i) {
        const auto b = struct_bytes(sub);
        data.insert(data.end(), b.begin(), b.end());
      }
      fbb.StartVector(n, sub.bytesize(), sub.minalign());
      fbb.PushBytes(data.data(), data.size());
      return fbb.EndVector(n);
    }
    std::vector<flatbuffers::Offset<void>> v;
    for (std::size_t i = 0; i < n; ++i) v.push_back(flatbuffers::Offset<void>(table(fbb, sub, depth + 1)));
    return fbb.CreateVector(v).o;
  }

  flatbuffers::uoffset_t table(flatbuffers::FlatBufferBuilder& fbb, const reflection::Object& o, int depth) {
    struct Pending {
      const reflection::Field* field;
      enum { Offset, Scalar, Struct } kind;
      flatbuffers::uoffset_t offset = 0;
      std::vector<std::uint8_t> bytes = {};
    };
    std::vector<Pending> pending;
    std::map<std::uint16_t, const reflection::Field*> by_id;
    for (const reflection::Field* f : *o.fields()) by_id[f->id()] = f;
    std::set<std::uint16_t> union_types_done;
    for (const auto& [id, f] : by_id) {
      const reflection::Type& type = *f->type();
      const auto bt = type.base_type();
      if (bt == reflection::UType) continue;  // with its union, below
      const bool deep = depth >= kMaxDepth;
      if (is_scalar(bt)) {
        if (below(4) == 0) {
          note(o, *f, "absent");
          continue;
        }
        note(o, *f, "present");
        Pending p{f, Pending::Scalar};
        p.bytes.resize(8);
        scalar_bytes(bt, f, p.bytes.data());
        listed(type, bt, p.bytes.data());
        pending.push_back(std::move(p));
      } else if (bt == reflection::String) {
        const std::uint64_t pick = below(3);
        note(o, *f, pick == 0 ? "absent" : "present");
        if (pick == 0) continue;
        pending.push_back({f, Pending::Offset, fbb.CreateString(std::string(pick == 1 ? 0 : 1 + below(6), 'x')).o});
      } else if (bt == reflection::Vector) {
        const std::uint64_t pick = deep ? below(2) : below(4);
        if (pick == 0) {
          note(o, *f, "absent");
          continue;
        }
        const std::size_t n = pick == 1 ? 0 : pick == 2 ? 1 : 2 + below(3);
        note(o, *f, n == 0 ? "length 0" : n == 1 ? "length 1" : "length n");
        pending.push_back({f, Pending::Offset, vector(fbb, type, n, depth)});
      } else if (bt == reflection::Obj) {
        const reflection::Object& sub = object_at(type.index());
        if (below(4) == 0 || (deep && !sub.is_struct())) {
          note(o, *f, "absent");
          continue;
        }
        note(o, *f, "present");
        if (sub.is_struct())
          pending.push_back({f, Pending::Struct, 0, struct_bytes(sub)});
        else
          pending.push_back({f, Pending::Offset, table(fbb, sub, depth + 1)});
      } else if (bt == reflection::Union) {
        // Each member with its value; NONE; a member's type without a value; a
        // value under no type; a type the schema does not list.
        const reflection::Enum& e = *schema().enums()->Get(type.index());
        const reflection::Field* tf = by_id.count(id - 1) ? by_id[id - 1] : nullptr;
        const std::uint64_t pick = deep ? 0 : below(e.values()->size() + (sound() ? 0 : 3));
        std::uint8_t utype = 0;
        const reflection::Object* member = nullptr;
        std::string shape;
        if (pick == 0) {
          shape = "none";
        } else if (pick < e.values()->size()) {
          const reflection::EnumVal* v = e.values()->Get(flatbuffers::uoffset_t(pick));
          utype = std::uint8_t(v->value());
          member = &object_at(v->union_type()->index());
          shape = "member " + v->name()->str();
        } else if (pick == e.values()->size()) {
          utype = std::uint8_t(e.values()->Get(e.values()->size() - 1)->value());
          shape = "type without value";
        } else if (pick == e.values()->size() + 1) {
          member = &object_at(e.values()->Get(e.values()->size() - 1)->union_type()->index());
          shape = "value without type";
        } else {
          utype = 250;
          member = &object_at(e.values()->Get(e.values()->size() - 1)->union_type()->index());
          shape = "unknown type";
        }
        note(o, *f, shape);
        if (member != nullptr) pending.push_back({f, Pending::Offset, table(fbb, *member, depth + 1)});
        if (utype != 0 && tf != nullptr) {
          Pending p{tf, Pending::Scalar};
          p.bytes = {utype, 0, 0, 0, 0, 0, 0, 0};
          pending.push_back(std::move(p));
        }
        union_types_done.insert(id - 1);
      }
    }
    const flatbuffers::uoffset_t start = fbb.StartTable();
    for (const Pending& p : pending) {
      const auto off = p.field->offset();
      switch (p.kind) {
        case Pending::Offset: fbb.AddOffset(off, flatbuffers::Offset<void>(p.offset)); break;
        case Pending::Scalar: add_scalar(fbb, p.field->type()->base_type(), off, p.bytes.data()); break;
        case Pending::Struct: {
          const reflection::Object& sub = object_at(p.field->type()->index());
          fbb.Align(std::size_t(sub.minalign()));
          fbb.PushBytes(p.bytes.data(), p.bytes.size());
          fbb.TrackField(off, fbb.GetSize());
          break;
        }
      }
    }
    return fbb.EndTable(start);
  }

  std::uint64_t fault_in_;
  std::mt19937_64 rng_;
};

Hash reflective_hash(const reflection::Object& type, const flatbuffers::Table& table) {
  static constexpr char kDomain[] = "palladion.canonical.v1";  // with its NUL
  std::vector<std::uint8_t> bytes(kDomain, kDomain + sizeof kDomain);
  const auto enc = reflective_canonical_encoding(type, table);
  bytes.insert(bytes.end(), enc.begin(), enc.end());
  return blake3(bytes);
}

/// The plan's bytes and hash for a buffer, against the reflective encoder's.
void expect_same(const reflection::Object& type, const std::vector<std::uint8_t>& buffer, const std::string& what) {
  const auto& table = *flatbuffers::GetRoot<flatbuffers::Table>(buffer.data());
  const auto want = reflective_canonical_encoding(type, table);
  const auto got = canonical_encoding(type, table);
  ASSERT_EQ(got.size(), want.size()) << what;
  ASSERT_TRUE(got == want) << what << ": first difference at byte "
                           << (std::mismatch(got.begin(), got.end(), want.begin()).first - got.begin());
  ASSERT_EQ(canonical_hash(type, table), reflective_hash(type, table)) << what;
}

class PlanCorpus : public ::testing::Test {
 protected:
  // The comparison here is explicit; the self-check would only repeat it.
  void SetUp() override {
    was_ = self_check();
    set_self_check(false);
  }
  void TearDown() override { set_self_check(was_); }
  bool was_ = false;
};

TEST_F(PlanCorpus, GeneratedTablesOfEveryShapeEncodeAsTheReflectiveEncoderDoes) {
  auto tables = snapshot_tables();
  const std::size_t drawn = tables.size();
  const auto more = package_tables(true);
  tables.insert(tables.end(), more.begin(), more.end());
  std::set<std::string> seen;
  for (std::size_t r = 0; r < tables.size(); ++r) {
    const reflection::Object* root = tables[r];
    for (std::uint64_t seed = 0; seed < 300; ++seed) {
      Generator g(seed * 7919 + r);
      // A package's tables are many and wide: each is a root, with two levels below it.
      const auto buffer = g.build(*root, r < drawn ? 0 : 5);
      expect_same(*root, buffer, root->name()->str() + " seed " + std::to_string(seed));
      if (HasFatalFailure()) return;
      seen.insert(g.seen.begin(), g.seen.end());
    }
  }
  // Every field of every table took every shape it can take.
  std::vector<std::string> missing;
  for (const reflection::Object* o : tables)
    for (const reflection::Field* f : *o->fields()) {
      const reflection::Type& t = *f->type();
      std::vector<std::string> shapes;
      if (t.base_type() == reflection::UType) continue;
      if (t.base_type() == reflection::Vector) {
        shapes = {"absent", "length 0", "length 1", "length n"};
      } else if (t.base_type() == reflection::Union) {
        shapes = {"none", "type without value", "value without type", "unknown type"};
        for (const reflection::EnumVal* v : *schema().enums()->Get(t.index())->values())
          if (v->value() != 0) shapes.push_back("member " + v->name()->str());
      } else {
        shapes = {"absent", "present"};
      }
      for (const std::string& s : shapes) {
        const std::string key = o->name()->str() + "." + f->name()->str() + ":" + s;
        if (!seen.count(key)) missing.push_back(key);
      }
    }
  EXPECT_TRUE(missing.empty()) << missing.size() << " shapes never generated, first " << missing.front();
}

TEST_F(PlanCorpus, ALargeTableStreamsIntoTheHashAcrossItsBuffer) {
  // An overlay step of many draws, one of them an inline path far longer than the
  // hash's 64 KiB buffer, so runs of every size cross a buffer boundary.
  namespace S = palladion::schema;
  S::OverlayStepT step;
  for (int i = 0; i < 3000; ++i) {
    auto d = std::make_unique<S::Draw2DT>();
    if (i == 1500) {
      S::InlinePathT path;
      for (int k = 0; k < 40000; ++k) {
        path.verbs.push_back(std::uint8_t(k % 5));
        path.points.emplace_back(float(k), float(-k));
      }
      d->geometry.Set(std::move(path));
    } else {
      S::PathGeometryT g;
      std::uint8_t h[32] = {std::uint8_t(i), std::uint8_t(i >> 8)};
      g.path = std::make_unique<S::Hash256>(flatbuffers::span<const std::uint8_t, 32>(h));
      d->geometry.Set(std::move(g));
    }
    d->transform = std::make_unique<S::Affine2f>();
    S::SolidPaintT paint;
    paint.color = std::make_unique<S::Vec4f>(1, 0, float(i), 1);
    d->paint.Set(std::move(paint));
    d->opacity = 0.5f;
    step.draws.push_back(std::move(d));
  }
  flatbuffers::FlatBufferBuilder fbb;
  fbb.ForceDefaults(true);
  fbb.Finish(S::OverlayStep::Pack(fbb, &step));
  const std::vector<std::uint8_t> buffer(fbb.GetBufferPointer(), fbb.GetBufferPointer() + fbb.GetSize());
  expect_same(object_of<S::OverlayStep>(), buffer, "a large overlay step");
}

TEST_F(PlanCorpus, ThePlannedWalksFindWhatTheReflectiveOnesDo) {
  auto tables = package_tables(false);
  const auto drawn = snapshot_tables();
  tables.insert(tables.end(), drawn.begin(), drawn.end());
  std::set<std::string> at_fault;  // "<table>.<field>" the reflective walk named
  std::size_t sound = 0, refs = 0;
  for (std::size_t r = 0; r < tables.size(); ++r) {
    const reflection::Object* root = tables[r];
    for (std::uint64_t seed = 0; seed < 400; ++seed) {
      // Every bit pattern; one fault in a few values; none but a rare one, some levels down.
      const std::uint64_t fault_in = seed % 4 == 0 ? 0 : seed % 4 == 3 ? 200 : 6;
      const auto buffer = Generator(seed * 7919 + r, fault_in).build(*root, seed % 4 == 3 ? 4 : 6);
      const auto& table = *flatbuffers::GetRoot<flatbuffers::Table>(buffer.data());
      const std::string want = reflective_first_invalid_enum_or_union(*root, table);
      ASSERT_EQ(first_invalid_enum_or_union(*root, table), want) << root->name()->str() << " seed " << seed;
      const auto places = reflective_resource_refs(*root, table);
      ASSERT_EQ(resource_refs(*root, table), places) << root->name()->str() << " seed " << seed;
      sound += want.empty();
      refs += places.size();
      if (!want.empty()) at_fault.insert(root->name()->str() + "." + want.substr(0, want.find_first_of(":[.")));
    }
  }
  EXPECT_GT(sound, 1000u);
  EXPECT_GT(refs, 1000u);
  // Every enum field and every union of every table was once the first at fault.
  for (const reflection::Object* o : tables)
    for (const reflection::Field* f : *o->fields()) {
      const auto t = f->type()->base_type();
      if (f->deprecated() || !(t == reflection::Union || (t != reflection::UType && is_scalar(t) && f->type()->index() >= 0)))
        continue;
      const std::string name = o->name()->str() + "." + f->name()->str();
      EXPECT_TRUE(at_fault.contains(name)) << name;
    }
}

TEST_F(PlanCorpus, ARunAsLongAsTheHashBufferGoesStraightIntoTheHash) {
  // An inline path whose verbs, one contiguous run, are one byte short of the
  // 64 KiB buffer, exactly it and one byte over, after a pending header and before
  // trailing fields.
  namespace S = palladion::schema;
  for (std::size_t n : {std::size_t(65535), std::size_t(65536), std::size_t(65537), std::size_t(3 * 65536 + 5)}) {
    S::Draw2DT draw;
    S::InlinePathT path;
    path.verbs.assign(n, 1);
    path.points = {S::Vec2f(1, 2)};
    draw.geometry.Set(std::move(path));
    draw.opacity = 0.25f;
    flatbuffers::FlatBufferBuilder fbb;
    fbb.ForceDefaults(true);
    fbb.Finish(S::Draw2D::Pack(fbb, &draw));
    const std::vector<std::uint8_t> buffer(fbb.GetBufferPointer(), fbb.GetBufferPointer() + fbb.GetSize());
    expect_same(object_of<S::Draw2D>(), buffer, "verbs of " + std::to_string(n));
  }
}

TEST(EncodingPlan, SelfCheckIsOnInDebugBuildsAndCanBeSet) {
  const bool was = self_check();
#ifndef NDEBUG
  EXPECT_TRUE(was);
#endif
  set_self_check(!was);
  EXPECT_EQ(self_check(), !was);
  set_self_check(was);
}

}  // namespace
}  // namespace palladion::ir
