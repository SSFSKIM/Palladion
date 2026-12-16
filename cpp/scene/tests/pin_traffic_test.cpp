// The reference traffic of a later frame's describe (C12's rule for N1: a later frame's describe
// writes no line another worker writes), counted untimed. A measurement, not a check: it runs only
// when PLD_SCENE_PIN_PACKAGES names packages (space-separated paths) and the kernel lets this
// thread set a hardware write breakpoint (perf_event_open; root where perf_event_paranoid forbids
// it), on Linux x86-64 with libstdc++. Per package and shutter-step count it warms a worker on a
// few frames, then over the next frames counts the writes to the two count words (use and weak)
// of each control block a description can reach: the opened scene's, the resident generation's,
// and each pin the description holds; for the describe and for the description's drop apart.
// PLD_SCENE_PIN_STEPS (default "1 8") and PLD_SCENE_PIN_FRAMES (default 12) set the rest.
#include <gtest/gtest.h>

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

#include "palladion/ir/diagnostics.h"
#include "palladion/scene/frame_program.h"
#include "program.h"

#if defined(__linux__) && defined(__x86_64__) && defined(__GLIBCXX__)
#include <linux/hw_breakpoint.h>
#include <linux/perf_event.h>
#include <sys/ioctl.h>
#include <sys/syscall.h>
#include <unistd.h>
#define PLD_PIN_TRAFFIC 1
#endif

namespace palladion::scene::test {
namespace {

std::vector<std::string> words(const char* s) {
  std::vector<std::string> out;
  std::istringstream in(s ? s : "");
  for (std::string w; in >> w;) out.push_back(w);
  return out;
}

#ifdef PLD_PIN_TRAFFIC
/// The control block of a shared pointer: libstdc++ holds {pointer, control block}, and the block's
/// two counts (use, weak: ints after the vtable pointer) are the 8 bytes at offset 8.
template <class T>
const void* control(const std::shared_ptr<T>& p) {
  static_assert(sizeof(p) == 2 * sizeof(void*));
  return reinterpret_cast<const void* const*>(&p)[1];
}

/// Writes to a control block's count words by this thread, counted by a hardware breakpoint.
class Writes {
 public:
  explicit Writes(const void* block) {
    perf_event_attr a{};
    a.type = PERF_TYPE_BREAKPOINT;
    a.size = sizeof a;
    a.bp_type = HW_BREAKPOINT_W;
    a.bp_addr = reinterpret_cast<std::uintptr_t>(block) + 8;
    a.bp_len = HW_BREAKPOINT_LEN_8;
    a.disabled = 1;
    a.exclude_kernel = 1;
    a.exclude_hv = 1;
    fd_ = int(syscall(SYS_perf_event_open, &a, 0, -1, -1, 0));
  }
  ~Writes() {
    if (fd_ >= 0) close(fd_);
  }
  Writes(const Writes&) = delete;
  Writes& operator=(const Writes&) = delete;
  bool ok() const { return fd_ >= 0; }
  void start() const {
    ioctl(fd_, PERF_EVENT_IOC_RESET, 0);
    ioctl(fd_, PERF_EVENT_IOC_ENABLE, 0);
  }
  std::uint64_t stop() const {
    ioctl(fd_, PERF_EVENT_IOC_DISABLE, 0);
    std::uint64_t n = 0;
    return read(fd_, &n, sizeof n) == ssize_t(sizeof n) ? n : ~std::uint64_t(0);
  }

