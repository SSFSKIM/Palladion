// Numbers on a grid (package.fbs SampledField): what they are between places and between moments, how a sample lies in a
// texture, and what is refused by name.
#include <gtest/gtest.h>

#include <cmath>
#include <functional>
#include <set>
#include <string>
#include <vector>

#include "palladion/eval/fields.h"
#include "scene_build.h"

namespace palladion::eval::test {
namespace {

using Kind = S::ColumnKind;
using P = S::PropertyId;
using U = std::uint32_t;
constexpr U kNo = 0xFFFFFFFFu;

struct Open {
  std::unique_ptr<Built> built;
  std::optional<GridField> field;

  Open(Package& s, U node) {
    s.t().root = s.frames(60);
    built = build(s);
    if (!built) return;
    const ir::Container& c = *built->container;
    field.emplace(*c.package()->composition()->nodes()->Get(node)->kind_as_SampledField(),
                  PackageResources{[&c](U i) { return c.resource(i); }, U(c.resources.size())});
  }
  std::vector<double> at(U column, std::vector<double> place, RowTable::Moment m = {}, U width = 1) const {
    std::vector<double> out(width);
    field->value(column, place, m, out);
    return out;
  }
};
void near(const std::vector<double>& got, const std::vector<double>& want) {
  ASSERT_EQ(got.size(), want.size());
  for (std::size_t k = 0; k < got.size(); ++k) EXPECT_NEAR(got[k], want[k], 1e-12) << k;
}

TEST(Fields, WhatIsLinearInItsPlaceIsItselfBetweenPlaces) {
  Package s;
  const U f = s.grid({axis(4, -1, 0.5), axis(3, 10, -2), axis(2, 0, 4)});
  const auto value = [](double x, double y, double z) { return 2 * x - 3 * y + 0.5 * z; };
  std::vector<double> v;
  std::vector<float> two;
  for (int z = 0; z < 2; ++z)
    for (int y = 0; y < 3; ++y)
      for (int x = 0; x < 4; ++x) v.push_back(value(-1 + 0.5 * x, 10 - 2 * y, 4 * z)), two.push_back(float(x)), two.push_back(float(y));
  s.grid_column(f, "slope", 1, column_data(v));
  s.grid_column(f, "place", 2, column_data(two));
  s.grid_column(f, "kind", 2, column_data(two), Kind::Whole);
  const Open o(s, f);
  ASSERT_TRUE(o.field);
  near(o.at(0, {0.13, 7.7, 1.9}), {value(0.13, 7.7, 1.9)});
  near(o.at(1, {-0.9, 9.5, 3}, {}, 2), {0.2, 0.25});
  near(o.at(2, {-0.74, 8.9, 3}, {}, 2), {1, 1});
  near(o.at(0, {99, 10, 0}), {value(0.5, 10, 0)});  // past an end, the end's
  EXPECT_TRUE(std::isnan(o.at(0, {NAN, 0, 0})[0]));
}

TEST(Fields, PastItsEndsAnAxisGoesOnAsItSays) {
  for (const S::Spread past : {S::Spread::Pad, S::Spread::Repeat, S::Spread::Reflect}) {
    Package s;
    const U f = s.grid({axis(4, 0, 90, past)});
    s.grid_column(f, "a", 1, column_data(std::vector<std::uint16_t>{0x3c00, 0x4000, 0x4200, 0x4400}));  // 1 2 3 4, in 16 bits
    const Open o(s, f);
    ASSERT_TRUE(o.field);
    std::vector<double> got;
    for (int k = -4; k <= 8; ++k) got.push_back(o.at(0, {90.0 * k})[0]);
    const std::vector<double> want = past == S::Spread::Pad      ? std::vector<double>{1, 1, 1, 1, 1, 2, 3, 4, 4, 4, 4, 4, 4}
                                     : past == S::Spread::Repeat ? std::vector<double>{1, 2, 3, 4, 1, 2, 3, 4, 1, 2, 3, 4, 1}
                                                                 : std::vector<double>{3, 4, 3, 2, 1, 2, 3, 4, 3, 2, 1, 2, 3};
    near(got, want);
    near(o.at(0, {315}), {past == S::Spread::Repeat ? 2.5 : past == S::Spread::Pad ? 4 : 3.5});  // a longitude closes on itself
  }
}

TEST(Fields, BetweenMomentsAColumnIsMixedAsATablesIsOrFollowed) {
  constexpr std::int64_t kSecond = kFlicksPerSecond;
  constexpr U kMany = 41;
  Package s;
  const U f = s.grid({axis(kMany, 0, 0.25)}, 2 * kSecond);
  const auto hump = [](double x) { return std::exp(-(x - 3) * (x - 3)); };
  std::vector<double> a, flow(2 * kMany, 1.5), light, rate(2 * kMany, 0.0);
  for (U t = 0; t < 2; ++t)
    for (U k = 0; k < kMany; ++k) {
      a.push_back(hump(0.25 * k - 3 * t));  // moves by 1.5 a second
      light.insert(light.end(), {double(t), 0, 1.0 - t, t ? 0.25 : 0.75});
    }
  s.grid_column(f, "a", 1), s.grid_column(f, "light", 4, {}, Kind::Light), s.grid_column(f, "flow", 1);
  s.grid_samples(f, 2, {column_data(a), column_data(light), column_data(flow)});
  const U mixed = s.grid({axis(kMany, 0, 0.25)}, 2 * kSecond);
  s.grid_column(mixed, "a", 1), s.grid_column(mixed, "eased", 1).rate = 2, s.grid_column(mixed, "rate", 1);
  s.grid_samples(mixed, 2, {column_data(a), column_data(a), column_data(rate)});
  s.grid_of(f).flow = 2;
  const Open still(s, mixed), o(s, f);
  ASSERT_TRUE(o.field && still.field);
  const RowTable::Moment half = o.field->rows().after(1);
  EXPECT_EQ(half.k, 0u);
  EXPECT_EQ(half.share, 0.5);
  near(o.at(0, {4.5}, half), {1});  // the hump is whole, half way
  near(still.at(0, {4.5}, half), {0.5 * hump(4.5) + 0.5 * hump(1.5)});  // mixed in place it is two pale ones
  const double w = 0.25, eased = w * w * (3 - 2 * w);
  near(still.at(1, {3}, {0, w}), {hump(3) + (hump(0) - hump(3)) * eased});
  near(o.at(1, {5}, half, 4), {0.25, 0, 0.75, 0.5});  // light counts by its alpha
}

TEST(Fields, EveryPlaceHasATexelOfItsOwn) {
  for (const std::array<U, 3> count : {std::array<U, 3>{5, 1, 1}, {40000, 1, 1}, {40000, 9, 1}, {9, 40000, 1}, {7, 5, 3}, {300, 200, 100}, {3, 16000, 5}, {16384, 1, 200}}) {
    S::SampledFieldT made;
    for (const U n : count) made.axes.push_back(std::make_unique<S::FieldAxisT>(axis(n)));
    flatbuffers::FlatBufferBuilder fb;
    fb.Finish(S::SampledField::Pack(fb, &made));
    const auto t = GridTexture::of(*flatbuffers::GetRoot<S::SampledField>(fb.GetBufferPointer()));
    ASSERT_TRUE(t) << count[0] << " " << count[1] << " " << count[2];
    std::vector<bool> had(std::size_t(t->width) * t->height);
    bool once = true;
    for (U z = 0; z < count[2]; ++z)
      for (U y = 0; y < count[1]; ++y)
        for (U x = 0; x < count[0]; ++x) {
          const auto [u, v] = t->texel(x, y, z);
          once = once && u < t->width && v < t->height && !had[std::size_t(v) * t->width + u];
          if (once) had[std::size_t(v) * t->width + u] = true;
        }
    EXPECT_TRUE(once) << count[0] << " " << count[1] << " " << count[2];
  }
}

/// A column of `f` made by a texture of that size.
S::ColumnT* made(Package& s, U f, U width, U height) {
  const U maker = s.shader(S::ShaderPoint::DataTexel, "Maker", "m");
  s.shader_of(maker).width = width, s.shader_of(maker).height = height;
  S::ColumnT& c = s.grid_column(f, "made", 1);
  c.source = S::ColumnSource::Made, c.maker = maker, c.least = {0}, c.greatest = {1};
  return &c;
}

TEST(Fields, SmallerCopiesLieBesideTheNumbersAndNoneOnAnother) {
  for (const auto& [x, y] : std::vector<std::array<U, 2>>{{1, 1}, {2, 1}, {1, 5}, {37, 21}, {512, 512}, {513, 512}, {100, 260}, {8000, 3}, {10900, 10900}}) {
    const GridCopies c = GridCopies::of(GridTexture::of({x, y, 1}));
    ASSERT_EQ(c.levels, U(std::bit_width(std::max(x, y) - 1)));
    U at = 0, last = 0;
    for (U l = 1; l <= c.levels; ++l) {
      const U w = ((x - 1) >> l) + 1, h = ((y - 1) >> l) + 1;
      EXPECT_GE(GridCopies::along(std::max(x, y), l), at) << x << " x " << y << " level " << l;
      at = GridCopies::along(std::max(x, y), l);
      EXPECT_LE(x >= y ? at + w : x + w, c.width);
      EXPECT_LE(x >= y ? y + h : at + h, c.height);
      at += x >= y ? w : h, last = w * h;
    }
    if (c.levels) EXPECT_EQ(last, 1u);
  }
  EXPECT_EQ(GridCopies::of(GridTexture::of({16384, 16384, 1})).levels, 0u);
  EXPECT_EQ(GridCopies::of(GridTexture::of({4, 4, 4})).levels, 0u);
}

TEST(Fields, WhatDoesNotHoldTogetherIsRefusedByName) {
  struct Case {
    const char* what;
    std::function<void(Package&, U)> change;
  };
  const auto four = [] { return column_data(std::vector<float>{1, 2, 3, 4}); };
  const Case cases[] = {
      {"has 0 axes", [](Package& s, U f) { s.grid_of(f).axes.clear(); }},
      {"has 4 axes", [](Package& s, U f) { for (int k = 0; k < 2; ++k) s.grid_of(f).axes.push_back(std::make_unique<S::FieldAxisT>(axis(1))); }},
      {"axis 1 with no sample", [](Package& s, U f) { s.grid_of(f).axes[1]->count = 0; }},
      {"a step is not 0", [](Package& s, U f) { s.grid_of(f).axes[0]->step = 0; }},
      {"both are finite", [](Package& s, U f) { s.grid_of(f).axes[0]->first = INFINITY; }},
      {"2^30 at the most", [](Package& s, U f) { s.grid_of(f).axes[0]->count = 1u << 31; }},
      {"has no column", [](Package& s, U f) { s.grid_of(f).columns.clear(); }},
      {"holds 4 values in place of 6", [](Package& s, U f) { s.grid_of(f).axes[0]->count = 3; }},
      {"not finite, value 2", [](Package& s, U f) { *s.grid_of(f).columns[0]->data = s.ref(column_data(std::vector<std::uint16_t>{0, 0, 0x7c00, 0})); }},
      {"in several widths", [](Package& s, U f) {
         flatbuffers::FlatBufferBuilder fb;
         const std::vector<float> a{1, 2};
         const std::vector<std::uint16_t> b{1, 2};
         fb.Finish(S::CreateColumnDataDirect(fb, &a, nullptr, &b));
         *s.grid_of(f).columns[0]->data = s.ref({fb.GetBufferPointer(), fb.GetBufferPointer() + fb.GetSize()});
       }},
      {"a Turn; a grid holds", [](Package& s, U f) { s.grid_column(f, "t", 4, column_data(std::vector<float>(16, 1)), Kind::Turn); }},
      {"a formula, which a grid's columns are not", [](Package& s, U f) {
         S::ColumnT& c = s.grid_column(f, "t", 1);
         c.source = S::ColumnSource::Formula, c.formula = std::make_unique<S::ExprRefT>(), c.formula->outputs = {s.b.time().id};
       }},
      {"not a member of SamplesBetween", [](Package& s, U f) { s.grid_of(f).columns[0]->between = S::SamplesBetween(3); }},
      {"that is a Whole", [](Package& s, U f) { s.grid_of(f).columns[0]->between = S::SamplesBetween::Nearest; }},
      {"a Whole that is a curve", [&](Package& s, U f) { s.grid_column(f, "w", 1, four(), Kind::Whole).between = S::SamplesBetween::Curve; }},
      {"a Color that is a curve", [](Package& s, U f) { s.grid_column(f, "c", 3, column_data(std::vector<float>(12)), Kind::Color).between = S::SamplesBetween::Curve; }},
      {"made by a shader, and a curve", [](Package& s, U f) { made(s, f, 2, 2)->between = S::SamplesBetween::Curve; }},
      {"no sampled Number 2 wide", [](Package& s, U f) { s.grid_of(f).flow = 0; }},
      {"no sampled Number 2 wide", [](Package& s, U f) { s.grid_of(f).flow = 7; }},
      {"beside the field's flow", [&](Package& s, U f) {
         s.grid_column(f, "v", 2), s.grid_column(f, "a", 1).rate = 3, s.grid_column(f, "r", 1);
         s.grid_of(f).flow = 1;
         s.grid_samples(f, 1, {column_data(std::vector<float>(8)), four(), four()});
       }},
      {"of some places only", [](Package& s, U f) {
         s.grid_samples(f, 1, {});
         flatbuffers::FlatBufferBuilder fb;
         const std::vector<U> rows{0};
         fb.Finish(S::CreateRowListDirect(fb, &rows));
         s.grid_of(f).samples[0]->rows = std::make_unique<S::ResourceRef>(s.ref({fb.GetBufferPointer(), fb.GetBufferPointer() + fb.GetSize()}));
       }},
      {"alpha is below 0, column \"glow\", sample 0, place 3", [](Package& s, U f) {
         std::vector<float> v(16, 1);
         v[15] = -0.5f;
         s.grid_column(f, "glow", 4, column_data(v), Kind::Light);
       }},
      {"2^30 at the most", [](Package& s, U f) {  // which a shader reads, whose texture would be of no size
         s.grid_of(f).axes.clear(), s.grid_of(f).axes.push_back(std::make_unique<S::FieldAxisT>(axis(1))), s.grid_of(f).axes.push_back(std::make_unique<S::FieldAxisT>(axis(1)));
         s.grid_of(f).axes.push_back(std::make_unique<S::FieldAxisT>(axis(UINT32_MAX)));
         s.shader_grid(s.shader(S::ShaderPoint::FrameEffect, "A", "a"), "f", f, 0);
       }},
      {"names no shader that makes it", [](Package& s, U f) { made(s, f, 2, 2)->maker = UINT32_MAX; }},
      {"and is not Made", [](Package& s, U f) { s.grid_of(f).columns[0]->maker = made(s, f, 2, 2)->maker; }},
      {"only what a shader makes does", [](Package& s, U f) { s.grid_of(f).columns[0]->least = {0}; }},
      {"in 1 and 0 numbers; each has 1", [](Package& s, U f) { made(s, f, 2, 2)->greatest.clear(); }},
      {"the first is not above the second", [](Package& s, U f) { made(s, f, 2, 2)->least = {2}; }},
      {"both are finite", [](Package& s, U f) { made(s, f, 2, 2)->greatest = {INFINITY}; }},
      {"a texture of 4 x 1; the grid has 2 x 2 places", [](Package& s, U f) { made(s, f, 4, 1); }},
      {"which makes no texture", [](Package& s, U f) { made(s, f, 2, 2)->maker = 0; }},
      {"a grid of three axes has none yet", [](Package& s, U f) { s.grid_of(f).axes.push_back(std::make_unique<S::FieldAxisT>(axis(1))), made(s, f, 2, 2); }},
      {"a Color made by a shader", [](Package& s, U f) {
         S::ColumnT& c = *made(s, f, 2, 2);
         c.kind = Kind::Color, c.width = 3, c.least = {0, 0, 0}, c.greatest = {1, 1, 1};
       }},
      {"whose alpha may be below 0", [](Package& s, U f) {
         S::ColumnT& c = *made(s, f, 2, 2);
         c.kind = Kind::Light, c.width = 4, c.least = {0, 0, 0, -1}, c.greatest = {1, 1, 1, 1};
       }},
      {"made from its own", [](Package& s, U f) { s.shader_grid(made(s, f, 2, 2)->maker, "f", f, 1); }},
      {"lies under a SampledField", [](Package& s, U f) { s.group(f); }},
      {"is a Table's, a SampledField's, a Footage's, or a Surface's", [](Package& s, U) { s.base(s.group(), P::SampleTime, constant({1})); }},
  };
  for (const Case& c : cases) {
    Package s;
    s.t().root = s.frames(60);
    const U f = s.grid({axis(2), axis(2)}, kFlicksPerSecond);
    s.grid_column(f, "a", 1, four()).name = "heat";
    c.change(s, f);
    ir::Diagnostics d;
    EXPECT_FALSE(ir::build_package(s.wire(), d)) << c.what;
    EXPECT_NE(messages(d).find(c.what), std::string::npos) << c.what << ": " << messages(d);
  }
}

}  // namespace
}  // namespace palladion::eval::test
