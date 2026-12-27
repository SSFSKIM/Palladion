#include "palladion/render/exprnodes/kernels.h"

#include <cstddef>
#include <cstring>
#include <stdexcept>

#include "palladion/render/expr/abi.h"
#include "palladion/render/exprnodes/frame_data.h"

namespace palladion::render::exprnodes {

namespace {
// ExprPush's address and four words after the five pointers, and the entry finding its surface (bind.py's chunkUnit, for one pass).
constexpr char kMslChunkWords[] = "    ulong textures;\n    uint unit_base;\n    uint unit_end;\n    uint first;\n    uint count;\n";
constexpr char kMslChunkEntry[] =
    "(uint3 pld_grp [[threadgroup_position_in_grid]], uint3 pld_lt [[thread_position_in_threadgroup]], "
    "PldExprGroup constant* pld_push [[buffer(0)]]) {\n"
    "    uint pld_unit = pld_push->unit_base + pld_grp.y * 32768u + pld_grp.x;\n"
    "    if (pld_unit >= pld_push->unit_end) return;\n"
    "    uint pld_at = pld_push->first;\n"
    "    for (uint pld_n = pld_push->count; pld_n > 1u;) {\n"
    "        uint pld_half = pld_n / 2u;\n"
    "        if (pld_push->job[(pld_at + pld_half) * 26u + 19u] <= pld_unit) { pld_at += pld_half; pld_n -= pld_half; }\n"
    "        else pld_n = pld_half;\n"
    "    }\n"
    "    PldExprGroup pld_own = *pld_push;\n"
    "    pld_own.job += pld_at * 26u;\n"
    "    pld_own.leaves += pld_own.job[16];\n"
    "    pld_own.aux += pld_own.job[17];\n"
    "    pld_own.uv += pld_own.job[18];\n"
    "    thread const PldExprGroup* g = &pld_own;\n"
    "    pld_unit -= g->job[19];\n"
    "    uint3 gid = uint3((pld_unit % g->job[21]) * 64u + pld_lt.x, pld_unit / g->job[21], 0u);\n";
// Where the kernel reads textures: those of its own surface (Record::textures).
constexpr char kMslTextures[] =
    "    texture2d<float, access::sample> device* g_textures = (texture2d<float, access::sample> device*)(pld_push->textures) + g->job[23];\n";
static_assert(kFold == 32768 && expr::abi::kGroupSize == 64 && sizeof(Record) == 26 * 4 && offsetof(Record, leaves) == 16 * 4 &&
                  offsetof(Record, aux) == 17 * 4 && offsetof(Record, uv) == 18 * 4 && offsetof(Record, first) == 19 * 4 &&
                  offsetof(Record, main) == 21 * 4 && offsetof(Record, seam) == 22 * 4 && offsetof(Record, textures) == 23 * 4 &&
                  offsetof(Record, first_folds) == 24 * 4 && offsetof(Record, folds) == 25 * 4,
              "kMslChunkEntry's literals, and bind.py's");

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
                   (o.derivative_stream ? "1" : "0") + ".nocontract";
  if (o.nonce) id += ".nonce" + std::to_string(*o.nonce);
  return id;
}

std::string kernel_msl(const expr::Lowered& lowered, const expr::EmitOptions& options) {
  std::string s = expr::emit_msl(lowered, options);
  s = replace_once(std::move(s), "    device uint* out;\n};\n", "    device uint* out;\n" + std::string(kMslChunkWords) + "};\n");
  s = replace_once(std::move(s), "(uint3 gid [[thread_position_in_grid]], PldExprGroup constant* g [[buffer(0)]]) {\n",
                   std::string(kMslChunkEntry) + (lowered.textures ? kMslTextures : ""));
  return "#pragma METAL fp contract(off)\n" + s;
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
  m->noContract = true;
  return m;
}

}  // namespace palladion::render::exprnodes
