// Dispatches of one solver, gathered into submissions of a few milliseconds (gpu.h). What its kernels write lies in one slot
// of a frame that lives as long as the solver does, so every dispatch waits for the one before it, as small steps have to.
#pragma once
#include <condition_variable>
#include <cstdint>
#include <cstdlib>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "palladion/gpu/gpu.h"

namespace palladion::sim {

/// What never changes, on the card. Whoever has it retires it.
std::shared_ptr<gpu::ResidentRange> resident(gpu::Device& device, const std::vector<std::uint8_t>& bytes, const std::string& what);

/// A solver's kernels, made beside each other: the first time that a card sees a large one its driver takes seconds for it.
class Pipelines {
 public:
  Pipelines(gpu::Device& device, std::string whose) : device_(device), whose_(std::move(whose)) {}
  void operator()(std::shared_ptr<gpu::Pipeline>& into, std::shared_ptr<const gpu::ShaderModule> module, const char* entry) { asked_.push_back({&into, std::move(module), entry}); }
  /// Makes all that were asked for, or throws.
  void all();

 private:
  struct Asked {
    std::shared_ptr<gpu::Pipeline>* into;
    std::shared_ptr<const gpu::ShaderModule> module;
    const char* entry;
  };
  gpu::Device& device_;
  const std::string whose_;
  std::vector<Asked> asked_;
};

class Card {
 public:
  struct Sizes {
    std::uint64_t state = 0;  // what kernels read and write
    std::uint64_t kept = 0;   // of its first bytes there is a second place, to which they can be copied and from which they come back
    std::uint64_t record = 0;  // a small record that every dispatch of a submission reads, written with it
    std::uint64_t back = 0;    // the most that one submission brings back
    std::uint64_t from = 0;    // the most that one submission writes from here; more is spread over several
    std::uint32_t at_once = 0;  // dispatches in a submission, at most
  };
  Card(gpu::Device& device, Sizes sizes, std::shared_ptr<gpu::ResidentRange> constant);
  ~Card();
  Card(const Card&) = delete;
  Card& operator=(const Card&) = delete;

  /// Arguments of an indirect dispatch: three words from word 4 * `at` of the slot `turns` on.
  struct Groups {
    std::uint32_t x = 1;
    std::int32_t turns = -1;  // or these arguments
    std::uint32_t y = 1;
  };
  /// Whose dispatches come: their record lies `record` bytes on in that of the submission, and their arguments `turns` words of four on.
  struct Side {
    std::uint64_t record = 0;
    std::uint32_t turns = 0;
  };
  void of(Side side) { side_ = side; }
  Side of() const { return side_; }
  /// `push`: its first eight bytes are filled with the record's address. `turns`: it writes arguments. `back`: it writes what comes back.
  void run(const std::shared_ptr<gpu::Pipeline>& kernel, std::span<const std::uint8_t> push, Groups groups, bool turns = false, bool back = false);
  template <class P>
  void run(const std::shared_ptr<gpu::Pipeline>& kernel, const P& push, Groups groups, bool turns = false, bool back = false) {
    run(kernel, std::span(reinterpret_cast<const std::uint8_t*>(&push), sizeof push), groups, turns, back);
  }
  void fill(std::uint64_t at, std::uint64_t bytes, std::uint32_t value);
  void save();  // the state's first `kept` bytes to their second place
  void load();  // and back
  void write(std::uint64_t at, std::span<const std::uint8_t> bytes);  // to the state, 4 bytes' multiples
  void read(std::uint64_t at, std::uint64_t bytes);  // of the state, to what comes back, behind what was asked before

  /// Where things are while a submission is recorded.
  struct Places {
    std::uint64_t state = 0, constant = 0, turns = 0, back = 0, record = 0;
  };
  /// Writes the record of a submission; called at each.
  std::function<void(std::span<std::byte>, const Places&)> record;

  /// Submits what was gathered. It waits while two submissions are under way.
  void flush();
  /// That, and waits until all is done: what the last submission that brought something back brought.
  std::vector<std::uint8_t> finish();
  /// Whether as many dispatches are gathered as go into one.
  bool full() const { return passes_.size() >= sizes_.at_once; }

 private:
  struct Pass {
    enum class Kind : std::uint8_t { Run, Fill, Save, Load, Write, Read } kind = Kind::Run;
    std::shared_ptr<gpu::Pipeline> kernel;
    std::vector<std::uint8_t> bytes;  // a push, or what is written
    Groups groups;
    bool turns = false, back = false;
    std::uint64_t at = 0, size = 0, from = 0;  // at: of a run, where its record is in the submission's
    std::uint32_t value = 0;
  };
  struct Done {
    std::mutex m;
    std::condition_variable cv;
    std::uint32_t under_way = 0;
    std::string failed;          // the first that did not end: those after it only miss what it was to write
    std::uint64_t incident = 0;  // and what the device counted it with, which says why
    std::vector<std::uint8_t> back;
  };
  void wait(std::uint32_t most);
  void wait_all();
  void admit();

  gpu::Device& device_;
  const Sizes sizes_;
  const std::shared_ptr<gpu::ResidentRange> constant_;
  std::shared_ptr<gpu::Frame> frame_;
  std::deque<std::shared_ptr<gpu::Recording>> live_;  // those that may be under way: a hook reads what one brought back
  Side side_;
  std::vector<Pass> passes_;
  std::uint64_t written_ = 0, asked_ = 0;  // bytes of what this submission writes from here, and brings back
  const bool each_ = std::getenv("PLD_SIM_EACH") != nullptr;  // for a kernel's first runs on a card: every dispatch by itself, and at the end how long each took
  struct Took {
    double most = 0, all = 0, least = 1e9;
    std::uint32_t n = 0;
  };
  std::map<std::string, Took> took_;
  bool begun_ = false;    // the state's slot has been written
  std::shared_ptr<Done> done_ = std::make_shared<Done>();
};

}  // namespace palladion::sim
