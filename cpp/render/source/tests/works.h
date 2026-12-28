// What the frames of a job had made for them, counted as it is submitted: an instance that waited for another frame's
// product is made again, and only the last one draws.
#pragma once
#include <cstdint>
#include <map>
#include <mutex>
#include <set>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include "palladion/graph/instance.h"
#include "palladion/render/loop/engine.h"

namespace palladion::render::source {

class Works {
 public:
  void hook(loop::EngineOptions& options) {
    options.onInstance = [this](loop::JobId job, std::uint32_t pos, bool, const graph::Instance& instance) {
      std::vector<Unit> units;
      for (const auto& unit : instance.units) {
        std::set<std::uint32_t> works;
        for (const auto& pass : unit.passes)
          if (pass.kind == graph::PassSite::Kind::Work) works.insert(pass.work);
        auto& [names, stored] = units.emplace_back();
        for (const auto w : works) names.push_back(instance.works[w].implementation);
        stored = unit.kind == graph::Unit::Kind::Producer;
      }
      std::lock_guard l(m_);
      for (const auto& [id, demand] : instance.demands) short_[{job, pos}][id.implementation + "." + id.role] = demand;
      made_[{job, pos, instance.only.has_value()}] = std::move(units);
    };
    options.onSubmitted = [this, before = std::move(options.onSubmitted)](gpu::Serial serial, const auto& segments) {
      if (before) before(serial, segments);
      std::lock_guard l(m_);
      for (const auto& s : segments) {
        if (!s.ahead) rounds_[{s.job, s.pos}].emplace(s.att, s.round);
        if (s.segment) continue;
        const Unit& unit = made_.at({s.job, s.pos, s.ahead}).at(s.unit);
        for (const auto& name : unit.names) ++drawn_[name];
        if (unit.stored && !unit.names.empty()) ++stored_[unit.names.back()];
      }
    };
  }
  // By implementation. Once the job has settled.
  std::map<std::string, std::uint32_t> drawn() const {
    std::lock_guard l(m_);
    return drawn_;
  }
  // What was put into the store, by the implementation that made it.
  std::map<std::string, std::uint32_t> stored() const {
    std::lock_guard l(m_);
    return stored_;
  }
  // What a position's frame did not hold, by implementation and the capacity's role, with what it then asked for.
  std::map<std::uint32_t, std::map<std::string, std::uint64_t>> lacked(loop::JobId job) const {
    std::lock_guard l(m_);
    std::map<std::uint32_t, std::map<std::string, std::uint64_t>> out;
    for (const auto& [at, needs] : short_)
      if (at.first == job) out.emplace(at.second, needs);
    return out;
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
  struct Unit {
    std::vector<std::string> names;  // its works' implementations
    bool stored = false;
  };
  mutable std::mutex m_;
  std::map<std::tuple<loop::JobId, std::uint32_t, bool>, std::vector<Unit>> made_;  // and whether ahead of the frame
  std::map<std::pair<loop::JobId, std::uint32_t>, std::map<std::string, std::uint64_t>> short_;
  std::map<std::string, std::uint32_t> drawn_, stored_;
  std::map<std::pair<loop::JobId, std::uint32_t>, std::set<std::pair<loop::AttemptId, std::uint32_t>>> rounds_;
};

}  // namespace palladion::render::source
