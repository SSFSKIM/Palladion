// A run: its steps' names, the list of those that were worked out, and the loop that works out the rest.
#pragma once
#include <cstdint>
#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "palladion/sim/solver.h"

namespace palladion::sim {

using Digest = std::array<std::uint8_t, 32>;  // SHA-256, as the blob store names a file

/// The names of a run's moments, each known before it is worked out: names[0] is the start's, and names[n] is made of
/// names[n - 1] and of what step n is given. `given[n]` is that alone (given[0]: zero).
struct Names {
  std::vector<ir::Hash> names, given;
  explicit Names(const Plan& plan);
};

/// What the list says of one moment.
struct Entry {
  struct Sample {
    Digest digest{};
    std::uint64_t size = 0;
    std::array<float, 3> low{}, high{}, fastest{};
    bool operator==(const Sample&) const = default;
  };
  std::uint32_t moment = 0;
  ir::Hash name;
  std::vector<Sample> samples;  // for each thing that the run gives; none before the first sample
  Digest kept{};                // the state after it, where kept_size isn't 0
  std::uint64_t kept_size = 0;
  Measures measures;
  std::string machine;  // the card and its driver
};

/// The store's list of one start: a file that only grows, <blobs>/runs/<two digits>/<the start's name>. It holds every step ever
/// worked out from that start, by name, so an edit adds what follows it and an edit that is taken back finds what was there.
/// A record is written after the blobs that it names, and one that was cut short is none. Of two records of one name the first
/// holds; a later one of the same samples may add the state that it lacks, and nothing else.
///
/// Whoever works on a start holds its list (`hold`) from before he looks where it ends until his last record is written, so each
/// moment goes on from the one before it that is there, whichever cards and drivers have a hand in it. Reading holds nobody up.
/// Throws std::runtime_error where the file is there and can't be read or written.
class List {
 public:
  List(const std::filesystem::path& blobs, const ir::Hash& start);
  ~List() { release(); }
  List(const List&) = delete;
  List& operator=(const List&) = delete;
  /// Waits until nobody else holds it, and reads what they have added. False: `stop` was true meanwhile. A second hold by this one is none.
  bool hold(const Stop& stop);
  void release();
  const Entry* find(const ir::Hash& name) const;
  /// The moments from 0 on that are there one after another.
  std::uint32_t reach(const Names& names) const;
  void add(const Entry& entry);  // holds it for so long where nobody does
  const std::filesystem::path& file() const { return file_; }

 private:
  void read(int fd);
  bool take(Entry entry);   // whether that said anything new
  std::filesystem::path file_;
  int held_ = -1;           // the file, while this one holds it
  std::uint64_t good_ = 0;  // how far the file is whole
  std::map<ir::Hash, Entry> entries_;
};

/// The blob store at `root` (<root>/sha256/<2 hex>/<64 hex>), as far as a run needs it.
struct Store {
  std::filesystem::path root;
  std::filesystem::path path(const Digest& digest) const;
  bool has(const Digest& digest, std::uint64_t size) const;
  Digest put(std::span<const std::uint8_t> bytes) const;
  std::optional<Bytes> get(const Digest& digest, std::uint64_t size) const;
};

struct Progress {
  std::uint32_t reached = 0;    // moments that are there from 0 on
  std::uint32_t worked_out = 0;  // of them by this call
  std::uint32_t slept = 0;      // of those without the solver, since all lay still
  std::uint32_t repeated = 0;   // steps worked out a second time after a kept state
  std::uint32_t differed = 0;   // of those, whose samples were not those in the list
  bool waited = false;          // somebody else is at work on this start, and `stop` was true before he was done
  bool whole = false;
};

/// Works a run out from where its list ends, until it is whole or `stop` says so, and leaves a kept state at the end of what it
/// did. The solver, which may be one that was at work on this run before, is brought to where the list ends. Where somebody else
/// is at work on the same start, it waits and goes on from what he leaves.
class Runner {
 public:
  Runner(const Plan& plan, const Names& names, Store store, std::string machine);
  /// The solver will be asked again and stays: states are kept, on the way and as a call ends, only as often as costs a tenth of
  /// the time that the steps take. A large one is half a gigabyte, and to keep it and take it up again takes longer than a step.
  void stays() { stays_ = true; }
  /// `until`: no further than this moment. `stop` is asked once a moment that wasn't there has been worked out, so that whoever
  /// asks again and again for a short time comes to an end.
  Progress run(List& list, gpu::Device* card, const Stop& stop, std::uint32_t until = 0xFFFFFFFFu);

 private:
  const Plan& plan_;
  const Names& names_;
  const Store store_;
  const std::string machine_;
  std::unique_ptr<Solver> solver_;
  bool stays_ = false;
  double unkept_ = 0, keeping_ = 0;  // seconds of steps since a state was kept, and what that took
  std::int64_t at_ = -1;  // the moment that the solver's state is; -1: it has only begun, and nobody asked for its samples at 0 yet
};

}  // namespace palladion::sim
