// What a surface's kernel does where its formula reads a field (package.fbs ExprOp.Field) at a place that differs from point to
// point: the reading's rule (field_rule.h) as ordinary operations over the texels of the frame's textures, so that every
// evaluator of a kernel has it once it has two small ones (expr_ops.h Fetch and Held). internal to cpp/eval.
#pragma once
#include <functional>
#include <span>
#include <string>
#include <vector>

#include "palladion/eval/expr_graph.h"
#include "palladion/eval/fields.h"

namespace palladion::eval {

/// `kernel` with every Field node that `outputs` need worked out in place, `outputs` renumbered with it. `read` tells what a
/// Field node of it reads, and `moment` which of the kernel's values has the moment it reads that at. `leaves` is the kernel's
/// list, before which the share of each moment is put, and `fields` gets what each group of textures is of. An error by name
/// where a field can't be read so.
struct KernelReading {
  std::uint32_t node = kNone, column = kNone, component = 0;  // the SampledField, a column of it
  std::shared_ptr<const GridField> field;
};
Graph with_fields(const Graph& kernel, std::span<std::uint32_t> outputs, const std::function<KernelReading(std::uint32_t)>& read,
                  const std::function<std::uint32_t(std::uint32_t)>& moment, std::vector<std::uint32_t>& leaves, std::vector<KernelField>& fields, std::string& error,
                  bool slopes = true);

}  // namespace palladion::eval
