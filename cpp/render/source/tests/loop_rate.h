// On-demand raw route. No instrumentation of the loop on the throughput arm.
#pragma once
#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <deque>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <map>
#include <mutex>
#include <numeric>
#include <set>
#include <sstream>
#include <stdexcept>
#include <optional>
#include <thread>
#include <utility>

#include "loop_threads.h"
#include "rate.h"
#include "palladion/gpu/export.h"
#ifdef __APPLE__
#include <CoreVideo/CoreVideo.h>
#include <IOSurface/IOSurfaceRef.h>
#include "palladion/gpu/import.h"
#endif
#include "palladion/media/loop_sinks.h"
#include "palladion/render/loop/outputs.h"
#include "palladion/render/loop/tally_view.h"
#include "palladion/render/regions/context.h"
#include "palladion/render/source/package.h"

namespace palladion::render::source::rate {

inline constexpr std::uint32_t kRing = 16;  // frames a run keeps
inline constexpr std::uint32_t kLongEnds = 500;  // frames compared at each end of the long job

// An encoder's surfaces without the encoder: each is let go as its frame is committed.
class DeviceSink final : public loop::Sink {
 public:
  DeviceSink(gpu::Device& d, const media::VideoFormat& f, std::uint32_t ring, Capture& capture, std::uint32_t bits = 8) : capture_(capture) {
    gpu::PlaneDesc plane;
    plane.kind = gpu::SlotKind::Bytes;
    plane.bytes = loop::linear_surface_bytes(f.width, f.height, bits);
    for (std::uint32_t i = 0; i < ring; ++i) {
#ifdef __APPLE__
      const void* keys[] = {kCVPixelBufferIOSurfacePropertiesKey, kCVPixelBufferMetalCompatibilityKey};
      CFDictionaryRef none = CFDictionaryCreate(nullptr, nullptr, nullptr, 0, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
      const void* values[] = {none, kCFBooleanTrue};
      CFDictionaryRef asked = CFDictionaryCreate(nullptr, keys, values, 2, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
      CVPixelBufferRef buffer = nullptr;
      CVPixelBufferCreate(nullptr, f.width, f.height, bits == 10 ? kCVPixelFormatType_420YpCbCr10BiPlanarVideoRange : kCVPixelFormatType_420YpCbCr8BiPlanarVideoRange, asked, &buffer);
      CFRelease(asked), CFRelease(none);
      if (!buffer) throw std::runtime_error("no surface: Core Video gives no buffer");
      auto x = gpu::importSurface(d, CVPixelBufferGetIOSurface(buffer), "rate ring");  // whose textures keep it
      CVPixelBufferRelease(buffer);
#else
      auto x = gpu::exportableSurface(d, {plane}, "rate ring");
#endif
      if (!x.surface) throw std::runtime_error("no surface: " + x.what);
      surfaces_.push_back(std::move(x.surface));
    }
  }
  std::uint32_t ring() const override { return std::uint32_t(surfaces_.size()); }
  std::shared_ptr<gpu::Surface> surface(std::uint32_t i) override { return surfaces_.at(i); }
  void onRelease(std::function<void(std::uint32_t)> wake) override { wake_ = std::move(wake); }
  void commit(const loop::Output& o) override {
    for (std::uint32_t k = 0; k < o.count; ++k) capture_.tick(o.position + k), ++done_;
    surfaces_.at(std::uint32_t(o.surface))->released();
    if (wake_) wake_(std::uint32_t(o.surface));
  }
  bool drain() override { return false; }
  std::uint32_t finish() override { return done_; }

 private:
  Capture& capture_;
  std::vector<std::shared_ptr<gpu::Surface>> surfaces_;
  std::function<void(std::uint32_t)> wake_;
  std::uint32_t done_ = 0;
};

// Every submission's GPU interval, by frame, for a profile. Read as the job goes: the layer keeps the last few thousand.
class GpuTimes {
 public:
  // `lines`: finish can write a line a submission.
  explicit GpuTimes(gpu::Device& device, bool lines = false) : device_(device), lines_(lines) {}
  // After the hook that is already there.
  void hook(loop::EngineOptions& options) {
    options.onSubmitted = [this, before = std::move(options.onSubmitted)](gpu::Serial serial, const auto& segments) {
      if (before) before(serial, segments);
      std::lock_guard l(m_);
      if (lines_) {
        Made& made = made_.emplace_back();
        made.handed = std::uint64_t(std::chrono::steady_clock::now().time_since_epoch() / std::chrono::nanoseconds(1));
        for (const auto& x : segments) made.of.push_back({x.pos, x.unit, x.round, x.producer});
      }
      waiting_.push_back({serial, segments.empty() ? UINT32_MAX : segments.front().pos});
      // More than a window ever holds stay unread, so a submission still running is not waited for.
      if (waiting_.size() >= 1024) read(512);
    };
  }
  void clear() {
    std::lock_guard l(m_);
    waiting_.clear(), spans_.clear(), frames_.clear(), made_.clear(), again_ = 0;
  }
  // Once the job has settled. Time covered by any interval, and between one frame's last and the next one's first:
  // negative where they overlap. `timeline`: a file that gets a line a submission: when it had been handed over, by the
  // machine's clock, from when to when it ran, by the card's (0 where the card tells nothing of it), and frame:unit:round of
  // its segments.
  void finish(const std::string& timeline = {}) {
    std::lock_guard l(m_);
    read(0);
    if (!timeline.empty()) {
      std::ofstream out(timeline);
      for (const Made& x : made_) {
        out << x.handed << ' ' << x.start << ' ' << x.end;
        for (const auto& of : x.of) out << ' ' << of.pos << ':' << of.unit << ':' << of.round << (of.producer ? "p" : "");
        out << '\n';
      }
      out.close();
      if (!out) throw std::runtime_error(timeline + ": not written");
    }
    std::sort(spans_.begin(), spans_.end());
    std::uint64_t end = 0;
    for (auto [a, b] : spans_) {
      if (b > end) busy_ += b - std::max(a, end);
      end = std::max(end, b);
    }
    std::vector<std::uint64_t> took;
    for (const auto& [pos, span] : frames_) took.push_back(span.second - span.first);
    std::sort(took.begin(), took.end());
    if (!took.empty()) frame_ = took[took.size() / 2];
    std::vector<std::int64_t> gaps;
    for (auto it = frames_.begin(); it != frames_.end(); ++it)
      if (const auto next = std::next(it); next != frames_.end())
        gaps.push_back(std::int64_t(next->second.first) - std::int64_t(it->second.second));
    if (gaps.empty()) return;
    std::sort(gaps.begin(), gaps.end());
    gap_ = gaps[gaps.size() / 2], longGap_ = gaps[gaps.size() * 9 / 10];
  }
  std::uint64_t busy() const { return busy_; }
  // Submissions whose work was made again because it did not fit.
  std::uint32_t again() const { return again_; }
  // After finish(): of the time from one frame's first submission to a later one's end, what no submission ran in, and the
  // longest stretch of it.
  std::pair<std::uint64_t, std::uint64_t> idle(std::uint32_t from, std::uint32_t to) const {
    std::uint64_t end = frames_.at(from).first, all = 0, longest = 0;
    for (const auto& [a, b] : spans_) {
      if (a >= frames_.at(to).second) break;
      if (a > end) all += a - end, longest = std::max(longest, a - end);
      end = std::max(end, b);
    }
    return {all, longest};
  }
  std::string json() const {
    return ",\"gpu_gap_ns\":{\"median\":" + std::to_string(gap_) + ",\"p90\":" + std::to_string(longGap_) +
           "},\"frame_gpu_ns\":" + std::to_string(frame_);
  }

 private:
  void read(std::size_t keep) {
    for (; waiting_.size() > keep; waiting_.pop_front()) {
      const auto [serial, pos] = waiting_.front();
      const auto c = ended(serial);
      if (lines_) {
        Made& made = made_[made_.size() - waiting_.size()];
        made.start = c.gpuStartNs, made.end = c.gpuEndNs;
      }
      // Work that did not fit in the room it was given: the engine makes the frame again with more. The device tells no time
      // of it, so it is counted, and in none of the figures.
      if (c.outcome == gpu::Outcome::Failed && c.incidents.empty()) {
        ++again_;
        continue;
      }
      // Missing (including expired) brackets invalidate a profile rather than counting as zero.
      if (c.outcome != gpu::Outcome::Completed) throw std::runtime_error("a submission failed: " + c.what);
      if (!c.gpuStartNs || c.gpuEndNs <= c.gpuStartNs) throw std::runtime_error("missing submission GPU interval");
      spans_.emplace_back(c.gpuStartNs, c.gpuEndNs);
      if (pos == UINT32_MAX) continue;  // uploads alone
      const auto [frame, first] = frames_.try_emplace(pos, spans_.back());
      if (!first) frame->second = {std::min(frame->second.first, c.gpuStartNs), std::max(frame->second.second, c.gpuEndNs)};
    }
  }
  gpu::Completion ended(gpu::Serial serial) {
    try {
      return device_.wait(serial);
    } catch (const gpu::SubmissionFailed&) {  // it has ended, so what it left is told at once
      gpu::Completion c;
      device_.onComplete(serial, [&c](const gpu::Completion& x) { c = x; });
      return c;
    }
  }
  struct Made {
    struct Segment {
      std::uint32_t pos, unit, round;
      bool producer;
    };
    std::uint64_t handed = 0, start = 0, end = 0;
    std::vector<Segment> of;
  };
  gpu::Device& device_;
  const bool lines_;
  std::mutex m_;
  std::deque<std::pair<gpu::Serial, std::uint32_t>> waiting_;
  std::vector<Made> made_;  // with lines_: every submission since the last clear; the last of them are those that wait
  std::vector<std::pair<std::uint64_t, std::uint64_t>> spans_;
  std::map<std::uint32_t, std::pair<std::uint64_t, std::uint64_t>> frames_;
  std::uint64_t busy_ = 0, frame_ = 0;  // frame_: the median from a frame's first start to its last end
  std::uint32_t again_ = 0;
  std::int64_t gap_ = 0, longGap_ = 0;
};

// GPU time by node, from the graph's own timestamps (its tuning `timed`, which runs each unit in program order, so the
// total is not a production frame's), beside what the rules estimate for the node's passes (their Costs, summed). The
// unit with the output is named by its passes' labels; one that publishes a product has only that product's node in it.
class PassTimes {
 public:
  // `waits`: how many submissions may wait to be read. The layer forgets the oldest stamps, so where every dispatch is
  // timed (graph::InstanceContext::time_each_dispatch), which makes many, it is few.
  explicit PassTimes(gpu::Device& device, std::size_t waits = 256) : device_(device), waits_(waits) {}
  // After the other hooks, which it calls.
  void hook(loop::EngineOptions& options) {
    options.onInstance = [this, before = std::move(options.onInstance)](loop::JobId job, std::uint32_t pos, bool retry,
                                                                        const graph::Instance& instance) {
      if (before) before(job, pos, retry, instance);
      std::vector<std::vector<Bracket>> units;
      for (const auto& unit : instance.units) units.push_back(brackets(unit));
      std::lock_guard l(m_);
      made_[{job, pos}] = std::move(units);  // a retry's, once there is one: only its units are submitted after it
    };
    options.onSubmitted = [this, before = std::move(options.onSubmitted)](gpu::Serial serial, const auto& segments) {
      if (before) before(serial, segments);
      std::lock_guard l(m_);
      for (const auto& s : segments)
        if (!s.segment) waiting_.push_back({serial, s.pos, s.recording, made_.at({s.job, s.pos}).at(s.unit)});
      if (waiting_.size() >= waits_) read(waits_ / 2);
    };
  }
  void clear() {
    std::lock_guard l(m_);
    made_.clear(), waiting_.clear(), spent_.clear();
  }
  // Once settled: per node, each frame's nanoseconds and its rules' estimate, 0 where it did not run.
  std::string json(std::uint32_t count) {
    std::lock_guard l(m_);
    read(0);
    if (spent_.empty()) throw std::runtime_error("no node was timed");
    return list("node_ns", count, [](const Spent& s) { return s.ns; }) +
           list("node_estimate_ns", count, [](const Spent& s) { return s.estimate_ps / 1000; });
  }
  // Once settled: by name, without its nodes' numbers, a frame's mean microseconds and how many were timed in it.
  std::string sums(std::uint32_t count) {
    std::lock_guard l(m_);
    read(0);
    std::map<std::string, std::pair<double, std::uint64_t>> by;
    for (const auto& [name, frames] : spent_) {
      std::string kind;
      for (std::size_t i = 0; i < name.size(); ++i)
        if (name[i] != '#') kind += name[i];
        else while (i + 1 < name.size() && name[i + 1] >= '0' && name[i + 1] <= '9') ++i;
      for (const auto& [_, x] : frames) by[kind].first += double(x.ns), ++by[kind].second;
    }
    if (by.empty()) throw std::runtime_error("no node was timed");
    std::ostringstream out;
    const char* comma = ",\"pass_us\":{";
    for (const auto& [name, v] : by)
      out << std::exchange(comma, ",") << std::quoted(name) << ":[" << v.first / count / 1000 << ',' << double(v.second) / count << ']';
    return out.str() + "}";
  }

 private:
  struct Bracket {
    std::uint32_t open = 0, close = 0;
    std::string name;
    std::uint64_t estimate_ps = 0;
  };
  struct Waiting {
    gpu::Serial serial;
    std::uint32_t pos;
    std::shared_ptr<gpu::Recording> recording;
    std::vector<Bracket> brackets;
  };
  struct Spent {
    std::uint64_t ns = 0, estimate_ps = 0;
  };
  static std::vector<Bracket> brackets(const graph::Unit& unit) {
    std::vector<Bracket> found;
    std::optional<Bracket> open;
    for (std::uint32_t p = 0; p < unit.passes.size(); ++p) {
      const auto& site = unit.passes[p];
      if (site.kind == graph::PassSite::Kind::Work && open) {
        if (open->name.empty())
          open->name = unit.kind == graph::Unit::Kind::Producer ? "published product" : unit.labels.passes.at(p);
        open->estimate_ps += site.estimate_ps;
      } else if (site.kind == graph::PassSite::Kind::Timestamp) {
        if (open) open->close = p, found.push_back(*std::exchange(open, std::nullopt));
        else open.emplace().open = p;
      }
    }
    return found;
  }
  std::string list(const char* key, std::uint32_t count, auto value) const {
    std::string out = std::string(",\"") + key + "\":{";
    for (const auto& [name, frames] : spent_) {
      if (out.back() != '{') out += ',';
      out += "\"" + name + "\":[";
      for (std::uint32_t i = 0; i < count; ++i) {
        const auto it = frames.find(i);
        out += (i ? "," : "") + std::to_string(it == frames.end() ? 0 : value(it->second));
      }
      out += ']';
    }
    return out + "}";
  }
  void read(std::size_t keep) {
    for (; waiting_.size() > keep; waiting_.pop_front()) {
      auto& w = waiting_.front();
      // One whose pools were too small is rejected and drawn again, while a scene is new: that frame's passes are counted then.
      try {
        device_.wait(w.serial);
      } catch (const gpu::SubmissionFailed&) {
        failed_ = true;
        continue;
      }
      for (const auto& b : w.brackets) {
        const auto from = w.recording->timestamp(b.open), to = w.recording->timestamp(b.close);
        if (!from || !to || *from == gpu::kTimestampNotYet || *to == gpu::kTimestampNotYet || *to < *from) {
          if (failed_) continue;  // of a frame that was drawn again
          throw std::runtime_error("position " + std::to_string(w.pos) + ", " + b.name + ": a node's timestamps are missing, or its "
                                   "closing one is before its opening one");
        }
        auto& spent = spent_[b.name][w.pos];
        spent.ns += *to - *from, spent.estimate_ps += b.estimate_ps;
      }
    }
  }

  gpu::Device& device_;
  const std::size_t waits_;
  std::mutex m_;
  std::map<std::pair<loop::JobId, std::uint32_t>, std::vector<std::vector<Bracket>>> made_;  // by unit
  bool failed_ = false;  // a submission has
  std::deque<Waiting> waiting_;
  std::map<std::string, std::map<std::uint32_t, Spent>> spent_;
};

// For PassTimes: the preset with the graph's node timestamps on.
inline void time_nodes(schema::PresetT& preset) {
  auto timed = std::make_unique<schema::TuningEntryT>();
  timed->name = "timed", timed->value = 1;
  if (!preset.tuning) preset.tuning = std::make_unique<schema::TuningT>();
  preset.tuning->entries.push_back(std::move(timed));
}

// What the frames of one job were made of, read through the engine's test hooks. Only in the
// untimed verify and the separate profile: a rate run installs none of it.
class Facts {
 public:
  Facts(gpu::Device& device, loop::EngineOptions& options) : device_(device) {
    // The production choice, returned unchanged: this hook is where the loop shows the unit that holds the output.
    // The loop calls the next one straight after on the same thread, with the attempt. A recording the layer refused
    // is made again, so an attempt keeps its last.
    options.heldSlotOf = [this](const graph::Unit& unit, std::uint32_t chosen) {
      std::lock_guard l(m_);
      shown_[std::this_thread::get_id()] = Output{unit.recycling.views, folds(unit), unit.recycling.declined, needed(unit)};
      return chosen;
    };
    options.onOutputSlots = [this](loop::AttemptId att, std::uint32_t round, const auto&) {
      std::lock_guard l(m_);
      const auto shown = shown_.extract(std::this_thread::get_id());
      if (!round && shown) outputs_[att] = std::move(shown.mapped());  // later rounds rerun part of the frame
    };
    options.onSubmitted = [this](gpu::Serial, const std::vector<loop::SubmittedSegment>& segments) {
      std::uint32_t live = 0;
      std::uint64_t estimate = 0, granted = 0;
      engine_->read([&](const loop::Core& core) {
        live = core.liveAttempts();
        for (const auto& [req, grant] : core.ledger().grants)
          if (!grant.debt) estimate += grant.estimate, ++granted;
      });
      std::lock_guard l(m_);
      estimates_ += estimate, granted_ += granted;
      for (const auto& s : segments)
        if (!s.round) units_[s.pos][s.att].insert(s.unit);
      live_ = std::max(live_, live);
      ++submissions_, liveSum_ += live;
      frame_ = std::max(frame_, device_.frameBudget().used());
      derived_ = std::max(derived_, device_.derivedBudget().used());
    };
  }
  void attach(loop::Engine& engine) { engine_ = &engine; }
  void clear() {
    std::lock_guard l(m_);
    units_.clear(), shown_.clear(), outputs_.clear();
    live_ = 0;
    submissions_ = liveSum_ = frame_ = derived_ = estimates_ = granted_ = 0;
  }
  std::uint64_t peakFrame() const { return frame_; }
  std::string json(std::uint32_t count, std::uint64_t alone, bool surface = false) const {
    std::size_t fewest = SIZE_MAX, most = 0;
    std::uint32_t leastViews = UINT32_MAX, mostViews = 0, leastFolds = UINT32_MAX, mostFolds = 0;
    std::uint32_t stepwise = UINT32_MAX;  // the fewest views recycled by a frame that folds in several passes
    std::string declined;
    std::map<std::string, std::uint64_t> verdicts;
    for (const auto& [pos, attempts] : units_) {
      const auto& [att, units] = *attempts.rbegin();  // the latest submitted attempt: the one that delivered
      fewest = std::min(fewest, units.size()), most = std::max(most, units.size());
      const auto output = outputs_.find(att);
      if (output == outputs_.end() && surface) continue;  // no slot of the frame's
      if (output == outputs_.end()) throw std::runtime_error("a delivered frame's output unit was not observed");
      leastViews = std::min(leastViews, output->second.views), mostViews = std::max(mostViews, output->second.views);
      leastFolds = std::min(leastFolds, output->second.folds), mostFolds = std::max(mostFolds, output->second.folds);
      if (output->second.folds > 1) stepwise = std::min(stepwise, output->second.views);
      if (declined.empty()) declined = output->second.declined;
      for (const auto& [verdict, n] : output->second.needed) verdicts[verdict] += n;
    }
    if (units_.size() != count) throw std::runtime_error("a delivered frame was not observed");
    std::ostringstream o;
    o << ",\"units\":[" << fewest << ',' << most << "],\"recycled_views\":[" << leastViews << ',' << mostViews
      << "],\"fold_passes\":[" << leastFolds << ',' << mostFolds
      << "],\"stepwise_recycled\":" << (stepwise == UINT32_MAX ? "null" : std::to_string(stepwise)) << ",\"recycling_declined\":" << std::quoted(declined) << ",\"needed\":{";
    const char* comma = "";
    for (const auto& [verdict, n] : verdicts) o << std::exchange(comma, ",") << std::quoted(verdict) << ':' << n;
    o << "},\"live_frames\":{\"peak\":" << live_ << ",\"mean\":" << double(liveSum_) / double(submissions_)
      << "},\"frame_bytes_at_submission\":" << frame_ << ",\"store_bytes_at_submission\":" << derived_
      << ",\"one_frame_bytes\":" << alone << ",\"frame_budget_bytes\":" << device_.frameBudget().limit()
      << ",\"estimated_unit_ns\":" << (granted_ ? estimates_ / granted_ : 0);
    return o.str();
  }

 private:
  // #636's graph work adds Unit::needed; an older build reports no verdicts.
  template <class Unit>
  static std::map<std::string, std::uint64_t> needed(const Unit& unit) {
    std::map<std::string, std::uint64_t> verdicts;
    if constexpr (requires { unit.needed; })
      for (const auto& in : unit.needed) ++verdicts[name(in.verdict)];
    return verdicts;
  }
  // The passes in which the composite adds up the shutter steps' views: one a step, or one for several steps. A pass
  // cut into row bands counts once.
  static std::uint32_t folds(const graph::Unit& unit) {
    std::set<std::string> found;
    for (const auto& label : unit.labels.passes)
      if (const auto at = label.find("compose."); at != std::string::npos)
        found.insert(label.substr(at, label.find_first_not_of("0123456789", at + 8) - at));
    return std::uint32_t(found.size());
  }
  struct Output {
    std::uint32_t views = 0, folds = 0;
    std::string declined;
    std::map<std::string, std::uint64_t> needed;
  };

  gpu::Device& device_;
  loop::Engine* engine_ = nullptr;
  std::mutex m_;
  std::map<std::uint32_t, std::map<loop::AttemptId, std::set<std::uint32_t>>> units_;
  std::map<std::thread::id, Output> shown_;
  std::map<loop::AttemptId, Output> outputs_;
  std::uint32_t live_ = 0;
  std::uint64_t submissions_ = 0, liveSum_ = 0, frame_ = 0, derived_ = 0;
  std::uint64_t estimates_ = 0, granted_ = 0;  // the queue's: each unit on it, at every submission
};

// CPU time of the engine's own threads. Linux only; for the long job. They are the threads the warm-up and the
// measured job's first frame left alive that were not there before the engine; every sample reads the same ones.
class EngineThreads {
 public:
  EngineThreads() : before_(alive()) {
    if (before_.empty()) throw std::runtime_error("the long job needs Linux's per-thread clocks");
  }
  std::uint64_t ns() {
    if (ours_.empty()) {
      for (const auto& id : alive())
        if (!before_.contains(id)) ours_.insert(id);
      std::cerr << "engine threads sampled: " << ours_.size() << '\n';
    }
    std::uint64_t total = 0;
    for (const auto& id : ours_) {
      std::uint64_t t = 0;
      if (!(std::ifstream("/proc/self/task/" + id + "/schedstat") >> t)) return 0;  // lost: rate.py refuses the row
      total += t;
    }
    return total;
  }

 private:
  static std::set<std::string> alive() {
    std::set<std::string> ids;
    std::error_code absent;
    for (const auto& task : std::filesystem::directory_iterator("/proc/self/task", absent))
      ids.insert(task.path().filename().string());
    return ids;
  }
  std::set<std::string> before_, ours_;
};

inline void run(gpu::Device& device, loop::EngineJob base, const std::shared_ptr<const scene::OpenedScene>& scene,
                std::uint32_t first, const media::VideoFormat& format, const std::filesystem::path& output,
                std::string_view asked, std::string_view arm, std::uint32_t pool,
                std::uint32_t window, std::uint32_t queueMs, std::uint32_t ahead) {
  const bool passes = asked == "passes";  // a profile that also times every node, and so runs in another order
  const std::string_view mode = passes ? "profile" : asked;
  // Twice what a job holds at once, so that no measured frame is the first to ask for its memory.
  const std::uint32_t warm = std::max(6u, 2 * window);
  if (first < warm) throw std::invalid_argument("need " + std::to_string(warm) + " preceding warm frames");
  const auto count = base.spec.streams.at(0).positions;
  const bool surface = arm.starts_with("surface");
  const bool wide = base.preset->table.settings->output_transform != "sRGB";  // an output of 10 bits, in surfaces alone
  auto workers = std::make_shared<SceneWorkers>(scene);
  loop::EngineOptions options;
  options.poolThreads = pool;
  options.core.tq = std::uint64_t(queueMs) * 1'000'000;
  options.mastersAhead = ahead;
  std::optional<Facts> facts;
  if (mode == "verify" || mode == "profile") facts.emplace(device, options);
  std::optional<GpuTimes> gpu;
  if (mode == "profile") gpu.emplace(device), gpu->hook(options);
  std::optional<PassTimes> nodes;
  if (passes) nodes.emplace(device), nodes->hook(options);
  std::optional<EngineThreads> threads;
  if (mode == "long") threads.emplace();
  std::vector<std::uint64_t> cpuAt;  // the long job's: as its first and last 500 frames begin and end
  LoopThreads names;
  Used used;
  loop::Engine engine(device, options);
  names.engine_made(engine.poolThreads());
  if (facts) facts->attach(engine);
  auto source = [&](std::uint32_t start, std::uint32_t n) {
    std::vector<std::int64_t> frames(n);
    std::iota(frames.begin(), frames.end(), std::int64_t(start));
    return std::make_shared<PackageSource>(workers, std::move(frames), base.registry, base.preset, engine.residents(),
        graph::TodayRoots{{wide ? graph::OutputKind::Surface10 : surface ? graph::OutputKind::Surface : graph::OutputKind::Rgba8}, false, false, arm.ends_with("2") || arm.ends_with("views2-"), arm.ends_with("lit"),
                          {arm.ends_with("given2") ? 1u : 0u, 1}}, arm == "regions" ? ViewBounds::Swept : ViewBounds::Whole,
        Positions::Frames);
  };
  {
    auto preload = source(first - warm, warm + count);
    std::uint32_t local = 0, single = 0;
    for (std::uint32_t i = 0; i < warm + count; ++i) {
      auto frame = preload->describe(0, i);
      if (!frame->refusal.empty()) throw std::runtime_error(frame->refusal);
      if (i >= warm) {
        local += frame->contexts[0]->local();
        single += frame->contexts[0]->single_run();
      }
    }
    std::cerr << arm << " preflight: " << count << " frames, local folds=" << local
              << " single-run folds=" << single << '\n';
  }
  auto submit = [&](std::uint32_t id, std::uint32_t start, std::uint32_t n, Capture& capture, std::uint32_t inFlight) {
    loop::EngineJob job = base;
    job.spec.id = id;
    job.spec.window = inFlight;
    job.spec.streams.at(0).positions = n;
    job.source = source(start, n);
    media::LoopRawSinkOptions raw;
    raw.format = format;
    if (threads)
      raw.deliver = [&, n](auto pos, auto bytes) {
        if (n == count && (pos == 0 || pos == kLongEnds || pos == n - 1 - kLongEnds || pos == n - 1))
          cpuAt.push_back(threads->ns());
        return capture.deliver(pos, bytes);
      };
    else
      raw.deliver = [&capture](auto pos, auto bytes) {
        if (!pos) name_this_thread("stream");
        return capture.deliver(pos, bytes);
      };
    std::string why;
    std::shared_ptr<loop::Sink> sink;
    if (surface) sink = std::make_shared<DeviceSink>(device, format, inFlight + 4, capture, wide ? 10 : 8);
    else sink = media::createLoopRawSink(raw, &why);
    if (!sink) throw std::runtime_error(why);
    job.sinks.push_back(sink);
    if (id == 2) require_counting(), used.start();
    capture.start();
    engine.add(std::move(job));
    // The job ends once its sink has finished: stop the clocks there, not at settle's 1 ms poll.
    // Settle before anything can throw, so the engine is never torn down with callbacks outstanding.
    const bool ended = engine.wait(id, std::chrono::seconds(300));
    capture.stop();
    if (id == 2) used.stop();
    if (!ended || !engine.settle(std::chrono::seconds(300))) {
      std::cerr << "rate job did not end and settle; no rate recorded\n";
      std::_Exit(2);
    }
    if (engine.failure(id) != loop::Failure::None) throw std::runtime_error(engine.failureText(id));
    capture.check();
    if (device.errorCount() || sink->finish() != n) throw std::runtime_error("unclean raw delivery");
  };
  auto counts = [&] {
    loop::CoreCounters c;
    engine.read([&](const loop::Core& core) { c = loop::counters(core); });
    return c;
  };
  Capture measured(count, format.width, format.height, mode != "verify", kRing);
  Capture priming(warm, format.width, format.height, false);
  submit(1, first - warm, warm, priming, window);
  // One frame by itself, after one that teaches the capacities: what a frame is charged with no other in flight.
  std::uint64_t alone = 0;
  if (mode == "verify" && first >= warm + 2) {
    for (std::uint32_t k : {2u, 1u}) {
      Capture one(1, format.width, format.height, false);
      facts->clear();
      submit(2 + k, first - warm - k, 1, one, 1);
    }
    alone = facts->peakFrame();
  }
  const auto before = counts();
  if (facts) facts->clear();
  if (gpu) gpu->clear();
  if (nodes) nodes->clear();
  submit(2, first, count, measured, window);
  const auto after = counts();
  if (after.loadPauses) throw std::runtime_error("load guard interrupted measurement");
  std::string extra = used.json() + ",\"queue_ms\":" + std::to_string(queueMs) + ",\"ahead\":" + std::to_string(ahead);
  if (facts) extra += facts->json(count, alone, surface);
  if (gpu) gpu->finish(), extra += gpu->json();
  if (nodes) extra += nodes->json(count);
  if (threads) {
    if (cpuAt.size() != 4) throw std::runtime_error("missing engine CPU samples");
    std::ostringstream o;
    o << ",\"engine_cpu_ns\":[" << cpuAt[0] << ',' << cpuAt[1] << ',' << cpuAt[2] << ',' << cpuAt[3] << ']';
    extra += o.str();
  }
  measured.write(output, mode, arm, scene->package_hash().hex(), device.facts().adapter, window, engine.poolThreads(),
                 gpu ? gpu->busy() : 0, after.retries - before.retries, extra);
}

}  // namespace palladion::render::source::rate
