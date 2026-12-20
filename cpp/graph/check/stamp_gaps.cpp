// GraphCost.StampGaps's arm (stamp_gaps.h).
#include "stamp_gaps.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "palladion/graph/check/dispatch_timing.h"

namespace palladion::graph::check {

std::string commit_mapping_error(std::uint32_t stamps, std::size_t commits) {
  if (commits == stamps || commits == std::size_t(stamps) + 1) return {};
  return std::to_string(commits) + " commits for " + std::to_string(stamps) + " timestamps (Metal ends a commit at each: " +
         std::to_string(stamps) + " or " + std::to_string(stamps + 1) + ")";
}

CommitGap commit_gap(const std::vector<std::pair<double, double>>& times, std::uint32_t open) {
  CommitGap g;
  const std::size_t c = std::size_t(open) + 1;
  if (c >= times.size()) return g;
  const auto ns = [](double a, double b) { return std::int64_t(std::llround((b - a) * 1e9)); };
  const auto& [start, end] = times[c];
  if (start > 0 && end > 0) g.commit_ns = ns(start, end);
  if (start > 0 && times[c - 1].second > 0) g.idle_ns = ns(times[c - 1].second, start);
  return g;
}

namespace {

std::string opt(const std::optional<std::int64_t>& v) { return v ? std::to_string(*v) : "na"; }
std::string opt(const std::optional<std::uint64_t>& v) { return v ? std::to_string(*v) : "na"; }

/// One execution's submissions: serial, timestamps and commit times, in submission order (the run's one unit).
struct Submissions {
  std::vector<gpu::Serial> serials;
  std::vector<std::vector<std::pair<double, double>>> times;
};

/// The exec with its waited Completions read through a hook that keeps each submission's commit times.
Exec hooked(const Exec& ex, const CommitTimes& commit_times, Submissions* out) {
  Exec h = ex;
  gpu::Device* d = ex.device;
  h.completion = [d, commit_times, out](gpu::Serial s) {
    gpu::Completion c = d->wait(s);
    out->serials.push_back(s);
    out->times.push_back(commit_times ? commit_times(s) : std::vector<std::pair<double, double>>{});
    return c;
  };
  return h;
}

struct Arm {
  const StampGapsConfig& cfg;
  const CommitTimes& commit_times;
  std::string validation;  // "off", or "on (...)"
  bool measured = false;
  std::uint64_t stamps_before = 0;  // every timestamp this arm's submissions asked for, before the current execution
  bool any_times = false, missing_times = false;

  /// The submission lines and the stamp-to-commit mapping check.
  void submissions(const std::string& head, const std::vector<std::uint32_t>& stamps, const Submissions& s) {
    EXPECT_EQ(s.serials.size(), stamps.size()) << head << ": a waited Completion per segment";
    for (std::size_t k = 0; k < s.serials.size() && k < stamps.size(); ++k) {
      const auto& t = s.times[k];
      if (t.empty()) {
        missing_times = true;
      } else {
        any_times = true;
        EXPECT_EQ(commit_mapping_error(stamps[k], t.size()), "") << head << " submission " << k;
      }
      std::printf("stampgaps %s submission=%zu serial=%llu stamps=%u commits=%s validation=%s\n", head.c_str(), k,
                  (unsigned long long)s.serials[k], stamps[k], t.empty() ? "na" : std::to_string(t.size()).c_str(),
                  validation.c_str());
    }
    for (std::uint32_t n : stamps) stamps_before += n;
  }

