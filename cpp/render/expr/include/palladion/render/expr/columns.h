// The tables that an expression reads along a surface (ExprOp::Sampled), as the evaluators hold them: words of the
// auxiliary data (abi.h's `aux`), beside the constants or the tape.
//
// A column is one component of a table, its samples one after another in f32. Its header is four words of the surface's
// own, {at, count, min, scale}: where its samples start, in words from the header's own buffer start; how many there are,
// with the reading in its high bits; and the table's domain, as its minimum and (count - 1) / (max - min), f32 bits. One header per Sampled node, in the order
// of Lowered::columns, behind the constants (a kernel) or the instructions (a tape); a kernel takes count, min and scale
// from the first header of the same table (Column::domain). Surfaces that read one column point at the same samples.
#pragma once
#include <cstdint>
#include <vector>

#include "palladion/render/expr/lowering.h"

namespace palladion::render::expr {

inline constexpr std::uint32_t kColumnHeader = 4;  // words
inline constexpr std::uint32_t kCorners = 0x80000000u;
inline constexpr std::uint32_t kCurve = 0x20000000u, kNearest = 0x40000000u;  // SamplesBetween << 29; count <= 2^24

/// The samples of a column, f32 bits.
std::vector<std::uint32_t> samples_of(const Column& column);
/// Appends the headers of `lowered`'s columns, each with its samples placed nowhere yet (`at` 0).
void put_headers(std::vector<std::uint32_t>& aux, const Lowered& lowered);
/// A kernel's auxiliary data without samples: its constants, then its headers (from word constants.size() on).
std::vector<std::uint32_t> constant_words(const Lowered& lowered);
/// Appends the samples of `lowered`'s columns to `aux`, whose headers are from word `headers` on, and says there where
/// they are: auxiliary data that needs no other.
void put_samples(std::vector<std::uint32_t>& aux, std::uint32_t headers, const Lowered& lowered);

}  // namespace palladion::render::expr
