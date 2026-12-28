// The bound on one dispatch's case (f), one dispatch at a time (palladion/graph/check/dispatch_timing.h).
#include "palladion/graph/check/dispatch_timing.h"

#include "take.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <map>
#include <set>
#include <thread>
#include <tuple>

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
                             const gpu::Recording& recording, std::string_view name, const DispatchFilter& keep,
                             const std::vector<std::uint32_t>* recorded) {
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
  const auto timestamp = [&](std::size_t p) { return p < unit.passes.size() && unit.passes[p].kind == PassSite::Kind::Timestamp; };
  // Each stamp's ordinal in the unit: the instance places them in pairs (2i, 2i + 1), the empty pair first, so a
  // dispatch's own pair is an even stamp right before it and the next stamp right after it. Two stamps of different
  // pairs around a dispatch (bracket_only leaving it out between two chosen ones) are no pair of its own.
  std::vector<std::int64_t> ordinal(unit.passes.size(), -1);
  for (std::size_t p = 0, k = 0; p < unit.passes.size(); ++p)
    if (timestamp(p)) ordinal[p] = std::int64_t(k++);
  const auto own_pair = [&](std::size_t p) {
    return p > 0 && timestamp(p - 1) && timestamp(p + 1) && ordinal[p - 1] % 2 == 0 && ordinal[p + 1] == ordinal[p - 1] + 1;
  };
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
    if (recorded && p < recorded->size() && (*recorded)[p]) d.recorded = (*recorded)[p];
    const std::string where = std::string(name) + " " + d.label;
    // Its own bracket: a stamp right before it and right after it.
    if (!own_pair(p)) {
      if (out.error.empty())
        out.error = where + ": no timestamp pair of its own (instantiate with InstanceContext::time_each_dispatch)";
      out.lines.push_back(where + ": not bracketed on its own");
      out.dispatches.push_back(std::move(d));
      continue;
    }
    d.bracketed = true;
    // Read and judged by the shared validator (take.h, readStamp and stampInterval). A stamp not answered counts in
    // `unanswered`, which fails the caller's arm by its count; a stamp still pending after the retries, or the pair
    // reversed or zero-length, is `error`, by name. Neither gives an interval, so no zero reaches a median.
    const std::optional<std::uint64_t> began = readStamp(recording, std::uint32_t(p - 1), gpu::kTimestampNotYet);
    const std::optional<std::uint64_t> ended =  // a first stamp missing or pending is judged without reading the second
        began && *began != gpu::kTimestampNotYet ? readStamp(recording, std::uint32_t(p + 1), gpu::kTimestampNotYet) : began;
    const Measured<std::uint64_t> m = stampInterval(where, BracketKind::Work, began, ended, gpu::kTimestampNotYet);
    if (m.value) d.measured_ns = *m.value;
    if (!d.measured_ns && (!began || !ended)) {
      ++out.unanswered;
      out.lines.push_back(where + ": no interval (a timestamp not answered)");
    } else if (!d.measured_ns) {
      if (out.error.empty()) out.error = m.error;
      out.lines.push_back(m.error);
    } else {
      out.compared += d.estimate_ps.has_value();
      out.lines.push_back(where + ": " + sample_line(*d.measured_ns, d.estimate_ps, d.provenance, d.bound_ps));
    }
    out.dispatches.push_back(std::move(d));
  }
  return out;
}

std::string unanswered_error(const DispatchTimes& t, std::string_view name) {
  if (!t.unanswered) return {};
  std::size_t bracketed = 0;
  for (const DispatchTime& d : t.dispatches) bracketed += d.bracketed;
  return std::string(name) + ": the device did not answer " + std::to_string(t.unanswered) + " of " +
         std::to_string(bracketed) + " brackets; lower the dispatch count";
}

