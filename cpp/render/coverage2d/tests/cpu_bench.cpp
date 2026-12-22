// CPU-only, paired at the kept-coverage join. "check" runs both real
// arms without clocks. "cost" requires a booked, locked, quiet host.
#include "cpu_corpus.h"

#include <blake3.h>
#include <sys/resource.h>
#include <unistd.h>
#ifdef __APPLE__
#include <mach/mach.h>
#endif

#include <chrono>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <sstream>
#include <thread>
#include <string_view>

#include "tier0n/cpux.h"
#define CPUX_NS closed
#include "tier0n/cpux_api.inc"
#undef CPUX_NS
#include "tier0n/judge.h"

// The old executor also links an unused RGBA8 path (judge.cpp at b083dec1b).
namespace tier0n::judge {
uint8_t q(float x) {
  const float c = std::min(1.f, std::max(0.f, x));
  return uint8_t(std::floor(c * 255.f + 0.5f));
}
}  // namespace tier0n::judge

namespace {
using namespace palladion;
using namespace render::coverage2d;
using namespace corpus;
using namespace std::chrono;
namespace old = tier0n::cpux;
namespace corrected = tier0n::closed;
using Clock = steady_clock;

void require(bool ok, const char* what) {
  if (!ok) throw std::runtime_error(what);
}

struct Digest {
  blake3_hasher h;
  Digest() { blake3_hasher_init(&h); }
  void add(Record record) {
    const auto expanded = canonical(record);
    const uint64_t count = expanded.size();  // a length even for an empty tile
    blake3_hasher_update(&h, &count, sizeof count);
    if (count) blake3_hasher_update(&h, expanded.data(), count * 4);
  }
  ir::Hash finish() {
    ir::Hash hash;
    blake3_hasher_finalize(&h, hash.bytes.data(), hash.bytes.size());
    return hash;
  }
};

ir::Hash digest(Coverage v) {
  Digest h;
  for (size_t i = 0; i < v.index.size(); ++i) h.add(v.tile(i));
  return h.finish();
}

// Read what emit actually wrote, not the pre-emit tile scratch. Old
// offsets are absolute and its first word combined count and flags.
template <typename Kept>
ir::Hash digest(const Kept& k) {
  require(k.used == k.kc.size() && k.used && !k.kc[0], "bad kept region");
  Digest h;
  std::vector<uint32_t> record;
  size_t cursor = 1;
  for (size_t i = 0; i < k.off.size(); ++i) {
    const size_t off = k.off[i];
    if (!off) {
      h.add({});
      continue;
    }
    size_t j = i + 1;
    while (j < k.off.size() && !k.off[j]) ++j;
    const size_t end = j < k.off.size() ? k.off[j] : k.used;
    require(off == cursor && off < end && end <= k.used, "bad kept tile");
    cursor = end;
    const uint32_t n = k.kc[off] & 65535u, flags = k.kc[off] >> 16;
    record.resize(end - off + 1);
    record[0] = n;
    record[1] = flags;
    std::copy(k.kc.begin() + off + 1, k.kc.begin() + end, record.begin() + 2);
    const size_t first = flags ? 10 : 2;
    require(n && flags <= 1 && first + n <= record.size(), "bad kept header");
    size_t at = first + n;
    for (size_t e = first; e < first+n; ++e) {
      if (!(record[e] & kEdged)) continue;
      for (int c = 0; c < 8; ++c) {
        auto& addr = record.at(at++);
        if (addr) {
          require(off < addr && addr < end, "bad kept chunk");
          addr = uint32_t(addr - off + 1);
        }
      }
    }
    h.add(record);
  }
  require(cursor == k.used, "trailing kept data");
  return h.finish();
}

// Host busy CPU seconds less this process (including both pools).
double busy() {
  const double hz = double(sysconf(_SC_CLK_TCK));
  require(hz > 0, "unknown clock rate");
#ifdef __APPLE__
  natural_t n = 0;
  processor_info_array_t info = nullptr;
  mach_msg_type_number_t count = 0;
  require(host_processor_info(mach_host_self(), PROCESSOR_CPU_LOAD_INFO, &n, &info, &count) == KERN_SUCCESS && n,
          "host processor info");
  double ticks = 0;
  for (natural_t i = 0; i < n; ++i) {
    const auto* t = info + CPU_STATE_MAX * i;
    ticks += double(uint32_t(t[CPU_STATE_USER])) + double(uint32_t(t[CPU_STATE_SYSTEM])) +
             double(uint32_t(t[CPU_STATE_NICE]));
  }
  vm_deallocate(mach_task_self(), vm_address_t(info), vm_size_t(count * sizeof(integer_t)));
#else
  std::ifstream file("/proc/stat");
  std::string cpu;
  double user, nice, sys, idle, io, irq, soft, steal;
  require((file >> cpu >> user >> nice >> sys >> idle >> io >> irq >> soft >> steal) && cpu == "cpu", "cpu stats");
  double ticks = user + nice + sys + irq + soft + steal;
#endif
  return ticks / hz;
}

double own() {
  rusage u{};
  require(!getrusage(RUSAGE_SELF, &u), "getrusage");
  return double(u.ru_utime.tv_sec + u.ru_stime.tv_sec) + 1e-6 * double(u.ru_utime.tv_usec + u.ru_stime.tv_usec);
}

double load() {
  double one;
  require(getloadavg(&one, 1) == 1, "no load");
  return one;
}

struct Guard {
  Clock::time_point start;
  double machine, self;
  void begin() { start = Clock::now(); machine = busy(); self = own(); }
  void check() {
    const double whole = busy() - machine;
    const double foreign = whole - (own() - self);
    const double elapsed = duration<double>(Clock::now() - start).count();
    std::cerr << "seconds=" << elapsed << " foreign_cores=" << foreign/elapsed << " load=" << load() << '\n';
#ifdef __APPLE__
    constexpr double limit = 1.5;  // §16 measured macOS services at 0.5–1.2
#else
    constexpr double limit = .25;
#endif
    require(whole >= 0 && foreign <= limit * elapsed + .05, "busy host; discarding comparison");
  }
};

void profile_row(const CpuProfile& p, std::ostream& out) {
  std::vector<std::pair<uint64_t, size_t>> tasks;
  for (size_t i = 0; i < p.tile_ns.size(); ++i) if (p.tile_ns[i]) tasks.emplace_back(p.tile_ns[i], i);
  require(!tasks.empty(), "no busy tile");
  std::sort(tasks.begin(), tasks.end());
  auto [p99, at] = tasks[(tasks.size()*99 - 1)/100];
  auto [max, tile] = tasks.back();
  out << " geometry_ns=" << p.geometry_ns << " lists_ns=" << p.lists_ns << " tiles_ns=" << p.tiles_ns
      << " pack_ns=" << p.pack_ns << " key_replay_ns=" << p.key_replay_ns << " busy=" << tasks.size() << " tile_p99_ns=" << p99 << " p99_tile=" << at
      << " tile_max_ns=" << max << " max_tile=" << tile << '\n';
}

uint64_t elapsed(Clock::time_point start) {
  return duration_cast<nanoseconds>(Clock::now() - start).count();
}

void matrix(const std::string& dir, const char* name, bool timed, int width, std::ostream& out) {
  Corpus input(dir + "/" + name + ".pdl");
  require(input.source.frame_count > 0, "empty workload");
  const auto bg = pdl::background(input.source);
  t0::ThreadPool pool(width);
  Model oracle(pool);
  for (int scale : {1, 2}) {
    for (auto fr : {0u, input.source.frame_count/2}) {
      auto [list, desc] = input.picture(fr, float(scale));
      Output ref;
      oracle.render(list, ref);
      auto expected = digest(ref.view());
      for (int threads : {1, width}) {
        corrected::Executor prototype(threads);
        corrected::Kept kept;
        CpuExecutor exec(threads);
        auto label = [&] {
          out << "scene=" << name << " frame=" << fr << " scale=" << scale << " workers=" << threads;
        };
        auto historic = [&] {
          Clock::time_point start;
          if (timed) start = Clock::now();
          prototype.render(list, bg, nullptr);
          prototype.emit(kept);
          auto ns = timed ? elapsed(start) : 0;
          require(digest(kept) == expected, "prototype hash mismatch");
          // Its team spins for 2 ms; don't charge that contention to P
          // on AB laps where checking a sparse picture took less time.
          if (timed && threads > 1) std::this_thread::sleep_until(start + nanoseconds(ns) + milliseconds(3));
          return ns;
        };
        auto current = [&](CpuProfile* profile, bool check_pixels) {
          CpuFrame frame(desc, list.width, list.height);
          Clock::time_point start;
          if (timed) start = Clock::now();
          const auto& step = frame.sizes(0, exec, profile);
          auto ns = timed ? elapsed(start) : 0;
          auto v = step.view();
          require(digest(v) == expected, "P hash mismatch");
          require(v.index.size() == ref.index.size(), "wrong tile count");
          for (size_t i = 0; i < ref.index.size(); ++i)
            require(v.index[i].key == ref.index[i].key, "P key mismatch");
          if (check_pixels) compare(step, ref);
          return ns;
        };
        historic();
        current(nullptr, true);
        label();
        out << " checked_blake3=" << expected.hex() << '\n';
        // One unpaired control, checked against F before the bin
        // correction (a329722fb, identical N1-representable inputs).
        if (fr == 0) {
          static constexpr struct { const char* scene; int scale; const char* hash; } original[] = {
            {"W-math", 1, "2a586ff33dbe38e81ee2dd9f2bfcacb18a650a519285bf9af6199e700f530234"},
            {"W-math", 2, "67b51da41fd5a7547be40aadd37073eb47cfe8fd25d7c585fb87d8d3ec5f99b1"},
            {"W-illus-flat", 1, "60f571c3d8c23ad611db3b51c5e4a8405b4e431ed38a9d5eb96a266120ef0063"},
            {"W-illus-flat", 2, "b0f3e603dd6cf02069cba7f8897277e26fc1739fccca09838c23ee9e40458eed"},
            {"S-60k", 1, "2451ff7fddc28a8f43ee648c49fb7efa37b2578a4ec248fbf6b67277bb052fa5"},
            {"S-60k", 2, "623029a47318e911e9038e33c4e6fe2648ea1a2d05ae36e15808fae4f6b27e6b"},
          };
          auto pin = std::find_if(std::begin(original), std::end(original), [&](auto& x) {
            return x.scene == std::string_view(name) && x.scale == scale;
          });
          require(pin != std::end(original), "missing original oracle hash");
          old::Executor raw(threads);
          old::Kept region;
          auto run = [&] {
            Clock::time_point start;
            if (timed) start = Clock::now();
            raw.render(list, bg, nullptr);
            raw.emit(region);
            auto ns = timed ? elapsed(start) : 0;
            require(digest(region).hex() == pin->hash, "untouched prototype hash mismatch");
            return ns;
          };
          run();
          if (timed) {
            Guard control;
            control.begin();
            label();
            out << " untouched_b083dec1b_ns=" << run() << '\n';
            control.check();
          }
        }
        if (!timed) {
          CpuProfile p;
          current(&p, false);  // checks the key replay too
          continue;
        }

        Guard block;
        block.begin();  // don't dilute a competing build across scales or workers
        std::vector<uint64_t> sizes;
        for (int lap = 0; lap < 4; ++lap) {
          uint64_t a, b;
          if (lap % 2) { b = current(nullptr, false); a = historic(); }
          else { a = historic(); b = current(nullptr, false); }
          sizes.push_back(b);
          label();
          out << " lap=" << lap << " closed_b083dec1b_ns=" << a << " sizes_ns=" << b << '\n';
        }
        // The synchronous whole-call wait and one tile's work are
        // different questions. Never include per-tile clocks above.
        std::sort(sizes.begin(), sizes.end());
        block.check();  // before the diagnostic, which would widen its allowance
        CpuProfile p;
        block.begin();
        current(&p, false);
        block.check();
        label();
        out << " sizes_max_ns=" << sizes.back() << " sizes_median_ns=" << (sizes[1] + sizes[2])/2;
        profile_row(p, out);
      }

    }
  }
}
}  // namespace

