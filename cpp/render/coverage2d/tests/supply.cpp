// How many frames a second the CPU can hand to the GPU, with no GPU: every
// output frame of a whole video is described from the package (N1), and
// each that differs from the one before is drawn by P (kept outlines, reuse)
// and copied into the upload buffers of its place in the window. Frames
// start in order, at most `window` past the last one finished in order, as
// in the loop. A frame's description and records live until then.
//
// Arms: `together`, WORKERS threads on one video as the loop has them;
// `apart`, as many single workers, each with a video, an opened package and
// stores of its own. A stage that is slower together than apart waits for
// shared state; slower apart than alone, for the machine.
//
// "cost" needs a booked, quiet host; "loop" has no guard and is for direction.
#include <condition_variable>
#include <ctime>
#include <sstream>

#include "cpu_quiet.h"
#include "palladion/eval/scene.h"
#include "palladion/render/coverage2d/cpu.h"
#include "palladion/scene/frame_program.h"

namespace {
using namespace palladion;
using namespace render::coverage2d;
using namespace quiet;
constexpr size_t kWindow = 26;

uint64_t cpu_ns() {
  timespec t;
  clock_gettime(CLOCK_THREAD_CPUTIME_ID, &t);
  return uint64_t(t.tv_sec) * 1'000'000'000 + uint64_t(t.tv_nsec);
}

std::shared_ptr<const scene::OpenedScene> open(const std::string& file) {
  ir::Diagnostics diag;
  auto opened = scene::OpenedScene::open_file(file, diag);
  require(opened != nullptr, "cannot open the package");
  return opened;
}

std::shared_ptr<const scene::FrameDescription> describe(scene::Worker& worker, size_t frame) {
  ir::Diagnostics diag;
  auto f = worker.describe(int64_t(frame), {1}, diag);
  require(f && !diag.has_errors() && f->overlay.size() == 1, "cannot describe a frame");
  return f;
}

// Nanoseconds of the clock, over all threads. `first` is each worker's
// first description, which finds nothing kept. `cpu` is their processor
// time, so what the stages have beyond it was spent waiting or not running.
struct Stages {
  uint64_t first = 0, describe = 0, held_describe = 0, draw = 0, upload = 0, release = 0, window = 0, cpu = 0, bytes = 0, longest = 0;
  void add(const Stages& o) {
    first += o.first, describe += o.describe, held_describe += o.held_describe, draw += o.draw, upload += o.upload;
    release += o.release, window += o.window, cpu += o.cpu, bytes += o.bytes, longest = std::max(longest, o.longest);
  }
};

class Stream {
 public:
  Stream(const std::string& file, const std::vector<uint8_t>& changed, int height)
      : opened_(open(file)), changed_(changed), height_(height), slots_(kWindow) {}

  void work(Stages& sum) {
    const auto began = cpu_ns();
    scene::Worker worker(opened_);
    const CpuResources resources = [&](const ir::Hash& hash) { return opened_->evaluator().resource(hash).value(); };
    CpuExecutor executor(1, outlines_);
    for (size_t p, n = 0; take(p, sum); ++n) {
      auto at = Clock::now();
      const auto began_frame = at;
      const auto lap = [&](uint64_t& stage) {
        const auto now = Clock::now();
        stage += uint64_t(duration_cast<nanoseconds>(now - at).count());
        at = now;
      };
      Slot& slot = slots_[p % kWindow];
      slot.description = describe(worker, p);
      lap(n == 0 ? sum.first : changed_[p] ? sum.describe : sum.held_describe);
      if (changed_[p]) {
        slot.frame = std::make_unique<CpuFrame>(slot.description, height_ * 16 / 9, height_, resources, kCurveTolerance, Keys::Write, reuse_);
        const auto& step = slot.frame->sizes(0, executor);
        lap(sum.draw);
        const auto n = step.bytes();
        const auto fit = [](std::vector<std::byte>& b, size_t size) {
          if (b.size() < size) b.resize(size + size / 2);
          return std::span(b).first(size);
        };
        step.copy_to(fit(slot.index, n.index), fit(slot.words, n.words), fit(slot.paint, n.paint));
        lap(sum.upload);
        sum.bytes += n.index + n.words + n.paint;
      }
      sum.longest = std::max(sum.longest, uint64_t(duration_cast<nanoseconds>(at - began_frame).count()));
      finish(p);
      lap(sum.release);
    }
    sum.cpu += cpu_ns() - began;
  }
  void fail() {
    std::lock_guard lock(mutex_);
    failed_ = true;
    ready_.notify_all();
  }

 private:
  struct Slot {
    std::shared_ptr<const scene::FrameDescription> description;
    std::unique_ptr<CpuFrame> frame;
    std::vector<std::byte> index, words, paint;  // stand for the upload ring
    bool done = false;
  };
  bool take(size_t& p, Stages& sum) {
    const auto start = Clock::now();
    std::unique_lock lock(mutex_);
    ready_.wait(lock, [&] { return failed_ || next_ == changed_.size() || next_ < finished_ + kWindow; });
    sum.window += elapsed(start);
    if (failed_ || next_ == changed_.size()) return false;
    p = next_++;
    return true;
  }
  void finish(size_t p) {
    std::vector<std::pair<std::shared_ptr<const scene::FrameDescription>, std::unique_ptr<CpuFrame>>> old;
    std::unique_lock lock(mutex_);
    slots_[p % kWindow].done = true;
    const size_t before = finished_;
    for (; finished_ < next_ && slots_[finished_ % kWindow].done; ++finished_) {
      Slot& s = slots_[finished_ % kWindow];
      s.done = false;
      old.emplace_back(std::move(s.description), std::move(s.frame));
    }
    const bool room = finished_ != before;
    lock.unlock();
    if (room) ready_.notify_all();
  }

