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
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <optional>
#include <string>
#include <thread>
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

// A wall time that cannot be re-taken (a cold first run: a retake would be warm), judged where it ran: a figure only
// from a run that neither failed nor waited for room, else why there is none. No later run stands in for it.
struct ColdSample {
  std::optional<double> ms;
  std::string unavailable;  // set exactly when `ms` is not: "waited for room", or "failed: " and the run's error
  std::string text() const {
    if (!ms) return "unavailable (" + unavailable + ")";
    char b[32];
    std::snprintf(b, sizeof b, "%.1f ms", *ms);
    return b;
  }
};
// The run `what`'s error first (named), then its rounds waited for room.
inline ColdSample coldSample(const std::string& what, const std::string& error, std::uint64_t waits, double ms) {
  if (!error.empty()) return {std::nullopt, "failed: " + what + ": " + error};
  if (waits) return {std::nullopt, "waited for room"};
  return {ms, {}};
}

// What a bracket holds, stated by every caller of the validator (no default chooses): Empty, a bracket with no work
// inside it by construction (the hand-over and the empty pair), whose interval may be zero; Work, a bracket around
// work, where a zero-length interval is no measurement.
enum class BracketKind : std::uint8_t { Empty, Work };

// The one bracket validator: the interval between two timestamps of one recording, judged. Every bracket the harness
// times (a graph's, a run's, the hand-over and the empty pair, the submission pair's) is read through it inside its
// take, and each way a bracket can be no measurement is a named error, never a zero, a sentinel or an "unanswered"
// flag: a stamp missing (not answered), pending (still being checked), the pair reversed, or, for a Work bracket, the
// bracket zero-length. An Empty bracket's zero is its measurement.
inline Measured<std::uint64_t> stampInterval(const std::string& what, BracketKind kind, std::optional<std::uint64_t> a,
                                             std::optional<std::uint64_t> b, std::uint64_t notYet) {
  if (!a || !b) return Measured<std::uint64_t>::failed(what + ": a timestamp was not answered");
  if (*a == notYet || *b == notYet) return Measured<std::uint64_t>::failed(what + ": a timestamp is still being checked");
  if (*b < *a)
    return Measured<std::uint64_t>::failed(what + ": the timestamps are reversed (" + std::to_string(*a) + ", " +
                                           std::to_string(*b) + ")");
  if (*b == *a && kind == BracketKind::Work)
    return Measured<std::uint64_t>::failed(what + ": the bracket is zero-length (both " + std::to_string(*a) + ")");
  return Measured<std::uint64_t>::ok(*b - *a);
}

// A stamp of `rec` (a gpu::Recording), asked again briefly (200 times, 10 ms apart) while it answers `notYet`; still
// pending after that, it is returned as it is, so stampInterval names it pending rather than missing.
template <class Recording>
std::optional<std::uint64_t> readStamp(const Recording& rec, std::uint32_t pass, std::uint64_t notYet) {
  std::optional<std::uint64_t> v;
  for (int tries = 0; tries < 200; ++tries) {
    v = rec.timestamp(pass);
    if (!v || *v != notYet) return v;
    std::this_thread::sleep_for(std::chrono::milliseconds(10));
  }
  return v;
}

// The bracket of `rec` between its Timestamp passes `a` and `z`, read and judged by stampInterval. A first stamp
// missing or pending is named without reading the second.
template <class Recording>
Measured<std::uint64_t> readBracket(const std::string& what, BracketKind kind, const Recording& rec, std::uint32_t a,
                                    std::uint32_t z, std::uint64_t notYet) {
  const std::optional<std::uint64_t> begin = readStamp(rec, a, notYet);
  if (!begin || *begin == notYet) return stampInterval(what, kind, begin, begin, notYet);
  return stampInterval(what, kind, begin, readStamp(rec, z, notYet), notYet);
}

}  // namespace palladion::graph::check
