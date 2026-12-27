// A video's plan, made while its first chunks are drawn (chunk_encode's `parts`; C12's plan, "A master is drawn while it is
// planned"). Threads of its own describe the frames in the film's order. Every range that no later frame can change is a
// chunk (media/chunks.h, chunkRangesSoFar), under the key that the whole plan gives it; it is looked up, and is the draw's
// to make where it is nowhere. The description a frame was named by is the one it is drawn from, while memory allows.
#pragma once
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <exception>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "chunk_path.h"
#include "frame_keys.h"
#include "palladion/ir/diagnostics.h"
#include "palladion/media/chunks.h"
#include "palladion/scene/frame_block.h"

namespace palladion::daemon::jobs::detail {

class PlanAhead {
 public:
  // What is cut into chunks by itself: a video's frames, a film's shot, or a passage between two.
  struct Part {
    std::uint32_t package = 0;          // of the request's
    std::int64_t first = 0, count = 0;  // its frames
    std::vector<W::MixedFrame> mixed;   // or these, `count` of them, each made of two pictures
  };
  struct Chunk {
    std::uint32_t part = 0;
    std::int64_t first = 0, count = 0;  // of the part's frames
    std::span<const ir::Hash> keys;     // of them
    std::string key;
    std::size_t pictures = 0;  // those that differ from the one before
    bool there = false;        // found, or the same as one before it: nobody has to make it
  };
  struct With {
    std::span<const ChunkPackage> packages;
    std::vector<Part> parts;
    render::source::Blur blur;
    media::CutRule rule;
    std::function<std::string(std::span<const ir::Hash>)> name;  // a chunk's key, by its frames'
    std::function<bool(const Chunk&)> there;                     // whether it is where it belongs, whole; from any thread
    std::function<bool()> give_way;                              // whether an author's picture is being made: planning waits then
  };

  explicit PlanAhead(With);
  ~PlanAhead() { stop(); }
  // Ends its threads, whatever they have not planned. Frames described so far stay known (frame_keys.h). From then on nothing
  // moves: over() says whether the draw had all there is, and `there` is not called any more.
  void stop();

  // Of every package. Waits until all are open; one that would not is failed()'s to say.
  std::vector<render::source::Brought> brought();
  // The chunks to be made that were settled since the last call; waits for one where there is none, `most` at the longest.
  std::vector<const Chunk*> take(std::chrono::milliseconds most);
  // Whether no more will come: all is planned, or a frame or a package failed, and every chunk before it was taken.
  bool over() const;
  // After over(): the part with a frame that has no description, the reason in `d`. Throws what else failed.
  std::optional<std::uint32_t> failed(ir::Diagnostics& d) const;
  // Every so often: how many pictures of the chunks taken are not drawn yet. While that is few, planning is what the draw
  // waits for, and has every processor; else it leaves them to the draw but for a few.
  void to_draw(std::size_t pictures) { to_draw_ = pictures; }
  // The description a frame was planned by, once; null where it isn't kept. From any thread.
  std::shared_ptr<const scene::FrameDescription> description(std::uint32_t package, std::int64_t frame);

  // What is planned so far, by part, in its order. The draw's thread, once it has stopped asking.
  std::span<const ir::Hash> keys(std::size_t part) const;  // of the part's first frames, as many as are known
  std::vector<const Chunk*> chunks(std::size_t part) const;
  bool whole(std::size_t part) const;
  // The curves drawn unresolved, each once for every run of a package's frames that the parts show (PLOT_APPROXIMATE).
  void report_loose(ir::Diagnostics&) const;

 private:
  using Clock = std::chrono::steady_clock;
  // Frames to describe, one after another: a part's, and those that they are made from (graph/neighbours.h).
  struct Stretch {
    std::uint32_t part = 0, package = 0;
    std::int64_t first = 0, count = 0;
  };
  struct Block : Stretch {
    std::uint64_t order = 0;  // its first frame's place among all that are described
    bool keep = false;
    bool goes_on = false;  // the frame before its first is of its stretch too
  };
  class Running;  // a block that a thread is at
  // What frames of a package take to describe, as far as is known: a block's first, for which a worker looks at more than what
  // changed since the frame before, and those that follow one another.
  struct Cost {
    std::atomic<std::int64_t> first_ns{0}, firsts{0}, next_ns{0}, nexts{0};
    double first() const { return firsts ? double(first_ns) / double(firsts) : 0; }  // 0: not known
    double next() const { return nexts ? double(next_ns) / double(nexts) : 0; }
  };
  struct Progress {
    Part of;
    std::vector<std::int64_t> beats;
    std::vector<ir::Hash> mixed;  // of a passage's frames, as they are known
    std::int64_t known = 0;       // of its first frames
    std::int64_t looked = 0;      // ... when it was last cut
    std::int64_t cut = 0;         // the end of its last chunk
    std::deque<Chunk> chunks;
  };
  struct Failure {
    std::uint64_t order = 0;
    std::exception_ptr thrown;  // or
    std::uint32_t part = 0, package = 0;
    ir::Diagnostics said;
  };
  class Describing;  // a thread's worker, of the package it is at

  void work(std::size_t thread);
  void open(std::uint32_t package);
  bool describe(Running&, std::unique_ptr<Describing>&, Failure&);
  // Under m_:
  std::optional<Block> next(std::size_t thread);
  std::optional<Block> share();  // of a block that somebody is at, the later half of what is left
  void advance();
  void settle(Chunk&, bool there);
  void fail(Failure);
  bool planned() const;
  std::size_t held() const;  // bytes, by the descriptions kept and those being drawn
  std::span<const ir::Hash> keys_of(const Progress&) const;

  // The descriptions that wait for the draw.
  struct Kept {
    std::shared_ptr<const scene::FrameDescription> description;
    std::size_t bytes = 0;  // of what is not in its block
  };
  void let_go(const Progress&, const Chunk&);  // those nobody will ask for

  const With with_;
  const std::size_t processors_, few_, most_held_;
  std::vector<Stretch> stretches_;  // the film's, in its order
  std::atomic<std::size_t> to_draw_{0};
  std::atomic<bool> stop_{false};

  mutable std::mutex m_;
  std::condition_variable moved_;  // something is known, settled, taken or drawn
  std::vector<std::shared_ptr<PlannedFrames>> plans_;  // by package, once open
  std::uint32_t opening_ = 0, open_ = 0;  // packages begun, and done
  std::vector<Progress> parts_;
  std::size_t first_part_ = 0, last_part_ = 0;  // those that may move
  std::size_t stretch_ = 0;                     // the next frame to be described: in it, `at_` on
  std::int64_t at_ = 0;
  std::uint64_t order_ = 0;
  std::int64_t to_describe_ = 0;    // frames in no block yet
  std::vector<Running*> running_;
  std::unique_ptr<Cost[]> costs_;  // by package
  std::size_t busy_ = 0;  // threads at something
  std::map<std::string, const Chunk*> named_;
  std::deque<Chunk*> looks_;         // to be looked up
  std::vector<const Chunk*> ready_;  // to be taken
  std::size_t ready_pictures_ = 0;
  std::optional<Failure> failure_;  // the earliest in the film
  std::vector<std::shared_ptr<const scene::FrameBlocks>> blocks_;  // of every thread's workers

  mutable std::mutex kept_m_;
  std::map<std::pair<std::uint32_t, std::int64_t>, Kept> kept_;
  std::size_t kept_bytes_ = 0;

  std::vector<std::thread> threads_;  // last: they use all of the above
};

}  // namespace palladion::daemon::jobs::detail