  std::shared_ptr<const scene::OpenedScene> opened_;
  const std::vector<uint8_t>& changed_;
  const int height_;
  std::shared_ptr<OutlineStore> outlines_ = std::make_shared<OutlineStore>();
  std::shared_ptr<CpuReuse> reuse_ = std::make_shared<CpuReuse>();
  std::vector<Slot> slots_;
  std::mutex mutex_;
  std::condition_variable ready_;
  size_t next_ = 0, finished_ = 0;
  bool failed_ = false;
};

void measure(const std::string& file, int height, int most, int laps, std::ostream& out) {
  std::vector<uint8_t> changed;
  size_t drawn = 0;
  {
    const auto opened = open(file);
    scene::Worker worker(opened);
    ir::Hash last{};
    for (size_t i = 0, end = size_t(std::max<int64_t>(opened->duration(), 1)); i < end; ++i) {
      const auto f = describe(worker, i);
      changed.push_back(i == 0 || f->overlay[0]->hash != last);
      drawn += changed.back();
      last = f->overlay[0]->hash;
    }
  }
  struct Arm {
    int threads;
    bool apart;
  };
  std::vector<Arm> arms{{1, false}, {most, false}, {most, true}};
  if (most >= 4) arms.insert(arms.begin() + 1, {most / 2, false});
  for (int lap = 0; lap < laps; ++lap)
    for (size_t k = 0; k < arms.size(); ++k) {
      const auto [threads, apart] = arms[(size_t(lap) + k) % arms.size()];
      std::vector<std::unique_ptr<Stream>> streams;
      for (int i = 0; i < (apart ? threads : 1); ++i) streams.push_back(std::make_unique<Stream>(file, changed, height));
      std::vector<Stages> sums(size_t(threads), Stages{});
      std::vector<std::string> errors(sums.size());
      std::vector<std::thread> team;
      const auto start = Clock::now();
      for (size_t i = 0; i < sums.size(); ++i)
        team.emplace_back([&, i] {
          Stream& stream = *streams[apart ? i : 0];
          Stages own;  // not beside another thread's
          try {
            stream.work(own);
          } catch (const std::exception& e) {
            errors[i] = e.what();
            stream.fail();
          }
          sums[i] = own;
        });
      for (auto& t : team) t.join();
      const double wall = double(elapsed(start));
      for (const auto& e : errors) require(e.empty(), e.c_str());
      Stages sum;
      for (const auto& s : sums) sum.add(s);
      const double frames = double(changed.size()) * double(streams.size()), shown = double(drawn) * double(streams.size());
      const auto us = [](double ns, double n) { return n > 0 ? ns / n / 1000 : 0; };
      out << "scene=" << file.substr(file.rfind('/') + 1) << " height=" << height << " arm=" << (apart ? "apart" : "together")
          << " threads=" << threads << " lap=" << lap << " frames=" << changed.size() << " changed=" << drawn
          << " fps=" << frames / wall * 1e9 << " thread_us_per_frame=" << us(wall * threads, frames)
          << " cpu_us_per_frame=" << us(double(sum.cpu), frames) << " window_us_per_frame=" << us(double(sum.window), frames)
          << " first_describe_us_per_thread=" << us(double(sum.first), threads) << " describe_us=" << us(double(sum.describe), shown) << " held_describe_us=" << us(double(sum.held_describe), frames - shown)
          << " draw_us=" << us(double(sum.draw), shown) << " upload_us=" << us(double(sum.upload), shown)
          << " release_us=" << us(double(sum.release), frames) << " longest_frame_us=" << double(sum.longest) / 1000 << " upload_bytes=" << uint64_t(double(sum.bytes) / shown) << '\n';
    }
}
}  // namespace

int main(int argc, char** argv) try {
  const std::string mode = argc > 1 ? argv[1] : "";
  const bool timed = mode == "cost";
  require(argc >= 6 && (timed || mode == "loop") && std::atoi(argv[2]) > 0 && std::atoi(argv[3]) > 0 && std::atoi(argv[4]) > 0,
          "usage: cost|loop HEIGHT THREADS LAPS PACKAGE...  (THREADS at most the processors)");
  const int threads = std::min(std::atoi(argv[3]), std::max(1, int(std::thread::hardware_concurrency())));
  std::ostringstream report;  // nothing is printed from a refused run
  if (timed) report << "load_start=" << preflight() << '\n';
  Guard guard;
  if (timed) guard.begin();
  for (int i = 5; i < argc; ++i) measure(argv[i], std::atoi(argv[2]), threads, std::atoi(argv[4]), report);
  if (timed) guard.check();
  std::cout << report.str();
} catch (const std::exception& e) {
  std::cerr << "n5-supply: " << e.what() << '\n';
  return 1;
}
