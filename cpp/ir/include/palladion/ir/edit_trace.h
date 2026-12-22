// PRIVATE PROBE (edit-preview): spans on the monotonic clock Python's trace uses, appended to
// the file named by a line in $PALLADION_EDIT_TRACE. Not for main.
#pragma once
#include <time.h>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
namespace palladion::edit_trace {
inline std::int64_t now() {
#ifdef __APPLE__
  return std::int64_t(clock_gettime_nsec_np(CLOCK_MONOTONIC_RAW));
#else
  timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return std::int64_t(t.tv_sec) * 1000000000 + t.tv_nsec;
#endif
}
inline const char* path() {
  static const char* const p = std::getenv("PALLADION_EDIT_TRACE");
  return p;
}
inline void emit(const char* name, std::int64_t a, std::int64_t b, std::int64_t n = -1) {
  if (!path()) return;
  if (std::FILE* f = std::fopen(path(), "a")) {
    std::fprintf(f, "{\"s\":\"%s\",\"a\":%lld,\"b\":%lld,\"n\":%lld}\n", name, (long long)a, (long long)b, (long long)n);
    std::fclose(f);
  }
}
struct Span {
  const char* name;
  std::int64_t n, a = path() ? now() : 0;
  bool open = true;
  explicit Span(const char* s, std::int64_t k = -1) : name(s), n(k) {}
  void end() { if (open && path()) emit(name, a, now(), n); open = false; }
  ~Span() { end(); }
};
}  // namespace palladion::edit_trace
