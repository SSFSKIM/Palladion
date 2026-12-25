// The one resident store of an engine (residency.h). What it holds is the core's word (core.h, NX9): a set here is the
// core's RangeSet with the contents behind it, a range is there from the core's Load to its RetireRange.
#pragma once
#include <condition_variable>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <string>
#include <unordered_map>
#include <vector>

#include "palladion/render/loop/core.h"
#include "palladion/render/loop/residency.h"

namespace palladion::render::loop {

class Residents final : public ResidentStore {
 public:
  // `limit`: the core's (Config::residentLimit). `staged`: as on a device that maps no resident memory, for tests on one
  // that does.
  Residents(gpu::Device& dev, std::uint64_t limit, bool staged) : dev_(dev), limit_(limit), shared_limit_(dev.derivedBudget().limit()) {
    if (staged) staged_ = true;
    else learnStaged();
  }

  using ResidentStore::request;
  std::shared_ptr<const ResidentSet> request(std::span<const ResidentRequest>) override;
  std::shared_ptr<const ResidentSet> join(std::span<const std::shared_ptr<const ResidentSet>> parts) override;
  std::uint64_t sampler(const gpu::SamplerDesc& s) const override { return dev_.samplerHandle(s); }

  std::uint64_t limit() const override { return limit_; }
  std::uint64_t shared_limit() const override { return shared_limit_; }

  // The core's name for a set, which keeps the set. Null for a set of another store.
  std::shared_ptr<const RangeSet> rangeSet(const std::shared_ptr<const ResidentSet>&) const;

  // Allocates and writes ranges of `set` in order, until one is refused, its loader throws, or `stop` says so between
  // two. `loaded` of them are there: published, or their staging written and to be committed by commit().
  struct Load {
    std::size_t loaded = 0;
    gpu::Refusal refused;      // of the next one, or of its staging (nothing of it is kept)
    std::uint64_t asked = 0;   // what that would have charged
    std::string text;          // of the refusal, or of what the loader threw
    bool threw = false;
    bool final = false;        // refused for good, whatever `refused` says
  };
  Load load(const ResidentSet& set, std::span<const RangeId> ids, const std::function<bool()>& stop);
  bool commit(RangeId);    // queues its staged copy; false: there is none
  void retire(RangeId);    // its memory goes with its last pin
  void clear();            // every range goes: the engine's end

  struct Counts {
    std::size_t sets = 0, contents = 0, ranges = 0;  // known to the tables; there
    std::uint64_t measured = 0;
  };
  Counts counts() const;
  std::shared_ptr<gpu::ResidentRange> range(RangeId) const;  // null: not there
  std::shared_ptr<gpu::ResidentRange> range(const ResidentSet&, std::uint32_t place) const;

 private:
  struct Content;
  struct Set;
  std::shared_ptr<const Set> known(std::span<const ResidentRequest>, std::uint64_t hash, std::unique_lock<std::mutex>&) const;
  std::vector<std::shared_ptr<const Set>> known() const;                      // every one there is; under m_
  std::shared_ptr<Content> content(const ResidentRequest&, const ir::Hash&);  // under m_
  void measure(const ResidentLoader&, Content&, bool wait);
  void seal(Set&, bool unmapped) const;  // what the core reads of it, once every content is measured
  std::string learnStaged();  // empty, or why it is not known yet
  bool staged();

  gpu::Device& dev_;
  const std::uint64_t limit_, shared_limit_;
  std::optional<bool> staged_;  // resident memory is not mapped: one answer for good, since the core keeps it by range
  mutable std::mutex m_;
  std::condition_variable measuredCv_;
  // Weak: a content goes with the last set that names it once its range is not there either, a set with its last frame.
  std::unordered_map<ResidentKey, std::weak_ptr<Content>, ResidentKeyHash> contents_;
  std::unordered_multimap<std::uint64_t, std::weak_ptr<const Set>> sets_;  // by a hash of the request
  std::map<std::vector<SetId>, std::weak_ptr<const Set>> joined_;  // by its parts
  std::unordered_map<RangeId, std::shared_ptr<Content>> there_;
  std::size_t sweepContents_ = 64, sweepSets_ = 64, sweepJoined_ = 64;
  RangeId lastRange_ = 0;
  SetId lastSet_ = 0;
  std::uint64_t measured_ = 0;
};

}  // namespace palladion::render::loop
