// A description against production's snapshot (D4, D18): byte for byte without a view group;
// with one, after composing, the composed transform and stroke width of each draw in view within
// a bound and everything else byte for byte, step for step with a collapsed side expanded.
//
// The bound (the report's tolerance row), derived. Both sides start from the view group's world
// W_g bit for bit (the header is production's own value) and multiply it by the same n locals
// below the group (n: the nodes from just below the group down to the draw's), in binary64.
// Production multiplies W_g by them one at a time; the description multiplies the n locals first
// (Impl::relative, root-down from the identity, whose product is exact) and W_g by their product
// once. Each side is n matrix products, each component of each an inner product of at most four
// terms, so each is within gamma_4n = 4n u / (1 - 4n u) (u = 2^-53, Higham's form, higher orders
// included) of the exact product relative to the product of the absolute values, and the two are
// within 2 gamma_4n T, T the component of |W_g| |P| (|P| standing for |L_1| ... |L_n|; equal when
// the chain below the group has no cancellation, smaller when it has, so the bound errs toward
// reporting a difference). Each side is then narrowed to float32 once, within 2^-24 of its
// magnitude, so
//   |a - b| <= 2^-23 max(|a|, |b|) + 2 gamma_4n T + 2^-149   (2^-149: float32's subnormal step).
// A stroke's width is products alone: both sides take the group's stroke scale s_g bit for bit,
// then n + 1 rounded products each (production: s_g times the n scales below it, times
// StrokeWidth; the description: the n scales from 1, the first exact, times StrokeWidth, times
// s_g), so 2 gamma_(n+1) relative: T = |s_g x the width below the group| with 2 gamma_(n+1). No
// safety factor is taken. n is any depth (gamma_k is finite for k u < 1); the deepest chain below
// a view group in the corpus and the fixtures is the report's.
//
// The range (registered with the bound: the row holds for draws whose factors are within it; a
// draw outside it is written own and compared byte for byte). The rounding model above,
// fl(x op y) = (x op y)(1 + d) with |d| <= u, holds only while no result overflows and no product
// leaves the normal range: under gradual underflow a product carries an absolute error of up to
// 2^-1075 besides (a sum of normal numbers that rounds into the subnormal range is exact, so sums
// need no care). So the bound holds while every nonzero product term of every partial product, in
// production's order and in N1's, is a normal binary64 number and every partial sum is finite;
// and a stroke's presence (trunk's stroke_shows: its width narrowed to float32 above zero) is the
// same both ways while the width's products stay inside float32's normal range, where narrowing
// neither rounds to zero nor overflows (the sign of a product is exact either way).
//
// For a finite x != 0, up(x) = ceil(log2 |x|) and dn(x) = -floor(log2 |x|), so 2^-dn <= |x| <= 2^up;
// 0 costs nothing (a product with it is exactly 0 either way); a value that is not finite is outside.
// Each term of a component of W_g L_1 ... L_n (either order) is one linear entry from each matrix
// of a prefix times at most one translation entry, so it lies in [2^-(D), 2^U] with
//   U = up_g + Σ up_m + max(t_up), D = dn_g + Σ dn_m + max(t_dn),
// up_m (dn_m) the largest up (dn) over matrix m's nonzero linear entries (3 x 3), floored at 0, and
// t_up (t_dn) the same over the translation entries. Two fixed budgets split U and D, so that a record
// is tested once, when written, on its own factors, and a camera frame tests only the header, once a
// step (a header whose world is outside its budget writes every draw in view of the step own; one
// whose stroke scale is outside, or 0, every stroke in view; a record outside its transform budget is
// written own, and one outside its width budget has its stroke written own):
//   header (W_g):         up_g + t_up(g) <= kHeaderUp,  dn_g + t_dn(g) <= kHeaderDown;
//   record (L_1 .. L_n):  Σ up_m + max t_up <= kRecordUp,  Σ dn_m + max t_dn <= kRecordDown,  n <= kRecordDepth.
// Then every term of the fully expanded product is at least 2^-(256 + 766) = 2^-1022 (normal) and at
// most 2^(256 + 448), and a component sums at most 4^(n+1) terms, so every partial sum is below
// 2^(704 + 2 x 65) = 2^834. These bound the expanded monomials, not the operands eval::multiply
// takes: a partial product's entry is a sum, and cancellation inside a prefix can leave it below
// every monomial it sums. So the normal-product guarantee holds absent cancellation within a prefix;
// at the extreme of the budgets cancellation can reach gradual underflow (a 45-degree turn at a
// scale of 2^-255 in the header, another 45-degree turn below it, then a scale of 2^-765: entries
// near 2^-1072). That needs scales near 2^-1000, which no ordinary scene has. Its size: an
// underflowing product carries at most 2^-1075 absolute; the later factors inside the budgets
// magnify it at most 2^(256 + 448) times 4^65 (the terms a component sums) = 2^834, and at most
// 64 x 65 < 2^13 products can underflow, so the extra error is under 2^(834 + 13 - 1075) = 2^-228,
// far under the bound's own absolute term (2^-149). The formula is unchanged.
// The width's terms are products alone: s_g, the n scales below the group and StrokeWidth:
//   header (s_g):  up <= kScaleUp, dn <= kScaleDown;
//   record (the n scales and StrokeWidth):  Σ up <= kWidthUp, Σ dn <= kWidthDown,
// so every partial product lies in [2^-(48 + 78), 2^(48 + 79)] = [2^-126, 2^127], float32's normal
// range with its top binade kept free (rounding within gamma cannot carry it to infinity).
// What they admit: a header whose linear entries and translations together stay within 2^256 (a zoom
// of 2^100 with translations of 2^150, say) and above 2^-256, and a stroke scale within 2^±48; a record
// at most 64 deep whose locals' scales and translations stay within 2^448 together (identity levels
// cost nothing; a level's entries of 6e-17 from a turn of 90 degrees cost 54 of the 766 below), and a
// width whose StrokeWidth and scales below the group stay within 2^79 above and 2^-78 below together
// (a StrokeWidth of 1e-6 with scales of 1e-12 below it, say).
#pragma once
#include <array>
#include <cmath>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

