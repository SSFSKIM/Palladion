// The exact integer (exact_int.h) and the exact program's range, rank and width (exact_lp.h), on the CPU. The
// program's optima are calibrate_test's (through envelope_lp).
#include "palladion/graph/check/exact_lp.h"

#include <gtest/gtest.h>

#include <cstdint>
#include <random>
#include <string>
#include <vector>

namespace palladion::graph::check {
namespace {

using I2 = exact::Int<2>;  // 128 bits of magnitude: where __int128 is the reference
using u128 = unsigned __int128;

/// 2^bits as an Int<L>, built by products.
template <std::size_t L>
exact::Int<L> pow2(std::size_t bits) {
  exact::Int<L> r(1);
  for (; bits >= 32; bits -= 32) r = r * exact::Int<L>(std::uint64_t(1) << 32);
  return r * exact::Int<L>(std::uint64_t(1) << bits);
}

// ---- Carries and borrows ---------------------------------------------------------------------------------------

TEST(ExactInt, CarriesRunAcrossEveryLimb) {
  using I = exact::Int<7>;
  const I top = pow2<7>(320);
  const I ones = top - I(1);  // five limbs of all ones
  for (std::size_t i = 0; i < 5; ++i) EXPECT_EQ(ones.limb(i), ~std::uint64_t(0)) << i;
  EXPECT_EQ(ones.limb(5), 0u);
  EXPECT_EQ(ones.bit_length(), 320u);
  const I back = ones + I(1);  // the carry ripples through five limbs
  EXPECT_EQ(back, top);
  for (std::size_t i = 0; i < 5; ++i) EXPECT_EQ(back.limb(i), 0u) << i;
  EXPECT_EQ(back.limb(5), 1u);
  EXPECT_EQ(back.bit_length(), 321u);
  // A product whose partial sums carry into the next limb: (2^64 - 1)^2 = 2^128 - 2^65 + 1.
  const I m = I(~std::uint64_t(0)) * I(~std::uint64_t(0));
  EXPECT_EQ(m.limb(0), 1u);
  EXPECT_EQ(m.limb(1), ~std::uint64_t(0) - 1);
  // (2^192 - 1)^2 = 2^384 - 2^193 + 1: every partial product carries.
  const I a = pow2<7>(192) - I(1);
  EXPECT_EQ(a * a, pow2<7>(384) - pow2<7>(193) + I(1));
}

// ---- Signs, against __int128 -------------------------------------------------------------------------------------

TEST(ExactInt, SignsAgreeWithInt128) {
  std::mt19937_64 rng(11);
  const auto draw = [&](int bits) {
    const std::int64_t v = std::int64_t(rng() >> (64 - bits));
    return rng() & 1 ? -v : v;
  };
  for (int trial = 0; trial < 20000; ++trial) {
    const int bits = 1 + int(rng() % 62);
    const std::int64_t a = draw(bits), b = draw(1 + int(rng() % 62));
    const I2 A(a), B(b);
    EXPECT_EQ((A + B).to_i128(), __int128(a) + b) << a << " + " << b;
    EXPECT_EQ((A - B).to_i128(), __int128(a) - b) << a << " - " << b;
    EXPECT_EQ((A * B).to_i128(), __int128(a) * b) << a << " * " << b;
    EXPECT_EQ((-A).to_i128(), -__int128(a));
    EXPECT_EQ(A < B, a < b);
    EXPECT_EQ(A == B, a == b);
    EXPECT_EQ((A * B).sign(), (a == 0 || b == 0) ? 0 : ((a < 0) != (b < 0) ? -1 : 1));
  }
  // Zero has no sign whatever produced it.
  EXPECT_EQ(I2(-5) + I2(5), I2(0));
  EXPECT_FALSE((I2(-5) + I2(5)).negative());
  EXPECT_FALSE((I2(-5) * I2(0)).negative());
  EXPECT_FALSE((-I2(0)).negative());
  EXPECT_EQ(I2(INT64_MIN).to_i128(), __int128(INT64_MIN));
  const __int128 lo = -(__int128(1) << 126) * 2;  // INT128_MIN
  EXPECT_EQ(I2::from_i128(lo).to_i128(), lo);
  EXPECT_EQ(I2::from_i128(lo).to_string(), "-170141183460469231731687303715884105728");
}

// ---- Division, verified --------------------------------------------------------------------------------------

TEST(ExactInt, DivisionAgreesWithInt128AndMultipliesBack) {
  std::mt19937_64 rng(13);
  for (int trial = 0; trial < 20000; ++trial) {
    const int abits = 1 + int(rng() % 126), bbits = 1 + int(rng() % 126);
    const u128 ua = ((u128(rng()) << 64) | rng()) >> (128 - abits), ub = ((u128(rng()) << 64) | rng()) >> (128 - bbits);
    if (ub == 0) continue;
    const __int128 a = rng() & 1 ? -__int128(ua) : __int128(ua), b = rng() & 1 ? -__int128(ub) : __int128(ub);
    I2 q, r;
    I2::divmod(I2::from_i128(a), I2::from_i128(b), q, r);
    EXPECT_EQ(q.to_i128(), a / b) << trial;
    EXPECT_EQ(r.to_i128(), a % b) << trial;
    // An exact division of the product back by either factor.
    const std::int64_t x = std::int64_t(rng() >> 2) * (rng() & 1 ? -1 : 1), y = std::int64_t(rng() >> 3) | 1;
    EXPECT_EQ(I2::exact_div(I2(x) * I2(y), I2(y)), I2(x));
  }
  EXPECT_EQ(I2::ceil_div(I2(7), I2(2)), I2(4));
  EXPECT_EQ(I2::ceil_div(I2(8), I2(2)), I2(4));
  EXPECT_EQ(I2::ceil_div(I2(-7), I2(2)), I2(-3));
}

// Multi-limb: q b + r == a with |r| < |b| over wide random operands, and the one quotient digit in Knuth's step D3 that
// the two-digit estimate leaves one too large (the add-back: 3 x 2^128 / (2^128 + 1)).
TEST(ExactInt, WideDivisionReconstructs) {
  using I = exact::Int<24>;
  std::mt19937_64 rng(17);
  const auto wide = [&](std::size_t limbs) {
    I v(0);
    for (std::size_t i = 0; i < limbs; ++i) v = v * pow2<24>(64) + I(rng() >> (rng() % 3 == 0 ? rng() % 64 : 0));
    return rng() & 1 ? -v : v;
  };
  for (int trial = 0; trial < 4000; ++trial) {
    const I a = wide(1 + rng() % 15), b = wide(1 + rng() % 8);
    if (b.is_zero()) continue;
    I q, r;
    I::divmod(a, b, q, r);
    EXPECT_EQ(q * b + r, a) << trial;
    EXPECT_LT(r.abs(), b.abs()) << trial;
    EXPECT_TRUE(r.is_zero() || r.negative() == a.negative()) << trial;
    EXPECT_EQ(I::exact_div(a * b, b), a) << trial;
  }
  I q, r;
  I::divmod(I(3) * pow2<24>(128), pow2<24>(128) + I(1), q, r);
  EXPECT_EQ(q, I(2));
  EXPECT_EQ(r, pow2<24>(128) - I(2));
}

// ---- Refusals by name: nothing wraps -------------------------------------------------------------------------

TEST(ExactInt, OverflowAndInexactDivisionAreRefusedByName) {
  const I2 max = I2::from_u128(~u128(0));  // 2^128 - 1, the widest magnitude
  EXPECT_THROW(max + I2(1), exact::Overflow);
  EXPECT_THROW(-max - I2(1), exact::Overflow);
  EXPECT_EQ((max - I2(1)) + I2(1), max);
  EXPECT_THROW(I2::from_u128(u128(1) << 64) * I2::from_u128(u128(1) << 64), exact::Overflow);
  EXPECT_THROW(I2::from_u128((u128(1) << 127) + 1) * I2(2), exact::Overflow);
  // (2^64 - 1)(2^64 + 1) = 2^128 - 1 fits exactly.
  EXPECT_EQ(I2(~std::uint64_t(0)) * I2::from_u128((u128(1) << 64) + 1), max);
  try {
    (void)(max * max);
    ADD_FAILURE() << "no overflow";
  } catch (const exact::Overflow& e) {
    EXPECT_NE(std::string(e.what()).find("a product beyond 128 bits"), std::string::npos) << e.what();
  }
  EXPECT_THROW(max.to_i128(), exact::Overflow);
  EXPECT_THROW(exact::Int<2>::from(exact::Int<4>(1) * pow2<4>(130)), exact::Overflow);
  EXPECT_EQ(exact::Int<2>::from(exact::Int<4>(-7)), I2(-7));
  EXPECT_THROW(I2(1) / I2(0), exact::Inexact);
  try {
    (void)I2::exact_div(I2(7), I2(2), "a test's division");
    ADD_FAILURE() << "no refusal";
  } catch (const exact::Inexact& e) {
    EXPECT_NE(std::string(e.what()).find("a test's division left a remainder"), std::string::npos) << e.what();
  }
  EXPECT_EQ(I2(-123456789).to_string(), "-123456789");
  EXPECT_EQ(pow2<4>(200).to_string(), "1606938044258990275541962092341162602522202993782792835301376");
}

// ---- The program's range, rank and width ----------------------------------------------------------------------

TEST(ExactLp, InputsBeyondTheAdmittedRangeAreRefusedByName) {
  const std::int64_t big = kLpMaxValue + 1;
  ExactRow row;
  EXPECT_EQ(exact_envelope({{1, big}}, {1}, SIZE_MAX, row), "row 0: an entry of 9007199254740993, above the admitted 2^53");
  EXPECT_EQ(exact_envelope({{1, 2}}, {big}, SIZE_MAX, row), "row 0: a target of 9007199254740993, above the admitted 2^53");
  EXPECT_EQ(exact_envelope({{1, -2}}, {1}, SIZE_MAX, row), "row 0: a negative entry");
  EXPECT_EQ(exact_envelope({{1}}, {-1}, SIZE_MAX, row), "row 0: a negative target (a caller clamps a corrected timing at 0)");
  EXPECT_EQ(exact_envelope({std::vector<std::int64_t>(9, 1)}, {1}, SIZE_MAX, row), "9 columns, above the admitted 8");
  EXPECT_EQ(exact_envelope(std::vector<std::vector<std::int64_t>>(kLpMaxRows + 1, {1}), std::vector<std::int64_t>(kLpMaxRows + 1, 1),
                           SIZE_MAX, row),
            "65537 rows, above the admitted 65536");
  // The bounds themselves are admitted.
  EXPECT_EQ(exact_envelope({{kLpMaxValue}}, {kLpMaxValue}, SIZE_MAX, row), "");
  EXPECT_EQ(row.num[0], row.den);
}

// A zero target and one at 2^51 ps span 32 octaves above the 1 us floor. At 31 octaves the weight fits,
// but 4096 copies of a 2^53 count at that weight sum to 2^96. Refuse both before taking any pivot.
TEST(ExactLp, RefusesAnOversizedWeightOrWeightedColumnBeforeSolving) {
  ExactRow row;
  const std::string weight = exact_envelope({{1}, {1}}, {0, kLpMaxValue / 4}, SIZE_MAX, row, 0);
  EXPECT_NE(weight.find("row 0: weight"), std::string::npos) << weight;
  std::vector<std::vector<std::int64_t>> X(4097, {kLpMaxValue});
  std::vector<std::int64_t> t(X.size(), 0);
  t.back() = kLpMaxValue / 8;
  const std::string column = exact_envelope(X, t, SIZE_MAX, row, 0);
  EXPECT_NE(column.find("weighted objective coefficient 0"), std::string::npos) << column;
  X.pop_back();
  t.erase(t.begin());
  ASSERT_EQ(exact_envelope(X, t, SIZE_MAX, row), "");
  EXPECT_EQ(row.num[0] * LpInt(8), row.den);
}

// At a sweep's scales a 2^16 weight on 552 million counts is ordinary, far inside the admitted range.
TEST(ExactLp, ALongSweepCanStillGiveTheShortPointItsFullWeight) {
  ExactRow row;
  ASSERT_EQ(exact_envelope({{552'000'000}, {1}}, {0, 1LL << 35}, SIZE_MAX, row), "");
  EXPECT_EQ(row.objective, (LpInt(552'000'000) * LpInt(65536) + LpInt(1)) * row.num[0]);
}

TEST(ExactLp, TheRankIsExactAtTheAdmittedMagnitudes) {
  // Two columns near 2^53, the second exactly 3 times the first: rank 1, which a relative tolerance would also see;
  // then one entry off by 1 (relatively 1e-16, under a double's resolution): rank 2.
  std::vector<std::vector<std::int64_t>> X;
  for (std::int64_t k = 1; k <= 6; ++k) X.push_back({(kLpMaxValue / 3) - k * 1000, 3 * ((kLpMaxValue / 3) - k * 1000)});
  std::string why;
  EXPECT_EQ(exact_rank(X, {0, 1}, why), 1u) << why;
  X[4][1] += 1;
  EXPECT_EQ(exact_rank(X, {0, 1}, why), 2u) << why;
  EXPECT_EQ(exact_rank(X, {1}, why), 1u);
  EXPECT_EQ(why, "");
  X[2][0] = kLpMaxValue + 1;
  exact_rank(X, {0, 1}, why);
  EXPECT_EQ(why, "row 2: an entry outside the admitted 0 to 2^53");
}

// The pivot budget is a resource contract named on its own: spent before the optimum, it is refused by its name, never
// as "no row found"; an optimum reached within it is kept.
TEST(ExactLp, ASpentPivotBudgetIsRefusedByItsName) {
  const std::vector<std::vector<std::int64_t>> X{{1, 0}, {0, 1}, {1, 1}};
  const std::vector<std::int64_t> t{1, 1, 3};
  ExactRow row;
  ASSERT_EQ(exact_envelope(X, t, SIZE_MAX, row), "");
  ASSERT_GE(row.pivots, 2u);
  const std::size_t needed = row.pivots;
  EXPECT_EQ(exact_envelope(X, t, SIZE_MAX, row, needed - 1), "the pivot budget of " + std::to_string(needed - 1) +
                                                                  " was spent before the optimum");
  EXPECT_EQ(exact_envelope(X, t, SIZE_MAX, row, needed), "") << "the optimum reached on the budget's last pivot is kept";
  EXPECT_EQ(kLpPivotBudget, 8 * kLpMaxRows);
}

// A selected column past a row's width, or beyond every row, is refused by name before any entry is read.
TEST(ExactLp, TheRankRefusesAColumnPastARowsWidth) {
  std::string why;
  EXPECT_EQ(exact_rank({{1}, {}}, {0}, why), 0u);
  EXPECT_EQ(why, "row 1 has 0 columns, column 0 is selected");
  EXPECT_EQ(exact_rank({{1}}, {1}, why), 0u);
  EXPECT_EQ(why, "row 0 has 1 columns, column 1 is selected");
  // The row limit is refused by name even with nothing selected.
  EXPECT_EQ(exact_rank(std::vector<std::vector<std::int64_t>>(kLpMaxRows + 1), {}, why), 0u);
  EXPECT_NE(why.find("rows, above the admitted"), std::string::npos) << why;
}

// The width holds at the admitted extremes: eight columns and every entry and target drawn up to 2^53, sixty-four
// rows; solved and certified with no overflow, the optimum's ratio's parts within the derived bounds (numerators
// 2^437, the determinant 2^436).
TEST(ExactLp, TheWidthHoldsAtTheAdmittedExtremes) {
  std::mt19937_64 rng(19);
  for (int trial = 0; trial < 6; ++trial) {
    std::vector<std::vector<std::int64_t>> X(64, std::vector<std::int64_t>(8));
    std::vector<std::int64_t> t(64);
    for (std::size_t j = 0; j < X.size(); ++j) {
      for (std::int64_t& v : X[j]) v = std::int64_t(rng() % std::uint64_t(kLpMaxValue + 1));
      t[j] = std::int64_t(rng() % std::uint64_t(kLpMaxValue + 1));
    }
    ExactRow row;
    ASSERT_EQ(exact_envelope(X, t, trial % 2 ? 3 : SIZE_MAX, row), "") << trial;
    EXPECT_LE(row.den.bit_length(), 437u) << trial;
    for (const LpInt& v : row.num) EXPECT_LE(v.bit_length(), 438u) << trial;
    std::printf("exact program, 64 x 8 at 2^53, trial %d: %zu pivots, determinant %zu bits\n", trial, row.pivots,
                row.den.bit_length());
  }
}

}  // namespace
}  // namespace palladion::graph::check
