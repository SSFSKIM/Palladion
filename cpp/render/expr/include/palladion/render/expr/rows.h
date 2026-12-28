// What a kernel of a column of a table of rows reads and writes (lowering.h lower_rows): the five bindings of abi.h with
// other words in them. Thread (i, s) works out row i of step s.
//   job     kRows* below
//   leaves  the values of Time and Read leaves, step after step
//   aux     the hoisted constants, the headers of the sampled functions it reads (columns.h), then a Use for each value of a
//           table; the functions' samples lie anywhere after those
//   uv      the values of all rows, 32-bit floats, in the words the fields below say
//   out     the same words, to write
// A value that is not there is not a number, and what is read of such a one is not either.
#pragma once
#include <cstdint>

namespace palladion::render::expr {

enum : std::uint32_t {
  kRowsCount = 0,       // the rows
  kRowsLeafStride = 1,  // leaves from one step to the next, 0 where one set serves all
  kRowsOut = 2,         // the words of row 0 at step 0, a row's values one after another
  kRowsOutStride = 3,   // words from one step to the next
  kRowsTurn = 4,        // 1: the four values are made of length 1
  kRowsHere = 5,        // 1: the words at kRowsItself say which rows are there, by what is a number
  kRowsItself = 6,
  kRowsItselfStride = 7,
};

/// A value of a table that a formula reads.
struct Use {
  std::uint32_t at = 0;      // the words of row 0 at step 0, of the component that is read
  std::uint32_t stride = 0;  // from one step to the next
  std::uint32_t width = 1;   // from one row to the next
  std::uint32_t rows = 0;
};
inline constexpr std::uint32_t kUseWords = sizeof(Use) / 4;

}  // namespace palladion::render::expr
