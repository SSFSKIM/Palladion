// One timed sample, taken whole (C12 N3): every timed figure graph-check, graph-cost and calibrate-filter keep comes
// through take(), which is the one place a sample is accepted, voided or failed.
//
// A take's function runs the sample and answers a Measured: the measurement, or a named error, every check of the
// measurement's validity made inside it (timestamps answered and increasing, a positive interval, the bytes it wrote,
// the hand-over its brackets gave), so nothing that is no measurement leaves it. It also says how many rounds its
// frames waited for room (frame_admit.h): a measurement that spans a wait is no measurement of the work.
//  - an error is returned at once, whether or not the sample waited: a retake would hide it behind a later success;
//  - a measurement that waited is void and the sample is re-taken, at most kRetakes times;
//  - past the bound, the take fails by name.
// No sentinel (a -1, a 0) stands for a failure: a Taken holds a value exactly when it holds no error, and a caller
// appends to a vector, commits a hand-over or prints a figure only from an accepted value.
#pragma once
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <utility>

namespace palladion::graph::check {

inline constexpr std::uint32_t kRetakes = 3;

// A take's answer: a measurement, or why there is none.
template <class M>
struct Measured {
  std::optional<M> value;  // set exactly when `error` is empty
  std::string error;
  static Measured ok(M m) { return {std::optional<M>(std::move(m)), {}}; }
  static Measured failed(std::string why) { return {std::nullopt, std::move(why)}; }
};

// A sample's result: the accepted measurement, or the error that ended it; and how many takes were voided.
template <class M>
struct Taken {
  std::optional<M> value;  // set exactly when `error` is empty
  std::string error;
  std::uint32_t voided = 0;
};

// Takes the sample `what` (its name, in the error of a take with neither value nor error, and in the bound's): `fn`
// runs it once and sets the rounds it waited.
template <class M>
Taken<M> take(const std::string& what, const std::function<Measured<M>(std::uint64_t& waits)>& fn,
              std::uint32_t retakes = kRetakes) {
  Taken<M> out;
  for (std::uint32_t i = 0; i <= retakes; ++i) {
    std::uint64_t waits = 0;
    Measured<M> m = fn(waits);
    if (!m.value || !m.error.empty()) {
      out.error = !m.error.empty() ? std::move(m.error) : what + ": the take gave neither a measurement nor an error";
      return out;
    }
    if (!waits) {
      out.value = std::move(m.value);
      return out;
    }
    ++out.voided;
  }
  out.error = what + ": every one of its " + std::to_string(retakes + 1) +
              " takes waited for room (the bound of " + std::to_string(retakes) + " retakes ran out)";
  return out;
}

// The interval between two timestamps of one recording, judged: both answered, neither still being checked, and the
// second later than the first; else a named error.
inline Measured<std::uint64_t> stampInterval(const std::string& what, std::optional<std::uint64_t> a,
                                             std::optional<std::uint64_t> b, std::uint64_t notYet) {
  if (!a || !b) return Measured<std::uint64_t>::failed(what + ": a timestamp was not answered");
  if (*a == notYet || *b == notYet) return Measured<std::uint64_t>::failed(what + ": a timestamp is still being checked");
  if (*b <= *a)
    return Measured<std::uint64_t>::failed(what + ": the timestamps do not increase (" + std::to_string(*a) + ", " +
                                           std::to_string(*b) + ")");
  return Measured<std::uint64_t>::ok(*b - *a);
}

}  // namespace palladion::graph::check
