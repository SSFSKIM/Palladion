// What the frames of a job had made for them, counted as it is submitted: an instance that waited for another frame's
// product is made again, and only the last one draws.
#pragma once
#include <cstdint>
#include <map>
#include <mutex>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "palladion/graph/instance.h"
#include "palladion/render/loop/engine.h"

namespace palladion::render::source {

class Works {
 public:
  void hook(loop::EngineOptions& options) {
    options.onInstance = [this](loop::JobId job, std::uint32_t pos, bool, const graph::Instance& instance) {
      std::vector<std::vector<std::string>> units;
      for (const auto& unit : instance.units) {
        std::set<std::uint32_t> works;
        for (const auto& pass : unit.passes)
          if (pass.kind == graph::PassSite::Kind::Work) works.insert(pass.work);
        auto& names = units.emplace_back();
        for (const auto w : works) names.push_back(instance.works[w].implementation);
      }
      std::lock_guard l(m_);
      made_[{job, pos}] = std::move(units);
    };
    options.onSubmitted = [this, before = std::move(options.onSubmitted)](gpu::Serial serial, const auto& segments) {
      if (before) before(serial, segments);
      std::lock_guard l(m_);
      for (const auto& s : segments) {
        rounds_[{s.job, s.pos}].emplace(s.att, s.round);
        if (!s.segment)
          for (const auto& name : made_.at({s.job, s.pos}).at(s.unit)) ++drawn_[name];
      }
    };
  }
  // By implementation. Once the job has settled.
  std::map<std::string, std::uint32_t> drawn() const {
    std::lock_guard l(m_);
    return drawn_;
  }
  // The positions of a job that had more than one attempt or round submitted, in order.
  std::vector<std::uint32_t> again(loop::JobId job) const {
    std::lock_guard l(m_);
    std::vector<std::uint32_t> out;
    for (const auto& [at, rounds] : rounds_)
      if (at.first == job && rounds.size() > 1) out.push_back(at.second);
    return out;
  }

 private:
  mutable std::mutex m_;
  std::map<std::pair<loop::JobId, std::uint32_t>, std::vector<std::vector<std::string>>> made_;  // by unit
  std::map<std::string, std::uint32_t> drawn_;
  std::map<std::pair<loop::JobId, std::uint32_t>, std::set<std::pair<loop::AttemptId, std::uint32_t>>> rounds_;
};

}  // namespace palladion::render::source