// Where the time goes: alternating laps in one process, no guard and no
// hash. For finding work to remove, not for a result to report.
void loop(const std::string& file, uint32_t fr, int scale, int threads, int laps) {
  require(laps > 0, "LAPS must be positive");
  Corpus input(file);
  const auto bg = pdl::background(input.source);
  auto [list, desc] = input.picture(fr, float(scale));
  corrected::Executor prototype(threads);
  corrected::Kept kept;
  CpuExecutor exec(threads);
  std::vector<uint64_t> closed, sizes, phase[4];
  for (int i = 0; i < laps; ++i) {
    auto start = Clock::now();
    prototype.render(list, bg, nullptr);
    prototype.emit(kept);
    closed.push_back(elapsed(start));
    if (threads > 1) std::this_thread::sleep_for(milliseconds(3));  // its team spins
    for (bool phases : {false, true}) {
      CpuFrame frame(desc, list.width, list.height);
      CpuProfile p;
      start = Clock::now();
      frame.sizes(0, exec, phases ? &p : nullptr);
      if (!phases) { sizes.push_back(elapsed(start)); continue; }
      const uint64_t ns[] = {p.geometry_ns, p.lists_ns, p.tiles_ns, p.pack_ns};
      for (int k = 0; k < 4; ++k) phase[k].push_back(ns[k]);
    }
  }
  auto mid = [](std::vector<uint64_t>& v) { std::sort(v.begin(), v.end()); return double(v[v.size()/2]) / 1000; };
  const double a = mid(closed), b = mid(sizes);
  std::cout << "scale=" << scale << " workers=" << threads << " closed_us=" << a << " sizes_us=" << b << " ratio=" << b/a
            << " geometry=" << mid(phase[0]) << " lists=" << mid(phase[1]) << " tiles=" << mid(phase[2])
            << " pack=" << mid(phase[3]) << '\n';
}

