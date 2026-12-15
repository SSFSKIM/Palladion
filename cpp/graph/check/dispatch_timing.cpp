// The bound on one dispatch's case (f), one dispatch at a time (palladion/graph/check/dispatch_timing.h).
#include "palladion/graph/check/dispatch_timing.h"

#include <algorithm>
#include <chrono>
#include <map>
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

const char* provenance_name(Cost::Provenance p) {
  return p == Cost::Provenance::Calibrated ? "calibrated" : "provisional";
}

std::string ratio(double over, double under) {
  if (under <= 0) return "n/a (zero measured interval)";
  char b[32];
  std::snprintf(b, sizeof b, "%.3f", over / under);
  return b;
}

/// Above, in picoseconds against nanoseconds: measured_ns x 1000 > ps.
bool above(std::uint64_t measured_ns, std::uint64_t ps) { return (unsigned __int128)(measured_ns) * 1000 > ps; }

/// The strict comparison of one interval: against its estimate (estimate/measured, and its provenance) and the bound.
std::string sample_line(std::uint64_t measured_ns, std::optional<std::uint64_t> estimate_ps, Cost::Provenance provenance,
                        std::uint64_t bound_ps) {
  std::string l = "measured " + ns(double(measured_ns));
  if (estimate_ps)
    l += ", estimated " + ns(double(*estimate_ps) / 1000.0) + " (" + provenance_name(provenance) + "), estimate/measured " +
         ratio(double(*estimate_ps) / 1000.0, double(measured_ns)) + (above(measured_ns, *estimate_ps) ? ", above its estimate" : "");
  else
    l += ", no estimate";
  if (bound_ps)
    l += ", bound " + ns(double(bound_ps) / 1000.0) + (above(measured_ns, bound_ps) ? ", above the bound" : "");
  return l;
}

}  // namespace

DispatchTimes dispatch_times(const gpu::Device& device, const Instance& instance, std::uint32_t unit_index,
                             const gpu::Recording& recording, std::string_view name, const DispatchFilter& keep) {
  DispatchTimes out;
  if (unit_index >= instance.units.size()) {
    out.error = std::string(name) + ": unit " + std::to_string(unit_index) + " is not one of the instance's";
    return out;
  }
  const Unit& unit = instance.units[unit_index];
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
    if (s.work < instance.works.size())
      d.key = {instance.works[s.work].node, instance.works[s.work].shadow, s.tmpl, s.repetition, s.band, s.region.y,
               s.chunk.index};
    if (s.estimated) d.estimate_ps = s.estimate_ps, d.provenance = s.provenance;
    d.bound_ps = instance.dispatch_bound_ps;
    const std::string where = std::string(name) + " " + d.label;
    // Its own bracket: a stamp right before it and right after it.
    if (p == 0 || !timestamp(p - 1) || !timestamp(p + 1)) {
      if (out.error.empty())
        out.error = where + ": no timestamp pair of its own (instantiate with InstanceContext::time_each_dispatch)";
      out.lines.push_back(where + ": not bracketed on its own");
      out.dispatches.push_back(std::move(d));
      continue;
    }
    d.bracketed = true;
    const std::optional<std::uint64_t> began = stamp(std::uint32_t(p - 1)), ended = stamp(std::uint32_t(p + 1));
    if (began && ended && *ended >= *began) d.measured_ns = *ended - *began;
    if (!d.measured_ns) {
      ++out.unanswered;
      out.lines.push_back(where + ": no interval (a timestamp not answered)");
    } else {
      out.compared += d.estimate_ps.has_value();
      out.lines.push_back(where + ": " + sample_line(*d.measured_ns, d.estimate_ps, d.provenance, d.bound_ps));
    }
    out.dispatches.push_back(std::move(d));
  }
  return out;
}

