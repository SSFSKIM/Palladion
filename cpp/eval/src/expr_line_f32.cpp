// A line's points and slopes in binary32, by the text that a kernel shares (shaders/formula/palladion/formula/steps.h).
#include <map>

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

bool LineProgram::knots_f32(std::span<const float> t, float* out) const {
  std::map<const SampledTable*, std::vector<float>> tables;
  for (const Op& op : ops_) {
    if (op.op == ExprOp::Field) return false;
    if (op.op == ExprOp::Sampled && op.context.table)
      if (std::vector<float>& to = tables[op.context.table]; to.empty())
        for (const double v : op.context.table->values) to.push_back(f::f32_tidy(float(v)));
  }
  std::vector<f::F32Knot> registers(registers_), constants;
  for (const Constant& c : constants_) constants.push_back({f::f32_tidy(float(c.value)), 0});
  const auto at = [&](Ref r) { return r >= 0 ? registers[std::size_t(r)] : constants[std::size_t(~r)]; };
  for (std::size_t i = 0; i < t.size(); ++i) {
    registers[0] = {f::f32_tidy(t[i]), 1};
    for (const Op& op : ops_) {
      f::F32Knot x[3] = {};
      for (int k = 0; k < std::min<int>(op.count, 3); ++k) x[k] = at(op.in[k]);
      f::F32Knot& to = registers[std::size_t(op.out)];
      if (op.op == ExprOp::Sampled) {
        const SampledTable* table = op.context.table;
        if (!table || op.context.index >= table->dims || table->count() < 2) {
          to = {f::f32_nan(), f::f32_nan()};
          continue;
        }
        to = f::f32_table(tables[table].data() + op.context.index, table->count(), table->dims, float(table->domain_min), float(table->domain_max),
                          float((table->count() - 1) / (table->domain_max - table->domain_min)), x[0]);
      } else {
        to = f::f32_step(std::uint32_t(op.op), x[0], x[1], x[2]);
      }
    }
    for (std::size_t k = 0; k < outputs_.size(); ++k) {
      const f::F32Knot v = at(outputs_[k]);
      out[k * t.size() + i] = f::f32_tidy(v.v), out[(outputs_.size() + k) * t.size() + i] = f::f32_tidy(v.d);
    }
  }
  return true;
}

}  // namespace palladion::eval
