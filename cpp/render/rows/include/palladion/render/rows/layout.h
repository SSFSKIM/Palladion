// Where the result of engine.rows (rows.h) lies in its product: for who reads it, without who makes it. Header-only; its users link
// pld_eval.
#pragma once
#include <cstdint>
#include <vector>

#include "palladion/eval/tables.h"

namespace palladion::render::rows {

inline constexpr std::uint32_t kNoCopy = 0xFFFFFFFFu, kMatrixWords = 12;

/// In words.
struct Layout {
  std::uint32_t steps = 1, rows = 0;
  std::uint64_t matrices = 0, which = 0;  // of placed copies
  std::vector<std::uint64_t> kept;        // of each value that was asked for
  std::uint64_t words = 0;
  std::uint64_t matrices_of(std::uint32_t step) const { return matrices + std::uint64_t(step < steps ? step : steps - 1) * rows * kMatrixWords; }
  std::uint64_t which_of(std::uint32_t step) const { return which + std::uint64_t(step < steps ? step : steps - 1) * rows; }
};

inline Layout layout_of(const eval::RowWork& w) {
  Layout l;
  const eval::RowPlan& plan = w.ask->plan;
  l.steps = w.steps;
  l.rows = w.tables->table(w.ask->table)->rows();
  const std::uint64_t each = std::uint64_t(l.steps) * l.rows;
  if (w.ask->placing) {
    l.which = each * kMatrixWords;
    l.words = l.which + each;
    return l;
  }
  for (const std::uint32_t v : plan.wanted) {
    l.kept.push_back(l.words);
    l.words += each * plan.values[v].width;
  }
  return l;
}

}  // namespace palladion::render::rows
