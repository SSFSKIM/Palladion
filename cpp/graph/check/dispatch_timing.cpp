// The bound on one dispatch's case (f), one dispatch at a time (palladion/graph/check/dispatch_timing.h).
#include "palladion/graph/check/dispatch_timing.h"

#include <chrono>
#include <cstdio>
#include <thread>

namespace palladion::graph::check {

namespace {

bool is_dispatch(const Unit& u, std::size_t p) {
  if (u.passes[p].kind != PassSite::Kind::Work || p >= u.graph.passes.size()) return false;
  const gpu::PassKind k = u.graph.passes[p].kind;
  return k != gpu::PassKind::Copy && k != gpu::PassKind::Fill;
}

std::string ns(double v) {
  char b[64];
  std::snprintf(b, sizeof b, "%.0f ns", v);
  return b;
}

}  // namespace

DispatchTimes dispatch_times(const gpu::Device& device, const Unit& unit, const gpu::Recording& recording,
                             std::string_view name, const DispatchFilter& keep) {
  DispatchTimes out;
  out.timestamps = device.facts().timestamps;
  if (!out.timestamps) {
    out.lines.push_back(std::string(name) + ": the device reports no timestamps; nothing compared");
    return out;
  }
  // A stamp the device has not answered yet (kTimestampNotYet) is asked again, briefly.
  const auto stamp = [&](std::uint32_t p) -> std::optional<std::uint64_t> {
    for (int tries = 0; tries < 200; ++tries) {
      const std::optional<std::uint64_t> v = recording.timestamp(p);
      if (!v || *v != gpu::kTimestampNotYet) return v;
      std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    return std::nullopt;
  };
  const auto timestamp = [&](std::size_t p) { return p < unit.passes.size() && unit.passes[p].kind == PassSite::Kind::Timestamp; };
  for (std::size_t p = 0; p < unit.passes.size(); ++p) {
    if (!is_dispatch(unit, p)) continue;
    const PassSite& s = unit.passes[p];
    if (keep && !keep(s)) continue;
    DispatchTime d;
    d.pass = std::uint32_t(p);
    d.work = s.work;
    d.tmpl = s.tmpl;
    d.label = p < unit.labels.passes.size() ? unit.labels.passes[p] : "pass " + std::to_string(p);
    if (s.estimated) d.estimate_ps = s.estimate_ps;
    const std::string where = std::string(name) + " " + d.label;
    // Its own bracket: a stamp right before it and right after it.
    if (p == 0 || !timestamp(p - 1) || !timestamp(p + 1)) {
      if (out.error.empty())
        out.error = where + ": no timestamp pair of its own (instantiate with InstanceContext::time_each_dispatch)";
      out.lines.push_back(where + ": not bracketed on its own");
      out.dispatches.push_back(std::move(d));
      continue;
    }
    const std::optional<std::uint64_t> began = stamp(std::uint32_t(p - 1)), ended = stamp(std::uint32_t(p + 1));
    if (began && ended && *ended >= *began) d.measured_ns = *ended - *began;
    if (!d.measured_ns) {
      ++out.unanswered;
      out.lines.push_back(where + ": no interval (a timestamp not answered)");
    } else if (!d.estimate_ps) {
      out.lines.push_back(where + ": measured " + ns(double(*d.measured_ns)) + ", no estimate");
    } else {
      ++out.compared;
      const double estimate_ns = double(*d.estimate_ps) / 1000.0, measured = double(*d.measured_ns);
      char ratio[32];
      if (*d.measured_ns) std::snprintf(ratio, sizeof ratio, "%.3f", estimate_ns / measured);
      else std::snprintf(ratio, sizeof ratio, "n/a (zero measured interval)");
      const std::string line =
          where + ": measured " + ns(measured) + ", estimated " + ns(estimate_ns) + ", estimate/measured " + ratio;
      out.lines.push_back(line);
      // An underestimate is the defect the bound guards against; a high estimate is not a failure.
      d.underestimate = (unsigned __int128)(*d.measured_ns) * 1000 > *d.estimate_ps;
      if (d.underestimate) out.failures.push_back(line + ": measured above its estimate");
    }
    out.dispatches.push_back(std::move(d));
  }
  return out;
}

}  // namespace palladion::graph::check
