// The emitters' shared half: a walker that writes a lowered expression's kernel in
// terms of a Target's primitives, so SPIR-V and MSL carry one definition of every
// rule. Internal to cpp/render/expr.
#pragma once
#include <cstdint>
#include <span>
#include <vector>

#include "palladion/render/expr/emit.h"

namespace palladion::render::expr::detail {

enum class Ty : std::uint8_t { F, B, U };

/// A value in the target: id 0 is no value (a tangent that is structurally zero).
struct V {
  std::uint32_t id = 0;
  Ty ty = Ty::F;
  explicit operator bool() const { return id != 0; }
};

enum class Un : std::uint8_t { FNeg, Not, IsNan, IsInf, SignBit, FAbs, UToF, FToU, FloatBits, BitsFloat };
enum class Bin : std::uint8_t { FAdd, FSub, FMul, FDiv, FLt, FLe, FEq, FMax, And, Or, IAdd, IMul, UDiv, UMod, ULt, UEq, Xor, Shr };
enum class Buf : std::uint8_t { Job, Leaves, Aux, Uv, Out };

/// FToU: of a float that is a whole number from 0 to below 2^32.
class Target {
 public:
  virtual ~Target() = default;
  virtual V flit(float) = 0;
  virtual V ulit(std::uint32_t) = 0;
  virtual V blit(bool) = 0;
  virtual V un(Un, V) = 0;
  virtual V bin(Bin, V, V) = 0;
  /// The lowering table's instruction for `op` (an elementary function, Floor, Ceil, or
  /// the raw Pow and Atan2 the walker guards).
  virtual V call(ExprOp op, V a, V b = {}) = 0;
  virtual V sel(V cond, V a, V b) = 0;
  /// Job and Aux load uint, Leaves and Uv float.
  virtual V load(Buf, V index) = 0;
  /// Out: a uint.
  virtual void store(V index, V value) = 0;
  /// The global invocation id's component k (uint).
  virtual V gid(int k) = 0;
  virtual void return_if(V cond) = 0;
  /// The texel (x, y) of the texture at `texture` among the surface's own, over all its steps, and a component of it. Only the
  /// frame's graph has textures: whoever lowers for another target refuses a kernel that reads one (Lowered::textures).
  virtual std::uint32_t texel(V texture, V x, V y);
  virtual V component(std::uint32_t texel, std::uint32_t k);
  /// A counted loop: the states' values inside the body (`init` gives their types) and
  /// the iteration number as a float in `index`.
  virtual std::vector<V> loop_begin(std::uint32_t trips, std::span<const V> init, V& index) = 0;
  /// Stores the updates together and closes the loop: the states' values after it.
  virtual std::vector<V> loop_end(std::span<const V> updates) = 0;
};

/// Writes the whole kernel body through `t`.
void walk_kernel(const Lowered& lowered, const EmitOptions& options, Target& t);

/// And a formula of a place (lower_place) at `arguments`, one value for each of its Params: its outputs.
std::vector<V> walk_place(const Lowered& lowered, std::span<const V> arguments, Target& t);
/// Of a surface: its place at (u, v) and what that changes by with u and with v, 0 where it doesn't.
struct Answer {
  V at[3], slope[2][3];
};
/// Writes that and nothing else, for a kernel of another's (exprnodes/place.h). Leaf i is Buf::Leaves' word i.
Answer walk_place(const Lowered& lowered, const EmitOptions& options, Target& t, V u, V v);

}  // namespace palladion::render::expr::detail