#include "palladion/scene/description.h"

namespace palladion::scene::detail {

/// compare.h's range, its budgets in binary exponents (the derivation above).
inline constexpr int kHeaderUp = 256, kHeaderDown = 256;
inline constexpr int kRecordUp = 448, kRecordDown = 766, kRecordDepth = 64;
inline constexpr int kScaleUp = 48, kScaleDown = 48;
inline constexpr int kWidthUp = 79, kWidthDown = 78;

/// The exponent costs of factors (the derivation's up and dn), summed; `finite` false once a factor
/// is not finite.
struct RangeCost {
  int up = 0, down = 0;
  bool finite = true;
  /// Adds one factor's costs.
  void add(double x);
  /// Adds the largest costs over `xs` (one matrix's linear entries, or its translation's).
  void add_largest(std::span<const double> xs);
  bool within(int up_budget, int down_budget) const { return finite && up <= up_budget && down <= down_budget; }
};
/// One factor's costs, without summing: (up, dn), each floored at 0; nullopt when it is not finite.
struct ExponentCost {
  int up = 0, down = 0;
  bool finite = true;
};
ExponentCost exponent_cost(double x);

/// The header's budgets, each half on its own: the view group's world `w` (a column-major Mat4), which
/// every draw in view's transform reads, and its inherited stroke scale, which only strokes read. A
/// stroke scale of 0 is outside: production's width is then 0 for every stroke in view, which a
/// record in view would carry latent (composing drops it) and an own one leaves out, so writing them
/// own keeps one form on both sides of the budget's edge (no production key split by list content).
struct HeaderRange {
  bool transform = true, scale = true;
};
HeaderRange header_in_range(std::span<const double, 16> w, double stroke_scale);

/// D19: K5.d's switch without the node's world. Production keeps a draw's plain form exactly where
/// overlay_magnitude(affine2(W), b) is not above kRebaseM0 (2^10), W = W_g L_1 ... L_n its world
/// (multiplied left to right, the transform steps' order) and b its local bounds: on frame axis i,
/// m_i = |W_i0| p_x + |W_i1| p_y + |W_i3|, p the bounds' largest |x| and |y|. With v = (p_x, p_y, 0, 1)
/// and q = |L_1| (|L_2| ( ... (|L_n| v))) (four numbers, entry by entry in absolute value, made with the
/// record), exactly Σ_k |W_ik| v_k <= Σ_j |W_g,ij| q_j (the triangle inequality, k over 0, 1, 3 and q
/// carrying what passes through z). Rounding: production's computed W is within gamma_4n of the exact
/// product relative to |W_g| |L_1| ... |L_n| (n products of 4 x 4 matrices, Higham), and its sum of
/// three nonnegative terms within gamma_3; the bound's own q and sum are nonnegative sums of
/// nonnegative products, at most n + 1 levels of four terms, within gamma_(4n + 4) below the exact
/// value. Inside compare.h's range (n <= 64, every monomial normal, the header and the record each
/// tested before the bound is used) 4n + 4 <= 260 and the three factors together stay under 3 x 2^-45,
/// so a slack of (1 + 2^-40) covers them with room for the final product's own rounding; 2^-1000 added
/// absolutely covers any underflow in production's product (the range keeps every monomial at or
/// above 2^-1022, so an underflow's absolute error is under 2^-1074 per operation). So where
/// certifies_plain is true production's magnitude is not above 2^10, and the plain form is
/// production's form. A NaN or an infinity anywhere never certifies. It certifies the plain form and
/// nothing else: where it is false, the node's exact world decides (keeps_plain).
inline constexpr double kSwitchSlack = 0x1p-40;
inline bool certifies_plain(std::span<const double, 16> header, const std::array<double, 4>& q) {
  for (int i = 0; i < 2; ++i) {
    const double s = std::fabs(header[std::size_t(i)]) * q[0] + std::fabs(header[std::size_t(4 + i)]) * q[1] +
                     std::fabs(header[std::size_t(8 + i)]) * q[2] + std::fabs(header[std::size_t(12 + i)]) * q[3];
    if (!(s * (1 + kSwitchSlack) + 0x1p-1000 <= 0x1p10)) return false;
  }
  return true;
}
/// q of one level: |L| q_in, L column-major.
inline std::array<double, 4> switch_reach(std::span<const double, 16> local, const std::array<double, 4>& in) {
  std::array<double, 4> out{};
  for (int r = 0; r < 4; ++r)
    out[std::size_t(r)] = std::fabs(local[std::size_t(r)]) * in[0] + std::fabs(local[std::size_t(4 + r)]) * in[1] +
                          std::fabs(local[std::size_t(8 + r)]) * in[2] + std::fabs(local[std::size_t(12 + r)]) * in[3];
  return out;
}

struct Comparison {
  std::string difference;    // empty: the same
  double largest_ratio = 0;  // the largest |a - b| over the bound, among the values compared under it
  std::uint32_t largest_entity = 0;  // the draw it was met on
  std::uint64_t composed = 0;  // values compared under the bound
};

/// `got` against production's snapshot bytes `want` (one encoding, `steps` shutter steps);
/// `view_depth` by entity, n above (Impl::view_depth).
Comparison compare_with_production(const FrameDescription& got, std::span<const std::uint8_t> want,
                                   std::uint32_t steps, std::span<const std::uint32_t> view_depth);

/// Production's snapshot as a worker with WorkerOptions::all_light describes the frame: without a fill and without what
/// surfaces send on. A snapshot always has them. Of a scene with suns and an automatic fill alone it has no sky either, where `got`, that
/// description, has one for the daylight (cpp/eval/src/frame_light.h): it is taken as it is. Nothing else differs.
std::vector<std::uint8_t> with_all_light(std::span<const std::uint8_t> snapshot, const FrameDescription* got);

/// `got` against the description's oracle: equal digests and equal entities, record for record
/// (entities are in no hash). Empty when they agree.
std::string compare_with_oracle(const FrameDescription& got, const FrameDescription& oracle);

}  // namespace palladion::scene::detail
