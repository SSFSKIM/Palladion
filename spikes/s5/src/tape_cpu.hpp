// f32 CPU execution of an interpreter tape (validates tape compilation and f32 behaviour).
#pragma once
#include "emit.hpp"
#include "exprs.hpp"
namespace s5 {
// Writes mode-0 output (header + 12 floats per sample), like the GPU kernels.
void run_tape_f32(const Tape& tp, bool surface, float t, const std::vector<Sample>& s, std::vector<float>& out);
}