int main(int argc, char** argv) try {
  if (argc == 7 && std::string(argv[1]) == "loop") {
    loop(argv[2], uint32_t(std::stoi(argv[3])), std::stoi(argv[4]), std::stoi(argv[5]), std::stoi(argv[6]));
    return 0;
  }
  require(argc == 3, "usage: check|cost DATA, or loop FILE FRAME SCALE WORKERS LAPS");
  const bool timed = std::string(argv[1]) == "cost";
  require(timed || std::string(argv[1]) == "check", "unknown mode");
  for (auto key : {"CPUX_LEFT", "CPUX_ROWS", "CPUX_LISTS", "CPUX_LANES"}) unsetenv(key);
  require(old::Executor::grid_bits() == kGridBits, "wrong historical grid");
  int width = timed ? int(std::thread::hardware_concurrency()) : 4;
  require(width > 1, "unknown or single-core host");
  std::ostringstream report;
  Guard guard;
  if (timed) {
    auto* lock = std::getenv("PALLADION_MEASURE_LOCK_FILE");
    require(lock && *lock, "requires tools/measure");
    for (int i = 0; i < 24 && load() > 3; ++i) std::this_thread::sleep_for(seconds(5));
    double before = load();
    std::cerr << "preflight load=" << before << '\n';
    require(before <= 3, "busy before run");
    guard.begin();
    std::this_thread::sleep_for(seconds(1));
    guard.check();
    report << "load_start=" << before << '\n';
  }
  for (auto name : {"W-math", "W-illus-flat", "S-60k"}) {
    if (timed) guard.begin();
    matrix(argv[2], name, timed, width, report);
    if (timed) guard.check();
  }
  if (timed) report << "load_end=" << load() << '\n';
  std::cout << report.str();
} catch (const std::exception& e) {
  std::cerr << "n5-cpu: " << e.what() << '\n';
  return 1;
}
