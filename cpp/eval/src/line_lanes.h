// The lane kernels of a LineProgram (expr_line.h), internal to cpp/eval: one operation of a line over the
// boxes, or the points, of a batch.
//
// A register is kRows rows of kLanes doubles. Of boxes they are the enclosures of the value's Taylor
// coefficients of order 0 to 4 over each box, a lower and an upper end by turns, and which lanes have none
// beyond the first two (kRough: a mask a lane). Of points they are the value and the slope.
//
// Every number is made of IEEE's + - * / and comparisons alone, one rounding each, so it is the same in every
// build of the kernels, on every machine: sine and cosine too, which are within an ulp of the C library's.
// `n` lanes are asked, rounded up to a multiple of kWide: the lanes past the batch hold what a caller put there.
#pragma once
#include <cstddef>
#include <cstdint>

#include "line_table.h"

namespace palladion::eval::line {

inline constexpr std::size_t kLanes = 64, kWide = 8;
inline constexpr std::size_t kRough = 10, kRows = 11;

/// Where the places of a batch of points lie among a grid's samples.
struct Places {
  alignas(64) std::int64_t segment[kLanes];
  double share[kLanes];                      // of the segment: -1 before the first sample, 2 from the last on
};
/// Where the ends of a batch of boxes do. A lane is `plain` (all ones) where its box lies inside one segment, clear of
/// both samples, and unmarked: what is read there is a line.
struct BoxPlaces {
  alignas(64) std::int64_t segment[kLanes];
  double from[kLanes], to[kLanes];
  std::int64_t plain[kLanes];
};

/// How far an operand's coefficients go: 1, a line of the parameter, or 4. `top` of a result is how far they are
/// asked, 1 or 4; the rows above an operand's own are 0 and not read.
struct Operand {
  const double* rows;
  int top;
};

struct Kernels {
  // ---- boxes, whose operands are finite and unmarked
  void (*add)(double* out, Operand a, Operand b, int top, std::size_t n);
  void (*subtract)(double* out, Operand a, Operand b, int top, std::size_t n);
  /// a + [lo, hi], and [lo, hi] - a.
  void (*offset)(double* out, Operand a, double lo, double hi, bool less, int top, std::size_t n);
  void (*scale)(double* out, Operand a, double by, int top, std::size_t n);
  void (*scale_between)(double* out, Operand a, double lo, double hi, int top, std::size_t n);
  void (*divide)(double* out, Operand a, double by, int top, std::size_t n);
  void (*multiply)(double* out, Operand a, Operand b, int top, std::size_t n);
  /// sin or cos.
  void (*sine)(double* out, Operand a, bool is_sin, int top, std::size_t n);
  /// The third to fifth coefficients of g(a), by g's own first to fourth over a: 8 rows from `g` on, ends by turns.
  void (*compose)(double* out, Operand a, const double* g, std::size_t n);
  /// Whether the first `rows` rows are finite.
  bool (*finite)(const double* rows, std::size_t count, std::size_t n);
  /// Adds the lanes whose third to fifth coefficients are not finite to the rough ones.
  void (*settle)(double* rows, std::size_t n);

  /// `marks` as LineProgram's, or none.
  void (*place_boxes)(const TableGrid& grid, const double* rows, const std::uint8_t* marks, BoxPlaces& out, std::size_t n);
  /// The table's enclosures at the plain lanes, and all its coefficients.
  void (*read_boxes)(double* out, const LineTable& table, const BoxPlaces& at, Operand a, int top, std::size_t n);

  // ---- points: a value and, with `slopes`, a slope a lane
  void (*add_points)(double* out, const double* a, const double* b, bool slopes, std::size_t n);
  void (*subtract_points)(double* out, const double* a, const double* b, bool slopes, std::size_t n);
  void (*multiply_points)(double* out, const double* a, const double* b, bool slopes, std::size_t n);
  void (*divide_points)(double* out, const double* a, const double* b, bool slopes, std::size_t n);
  void (*scale_points)(double* out, const double* a, double by, bool slopes, std::size_t n);
  /// a + by, or with `less` by - a.
  void (*offset_points)(double* out, const double* a, double by, bool less, bool slopes, std::size_t n);
  void (*sine_points)(double* out, const double* a, bool is_sin, bool slopes, std::size_t n);
  void (*place_points)(const TableGrid& grid, const double* x, Places& out, std::size_t n);
  void (*read_points)(double* out, const LineTable& table, const Places& at, const double* a, bool slopes, std::size_t n);

  // ---- tables
  /// out[r] = the sum over c < `width` of rows[r * width + c] * by[c], for `count` rows.
  void (*weigh)(double* out, const double* rows, std::size_t count, std::size_t width, const double* by);
  /// The least of `lo` and the greatest of `hi` over `count` samples, which are finite and one at least.
  void (*extent)(const double* lo, const double* hi, std::size_t count, double& least, double& greatest);
};

/// The kernels in use: those of the widest build that this CPU runs.
const Kernels& kernels();
/// A build by its name, "base", "avx2" or "avx512"; null where the CPU or the platform has it not.
const Kernels* kernels_named(const char* name);
/// For tests, while it lives and on one thread: `with` in place of the kernels in use. Without a `sine` and a `sine_points`
/// the table's rules give them; and unless `short_cuts`, a line does nothing that costs or saves a bit against its Program.
class Instead {
 public:
  explicit Instead(const Kernels& with, bool short_cuts = false);
  ~Instead();
  Instead(const Instead&) = delete;
  Instead& operator=(const Instead&) = delete;

 private:
  const Kernels* before_;
  bool short_cuts_;
};
/// Whether a sum of tables read at one place becomes one table, and the enclosure of what the instant alone decides the
/// number itself: always, but under an Instead that says no.
bool short_cuts();

/// The library's sine or cosine: of a number too large for the kernels' reduction, and of one that is none.
double library_sine(bool is_sin, double x);

}  // namespace palladion::eval::line
