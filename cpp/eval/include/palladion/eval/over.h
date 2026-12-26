// What a thing does over a span of time: rests, goes by at most so much, comes back, or it is not known. For whoever keeps a
// result over many instants and has to know that nothing happens between those it looked at: the shutter, the light at key
// instants (scene/light_keys.h), lint, kept pictures, simulation.
//
// An answer is a proof and never a sample: it holds at every instant of the span, those between frames too, and is made of
// the evaluator's own rules over intervals (range.h, which has the exact meaning of a span and of an enclosure). It may say
// more than what happens and never less. What the rules don't enclose is Unknown, with the reason; it is no error.
//
// Who asks cuts the span: a wheel over a second is anywhere on its circle, and over a tenth of it on an arc. `parts` cuts one
// call's span into so many equal pieces and holds each of them against both ends, which tells a thing that comes back from one that
// rests, whatever the two ends show. With fewer than 4 of them a thing that only goes is answered as one that returns.
//
//   const Over over(container);
//   const Goes g = over.goes({wheel}, box, t0, t1, 16);
//   if (g.does == Does::Rests) ...            // of all its points, nothing moves within the span
//   if (g.astray > reach) ...                 // somewhere between, it is further than that from where either end has it
//
// A thing is taken as a stiff one, by the box that holds it in its own space (or a point). Whether its shape changes too is not
// told here: the scene knows when it may (scene's Varies::changes_of).
#pragma once
#include <array>
#include <cstdint>
#include <limits>
#include <memory>
#include <optional>
#include <string>

#include "palladion/eval/expr_ops.h"
#include "palladion/eval/scene.h"
#include "palladion/ir/container.h"

namespace palladion::eval {

enum class Does : std::uint8_t {
  Rests,    // every point of it is where it was, all along, to rounding
  Goes,     // no point is ever further than `apart` from where it is at another instant of the span
  Returns,  // the same, and somewhere between it is further from both ends than the ends are from each other: what the two
            // ends show doesn't tell what lies between them. A wheel that turns by its pitch or by whole turns, a pendulum
  Unknown,  // `why`
};

struct Goes {
  Does does = Does::Unknown;
  /// In the lengths of what it is seen from. Not finite where nothing is known.
  double apart = std::numeric_limits<double>::infinity();   // the most between a point's places at any two instants
  double ends = std::numeric_limits<double>::infinity();    // between its places at the first and at the last
  double astray = std::numeric_limits<double>::infinity();  // at every instant, to the nearer of its places at the two ends
  bool jumps = false;    // it may go from one place to another at once
  bool present = true;   // false: it isn't shown at any instant of the span
  bool always = false;   // it is shown at each of them
  Bounds box;            // of all that it covers over the span, as it is seen from there; nothing where not known
  std::string why;       // Unknown: the node and what of it isn't enclosed
};

/// A thing, and from where it is seen: a node, and one that holds it, or the world. Seen from what carries both, two things that go
/// together rest.
struct Seen {
  std::uint32_t node = 0;
  std::uint32_t from = 0xFFFFFFFFu;  // the world
  /// How it is turned and scaled alone, as if its origin stayed: of a lamp whose light comes from far away.
  bool turned_alone = false;
};

/// Thread-safe, one answer at a time. It reads a built package with its bakes.
class Over {
 public:
  /// It holds the container, and prepares the package when it is first asked something.
  explicit Over(std::shared_ptr<const ir::Container> container);
  ~Over();

  /// `of`: what holds the thing in its own space, over the whole span. [t0, t1] in Flicks, both ends included.
  Goes goes(const Seen&, const Bounds& of, std::int64_t t0, std::int64_t t1, std::uint32_t parts = 1) const;

  /// Where the thing is over [t0, t1]: its matrix (scene.h), each number the interval of what it takes. None: not known.
  using Places = std::array<Interval, 16>;
  std::optional<Places> places(const Seen&, std::int64_t t0, std::int64_t t1, std::string* why = nullptr) const;

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

/// The most by which any one point of `of` may lie apart under a matrix of `a` and one of `b`; and what holds it under any of `a`.
double apart(const Over::Places& a, const Over::Places& b, const Bounds& of);
Bounds held(const Over::Places& a, const Bounds& of);

}  // namespace palladion::eval
