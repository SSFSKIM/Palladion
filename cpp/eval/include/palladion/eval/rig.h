// A figure's rig at an instant: steps over one row of doubles (resources.fbs RigProgram). The first numbers of the row are known, then come
// the inputs, which a scene tells or which are at rest, then what each step gives, one after another.
//
// The steps are recorded from the plain form, python/palladion/figures (tape.py), and mean what turns.py says of them, in binary64. Below
// kBlocks a step is ExprOp's, over `count` numbers at once; from there on it is one of RigOp's, over blocks: a turn is nine numbers, column
// after column, a matrix twelve, its place last. An operand is where its block begins; with kOne in it, one number for all of the step's.
#pragma once
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace palladion::eval {

enum class RigOp : std::uint16_t {
  Pack = 256,    // `count` numbers from as many places
  Mul12,         // a matrix after another
  Mul9,          // a turn after another
  Turn,          // a place turned
  Back12,        // a matrix undone
  Cross,
  Length,        // of three numbers
  Unit,          // the same three at length 1; what has no length stays none
  About,         // an angle about axis `how`
  FromEuler,     // three angles, their order `how`: xyz, xzy, yxz, yzx, zxy, zyx, the first letter's turn done first
  ToEuler,
  ToNearEuler,   // the angles of a turn that lie nearest three others
  Near,          // three angles by whole turns to near three others
  FromQuat,      // w, x, y, z
  ToQuat,        // w not below 0
  FromAxis,      // about an axis, by an angle
  Straight,      // each axis at length 1
  Size,          // how long each axis is
  Volume,
  Split,         // a turn that is one, and sizes, all three below 0 for a mirrored one
  Columns,       // each axis times a number of its own
  RightAngles,   // `how`: the axis that stays, + 4: all at length 1
  Between,       // two matrices and a share of the way
  AlongY,        // the turn whose y is three numbers of length 1, with the least twist, then rolled by an angle
  Curve,         // curve `how` at a number
  Pieces,        // the how + 1 ends of a bent bone's pieces: its cubic (12), stretch at both ends (3, 3), roll at both, its own stretch (3)
};
inline constexpr std::uint16_t kBlocks = 256;
inline constexpr std::uint32_t kOne = 1u << 31;

struct RigStep {
  std::uint16_t op = 0, how = 0;
  std::uint32_t count = 0;  // of the numbers that it gives
};

/// A curve through keys (RigOp::Curve): from key i to the next it is held, straight, or the cubic of four points.
struct RigCurve {
  enum class Way : std::uint8_t { Held = 0, Straight = 1, Cubic = 2 };
  std::vector<double> x, y;
  std::vector<Way> ways;        // one less than there are keys
  std::vector<double> cubics;   // eight numbers for each: x and y of its four points
  double before = 0, after = 0; // its slope outside
  double at(double x) const;
};

struct RigProgram {
  std::vector<double> numbers;       // known ones, then the inputs at rest
  std::uint32_t inputs = 0;
  std::vector<RigStep> steps;
  std::vector<std::uint32_t> args;
  std::vector<RigCurve> curves;

  /// Made by lay_out: where each step's operands begin, where what it gives lies, and how long the row is.
  std::vector<std::uint32_t> args_of, gives_at;
  std::uint32_t size = 0;

  std::uint32_t known() const { return std::uint32_t(numbers.size()) - inputs; }
};

/// How many operands a step has, and how many numbers the i-th of them; 0 for a step there is none of.
std::uint32_t rig_operands(const RigStep&);
std::uint32_t rig_width(const RigStep&, std::uint32_t operand);

/// Finds where everything lies, and what is wrong with the steps: an operand that lies behind its step, a step or a curve there is none of, one that gives
/// another count than it does. Empty where nothing is.
std::string lay_out(RigProgram&);

/// The steps, ascending, that the numbers at `places` come from; and the inputs (from 0) that reach them.
struct RigPartOf {
  std::vector<std::uint32_t> steps, inputs;
  std::uint64_t id = 0;  // of rig_part's answer and its copies, while the program runs
};
RigPartOf rig_part(const RigProgram&, std::span<const std::uint32_t> places);

/// Works out steps `which` (all of them where that is empty), in order, on a row that has the numbers before them.
void run_rig(const RigProgram&, std::span<double> row, std::span<const std::uint32_t> which = {});

/// A joint's nine numbers as a turn (w, x, y, z), its second axis kept, after what it stretches: for blending turns as turns.
void turn_and_stretch(const double* joint, double* quat, double* stretch);

}  // namespace palladion::eval