 private:
  int fd_ = -1;
};

TEST(PinTraffic, LaterFramesCountedPerControlBlock) {
  const std::vector<std::string> packages = words(std::getenv("PLD_SCENE_PIN_PACKAGES"));
  if (packages.empty()) GTEST_SKIP() << "PLD_SCENE_PIN_PACKAGES names no package";
  std::vector<std::uint32_t> step_counts;
  for (const std::string& w : words(std::getenv("PLD_SCENE_PIN_STEPS") ? std::getenv("PLD_SCENE_PIN_STEPS") : "1 8"))
    step_counts.push_back(std::uint32_t(std::stoul(w)));
  const std::int64_t frames = std::getenv("PLD_SCENE_PIN_FRAMES") ? std::stoll(std::getenv("PLD_SCENE_PIN_FRAMES")) : 12;
  for (const std::string& path : packages) {
    ir::Diagnostics d;
    const auto o = OpenedScene::open_file(path, d);
    ASSERT_TRUE(o) << path;
    for (const std::uint32_t steps : step_counts) {
      Worker w(o);
      const std::int64_t n = o->duration();
      const std::int64_t warm = 4, first = n / 3;
      ASSERT_GT(n, first + warm + frames) << path;
      std::shared_ptr<const FrameDescription> last;
      for (std::int64_t f = first; f < first + warm; ++f) {
        ir::Diagnostics x;
        last = w.describe(f, steps, x);
        ASSERT_TRUE(last) << path << " frame " << f;
      }
      // The blocks, named: the opened scene's, the generation's, then each pin of a warm description.
      std::vector<std::pair<std::string, const void*>> blocks = {{"scene", control(o)}};
      {
        std::uint64_t epoch = 0;
        blocks.emplace_back("generation", control(o->impl().generation(epoch)));
      }
      for (std::size_t p = 0; p < last->pins.size(); ++p) {
        const void* b = control(last->pins[p]);
        bool seen = false;
        for (const auto& [name, x] : blocks) seen = seen || x == b;
        if (!seen) blocks.emplace_back("pin" + std::to_string(p), b);
      }
      last.reset();
      ASSERT_LE(blocks.size(), 4u) << "four hardware breakpoints at most";
      std::vector<std::unique_ptr<Writes>> watch;
      for (const auto& [name, b] : blocks) {
        watch.push_back(std::make_unique<Writes>(b));
        if (!watch.back()->ok()) GTEST_SKIP() << "perf_event_open refused a breakpoint (perf_event_paranoid; run as root)";
      }
      std::vector<std::uint64_t> made(blocks.size(), 0), dropped(blocks.size(), 0);
      std::vector<std::uint64_t> made_max(blocks.size(), 0), dropped_max(blocks.size(), 0);
      for (std::int64_t f = first + warm; f < first + warm + frames; ++f) {
        ir::Diagnostics x;
        for (const auto& b : watch) b->start();
        auto desc = w.describe(f, steps, x);
        for (std::size_t b = 0; b < watch.size(); ++b) {
          const std::uint64_t c = watch[b]->stop();
          made[b] += c;
          made_max[b] = std::max(made_max[b], c);
        }
        ASSERT_TRUE(desc) << path << " frame " << f;
        for (const auto& b : watch) b->start();
        desc.reset();
        for (std::size_t b = 0; b < watch.size(); ++b) {
          const std::uint64_t c = watch[b]->stop();
          dropped[b] += c;
          dropped_max[b] = std::max(dropped_max[b], c);
        }
      }
      std::string row;
      for (std::size_t b = 0; b < blocks.size(); ++b) {
        char buf[200];
        std::snprintf(buf, sizeof buf, "%s\"%s\": {\"describe\": %.2f, \"describe_max\": %llu, \"drop\": %.2f, \"drop_max\": %llu}",
                      b ? ", " : "", blocks[b].first.c_str(), double(made[b]) / double(frames),
                      static_cast<unsigned long long>(made_max[b]), double(dropped[b]) / double(frames),
                      static_cast<unsigned long long>(dropped_max[b]));
        row += buf;
      }
      std::printf("{\"package\": \"%s\", \"steps\": %u, \"frames\": %lld, \"from\": %lld, \"writes_per_frame\": {%s}}\n",
                  path.c_str(), steps, static_cast<long long>(frames), static_cast<long long>(first + warm), row.c_str());
      std::fflush(stdout);
    }
  }
}
#else
TEST(PinTraffic, LaterFramesCountedPerControlBlock) {
  if (words(std::getenv("PLD_SCENE_PIN_PACKAGES")).empty()) GTEST_SKIP() << "PLD_SCENE_PIN_PACKAGES names no package";
  GTEST_SKIP() << "the count needs Linux x86-64 with libstdc++";
}
#endif

}  // namespace
}  // namespace palladion::scene::test
