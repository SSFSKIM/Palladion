// A measuring branch's stopwatch: what each step between a described frame and a recorded one takes the thread that does it
// (perf/workloads/debris/plan_cost.cpp). Never in a build that lands.
//
// A Span is the time from its making to its end, less the Spans inside it. By default it is the thread's processor time; with
// `wall` the steady clock's, which costs a tenth as much to read and counts the time a thread waits. A row is told the
// position its thread works at (At).
#pragma once
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <mutex>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace palladion::graph::probe {

struct Row {
  std::uint32_t pos = 0;
  const char* phase = "";   // what its thread was at (At)
  const char* name = "";
  std::uint64_t ns = 0;     // its own
  std::uint32_t spans = 0;  // that ended inside it, whose reading of the clock is in `ns`
  std::uint64_t from = 0, to = 0;  // on the steady clock, of all of it
};

inline std::atomic<bool> on{false}, wall{false};
inline std::mutex rows_m;
inline std::vector<Row> rows;
inline thread_local std::uint32_t at = UINT32_MAX;
inline thread_local const char* phase = "";

inline std::uint64_t steady() {
  return std::uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch()).count());
}
inline std::uint64_t now() {
#ifdef __linux__
  if (!wall.load(std::memory_order_relaxed)) {
    timespec t{};
    ::clock_gettime(CLOCK_THREAD_CPUTIME_ID, &t);
    return std::uint64_t(t.tv_sec) * 1'000'000'000 + std::uint64_t(t.tv_nsec);
  }
#endif
  return steady();
}

// With PLD_PROBE=FILE in the environment every row goes into that file as it comes: for a daemon, which nobody asks for them.
inline void write(std::FILE* f, const Row& r) {
  std::fprintf(f, "R\t%d\t%s\t%s\t%llu\t%u\t%llu\t%llu\n", r.pos == UINT32_MAX ? -1 : int(r.pos), r.phase, r.name, (unsigned long long)r.ns, r.spans,
               (unsigned long long)r.from, (unsigned long long)r.to);
}
inline std::FILE* const file = [] {
  const char* name = std::getenv("PLD_PROBE");
  std::FILE* f = name && *name ? std::fopen(name, "a") : nullptr;
  if (f) on = true;
  return f;
}();

class Span {
 public:
  explicit Span(const char* name) : name_(on.load(std::memory_order_relaxed) ? name : nullptr) {
    if (!name_) return;
    over_ = top_, top_ = this;
    from_ = steady(), begun_ = now();
  }
  ~Span() { end(); }
  void end() {
    if (!name_) return;
    const std::uint64_t whole = now() - begun_;
    top_ = over_;
    if (over_) over_->inside_ += whole, over_->spans_ += 1;
    mine().push_back({at, phase, name_, whole - inside_, spans_, from_, steady()});
    name_ = nullptr;
    if (!top_) {
      std::lock_guard l(rows_m);
      if (file) {
        for (const Row& r : mine()) write(file, r);
        std::fflush(file);
      } else {
        rows.insert(rows.end(), mine().begin(), mine().end());
      }
      mine().clear();
    }
  }
  Span(const Span&) = delete;
  Span& operator=(const Span&) = delete;

 private:
  static std::vector<Row>& mine() {
    static thread_local std::vector<Row> of;
    return of;
  }
  static inline thread_local Span* top_ = nullptr;
  const char* name_;
  Span* over_ = nullptr;
  std::uint64_t from_ = 0, begun_ = 0, inside_ = 0;
  std::uint32_t spans_ = 0;
};

class At {
 public:
  At(const char* of, std::uint32_t pos) : was_(at), phase_(phase) { at = pos, phase = of; }
  ~At() { at = was_, phase = phase_; }

 private:
  std::uint32_t was_;
  const char* phase_;
};

// A name made at run time, kept for good. Nothing while the probes are off.
inline const char* named(const char* what, const std::string& of) {
  if (!on.load(std::memory_order_relaxed)) return what;
  static std::mutex m;
  static std::set<std::string> all;
  std::lock_guard l(m);
  return all.insert(std::string(what) + " " + of).first->c_str();
}

inline std::vector<Row> take() {
  std::lock_guard l(rows_m);
  return std::exchange(rows, {});
}

}  // namespace palladion::graph::probe
