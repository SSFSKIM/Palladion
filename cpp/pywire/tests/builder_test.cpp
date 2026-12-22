// The writer's core alone, so the sanitizer builds see it: growth from any size, sharing, refusals. That its bytes are
// the Python Builder's is python/palladion/ir/tests/test_builder.py, where both are at hand.
#include "palladion/pywire/builder.h"

#include <gtest/gtest.h>

#include <string>

namespace palladion::pywire {
namespace {

using Bytes = std::vector<std::uint8_t>;

std::span<const std::uint8_t> as_bytes(const std::string& s) {
  return {reinterpret_cast<const std::uint8_t*>(s.data()), s.size()};
}

Bytes write(std::size_t initial, int tables) {
  Builder b(initial);
  b.force_defaults(true);
  std::vector<Builder::Offset> offs;
  for (int i = 0; i < tables; ++i) {
    const auto name = b.string(as_bytes(std::string(std::size_t(i % 23), 'x')));
    const Bytes raw(std::size_t(i % 5) * 8, std::uint8_t(i));
    const auto numbers = b.scalar_vector(raw, 8);
    b.start_object(5);
    b.prepend(std::uint32_t(i));
    b.slot(0);
    b.prepend(double(i) / 3);
    b.slot(3);
    b.prepend_offset(i % 2 ? name : numbers);
    b.slot(1);
    b.prep(8, 24);  // an inline struct
    for (int k = 0; k < 3; ++k) b.prepend(double(k));
    b.struct_slot(2, b.offset());
    offs.push_back(b.end_object());
  }
  b.start_vector(4, offs.size(), 4);
  for (std::size_t i = offs.size(); i-- > 0;) b.prepend_offset(offs[i]);
  const auto vec = b.end_vector();
  b.start_object(1);
  b.prepend_offset(vec);
  b.slot(0);
  b.finish(b.end_object(), as_bytes("PLIR"));
  const auto out = b.output();
  return {out.begin(), out.end()};
}

TEST(WireBuilder, TheStartingSizeDoesNotReachTheBytes) {
  const Bytes want = write(1 << 20, 300);
  for (const std::size_t initial : {0, 1, 2, 3, 7, 64, 1000, 4096}) EXPECT_EQ(write(initial, 300), want) << initial;
  EXPECT_EQ(std::string(want.begin() + 4, want.begin() + 8), "PLIR");
}

TEST(WireBuilder, TablesOfOneShapeShareAVtable) {
  Builder b(0);
  const auto table = [&](int field) {
    b.start_object(9);
    b.prepend(std::uint32_t(7));
    b.slot(std::size_t(field));
    return b.end_object();
  };
  // A vtable leaves the next table misaligned, and padding is part of a table's size: two sizes, so two vtables.
  for (int i = 0; i < 3; ++i) table(4);
  const auto second = table(4), third = table(4), other = table(5), after = table(4);
  EXPECT_EQ(third - second, 8u);  // the table alone: its vtable's offset and its one field
  EXPECT_EQ(other - third, 8u);
  EXPECT_GT(after - other, 8u);   // another shape wrote a vtable of its own
}

template <class F>
void refuses(BuilderError::Kind kind, F&& f) {
  try {
    f();
    ADD_FAILURE() << "nothing was thrown";
  } catch (const BuilderError& e) {
    EXPECT_EQ(e.kind, kind) << e.what();
  }
}

TEST(WireBuilder, Refusals) {
  using Kind = BuilderError::Kind;
  refuses(Kind::NotNested, [] { Builder(8).end_object(); });
  refuses(Kind::NotNested, [] { Builder(8).slot(0); });
  refuses(Kind::NotFinished, [] { (void)Builder(8).output(); });
  refuses(Kind::Offset, [] { Builder(8).prepend_offset(1); });
  refuses(Kind::Offset, [] { Builder(8).pad(9); });
  refuses(Kind::Size, [] { Builder(8).start_vector(8, std::size_t(1) << 60, 8); });
  refuses(Kind::Nested, [] { Builder b(8); b.start_object(1); b.string({}); });
  refuses(Kind::NotNested, [] { Builder b(8); b.start_object(1); b.slot(1); });
  refuses(Kind::Size, [] { Builder(~std::size_t(0)); });  // refused before it is allocated
  refuses(Kind::Offset, [] { Builder(8).finish(0, as_bytes("seventeen letters")); });
  refuses(Kind::Offset, [] { Builder(8).scalar_vector(Bytes(8), 0); });
  refuses(Kind::Offset, [] { Builder(8).scalar_vector(Bytes(9), 8); });
  refuses(Kind::StructNotInline, [] { Builder b(8); b.start_object(1); b.prepend(1.0); b.struct_slot(0, 4); });
  EXPECT_THROW(
      {
        Builder b(8);  // a table past what a vtable's 16 bits can say
        b.start_object(1);
        for (int i = 0; i < 9000; ++i) b.prepend(1.0);
        b.end_object();
      },
      FieldRange);
}

}  // namespace
}  // namespace palladion::pywire
