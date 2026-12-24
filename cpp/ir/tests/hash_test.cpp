#include <gtest/gtest.h>

#include <algorithm>
#include <cstring>
#include <limits>
#include <span>
#include <vector>

#include "palladion/ir/hash.h"
#include "test_support.h"

namespace palladion::ir {
namespace {

namespace S = palladion::schema;
using test::bits;

TEST(Hash, Blake3KnownAnswer) {
  EXPECT_EQ(blake3({}).hex(), "af1349b9f5f9a1a6a0404dea36dcc9499bcb25c9adc112b7cc9a93cae41f3262");
}

TEST(Hash, HexRoundTrip) {
  const Hash h = blake3(std::span<const std::uint8_t>(reinterpret_cast<const std::uint8_t*>("abc"), 3));
  EXPECT_EQ(Hash::from_hex(h.hex()), h);
  EXPECT_FALSE(Hash::from_hex("00"));
  EXPECT_FALSE(Hash::from_hex(std::string(63, '0') + "G"));
}

TEST(Hash, EachOfManyPartsIsItsOwn) {
  EXPECT_TRUE(blake3_each({}).empty());
  std::vector<std::uint8_t> bytes((std::size_t(9) << 20) + 5);  // enough for several threads
  for (std::size_t i = 0; i < bytes.size(); ++i) bytes[i] = std::uint8_t(i * 131 + (i >> 9));
  std::vector<std::span<const std::uint8_t>> parts{std::span(bytes).first(0), std::span(bytes).first(std::size_t(4) << 20)};
  for (std::size_t at = std::size_t(4) << 20, n = 1; at < bytes.size(); at += n, n = n * 5 % 90'001 + 1)
    parts.push_back(std::span(bytes).subspan(at, std::min(n, bytes.size() - at)));
  const std::vector<Hash> each = blake3_each(parts);
  ASSERT_EQ(each.size(), parts.size());
  for (std::size_t i = 0; i < parts.size(); ++i) EXPECT_EQ(each[i], blake3(parts[i])) << i;
}

TEST(SchemaVersion, Fingerprint) {
  // Fails whenever the schema changes: bump `version` in cpp/ir/schema/version.toml
  // and set its `fingerprint` to the value printed here.
  EXPECT_EQ(blake3(binary_schema()).hex(), PALLADION_SCHEMA_FINGERPRINT)
      << "the schema changed: bump version in cpp/ir/schema/version.toml and set fingerprint = \""
      << blake3(binary_schema()).hex() << "\"";
}

Hash property_hash(double v) {
  S::PropertyT p;
  p.id = S::PropertyId::Opacity;
  S::ConstantT c;
  c.values = {v};
  p.value.Set(std::move(c));
  flatbuffers::FlatBufferBuilder fbb;
  fbb.ForceDefaults(true);
  fbb.Finish(S::Property::Pack(fbb, &p));
  return canonical_hash(*flatbuffers::GetRoot<S::Property>(fbb.GetBufferPointer()));
}

TEST(CanonicalHash, ExactBits) {
  EXPECT_NE(property_hash(0.0), property_hash(-0.0));
  EXPECT_NE(property_hash(bits(0x7ff8000000000001)), property_hash(bits(0x7ff8000000000002)));
  EXPECT_NE(property_hash(bits(1)), property_hash(0.0));  // a denormal is not zero
  EXPECT_EQ(property_hash(0.5), property_hash(0.5));
}

TEST(CanonicalHash, IndependentOfLayout) {
  // The same Interval written with fields in two orders, and with and without a
  // shared vtable, hashes the same.
  auto build = [](bool reversed, bool twice) {
    flatbuffers::FlatBufferBuilder fbb;
    fbb.ForceDefaults(true);
    auto make = [&] {
      S::IntervalBuilder b(fbb);
      if (reversed) {
        b.add_max(std::numeric_limits<std::int64_t>::max());
        b.add_preferred(7);
        b.add_min(std::numeric_limits<std::int64_t>::min());
      } else {
        b.add_min(std::numeric_limits<std::int64_t>::min());
        b.add_preferred(7);
        b.add_max(std::numeric_limits<std::int64_t>::max());
      }
      return b.Finish();
    };
    if (twice) make();
    fbb.Finish(make());
    return canonical_hash(*flatbuffers::GetRoot<S::Interval>(fbb.GetBufferPointer()));
  };
  EXPECT_EQ(build(false, false), build(true, false));
  EXPECT_EQ(build(false, false), build(false, true));
}

TEST(CanonicalHash, AbsentScalarIsItsDefault) {
  flatbuffers::FlatBufferBuilder lean;  // defaults elided
  lean.Finish(S::CreateInterval(lean));
  flatbuffers::FlatBufferBuilder full;
  full.ForceDefaults(true);
  full.Finish(S::CreateInterval(full));
  EXPECT_LT(lean.GetSize(), full.GetSize());
  EXPECT_EQ(canonical_hash(*flatbuffers::GetRoot<S::Interval>(lean.GetBufferPointer())),
            canonical_hash(*flatbuffers::GetRoot<S::Interval>(full.GetBufferPointer())));
}

TEST(CanonicalHash, AbsentStringIsEmptyAbsentTableIsNot) {
  auto cue = [](bool name) {
    flatbuffers::FlatBufferBuilder fbb;
    fbb.ForceDefaults(true);
    auto n = name ? fbb.CreateString("") : flatbuffers::Offset<flatbuffers::String>();
    S::CueBuilder c(fbb);
    c.add_name(n);
    fbb.Finish(c.Finish());
    return canonical_hash(*flatbuffers::GetRoot<S::Cue>(fbb.GetBufferPointer()));
  };
  EXPECT_EQ(cue(false), cue(true));
  // A sub-table: Composition.timing absent against present and empty.
  auto comp = [](bool timing) {
    flatbuffers::FlatBufferBuilder fbb;
    auto t = timing ? S::CreateTiming(fbb) : flatbuffers::Offset<S::Timing>();
    S::CompositionBuilder c(fbb);
    c.add_timing(t);
    fbb.Finish(c.Finish());
    return canonical_hash(*flatbuffers::GetRoot<S::Composition>(fbb.GetBufferPointer()));
  };
  EXPECT_NE(comp(false), comp(true));
}

}  // namespace
}  // namespace palladion::ir
