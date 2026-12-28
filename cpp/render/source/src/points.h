#pragma once
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

#include "palladion/render/expr/columns.h"
#include "palladion/render/expr/tape.h"
#include "palladion/render/exprnodes/package.h"
#include "palladion/scene/description.h"

namespace palladion::render::source {

// A formula's points at a step of its values, on the CPU as the device works them out; none of one that has no tape.
inline std::vector<float> points_of(const exprnodes::Package& formulas, const scene::Kernel& k, std::size_t step) {
  const exprnodes::Surface* s = formulas.find(k.kernel, k.outputs);
  if (!s || !s->error.empty() || !s->tape_error.empty() || !s->lowered) return {};
  std::vector<std::uint32_t> tape = s->tape;
  if (!s->columns.empty()) expr::put_samples(tape, s->tape_headers, *s->lowered);
  const std::span<const float> leaves = std::span(k.params).subspan(step * k.leaf_count, k.leaf_count);
  std::vector<float> out;
  out.reserve(std::size_t(k.u_samples) * k.v_samples * 3);
  // As the interpreter's grid has it: both ends of each range exactly.
  const auto at = [](float from, float to, std::uint32_t i, std::uint32_t n) { return i + 1 == n ? to : from + (to - from) * (float(i) / float(n - 1)); };
  for (std::uint32_t v = 0; v < k.v_samples; ++v)
    for (std::uint32_t u = 0; u < k.u_samples; ++u) {
      const auto p = expr::run_tape(tape, at(k.domain[0], k.domain[1], u, k.u_samples), at(k.domain[2], k.domain[3], v, k.v_samples), leaves).p;
      out.insert(out.end(), p.begin(), p.end());
    }
  return out;
}

}  // namespace palladion::render::source
