// The expression tape (C1 FD11, contract Y7): what the fixed interpreter kernel
// (shaders/expr/expr_interp.slang) runs under `tape` presets. An edit to an expression
// uploads a new tape and compiles nothing.
//
// Format: 32-bit words in groups of four. Group 0 is the header {instruction count,
// register count, kTapeMagic, 0}; group k (1-based) is instruction k:
//   {op | dst << 8, a, b, c}
// op is a TapeOp (lowering.h); computational ops are their ExprOp id with operand
// registers a, b, c (Random's fields a and b have the low and the high half of its seed above their registers, and all
// three are there). Every register holds a value and its two tangents (d/du, d/dv); a
// Bool is 0 or 1. An instruction reads all its operands before it writes dst. Loops are
// instructions, not unrolled: LoopBegin {trip count, counter slot, the instruction after
// the loop's LoopEnd}, then the body, then LoopEnd {counter slot, the body's first
// instruction, trip count}; LoopIndex {counter slot} reads the counter. A loop's states
// live in registers that its body reads as LoopState and that hold its LoopResults after
// it; updates are moved in at the iteration's end. Behind the instructions are the headers of the columns that Sampled
// instructions read (columns.h), whose samples whoever holds the tape places.
#pragma once
#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "palladion/render/expr/lowering.h"

namespace palladion::render::expr {

inline constexpr std::uint32_t kTapeMagic = 0x31455450u;  // "PTE1"
/// Registers and loop counters of the interpreter kernel.
inline constexpr std::uint32_t kTapeRegisters = 64;
inline constexpr std::uint32_t kTapeCounters = 8;

struct Tape {
  std::vector<std::uint32_t> words;
  std::uint32_t instructions = 0;
  std::uint32_t registers = 0;
  std::uint32_t headers() const { return 4 * (instructions + 1); }  // the first column's header, a word of the tape
};

/// Compiles a lowered expression. Fails when it needs more registers or nested loops
/// than the interpreter has.
std::optional<Tape> compile_tape(const Lowered& lowered, std::string& error);
/// How many registers a surface's or a curve's tape needs, be it more than the interpreter has.
std::uint32_t tape_registers(const Lowered& lowered);

/// Empty when every register the tape reads was written before on every path (the
/// interpreter does not zero its registers); otherwise the first undefined read. A loop's
/// body may run no times, so what it writes is not defined after it. compile_tape checks
/// its every tape with this.
std::string tape_undefined_read(std::span<const std::uint32_t> tape);

/// The interpreter's semantics on the CPU in f32 (C's float functions): a model of an
/// exact f32 GPU interpreter, for testing the tape compiler without a GPU. Writes the
/// position and its two tangents, as the GPU writes them before the normal. A tape with columns has their samples in it
/// (put_samples).
struct TapeResult {
  std::array<float, 3> p{}, du{}, dv{};
};
TapeResult run_tape(std::span<const std::uint32_t> tape, float u, float v, std::span<const float> leaves);
/// The positions alone, to the bit those of run_tape, at many places at once: what is the same everywhere is worked out once,
/// and the rest an instruction at a time over all of them.
inline constexpr std::size_t kTapePlaces = 64;
using TapePlaces = std::array<float, kTapePlaces>;
std::array<TapePlaces, 3> run_tape_over(std::span<const std::uint32_t> tape, const TapePlaces& u, const TapePlaces& v, std::span<const float> leaves);

}  // namespace palladion::render::expr