  /// One execution of a chain bracketed per dispatch.
  void each(const ChunkKernels& k, const ChunkRun& c, const std::string& chain, std::uint32_t repeat) {
    const std::string head = "chain=" + chain + " repeat=" + std::to_string(repeat) + " warmup=" + (repeat < kTimingWarmups ? "1" : "0");
    std::string e;
    Run r = chunk_run(k, c, "stampgaps." + chain, ChunkBrackets::Each, &e);
    ASSERT_TRUE(r.build) << e;
    Submissions subs;
    const Exec ex = hooked(k.exec, commit_times, &subs);
    struct Row {
      DispatchTime t;
      std::string kind;
      std::int64_t chunk = -1;
      std::uint32_t segment = 0, open = 0;
    };
    std::vector<Row> rows;
    std::vector<std::uint32_t> stamps;
    r.waited = [&](const gpu::Device& d, const Instance& I, std::uint32_t ui, const gpu::Recording& rec) {
      const Unit& u = I.units[ui];
      const std::vector<StampSite> sites = stamp_sites(u);
      stamps = segment_stamps(u);
      const DispatchTimes t = dispatch_times(d, I, ui, rec, r.name);
      EXPECT_EQ(t.error, "") << head;
      std::int64_t chunk = 0;
      for (const DispatchTime& x : t.dispatches) {
        Row row{x, "", -1, 0, 0};
        const std::string impl = x.work < I.works.size() ? I.works[x.work].implementation : "";
        row.kind = impl == k.stage.kind ? "chunk" : impl.empty() ? "unknown" : impl.substr(impl.rfind('.') + 1);
        if (row.kind == "chunk") row.chunk = chunk++;
        if (x.pass > 0 && x.pass - 1 < sites.size() && sites[x.pass - 1].ordinal >= 0) {
          row.segment = sites[x.pass - 1].segment;
          row.open = std::uint32_t(sites[x.pass - 1].ordinal);
          EXPECT_TRUE(x.pass + 1 < sites.size() && sites[x.pass + 1].segment == row.segment) << head << " " << x.label << ": its two stamps in one submission";
        } else {
          ADD_FAILURE() << head << " " << x.label << ": no opening stamp of its own";
        }
        rows.push_back(std::move(row));
      }
    };
    const Outcome o = execute(ex, r);
    ASSERT_EQ(o.error, "") << head;
    EXPECT_EQ(chunk_structure(o, c), "") << head;
    EXPECT_EQ(stamps.size(), 1u) << head << ": one recording, one submission, so positions count from 0";
    for (std::size_t i = 0; i < rows.size(); ++i) {
      const Row& x = rows[i];
      // Every bracket answered and valid (dispatch_times gives none for a stamp missing, pending, or a pair reversed or
      // zero-length: take.h, stampInterval).
      EXPECT_TRUE(x.t.measured_ns.has_value()) << head << " index " << i << " " << x.t.label << ": no interval";
      CommitGap g;
      if (x.segment < subs.times.size()) {
        if (!subs.times[x.segment].empty() && std::size_t(x.open) + 1 >= subs.times[x.segment].size())
          ADD_FAILURE() << head << " index " << i << ": its commit " << x.open + 1 << " is past the submission's "
                        << subs.times[x.segment].size();
        g = commit_gap(subs.times[x.segment], x.open);
      }
      std::uint64_t rec_stamp = x.open;
      for (std::uint32_t s = 0; s < x.segment && s < stamps.size(); ++s) rec_stamp += stamps[s];
      const unsigned long long serial = x.segment < subs.serials.size() ? (unsigned long long)subs.serials[x.segment] : 0ull;
      std::printf("stampgaps %s index=%zu serial=%llu commit=%u rec_stamp=%llu kind=%s chunk=%s submission=%u stamp=%u "
                  "stamp_seq=%llu bracket_ns=%s idle_ns=%s commit_ns=%s validation=%s room_waits=%llu\n",
                  head.c_str(), i, serial, x.open + 1, (unsigned long long)rec_stamp, x.kind.c_str(),
                  x.chunk >= 0 ? std::to_string(x.chunk).c_str() : "na", x.segment, x.open,
                  (unsigned long long)(stamps_before + rec_stamp), opt(x.t.measured_ns).c_str(), opt(g.idle_ns).c_str(),
                  opt(g.commit_ns).c_str(), validation.c_str(), (unsigned long long)o.room_waits);
    }
    submissions(head, stamps, subs);
  }

