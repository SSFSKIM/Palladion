// Scratch: when each picture of an encoded film passed each stage. N5_TIMELINE names the file.
#pragma once
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <mutex>
#include <vector>

#include "loop_rate.h"

namespace palladion::render::source::rate {

class Timeline {
 public:
  explicit Timeline(gpu::Device& d) : device_(d) {}
  static bool wanted() { return std::getenv("N5_TIMELINE") != nullptr; }
  static std::uint32_t part() { const char* p = std::getenv("N5_PART"); return p ? std::uint32_t(std::atoi(p)) : 0; }
  void hook(loop::EngineOptions& o, loop::JobId job) {
    o.onInstance = [this, job](loop::JobId j, std::uint32_t pos, bool, const graph::Instance&) { if (j == job) mark("instance", pos); };
    o.onSubmitted = [this, job](gpu::Serial s, const auto& segments) {
      std::lock_guard l(m_);
      const auto t = now();
      for (const auto& g : segments) if (g.job == job) rows_.push_back({"submit", g.pos, t});
      if (!segments.empty() && segments.front().job == job) serials_.push_back({s, segments.front().pos});
    };
  }
  static std::uint64_t now() { return std::uint64_t(std::chrono::steady_clock::now().time_since_epoch().count()); }
  void mark(const char* what, std::uint32_t pos) {
    const auto t = now();
    std::lock_guard l(m_);
    rows_.push_back({what, pos, t});
  }
  void write() {
    std::FILE* f = std::fopen(std::getenv("N5_TIMELINE"), "w");
    for (const auto& r : rows_) std::fprintf(f, "%s %u %llu\n", r.what, r.pos, (unsigned long long)r.t);
    for (const auto& [s, pos] : serials_) {
      const auto c = device_.wait(s);
      std::fprintf(f, "gpu_start %u %llu\ngpu_end %u %llu\n", pos, (unsigned long long)c.gpuStartNs, pos, (unsigned long long)c.gpuEndNs);
    }
    std::fclose(f);
  }
  struct Source final : loop::JobSource {
    Source(Timeline& t, std::shared_ptr<loop::JobSource> s) : line(t), inner(std::move(s)) {}
    std::shared_ptr<const loop::Described> describe(std::uint32_t s, std::uint32_t pos) override {
      line.mark("describe0", pos);
      auto d = inner->describe(s, pos);
      line.mark("describe1", pos);
      return d;
    }
    std::uint32_t frames(std::uint32_t s, std::uint32_t pos) const override { return inner->frames(s, pos); }
    Timeline& line;
    std::shared_ptr<loop::JobSource> inner;
  };
  struct Sink final : loop::Sink {
    Sink(Timeline& t, std::shared_ptr<loop::Sink> s) : line(t), inner(std::move(s)) {}
    std::uint32_t ring() const override { return inner->ring(); }
    bool readsBytes() const override { return inner->readsBytes(); }
    loop::BytesLayout bytesLayout() const override { return inner->bytesLayout(); }
    bool takesCounts() const override { return inner->takesCounts(); }
    std::shared_ptr<gpu::Surface> surface(std::uint32_t i) override { return inner->surface(i); }
    std::array<std::uint32_t, 2> pictureSize() const override { return inner->pictureSize(); }
    void onRelease(std::function<void(std::uint32_t)> wake) override {
      inner->onRelease([this, wake](std::uint32_t i) { line.mark("release_surface", i); wake(i); });
    }
    void commit(const loop::Output& o) override {
      const std::uint32_t n = committed++;
      line.mark("commit0", n);
      line.mark("commit_surface", std::uint32_t(o.surface));
      inner->commit(o);
      line.mark("commit1", n);
    }
    bool drain() override { return inner->drain(); }
    std::uint32_t finish() override { return inner->finish(); }
    std::string failure() const override { return inner->failure(); }
    Timeline& line;
    std::shared_ptr<loop::Sink> inner;
    std::uint32_t committed = 0;
  };

 private:
  struct Row { const char* what; std::uint32_t pos; std::uint64_t t; };
  gpu::Device& device_;
  std::mutex m_;
  std::vector<Row> rows_;
  std::vector<std::pair<gpu::Serial, std::uint32_t>> serials_;
};

}  // namespace palladion::render::source::rate
