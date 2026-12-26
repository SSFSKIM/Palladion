// A line's points and slopes in binary32, by the text that a kernel shares (shaders/formula/palladion/formula/steps.h).
#include "expr_line.h"
#include "palladion/formula/steps.h"

namespace palladion::eval {
namespace f = formula;

#define PLD_SAME(op) static_assert(f::kStep##op == std::uint32_t(ExprOp::op))
PLD_SAME(Add);
PLD_SAME(Sub);
PLD_SAME(Mul);
PLD_SAME(Div);
PLD_SAME(Neg);
PLD_SAME(Pow);
PLD_SAME(Sin);
PLD_SAME(Cos);
PLD_SAME(Tan);
PLD_SAME(Asin);
PLD_SAME(Acos);
PLD_SAME(Atan);
PLD_SAME(Atan2);
PLD_SAME(Sinh);
PLD_SAME(Cosh);
PLD_SAME(Tanh);
PLD_SAME(Exp);
PLD_SAME(Log);
PLD_SAME(Sqrt);
PLD_SAME(Abs);
PLD_SAME(Floor);
PLD_SAME(Ceil);
PLD_SAME(Min);
PLD_SAME(Max);
PLD_SAME(Lt);
PLD_SAME(Le);
PLD_SAME(Eq);
PLD_SAME(Not);
PLD_SAME(And);
PLD_SAME(Or);
PLD_SAME(Select);
PLD_SAME(Mod);
#undef PLD_SAME

namespace {
/// The samples of a line's table that its reads take, each rounded once, and the places of the first and the last. The
/// segment before the first that a read takes is there too, and the one after the last (LineProgram::make): a place that
/// rounds past a sample finds its neighbour's slope, and only one past the grid's own end is held.
struct TableF32 {
  explicit TableF32(const LineTable& t) : samples(t.size), each(float(double(t.grid.count - 1) / (t.grid.max - t.grid.min))) {
    for (std::uint32_t k = 0; k < t.size; ++k) samples[k] = f::f32_tidy(float(t.at()[k]));
    const std::uint32_t last = t.grid.count - 1;
    const auto place = [&](std::uint32_t k) { return k == last ? t.grid.max : t.grid.min + (t.grid.max - t.grid.min) * (double(k) / last); };
    lo = float(place(t.first)), hi = float(place(t.first + t.size - 1));
  }
  f::F32Knot read(f::F32Knot x) const { return f::f32_table(samples.data(), std::uint32_t(samples.size()), 1, lo, hi, each, x); }
  std::vector<float> samples;
  float lo, hi, each;
};
}  // namespace

bool LineProgram::knots_f32(std::span<const float> t, float* out) const {
  for (const Op& op : ops_)
    if (op.op != ExprOp::Sampled && !f::f32_has_step(std::uint32_t(op.op))) return false;
  const std::vector<TableF32> tables(tables_.begin(), tables_.end());
  std::vector<f::F32Knot> registers(registers_), constants;
  for (const Constant& c : constants_) constants.push_back({f::f32_tidy(float(c.value)), 0});
  const auto at = [&](Ref r) { return r >= 0 ? registers[std::size_t(r)] : constants[std::size_t(~r)]; };
  for (std::size_t i = 0; i < t.size(); ++i) {
    registers[0] = {f::f32_tidy(t[i]), 1};
    for (const Op& op : ops_) {
      f::F32Knot x[kMostOperands] = {};
      for (int k = 0; k < op.count; ++k) x[k] = at(op.in[k]);
      registers[std::size_t(op.out)] = op.op == ExprOp::Sampled ? tables[std::size_t(op.table)].read(x[0]) : f::f32_step(std::uint32_t(op.op), x[0], x[1], x[2]);
    }
    for (std::size_t k = 0; k < outputs_.size(); ++k) {
      const f::F32Knot v = at(outputs_[k]);
      out[k * t.size() + i] = f::f32_tidy(v.v), out[(outputs_.size() + k) * t.size() + i] = f::f32_tidy(v.d);
    }
  }
  return true;
}

}  // namespace palladion::eval