DispatchJudgement judge_dispatches(const gpu::Device& device, std::string_view name,
                                   std::span<const std::vector<DispatchTime>> executions) {
  DispatchJudgement out;
  const std::string n(name);
  out.timestamps = device.facts().timestamps;
  if (!out.timestamps) {
    out.lines.push_back(n + ": vacuous: the device reports no timestamps; no dispatch was timed or judged");
    return out;
  }
  const gpu::ValidationState v = device.validationState();
  out.validation = std::string("API validation ") + (v.api ? "on" : "off") + ", shader validation " +
                   (v.shader ? "on" : "off") + (v.detail.empty() ? "" : " (" + v.detail + ")");
  out.judged = !v.on();
  if (executions.size() < kTimingWarmups + kTimingRepeats) {
    out.error = n + ": " + std::to_string(executions.size()) + " executions, fewer than " +
                std::to_string(kTimingWarmups + kTimingRepeats) + " (" + std::to_string(kTimingWarmups) +
                " warm-up and at least " + std::to_string(kTimingRepeats) + " judged)";
    return out;
  }
  // Each dispatch matched across the judged executions by its key: every one holds each key of the first judged one
  // once, and no other. The warm-ups are discarded before matching (one may make what later executions reuse).
  const std::vector<DispatchTime>& first = executions[kTimingWarmups];
  std::map<DispatchKey, std::size_t> at;
  for (std::size_t i = 0; i < first.size(); ++i)
    if (!at.emplace(first[i].key, i).second) {
      out.error = n + " " + first[i].label + ": two dispatches of one execution share a key";
      return out;
    }
  std::vector<std::vector<const DispatchTime*>> by(first.size());
  for (std::size_t e = kTimingWarmups; e < executions.size(); ++e) {
    std::vector<bool> seen(first.size(), false);
    for (const DispatchTime& d : executions[e]) {
      const auto it = at.find(d.key);
      if (it == at.end() || seen[it->second]) {
        out.error = n + " " + d.label + ": execution " + std::to_string(e) +
                    (it == at.end() ? " holds a dispatch execution " + std::to_string(kTimingWarmups) + " lacks"
                                    : " holds a key twice");
        return out;
      }
      seen[it->second] = true;
      by[it->second].push_back(&d);
    }
    if (std::find(seen.begin(), seen.end(), false) != seen.end()) {
      out.error = n + ": execution " + std::to_string(e) + " lacks a dispatch execution " + std::to_string(kTimingWarmups) +
                  " holds";
      return out;
    }
  }
  const std::size_t judged_runs = executions.size() - kTimingWarmups;
  if (out.judged)
    out.lines.push_back(n + ": judged (" + out.validation + "): each dispatch's median over " +
                        std::to_string(judged_runs) + " executions after " + std::to_string(kTimingWarmups) +
                        " warm-up fails (a) above its estimate where its Cost is calibrated, (b) above the bound in "
                        "force, whatever its provenance");
  else
    out.lines.push_back(n + ": not judged: the device validates (" + out.validation +
                        "); every figure is recorded only, since no row is timed under validation (design section 17)");
  for (std::size_t i = 0; i < first.size(); ++i) {
    DispatchVerdict d;
    d.key = first[i].key;
    d.label = first[i].label;
    d.estimate_ps = first[i].estimate_ps;
    d.provenance = first[i].provenance;
    d.bound_ps = first[i].bound_ps;
    const std::string where = n + " " + d.label;
    for (std::size_t r = 0; r < by[i].size(); ++r) {
      const DispatchTime& x = *by[i][r];
      if (!x.bracketed) continue;  // dispatch_times' error already names it
      ++out.bracketed;
      if (!x.measured_ns) {
        ++d.unanswered, ++out.unanswered;
        continue;
      }
      d.measured_ns.push_back(*x.measured_ns);
      // The strict per-sample comparison: a single sample above its estimate or the bound is printed, by name.
      if ((d.estimate_ps && above(*x.measured_ns, *d.estimate_ps)) || (d.bound_ps && above(*x.measured_ns, d.bound_ps)))
        out.samples_over.push_back(where + ": execution " + std::to_string(kTimingWarmups + r) + ": " +
                                   sample_line(*x.measured_ns, d.estimate_ps, d.provenance, d.bound_ps));
    }
    if (d.measured_ns.size() != judged_runs) {
      out.lines.push_back(where + ": " + std::to_string(judged_runs - d.measured_ns.size()) + " of " +
                          std::to_string(judged_runs) + " intervals not answered; no median");
      out.dispatches.push_back(std::move(d));
      continue;
    }
    ++out.compared;
    std::vector<std::uint64_t> sorted = d.measured_ns;
    std::sort(sorted.begin(), sorted.end());
    // The median in picoseconds: over an even count, the mean of the middle two (exact: their sum times 500).
    const std::size_t mid = sorted.size() / 2;
    d.median_ps = sorted.size() % 2 ? sorted[mid] * 1000 : (sorted[mid - 1] + sorted[mid]) * 500;
    d.min_ns = sorted.front();
    d.max_ns = sorted.back();
    std::string line = where + ": median " + ns(double(*d.median_ps) / 1000.0) + " (min " + ns(double(*d.min_ns)) + ", max " +
                       ns(double(*d.max_ns)) + ", " + std::to_string(judged_runs) + " executions)";
    if (d.estimate_ps)
      line += ", estimated " + ns(double(*d.estimate_ps) / 1000.0) + " (" + provenance_name(d.provenance) +
              "), estimate/median " + ratio(double(*d.estimate_ps), double(*d.median_ps));
    else
      line += ", no estimate";
    if (d.bound_ps) line += ", bound " + ns(double(d.bound_ps) / 1000.0);
    const bool over_estimate = d.estimate_ps && *d.median_ps > *d.estimate_ps;
    const bool over_bound = d.bound_ps && *d.median_ps > d.bound_ps;
    // A provisional figure's median above it is a calibration finding, printed; it fails nothing.
    if (over_estimate && d.provenance == Cost::Provenance::Provisional)
      out.calibration_findings.push_back(line + ": median above its provisional estimate");
    if (out.judged) {
      d.over_envelope = over_estimate && d.provenance == Cost::Provenance::Calibrated;
      d.over_bound = over_bound;
      if (d.over_envelope) out.envelope_failures.push_back(line + ": FAIL (a), median above its calibrated estimate");
      if (d.over_bound) out.bound_failures.push_back(line + ": FAIL (b), median above the bound in force");
      line += d.over_envelope || d.over_bound ? ": FAIL" : ": pass";
    } else {
      line += ": not judged (validation)";
    }
    out.lines.push_back(line);
    out.dispatches.push_back(std::move(d));
  }
  // The printed lists, after the per-dispatch lines, each under its heading.
  for (const auto& [heading, list] : {std::pair{"single samples above the estimate or the bound (printed)", &out.samples_over},
                                      std::pair{"calibration findings (printed)", &out.calibration_findings}})
    if (!list->empty()) {
      out.lines.push_back(n + ": " + heading + ":");
      for (const std::string& l : *list) out.lines.push_back("  " + l);
    }
  return out;
}

}  // namespace palladion::graph::check
