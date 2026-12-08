// The canonical encoding plan against the reflective encoder (hash.h). Two
// snapshots that encode alike share a frame key and one is served the other's
// frame, so the plan must write the reflective encoder's bytes for every table it
// serves. Both the plan and this test's generator are driven by the binary schema:
// a field added to snapshot.fbs is planned, generated and compared with no change
// here, and the field-list test fails if the plan ever leaves one out.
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
#include "palladion/ir/schema.h"
#include "palladion/ir/self_check.h"

namespace palladion::ir {
namespace {

bool is_scalar(reflection::BaseType t) { return t >= reflection::UType && t <= reflection::Double; }

const reflection::Object& object_at(std::int32_t index) { return *schema().objects()->Get(index); }

/// Every table a FrameSnapshot reaches through fields, vector elements and union
/// members, found here independently of the plan.
std::vector<const reflection::Object*> snapshot_tables() {
  std::vector<const reflection::Object*> out;
  std::set<const reflection::Object*> seen;
  std::vector<const reflection::Object*> todo{&object("palladion.schema.FrameSnapshot")};
  while (!todo.empty()) {
    const reflection::Object* o = todo.back();
    todo.pop_back();
    if (!seen.insert(o).second) continue;
    out.push_back(o);
    for (const reflection::Field* f : *o->fields()) {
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

bool non_semantic(const reflection::Field& f) {
  if (f.attributes() == nullptr) return false;
  for (const reflection::KeyValue* kv : *f.attributes())
    if (kv->key()->string_view() == "non_semantic") return true;
  return false;
}

TEST(EncodingPlan, EncodesEveryFieldOfEveryTableASnapshotReaches) {
  const auto tables = snapshot_tables();
  ASSERT_GE(tables.size(), 17u);  // FrameSnapshot, its sections, steps, draws, geometry, paint, ...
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
    ASSERT_TRUE(planned.has_value()) << o->name()->str() << " is reached from a snapshot and has no plan";
    EXPECT_EQ(*planned, want) << o->name()->str();
  }
  // Tables a snapshot does not reach keep the reflective encoder.
  EXPECT_FALSE(planned_field_ids(object("palladion.schema.ScenePackage")).has_value());
  EXPECT_FALSE(planned_field_ids(object("palladion.schema.ResolvedPreset")).has_value());
}

/// Random FlatBuffers of any table, built field by field from the binary schema,
/// and a record of which shapes of each field it has built: absent and present,
/// stored defaults, each union member and the union's broken forms, vectors of
/// length 0, 1 and several.
class Generator {
 public:
  explicit Generator(std::uint64_t seed) : rng_(seed) {}

  std::vector<std::uint8_t> build(const reflection::Object& root) {
    flatbuffers::FlatBufferBuilder fbb;
    fbb.ForceDefaults(true);
    fbb.Finish(flatbuffers::Offset<void>(table(fbb, root, 0)));
    return {fbb.GetBufferPointer(), fbb.GetBufferPointer() + fbb.GetSize()};
  }

  std::set<std::string> seen;  // "<table>.<field>:<shape>"

 private:
  static constexpr int kMaxDepth = 7;

  std::uint64_t below(std::uint64_t n) { return std::uniform_int_distribution<std::uint64_t>(0, n - 1)(rng_); }
  void note(const reflection::Object& o, const reflection::Field& f, const std::string& shape) {
    seen.insert(o.name()->str() + "." + f.name()->str() + ":" + shape);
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
        const std::uint64_t pick = deep ? 0 : below(e.values()->size() + 3);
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
  const auto tables = snapshot_tables();
  std::set<std::string> seen;
  for (std::size_t r = 0; r < tables.size(); ++r) {
    const reflection::Object* root = tables[r];
    for (std::uint64_t seed = 0; seed < 300; ++seed) {
      Generator g(seed * 7919 + r);
      const auto buffer = g.build(*root);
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
