// Emitters from ExprIR to shader source (Slang, MSL, WGSL) and to an interpreter tape.
//
// Kernel ABI shared by every path (one bind group / descriptor set, all storage buffers):
//   binding 0  Params  {u32 count, mode, gridW, gridH; f32 u0, u1, v0, v1, t, surface, pad, pad}  (48 B)
//   binding 1  float2 UV[]   per-sample parameters (mode 0)
//   binding 2  float  Out[]  Out[0..3] header (Out[0] = the shader's NONCE literal);
//              mode 0: sample i at 4 + 12 i = P.xyz, dP/du.xyz, dP/dv.xyz, n.xyz
//              mode 1 (grid): sample i at 4 + 8 i = P.xyz, 1, n.xyz, 0; u,v from the grid
//   binding 3  aux: float C[] (hoisted constants) or uint4 Tape[] (interpreter)
//   n = normalize(cross(dP/du, dP/dv)) when surface != 0, else normalize(dP/du).
//   Workgroup size 64, 1-D dispatch of ceil(count / 64).
#pragma once
#include "exprir.hpp"
#include <cstdint>
#include <string>
#include <vector>

namespace s5 {

enum class Dialect { Slang, MSL, WGSL };

struct EmitOptions {
  bool hoist_constants = false;   // constants read from aux buffer: structure-keyed pipelines
  double nonce = 0;               // written by thread 0 to Out[0]; defeats source/binary caches
};

// Full compute kernel source for one expression. Entry point: "s5_main".
std::string emit_kernel(const Graph& g, Dialect d, const EmitOptions& o, std::vector<float>* consts = nullptr);
// The same kernel emitted directly as SPIR-V words (Vulkan's target language), no front end involved.
std::vector<uint32_t> emit_spirv(const Graph& g, const EmitOptions& o, std::vector<float>* consts = nullptr);
// The fixed interpreter kernel (Slang source; compiled once per target, ahead of time).
std::string interpreter_slang(int max_regs);

// Tape: uint4 per instruction; [0] = {n_instr, n_regs, 0, 0}; then {op | dst << 8, a, b, c}.
// CONST carries its f32 bits in `a`. OUT (op 64) writes register `a` to output slot `dst`.
constexpr uint32_t TAPE_OUT = 64;
struct Tape { std::vector<uint32_t> words; int n_instr = 0, n_regs = 0; };
Tape compile_tape(const Graph& g);

} // namespace s5
