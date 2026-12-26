// An expression graph as `_palladion_expr` hands it to `_palladion_wire` (`Builder.ExprGraph`): a record per node, a
// node's operands before it, and beside them the operands of the loops and fields, uint32 one after another. The two extensions
// share nothing else, and a tree may hold them from two builds: each says which layout it has (`expr_records`), and
// `palladion.expr.Graph.write` puts them together only where the two agree. A change here is a new number.
#pragma once
#include <cstdint>

namespace palladion::pywire {

constexpr int kExprRecords = 1;
constexpr std::uint32_t kNoOperand = 0xFFFFFFFF;

struct ExprRecord {
  enum Extra : std::uint8_t { None, Operands, Resource };
  std::uint8_t op, type, extra, unused;
  std::uint32_t operands[3];  // node numbers, kNoOperand where there is none
  double value;
  std::uint32_t index;
  std::uint32_t resource;  // Operands: how many there are, following the last loop's; Resource: the resource's number
};
static_assert(sizeof(ExprRecord) == 32);

}  // namespace palladion::pywire