  /// One execution of the stamp-free chain: K chunks in one bracket. Returns the bracket.
  std::optional<std::uint64_t> once(const ChunkKernels& k, const ChunkRun& c, const std::string& chain, std::uint32_t repeat,
                                    bool print) {
    const std::string head = "chain=" + chain + " repeat=" + std::to_string(repeat) + " warmup=" + (repeat < kTimingWarmups ? "1" : "0");
    Submissions subs;
    ChunkKernels h = k;
    h.exec = hooked(k.exec, commit_times, &subs);
    const ChunkTiming t = time_chunks(h, c, "stampgaps." + chain);
    EXPECT_EQ(t.error, "") << head;
    if (!t.error.empty()) return std::nullopt;
    EXPECT_TRUE(t.bracket_ns.has_value()) << head << ": the run's bracket was not answered";
    CommitGap g;
    if (t.segment < subs.times.size()) g = commit_gap(subs.times[t.segment], t.open_stamp);
    std::uint64_t rec_stamp = t.open_stamp;
    for (std::uint32_t s = 0; s < t.segment && s < t.stamps.size(); ++s) rec_stamp += t.stamps[s];
    const unsigned long long serial = t.segment < subs.serials.size() ? (unsigned long long)subs.serials[t.segment] : 0ull;
    if (print) {
      char per[32] = "na";
      if (t.bracket_ns) std::snprintf(per, sizeof per, "%.1f", double(*t.bracket_ns) / c.chunks);
      std::printf("stampgaps %s index=na serial=%llu commit=%u rec_stamp=%llu chunks=%u submission=%u stamp=%u stamp_seq=%llu "
                  "bracket_ns=%s per_chunk_ns=%s idle_ns=%s commit_ns=%s validation=%s room_waits=%llu\n",
                  head.c_str(), serial, t.open_stamp + 1, (unsigned long long)rec_stamp, c.chunks, t.segment, t.open_stamp,
                  (unsigned long long)(stamps_before + rec_stamp),
                  opt(t.bracket_ns).c_str(), per, opt(g.idle_ns).c_str(), opt(g.commit_ns).c_str(), validation.c_str(),
                  (unsigned long long)t.outcome.room_waits);
      submissions(head, t.stamps, subs);
    } else {
      for (std::uint32_t n : t.stamps) stamps_before += n;
    }
    return t.bracket_ns;
  }
};

}  // namespace

void stamp_gaps_arm(const Exec& base, const StampGapsConfig& cfg, const CommitTimes& commit_times) {
  gpu::Device& dev = *base.device;
  ASSERT_TRUE(dev.facts().timestamps) << "stampgaps: the device reports no timestamps; nothing to bracket";
  const gpu::ValidationState v = dev.validationState();
  Arm arm{cfg, commit_times, {}};
  arm.validation = v.on() ? std::string("on") : std::string("off");
  arm.measured = !v.on() && base.kernels;
  std::string e;
  const ChunkKernels k = chunk_kernels(base, cfg.stage, cfg.chunks, &e);
  ASSERT_TRUE(k.exec.pipelines) << e;
  if (!arm.measured)
    std::printf("stampgaps: not a measurement (%s): every figure is printed for the integrity checks; nothing is judged\n",
                v.on() ? ("the device validates: API " + std::string(v.api ? "on" : "off") + ", shader " +
                          (v.shader ? "on" : "off") + (v.detail.empty() ? "" : ", " + v.detail)).c_str()
                       : "the device runs no kernels");

  const ChunkRun shortc{cfg.chunks, cfg.short_width, cfg.short_rows};
  ChunkRun control{cfg.chunks, cfg.control_width, cfg.control_rows};
  const std::uint32_t most_rows = std::max<std::uint32_t>(
      1, std::min<std::uint64_t>(chunk_rows_ceiling(k, control.width),
                                 cfg.max_pixels / (std::uint64_t(control.width) * control.chunks)));
  control.rows = std::min(control.rows, most_rows);
  // The control's extent: where the device measures, the guess scaled once by a stamp-free probe at it (one warm-up,
  // three timed, the median per chunk) so a chunk takes about control_target_ns; else the guess.
  if (arm.measured) {
    std::vector<std::uint64_t> per;
    for (std::uint32_t i = 0; i < 4; ++i)
      if (const auto b = arm.once(k, control, "probe", i, false); b && i > 0) per.push_back(*b / control.chunks);
    ASSERT_EQ(per.size(), 3u) << "stampgaps: the control's probe was not timed";
    std::sort(per.begin(), per.end());
    const std::uint64_t guess = control.rows;
    if (per[1] > 0)
      control.rows = std::uint32_t(std::clamp<double>(
          std::round(double(guess) * double(cfg.control_target_ns) / double(per[1])), 1.0, double(most_rows)));
    std::printf("stampgaps calibration probe_rows=%llu probe_per_chunk_ns=%llu target_ns=%llu control_rows=%u%s\n",
                (unsigned long long)guess, (unsigned long long)per[1], (unsigned long long)cfg.control_target_ns,
                control.rows, control.rows == most_rows ? " (at the most rows the raster cap and the bound allow)" : "");
  }
  const std::vector<std::pair<std::string, ChunkRun>> chains{{"short", shortc}, {"control", control}, {"stampfree", shortc}};
  for (const auto& [name, c] : chains)
    std::printf("stampgaps config chain=%s kernel=%s radius=%u chunks=%u width=%u rows=%u raster=%ux%u dispatch_ns=%llu "
                "texel_ps=%llu brackets=%s repeats=%zu warmups=%zu validation=%s\n",
                name.c_str(), k.stage.kind.c_str(), k.stage.radius, c.chunks, c.width, c.rows, c.width, c.height(),
                (unsigned long long)chunk_bound_ns(k, c.width, c.rows), (unsigned long long)k.texel_ps,
                name == "stampfree" ? "once" : "each", kTimingRepeats, kTimingWarmups, arm.validation.c_str());
  // The chains interleaved, one execution each a round: drift in the sitting falls on all three alike.
  for (std::uint32_t i = 0; i < kTimingWarmups + kTimingRepeats; ++i) {
    arm.each(k, shortc, "short", i);
    arm.each(k, control, "control", i);
    arm.once(k, shortc, "stampfree", i, true);
  }
  if (cfg.require_commit_times)
    EXPECT_FALSE(arm.missing_times) << "stampgaps: a submission without its commits' times on a backend that keeps them";
  std::printf("stampgaps done commit_times=%s measurement=%s\n",
              arm.any_times ? (arm.missing_times ? "partial" : "every submission") : "none on this device",
              arm.measured ? "yes" : "no");
}

}  // namespace palladion::graph::check
