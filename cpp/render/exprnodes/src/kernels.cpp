#include "palladion/render/exprnodes/kernels.h"

#include <cstring>
#include <stdexcept>

#include "palladion/render/expr/abi.h"

namespace palladion::render::exprnodes {

namespace {
// ExprPush's four words after the five pointers, and the entry deriving its unit (bind.py's wrapper, for one pass).
constexpr char kMslChunkWords[] = "    uint unit_base;\n    uint unit_end;\n    uint units_a_step;\n    uint main_units;\n";
constexpr char kMslChunkEntry[] =
    "(uint3 pld_grp [[threadgroup_position_in_grid]], uint3 pld_lt [[thread_position_in_threadgroup]], "
    "PldExprGroup constant* g [[buffer(0)]]) {\n"
    "    uint pld_unit = g->unit_base + pld_grp.y * 32768u + pld_grp.x;\n"
    "    if (pld_unit >= g->unit_end) return;\n"
    "    uint3 gid = uint3((pld_unit % g->units_a_step) * 64u + pld_lt.x, pld_unit / g->units_a_step, 0u);\n";
static_assert(kFold == 32768 && expr::abi::kGroupSize == 64, "kMslChunkEntry's literals");

std::string replace_once(std::string text, const std::string& old, const std::string& with) {
  const std::size_t at = text.find(old);
  if (at == std::string::npos || text.find(old, at + 1) != std::string::npos)
    throw std::logic_error("exprnodes: the emitted MSL kernel's prologue does not hold exactly one '" + old + "'");
  return text.replace(at, old.size(), with);
}
}  // namespace

expr::EmitOptions production_emit_options() {
  expr::EmitOptions o;
  o.metal_fast_math = true;
  o.derivative_stream = false;
  return o;
}

std::string kernel_module_id(const ir::Hash& structure, const expr::EmitOptions& o) {
  std::string id = "exprnodes.kernel." + structure.hex() + ".fast" + (o.metal_fast_math ? "1" : "0") + ".deriv" +
                   (o.derivative_stream ? "1" : "0");
  if (o.nonce) id += ".nonce" + std::to_string(*o.nonce);
  return id;
}

std::string kernel_msl(const expr::Lowered& lowered, const expr::EmitOptions& options) {
  std::string s = expr::emit_msl(lowered, options);
  s = replace_once(std::move(s), "    device uint* out;\n};\n", "    device uint* out;\n" + std::string(kMslChunkWords) + "};\n");
  s = replace_once(std::move(s), "(uint3 gid [[thread_position_in_grid]], PldExprGroup constant* g [[buffer(0)]]) {\n",
                   std::string(kMslChunkEntry));
  return s;
}

std::shared_ptr<const gpu::ShaderModule> kernel_module(const expr::Lowered& lowered, const expr::EmitOptions& options) {
  auto m = std::make_shared<gpu::ShaderModule>();
  m->id = kernel_module_id(lowered.structure, options);
  const std::vector<std::uint32_t> spv = kernel_spirv(lowered, options);
  m->spirv.resize(spv.size() * 4);
  std::memcpy(m->spirv.data(), spv.data(), m->spirv.size());
  m->msl = kernel_msl(lowered, options);
  gpu::ShaderEntry e;
  e.name = expr::kKernelEntry;
  e.stage = gpu::EntryStage::Compute;
  e.threads[0] = expr::abi::kGroupSize;
  e.pushIndex = 0;
  e.pushMask = 0;
  e.pushBytes = sizeof(ExprPush);
  m->entries = {e};
  m->noContract = false;  // compiled as today's kernels are: identity with today's needs today's contraction
  return m;
}

}  // namespace palladion::render::exprnodes