DispatchJudgement judge_dispatches(const gpu::Device& device, std::string_view name,
                                   std::span<const std::vector<DispatchTime>> executions, const DispatchIntervals& intervals) {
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
      // A call's recorded count is the first judged execution's in every one, or its intervals cannot be matched.
      if (d.recorded != first[it->second].recorded) {
        const auto count = [](const std::optional<std::uint32_t>& c) { return c ? std::to_string(*c) : std::string("unknown"); };
        out.error = n + " " + d.label + ": recorded dispatches change across the judged executions (" +
                    count(first[it->second].recorded) + " in execution " + std::to_string(kTimingWarmups) + ", " +
                    count(d.recorded) + " in execution " + std::to_string(e) +
                    "): no interval is matched to a dispatch and nothing is judged";
        out.dispatches.clear();
        return out;
      }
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
                        " warm-up fails (b) above the bound in force, whatever its provenance (a call of several "
                        "recorded dispatches on its supplied intervals); above its estimate it is printed, since (a) is "
                        "judged on stamp-free runs");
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
    d.recorded = first[i].recorded;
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
    if (d.recorded) line += ", " + std::to_string(*d.recorded) + " recorded dispatch" + (*d.recorded == 1 ? "" : "es");
    d.over_estimate = d.estimate_ps && *d.median_ps > *d.estimate_ps;
    const bool over_bound = d.bound_ps && *d.median_ps > d.bound_ps;
    // A median above its estimate, whatever its provenance, is a calibration finding, printed; it fails nothing (the
    // envelope is judged on stamp-free runs, judge_runs).
    if (d.over_estimate)
      out.calibration_findings.push_back(line + ": median above its " + provenance_name(d.provenance) + " estimate");
    if (out.judged) {
      // (b). A call of n > 1 recorded dispatches is bracketed whole: under the bound, each of them is; above it, each
      // supplied interval is judged, and with none supplied (or a count other than n) the call fails, by name.
      std::vector<std::string> failures;
      if (over_bound && d.recorded && *d.recorded > 1) {
        const std::uint32_t n = *d.recorded;
        const auto it = intervals.find(d.key);
        const std::string whole = "whole call of " + std::to_string(n) + " dispatches over the bound";
        if (it == intervals.end()) {
          failures.push_back(line + ": FAIL (b), " + whole + ", no per-dispatch intervals supplied");
        } else if (it->second.size() != n) {
          failures.push_back(line + ": FAIL (b), " + whole + ", " + std::to_string(it->second.size()) +
                             " intervals supplied for " + std::to_string(n) + " recorded dispatches, so none is used");
        } else {
          for (std::size_t k = 0; k < it->second.size(); ++k)
            if (above(it->second[k], d.bound_ps))
              failures.push_back(line + ": FAIL (b), dispatch " + std::to_string(k) + " of " + std::to_string(n) + ": interval " +
                                 ns(double(it->second[k])) + " above the bound");
        }
      } else if (over_bound) {
        failures.push_back(line + ": FAIL (b), median above the bound in force");
      }
      d.over_bound = !failures.empty();
      out.bound_failures.insert(out.bound_failures.end(), failures.begin(), failures.end());
      line += d.over_bound ? ": FAIL" : over_bound ? ": pass (each supplied interval within the bound)" : ": pass";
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

std::uint64_t median_of_ns(std::vector<std::uint64_t> ns) {
  if (ns.empty()) return 0;
  std::sort(ns.begin(), ns.end());
  const std::size_t mid = ns.size() / 2;
  return ns.size() % 2 ? ns[mid] * 1000 : (ns[mid - 1] + ns[mid]) * 500;
}

std::vector<std::uint32_t> segment_commits(const Unit& u) {
  const gpu::PassGraph& g = u.graph;
  std::vector<std::uint32_t> out(g.segments.size(), 0);
  for (std::uint32_t s = 0; s < g.segments.size(); ++s) {
    std::uint32_t stamps = 0;
    bool after = false;  // a pass follows the segment's last stamp (or it has none)
    const gpu::SegmentDecl& sd = g.segments[s];
    for (std::uint32_t l = sd.firstList; l < sd.firstList + sd.listCount && l < g.lists.size(); ++l)
      for (std::uint32_t p = g.lists[l].firstPass; p < g.lists[l].firstPass + g.lists[l].passCount && p < u.passes.size(); ++p) {
        if (u.passes[p].kind == PassSite::Kind::Timestamp) ++stamps, after = false;
        else after = true;
      }
    out[s] = stamps + (after ? 1 : 0);
  }
  return out;
}

namespace {

// One bracket of run_times, read and judged by the shared validator (take.h): an invalid one is a named error.
Measured<std::uint64_t> bracket(const gpu::Recording& recording, std::uint32_t a, std::uint32_t z, const std::string& at,
                                BracketKind kind) {
  return readBracket(at, kind, recording, a, z, gpu::kTimestampNotYet);
}

std::uint64_t sat_add(std::uint64_t a, std::uint64_t b) { return a > ~std::uint64_t(0) - b ? ~std::uint64_t(0) : a + b; }

const char* granularity_name(RunGranularity g) { return g == RunGranularity::Pass ? "pass" : "node"; }

}  // namespace

RunTimes run_times(const gpu::Device& device, const Instance& instance, std::uint32_t unit_index,
                   const gpu::Recording& recording, const std::string& name, RunGranularity granularity,
                   const std::vector<std::uint32_t>* recorded) {
  RunTimes out;
  out.granularity = granularity;
  if (unit_index >= instance.units.size()) {
    out.error = name + ": unit " + std::to_string(unit_index) + " is not one of the instance's";
    return out;
  }
  const Unit& u = instance.units[unit_index];
  out.timestamps = device.facts().timestamps;
  if (!out.timestamps) {
    out.lines.push_back(name + ": the device reports no timestamps; nothing read");
    return out;
  }
  const auto fail = [&](std::string why) {
    out.error = name + ": " + std::move(why);
    out.runs.clear();
    return out;
  };
  // The cap first: a recording past it is refused whole, nothing read.
  out.commits = segment_commits(u);
  for (std::size_t s = 0; s < out.commits.size(); ++s)
    if (out.commits[s] > kCalibrationMaxCommits)
      return fail("submission " + std::to_string(s) + " makes " + std::to_string(out.commits[s]) +
                  " commits (its stamps, plus 1 where a pass follows the last), above kCalibrationMaxCommits (" +
                  std::to_string(kCalibrationMaxCommits) +
                  ", past which Metal's commit positions cost about 100 us each): split the runs across submissions");
  std::vector<std::uint32_t> segment_of(u.passes.size(), 0);
  {
    const gpu::PassGraph& g = u.graph;
    for (std::uint32_t s = 0; s < g.segments.size(); ++s)
      for (std::uint32_t l = g.segments[s].firstList; l < g.segments[s].firstList + g.segments[s].listCount && l < g.lists.size(); ++l)
        for (std::uint32_t p = g.lists[l].firstPass; p < g.lists[l].firstPass + g.lists[l].passCount && p < segment_of.size(); ++p)
          segment_of[p] = s;
  }
  const auto dispatch = [&](std::size_t p) { return is_dispatch(u, p); };
  std::vector<std::uint32_t> stamps;
  for (std::uint32_t p = 0; p < u.passes.size(); ++p)
    if (u.passes[p].kind == PassSite::Kind::Timestamp) stamps.push_back(p);
  if (stamps.size() % 2) return fail(std::to_string(stamps.size()) + " timestamps: a bracket is left open");
  // Per work and template, and per work, its dispatches in the unit: what a complete bracket holds.
  std::map<std::pair<std::uint32_t, std::uint32_t>, std::uint32_t> per_template;
  std::map<std::uint32_t, std::uint32_t> per_work;
  for (std::uint32_t p = 0; p < u.passes.size(); ++p)
    if (dispatch(p)) ++per_template[{u.passes[p].work, u.passes[p].tmpl}], ++per_work[u.passes[p].work];
  std::vector<bool> inside(u.passes.size(), false);
  for (std::size_t k = 0; k < stamps.size(); k += 2) {
    const std::uint32_t a = stamps[k], z = stamps[k + 1];
    const std::string at = "the bracket of passes " + std::to_string(a) + " to " + std::to_string(z);
    if (segment_of[a] != segment_of[z]) return fail(at + " spans two submissions");
    RunTime r;
    r.unit = unit_index;
    if (u.empty_bracket == 2 && a == 0) {
      if (z != 1) return fail(at + ": the hand-over bracket holds passes");
      // Empty by construction: a stamp missing or pending, or the pair reversed, refuses the reading by name; a zero
      // is its measurement.
      const Measured<std::uint64_t> h = bracket(recording, a, z, at + " (the hand-over)", BracketKind::Empty);
      if (!h.value) return fail(h.error);
      out.handover_ns = *h.value;
      continue;
    }
    const bool empty = u.empty_bracket >= 0 && std::uint32_t(u.empty_bracket) == a;
    std::vector<std::uint32_t> held;
    for (std::uint32_t p = a + 1; p < z; ++p)
      if (dispatch(p)) held.push_back(p), inside[p] = true;
    if (empty) {
      if (z != a + 1) return fail(at + ": the empty bracket holds passes");
      r.empty = true;
      r.label = "empty bracket";
    } else {
      if (held.empty()) continue;  // a bracket around no dispatch (copies alone): no run
      const PassSite& f = u.passes[held[0]];
      const Work& w0 = instance.works[f.work];
      std::set<std::uint32_t> works;
      bool one_template = true;
      for (std::uint32_t p : held) {
        const PassSite& s = u.passes[p];
        works.insert(s.work);
        one_template &= s.work == f.work && s.tmpl == f.tmpl;
        if (granularity == RunGranularity::Node && s.work != f.work && !(s.run >= 0 && s.run == f.run))
          return fail(at + " holds dispatches of more than one node outside a run ('" + u.labels.passes[held[0]] + "', '" +
                      u.labels.passes[p] + "'): not a node's bracket");
      }
      if (granularity == RunGranularity::Pass) {
        if (!one_template)
          return fail(at + " holds dispatches of more than one pass template: not a pass's bracket (instantiate with "
                           "InstanceContext::time_each_pass)");
        const std::uint32_t all = per_template[{f.work, f.tmpl}];
        if (held.size() != all)
          return fail(at + " holds " + std::to_string(held.size()) + " of the " + std::to_string(all) + " dispatches of '" +
                      u.labels.passes[held[0]] + "''s template: not a pass's bracket");
      } else {
        std::uint32_t all = 0;
        for (std::uint32_t w : works) all += per_work[w];
        if (held.size() != all)
          return fail(at + " holds " + std::to_string(held.size()) + " of its nodes' " + std::to_string(all) +
                      " dispatches: not a node's bracket (instantiate with tuning `timed`)");
      }
      r.node = w0.node;
      r.shadow = w0.shadow;
      r.implementation = w0.implementation;
      const std::string& first_label = u.labels.passes[held[0]];
      const std::size_t hash = first_label.find('#');
      std::size_t cut = hash == std::string::npos ? first_label.size() : first_label.find('.', hash);
      if (cut != std::string::npos && w0.shadow && first_label.compare(cut, 8, ".shadow.") == 0) cut += 7;
      r.label = first_label.substr(0, cut == std::string::npos ? first_label.size() : cut);
      if (works.size() > 1) r.label = "run of " + std::to_string(works.size()) + " nodes from " + r.label;
      if (granularity == RunGranularity::Pass) {
        r.pass = f.tmpl;
        r.label += "." + w0.fragment->passes[f.tmpl].name;
      }
      r.chunks = std::uint32_t(held.size());
      r.estimated = true;
      r.calibrated = true;
      for (std::uint32_t p : held) {
        const PassSite& s = u.passes[p];
        r.units += s.units;
        r.estimate_ps = sat_add(r.estimate_ps, s.estimated ? s.estimate_ps : 0);
        r.estimated &= s.estimated;
        r.calibrated &= s.estimated && s.provenance == Cost::Provenance::Calibrated;
        if (r.outside.empty() && s.estimated && s.provenance == Cost::Provenance::Provisional) r.outside = s.cost_note;
        if (r.clamped.empty() && s.estimated && s.provenance == Cost::Provenance::Calibrated) r.clamped = s.cost_note;
        r.chunk_units.push_back(s.units);
      }
      r.recorded = recorded != nullptr;
      for (std::uint32_t p : held) r.recorded = r.recorded && p < recorded->size() && (*recorded)[p] > 0;
      // Its dispatches, and the run range its chunks' Costs swept (the tightest; none where one has none).
      bool every_ranged = true;
      for (std::uint32_t p : held) {
        const PassSite& s = u.passes[p];
        const Work& sw = instance.works[s.work];
        const PassCut* pc = s.tmpl < sw.cuts.size() ? &sw.cuts[s.tmpl] : nullptr;
        r.dispatches += r.recorded ? (*recorded)[p] : pc ? pc->dispatches : 1;
        if (!pc || !pc->swept_run) {
          every_ranged = false;
        } else if (!r.swept_run || pc->swept_run->max < r.swept_run->max) {
          r.swept_run = pc->swept_run;
        }
      }
      if (!every_ranged) r.swept_run.reset();
      if (r.recorded)
        for (std::uint32_t p : held) r.chunk_dispatches.push_back((*recorded)[p]);
      // The run-sum columns, where its chunks share one Cost.
      if (one_template && f.tmpl < w0.cuts.size() && w0.cuts[f.tmpl].estimated && w0.fragment->passes[f.tmpl].cost) {
        const PassCut& c = w0.cuts[f.tmpl];
        const Cost& cost = *w0.fragment->passes[f.tmpl].cost;
        r.declared_dispatches = c.dispatches;
        std::vector<std::string> names{"fixed", "unit"};
        r.per_dispatch = {"fixed"};
        for (std::size_t k = 0; k < cost.counts.size(); ++k) {
          names.push_back(cost.counts[k].name);
          if (k < c.terms.size() && c.terms[k].per_dispatch) r.per_dispatch.push_back(cost.counts[k].name);
        }
        std::vector<std::uint64_t> sums(names.size(), 0);
        for (std::uint32_t p : held) {
          const PassSite& s = u.passes[p];
          const std::optional<std::uint32_t> times =
              r.recorded ? std::optional<std::uint32_t>((*recorded)[p]) : std::nullopt;
          const std::vector<std::uint64_t> col = c.charged(s.units, times, s.chunk.index);
          for (std::size_t k = 0; k < col.size() && k < sums.size(); ++k) sums[k] = sat_add(sums[k], col[k]);
          r.chunk_columns.push_back(c.charged(s.units, 1, s.chunk.index));
        }
        for (std::size_t k = 0; k < names.size(); ++k) r.columns.push_back({names[k], sums[k]});
      }
    }
    // An invalid bracket refuses the reading by name; a zero is accepted only on the empty bracket (nothing between its
    // stamps by construction), never on a bracket of work (a bracket around no dispatch was skipped above).
    const Measured<std::uint64_t> m =
        bracket(recording, a, z, at + " (" + r.label + ")", r.empty ? BracketKind::Empty : BracketKind::Work);
    if (!m.value) return fail(m.error);
    r.measured_ns = *m.value;
    std::string l = name + " " + r.label + ": measured " + ns(double(*r.measured_ns));
    if (!r.empty)
      l += ", " + std::to_string(r.chunks) + " chunk" + (r.chunks == 1 ? "" : "s") + ", estimated sum " +
           ns(double(r.estimate_ps) / 1000.0) + " (" + (r.calibrated ? "calibrated" : "provisional") + ")";
    out.lines.push_back(l);
    out.runs.push_back(std::move(r));
  }
  // A dispatch outside every bracket is a work InstanceContext::bracket_only left out: not measured, and a unit it left
  // out whole yields its empty pair alone (or nothing). That holds only where some unit of the instance holds a bracket
  // of work (a pair, not the empty one, with a dispatch inside): an instance without one was instantiated without
  // brackets (the empty pairs alone are controls, not instrumentation), and is refused.
  bool instrumented = false;
  for (const Unit& v : instance.units) {
    std::int64_t open = -1;
    std::size_t ordinal = 0;
    for (std::uint32_t p = 0; p < v.passes.size() && !instrumented; ++p) {
      if (v.passes[p].kind == PassSite::Kind::Timestamp) {
        const bool empty_pair = v.empty_bracket >= 0 && (p == std::uint32_t(v.empty_bracket) || p == std::uint32_t(v.empty_bracket) + 1);
        if (ordinal++ % 2 == 0) open = empty_pair ? -1 : std::int64_t(p);
        else open = -1;
      } else if (open >= 0 && is_dispatch(v, p)) {
        instrumented = true;
      }
    }
  }
  if (!instrumented)
    for (std::uint32_t p = 0; p < u.passes.size(); ++p)
      if (dispatch(p))
        return fail("'" + u.labels.passes[p] + "' has no bracket, nor has any unit of the instance (instantiate with "
                    "tuning `timed` for nodes, or InstanceContext::time_each_pass for passes)");
  // The empty bracket first.
  std::stable_partition(out.runs.begin(), out.runs.end(), [](const RunTime& r) { return r.empty; });
  return out;
}

bool run_over_estimate(std::uint64_t median_ps, std::uint64_t subtracted_ps, std::uint64_t estimate_ps) {
  const std::uint64_t corrected = median_ps > subtracted_ps ? median_ps - subtracted_ps : 0;
  return corrected > estimate_ps;
}

RunJudgement judge_runs(const gpu::Device& device, const std::string& n, const std::vector<std::vector<RunTime>>& executions,
                        RunGranularity granularity, const RunJudgeOptions& options) {
  RunJudgement out;
  out.granularity = granularity;
  out.timestamps = device.facts().timestamps;
  if (!out.timestamps) {
    out.lines.push_back(n + ": vacuous: the device reports no timestamps; no run was timed or judged");
    return out;
  }
  const gpu::ValidationState v = device.validationState();
  out.validation = std::string("API validation ") + (v.api ? "on" : "off") + ", shader validation " + (v.shader ? "on" : "off") +
                   (v.detail.empty() ? "" : " (" + v.detail + ")");
  out.judged = !v.on();
  if (executions.size() < kTimingWarmups + kTimingRepeats) {
    out.error = n + ": " + std::to_string(executions.size()) + " executions, fewer than " +
                std::to_string(kTimingWarmups + kTimingRepeats) + " (" + std::to_string(kTimingWarmups) +
                " warm-up and at least " + std::to_string(kTimingRepeats) + " judged)";
    return out;
  }
  using Key = std::tuple<std::uint32_t, std::uint32_t, bool, std::uint32_t, bool>;
  const auto key = [](const RunTime& r) { return Key{r.unit, r.node, r.shadow, r.pass, r.empty}; };
  const std::vector<RunTime>& first = executions[kTimingWarmups];
  std::map<Key, std::size_t> at;
  for (std::size_t i = 0; i < first.size(); ++i) {
    if (!first[i].empty && (first[i].pass == RunTime::kNone) != (granularity == RunGranularity::Node)) {
      out.error = n + " " + first[i].label + ": a bracket read at the other granularity than " + granularity_name(granularity);
      return out;
    }
    if (!at.emplace(key(first[i]), i).second) {
      out.error = n + " " + first[i].label + ": two runs of one execution share a key";
      return out;
    }
  }
  std::vector<std::vector<const RunTime*>> by(first.size());
  for (std::size_t e = kTimingWarmups; e < executions.size(); ++e) {
    std::vector<bool> seen(first.size(), false);
    for (const RunTime& r : executions[e]) {
      const auto it = at.find(key(r));
      if (it == at.end() || seen[it->second]) {
        out.error = n + " " + r.label + ": execution " + std::to_string(e) +
                    (it == at.end() ? " holds a run execution " + std::to_string(kTimingWarmups) + " lacks" : " holds a key twice");
        return out;
      }
      seen[it->second] = true;
      by[it->second].push_back(&r);
      // A run is the first judged execution's in every one: its figures are judged against every execution's times.
      const RunTime& f = first[it->second];
      std::string what, was, is;
      const auto differs = [&](const char* name, auto a, auto b, auto show) {
        if (what.empty() && a != b) what = name, was = show(a), is = show(b);
      };
      const auto num = [](std::uint64_t v) { return std::to_string(v); };
      const auto yes = [](bool v) { return std::string(v ? "yes" : "no"); };
      const auto list = [](const std::vector<std::uint32_t>& v) {
        std::string s;
        for (std::uint32_t x : v) s += (s.empty() ? "" : " ") + std::to_string(x);
        return "{" + s + "}";
      };
      differs("chunks", std::uint64_t(f.chunks), std::uint64_t(r.chunks), num);
      differs("units", f.units, r.units, num);
      differs("estimated sum (ps)", f.estimate_ps, r.estimate_ps, num);
      differs("estimated", f.estimated, r.estimated, yes);
      differs("calibrated", f.calibrated, r.calibrated, yes);
      differs("recorded dispatches", f.chunk_dispatches, r.chunk_dispatches, list);
      if (!what.empty()) {
        out.error = n + " " + r.label + ": its " + what + " changes across the judged executions (" + was + " in execution " +
                    std::to_string(kTimingWarmups) + ", " + is + " in execution " + std::to_string(e) +
                    "): not judged on one execution's figures against the others' times";
        return out;
      }
    }
    if (std::find(seen.begin(), seen.end(), false) != seen.end()) {
      out.error = n + ": execution " + std::to_string(e) + " lacks a run execution " + std::to_string(kTimingWarmups) + " holds";
      return out;
    }
  }
  const std::size_t judged_runs = executions.size() - kTimingWarmups;
  // Per unit, its empty bracket's median, or why there is none.
  std::map<std::uint32_t, std::uint64_t> empty_median;
  std::map<std::uint32_t, std::string> empty_missing;
  for (std::size_t i = 0; i < first.size(); ++i) {
    if (!first[i].empty) continue;
    std::vector<std::uint64_t> ns_;
    for (std::size_t r = 0; r < by[i].size(); ++r) {
      ++out.bracketed;
      if (by[i][r]->measured_ns) {
        ns_.push_back(*by[i][r]->measured_ns);
      } else {
        ++out.unanswered;
        if (!empty_missing.count(first[i].unit))
          empty_missing[first[i].unit] = "its unit's empty bracket was not answered in execution " +
                                         std::to_string(kTimingWarmups + r) + ": no verdict for this execution set";
      }
    }
    if (!empty_missing.count(first[i].unit)) empty_median[first[i].unit] = median_of_ns(ns_);
  }
  if (out.judged && options.print_only)
    out.lines.push_back(n + ": judged (" + out.validation + "): (a) print-only (" + *options.print_only + "): each " +
                        granularity_name(granularity) + " run's median over " + std::to_string(judged_runs) +
                        " executions after " + std::to_string(kTimingWarmups) +
                        " warm-up, corrected (each run's line names its subtraction), is printed against its chunks' summed "
                        "estimate and fails nothing, calibrated or not");
  else if (out.judged)
    out.lines.push_back(n + ": judged (" + out.validation + "): each " + granularity_name(granularity) + " run's median over " +
                        std::to_string(judged_runs) + " executions after " + std::to_string(kTimingWarmups) +
                        " warm-up, less min(its unit's empty bracket, B), fails (a) above its chunks' summed estimate where "
                        "every chunk is calibrated; a provisional run above it is printed");
  else
    out.lines.push_back(n + ": not judged: the device validates (" + out.validation +
                        "); every figure is recorded only, since no row is timed under validation (design section 17)");
  for (std::size_t i = 0; i < first.size(); ++i) {
    if (first[i].empty) continue;
    RunVerdict d;
    d.run = first[i];
    const std::string where = n + " " + d.run.label;
    for (const RunTime* x : by[i]) {
      ++out.bracketed;
      if (x->measured_ns) d.measured_ns.push_back(*x->measured_ns);
      else ++d.unanswered, ++out.unanswered;
    }
    if (d.measured_ns.size() != judged_runs) {
      out.lines.push_back(where + ": " + std::to_string(d.unanswered) + " of " + std::to_string(judged_runs) +
                          " intervals not answered; no median");
      out.runs.push_back(std::move(d));
      continue;
    }
    ++out.compared;
    d.median_ps = median_of_ns(d.measured_ns);
    d.min_ns = *std::min_element(d.measured_ns.begin(), d.measured_ns.end());
    d.max_ns = *std::max_element(d.measured_ns.begin(), d.measured_ns.end());
    const auto em = empty_median.find(d.run.unit);
    if (em != empty_median.end()) d.empty_median_ps = em->second;
    std::string why_none;
    if (!d.empty_median_ps)
      why_none = empty_missing.count(d.run.unit) ? empty_missing[d.run.unit]
                                                 : "its unit holds no empty bracket (InstanceContext::empty_bracket)";
    // Past its Costs' swept run range, whatever else holds its verdict back or whatever its chunks' status: printed
    // beside the median and the estimate, and no (a) verdict.
    std::string past_run;
    if (d.run.swept_run && d.run.dispatches > d.run.swept_run->max)
      past_run = "outside the row's swept range (dispatches a run): " + std::to_string(d.run.dispatches) +
                 " dispatches, swept " + std::to_string(d.run.swept_run->min) + " to " +
                 std::to_string(d.run.swept_run->max);
    if (d.run.calibrated) {
      if (!options.calibrated_bracket_ns) why_none = "a Calibrated run with no calibrated bracket: B not supplied";
      if (why_none.empty() && !past_run.empty()) why_none = "outside the row's swept range (dispatches a run)";
      if (d.empty_median_ps && options.calibrated_bracket_ns)
        d.subtracted_ps = std::min(*d.empty_median_ps, *options.calibrated_bracket_ns * 1000);
    } else if (d.empty_median_ps) {
      d.subtracted_ps = *d.empty_median_ps;  // for the printed figure alone
    }
    const std::uint64_t corrected = *d.median_ps > d.subtracted_ps ? *d.median_ps - d.subtracted_ps : 0;
    d.over_estimate = run_over_estimate(*d.median_ps, d.subtracted_ps, d.run.estimate_ps);
    std::string line = where + ": median " + ns(double(*d.median_ps) / 1000.0) + " (min " + ns(double(*d.min_ns)) + ", max " +
                       ns(double(*d.max_ns)) + ", " + std::to_string(judged_runs) + " executions), empty bracket " +
                       (d.empty_median_ps ? ns(double(*d.empty_median_ps) / 1000.0) : std::string("none")) + ", B " +
                       (options.calibrated_bracket_ns ? ns(double(*options.calibrated_bracket_ns)) : std::string("none")) +
                       ", subtracted " + ns(double(d.subtracted_ps) / 1000.0) + ", corrected " + ns(double(corrected) / 1000.0) +
                       ", estimated sum " + ns(double(d.run.estimate_ps) / 1000.0) + " over " + std::to_string(d.run.chunks) +
                       " chunk" + (d.run.chunks == 1 ? "" : "s") + " (" + (d.run.calibrated ? "calibrated" : "provisional") +
                       "), sum/corrected " + ratio(double(d.run.estimate_ps), double(corrected));
    if (!d.run.outside.empty()) line += " (" + d.run.outside + ")";
    if (!d.run.clamped.empty()) line += " (" + d.run.clamped + ")";
    if (!past_run.empty()) line += " (" + past_run + ")";
    if (!d.run.calibrated) {
      if (d.over_estimate) out.calibration_findings.push_back(line + ": corrected median above its provisional sum");
      line += out.judged ? ": provisional (printed)" : ": not judged (validation)";
    } else if (!why_none.empty()) {
      d.no_verdict = why_none;
      if (out.judged) out.no_verdicts.push_back(line + ": no verdict: " + why_none);
      line += out.judged ? ": no verdict: " + why_none : ": not judged (validation)";
    } else if (out.judged && options.print_only) {
      line += ": (a) print-only (" + *options.print_only + "): " +
              (d.over_estimate ? "corrected median above its calibrated sum" : "within its calibrated sum");
      out.print_only.push_back(line);
    } else if (out.judged) {
      d.verdict = true;
      d.over_envelope = d.over_estimate;
      if (d.over_envelope) out.envelope_failures.push_back(line + ": FAIL (a), corrected median above its calibrated sum");
      line += d.over_envelope ? ": FAIL" : ": pass";
    } else {
      line += ": not judged (validation)";
    }
    out.lines.push_back(line);
    out.runs.push_back(std::move(d));
  }
  for (const auto& [heading, list] : {std::pair{"no verdict (named)", &out.no_verdicts},
                                      std::pair{"calibration findings (printed)", &out.calibration_findings}})
    if (!list->empty()) {
      out.lines.push_back(n + ": " + heading + ":");
      for (const std::string& l : *list) out.lines.push_back("  " + l);
    }
  return out;
}

}  // namespace palladion::graph::check
