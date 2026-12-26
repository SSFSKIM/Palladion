#include "palladion/sim/run.h"

#include <fcntl.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <condition_variable>
#include <cstring>
#include <deque>
#include <exception>
#include <fstream>
#include <mutex>
#include <stdexcept>
#include <system_error>
#include <thread>

#include "palladion/curve/shape_key.h"
#include "palladion/ir/container.h"

namespace palladion::sim {

namespace fs = std::filesystem;

namespace {

ir::Hash hash_of(std::string_view what, std::span<const std::uint8_t> a, std::span<const std::uint8_t> b) {
  Bytes all(what.begin(), what.end());
  all.insert(all.end(), a.begin(), a.end());
  all.insert(all.end(), b.begin(), b.end());
  return ir::blake3(all);
}

[[noreturn]] void failed(const std::string& what, const fs::path& path) {
  throw std::runtime_error(what + " " + path.string() + ": " + std::strerror(errno));
}

struct File {
  int fd;
  ~File() { ::close(fd); }
};

}  // namespace

// ---- names

Names::Names(const Plan& plan) {
  names.reserve(plan.moments() + 1), given.reserve(plan.moments() + 1);
  names.push_back(plan.start()), given.push_back({});
  for (std::uint32_t n = 1; n <= plan.moments(); ++n) {
    given.push_back(ir::blake3(plan.given(n)));
    names.push_back(hash_of("palladion.step/1", names.back().bytes, given.back().bytes));
  }
}

// ---- the blob store

fs::path Store::path(const Digest& digest) const {
  const std::string hex = curve::to_hex(digest);
  return root / "sha256" / hex.substr(0, 2) / hex;
}
bool Store::has(const Digest& digest, std::uint64_t size) const {
  std::error_code ec;
  const std::uint64_t is = fs::file_size(path(digest), ec);
  return !ec && is == size;
}
Digest Store::put(std::span<const std::uint8_t> bytes) const {
  const Digest digest = curve::sha256(bytes);
  if (has(digest, bytes.size())) return digest;
  const fs::path to = path(digest);
  std::error_code ec;
  fs::create_directories(to.parent_path(), ec);
  if (std::string error; !ir::write_file_atomic(to, bytes, error)) throw std::runtime_error("writing " + to.string() + ": " + error);
  return digest;
}
std::optional<Bytes> Store::get(const Digest& digest, std::uint64_t size) const {
  std::ifstream in(path(digest), std::ios::binary);
  if (!in) return std::nullopt;
  Bytes out(size);
  if (!in.read(reinterpret_cast<char*>(out.data()), std::streamsize(size)) || in.peek() != EOF || curve::sha256(out) != digest) return std::nullopt;
  return out;
}

// ---- the list
// A head, then records: how many bytes, the first four of their hash, the bytes. Numbers as they lie on every machine that
// runs us, lowest byte first.

namespace {

constexpr char kMagic[16] = {'p', 'a', 'l', 'l', 'a', 'd', 'i', 'o', 'n', '.', 'r', 'u', 'n', '/', '1', '\n'};

struct Writer {
  Bytes out;
  template <class T>
  void put(const T& v) {
    static_assert(std::is_trivially_copyable_v<T>);
    const auto* p = reinterpret_cast<const std::uint8_t*>(&v);
    out.insert(out.end(), p, p + sizeof v);
  }
};
struct Reader {
  std::span<const std::uint8_t> in;
  bool good = true;
  template <class T>
  T get() {
    T v{};
    if (in.size() < sizeof v) {
      good = false;
      return v;
    }
    std::memcpy(&v, in.data(), sizeof v);
    in = in.subspan(sizeof v);
    return v;
  }
};

Bytes written(const Entry& e) {
  Writer w;
  w.put(e.moment), w.put(e.name.bytes), w.put(e.kept), w.put(e.kept_size);
  w.put(e.measures.seconds), w.put(e.measures.fastest), w.put(e.measures.shortest), w.put(e.measures.again), w.put(e.measures.touching);
  w.put(std::uint32_t(e.samples.size()));
  for (const Entry::Sample& s : e.samples) w.put(s.digest), w.put(s.size), w.put(s.low), w.put(s.high), w.put(s.fastest);
  w.put(std::uint32_t(e.machine.size()));
  w.out.insert(w.out.end(), e.machine.begin(), e.machine.end());
  return std::move(w.out);
}
std::optional<Entry> entry_of(std::span<const std::uint8_t> bytes) {
  Reader r{bytes};
  Entry e;
  e.moment = r.get<std::uint32_t>(), e.name.bytes = r.get<Digest>(), e.kept = r.get<Digest>(), e.kept_size = r.get<std::uint64_t>();
  e.measures.seconds = r.get<double>(), e.measures.fastest = r.get<double>(), e.measures.shortest = r.get<double>();
  e.measures.again = r.get<std::uint32_t>(), e.measures.touching = r.get<std::uint32_t>();
  for (std::uint32_t n = r.get<std::uint32_t>(); r.good && n > 0; --n) {
    Entry::Sample s;
    s.digest = r.get<Digest>(), s.size = r.get<std::uint64_t>();
    s.low = r.get<std::array<float, 3>>(), s.high = r.get<std::array<float, 3>>(), s.fastest = r.get<std::array<float, 3>>();
    e.samples.push_back(s);
  }
  if (const auto n = r.get<std::uint32_t>(); r.good && r.in.size() == n) e.machine.assign(r.in.begin(), r.in.end());
  else return std::nullopt;
  return e;
}

}  // namespace

List::List(const fs::path& blobs, const ir::Hash& start) {
  const std::string hex = start.hex();
  file_ = blobs / "runs" / hex.substr(0, 2) / hex;
  read();
}

void List::read() {
  std::ifstream in(file_, std::ios::binary | std::ios::ate);
  if (!in) return;
  const std::uint64_t size = std::uint64_t(in.tellg());
  if (size <= good_) return;
  Bytes all(size - good_);
  in.seekg(std::streamoff(good_));
  if (!in.read(reinterpret_cast<char*>(all.data()), std::streamsize(all.size()))) return;
  std::span<const std::uint8_t> rest = all;
  if (good_ == 0) {
    if (rest.size() < sizeof kMagic || std::memcmp(rest.data(), kMagic, sizeof kMagic) != 0) return;
    rest = rest.subspan(sizeof kMagic), good_ = sizeof kMagic;
  }
  while (rest.size() >= 8) {
    std::uint32_t bytes, check, is;
    std::memcpy(&bytes, rest.data(), 4), std::memcpy(&check, rest.data() + 4, 4);
    if (rest.size() - 8 < bytes) break;
    const auto record = rest.subspan(8, bytes);
    std::memcpy(&is, ir::blake3(record).bytes.data(), 4);
    std::optional<Entry> e = is == check ? entry_of(record) : std::nullopt;
    if (!e) break;
    const ir::Hash name = e->name;
    entries_.insert_or_assign(name, std::move(*e));
    rest = rest.subspan(8 + bytes), good_ += 8 + bytes;
  }
}

const Entry* List::find(const ir::Hash& name) const {
  const auto it = entries_.find(name);
  return it == entries_.end() ? nullptr : &it->second;
}

std::uint32_t List::reach(const Names& names) const {
  std::uint32_t n = 0;
  while (n < names.names.size() && find(names.names[n])) ++n;
  return n;
}

void List::add(const Entry& entry) {
  std::error_code ec;
  fs::create_directories(file_.parent_path(), ec);
  const File f{::open(file_.c_str(), O_RDWR | O_CREAT | O_CLOEXEC, 0644)};
  if (f.fd < 0) failed("opening", file_);
  if (::flock(f.fd, LOCK_EX) != 0) failed("locking", file_);
  read();  // what another process has added meanwhile
  Writer w;
  if (good_ == 0) w.out.insert(w.out.end(), kMagic, kMagic + sizeof kMagic);
  const Bytes record = written(entry);
  std::uint32_t check;
  std::memcpy(&check, ir::blake3(record).bytes.data(), 4);
  w.put(std::uint32_t(record.size())), w.put(check);
  w.out.insert(w.out.end(), record.begin(), record.end());
  if (::ftruncate(f.fd, off_t(good_)) != 0) failed("shortening", file_);  // a record that was cut short
  for (std::size_t at = 0; at < w.out.size();) {
    const ssize_t n = ::pwrite(f.fd, w.out.data() + at, w.out.size() - at, off_t(good_ + at));
    if (n < 0 && errno == EINTR) continue;
    if (n <= 0) failed("writing", file_);
    at += std::size_t(n);
  }
  good_ += w.out.size();
  entries_.insert_or_assign(entry.name, entry);
}

// ---- the loop

namespace {

// Hashes and writes beside the solver, in order: the blobs of a moment, then its record.
class Behind {
 public:
  Behind() : thread_([this] { work(); }) {}
  ~Behind() {
    {
      const std::lock_guard lock(m_);
      over_ = true;
    }
    more_.notify_all();
    thread_.join();
  }
  void then(std::function<void()> f) {
    std::unique_lock lock(m_);
    less_.wait(lock, [&] { return todo_.size() < 4 || error_; });
    if (error_) std::rethrow_exception(error_);
    todo_.push_back(std::move(f));
    more_.notify_one();
  }
  void wait() {
    std::unique_lock lock(m_);
    less_.wait(lock, [&] { return (todo_.empty() && !busy_) || error_; });
    if (error_) std::rethrow_exception(error_);
  }

 private:
  void work() {
    for (std::unique_lock lock(m_);;) {
      more_.wait(lock, [&] { return over_ || !todo_.empty(); });
      if (todo_.empty()) return;
      const std::function<void()> f = std::move(todo_.front());
      todo_.pop_front(), busy_ = true;
      lock.unlock();
      std::exception_ptr error;
      try {
        f();
      } catch (...) {
        error = std::current_exception();
      }
      lock.lock();
      busy_ = false;
      if (error) error_ = error, todo_.clear();
      less_.notify_all();
      if (error) return;
    }
  }
  std::mutex m_;
  std::condition_variable more_, less_;
  std::deque<std::function<void()>> todo_;
  std::exception_ptr error_;
  bool over_ = false, busy_ = false;
  std::thread thread_;
};

}  // namespace

Runner::Runner(const Plan& plan, const Names& names, Store store, std::string machine)
    : plan_(plan), names_(names), store_(std::move(store)), machine_(std::move(machine)) {}

Progress Runner::run(List& list, gpu::Device* card, const Stop& stop, std::uint32_t until) {
  using Clock = std::chrono::steady_clock;
  Progress out;
  const std::uint32_t last = std::min(plan_.moments(), until), second = std::max(plan_.a_second, 1u), often = plan_.keeps ? plan_.keeps : std::max(second / 2, 1u);
  out.reached = list.reach(names_);
  out.whole = out.reached > plan_.moments();
  if (out.reached > last) return out;
  if (!solver_) solver_ = plan_.solver(card), solver_->begin(), at_ = 0;

  // Where the solver goes on from: where it stands, or the last state before the list's end that is kept.
  const std::uint32_t end = out.reached == 0 ? 0 : out.reached - 1;  // the last moment there is
  if (out.reached > 0 && at_ != end) {
    std::uint32_t from = 0;
    std::optional<Bytes> kept;
    for (std::uint32_t n = end; n > 0 && !kept && n != at_; --n)
      if (const Entry& e = *list.find(names_.names[n]); e.kept_size) kept = store_.get(e.kept, e.kept_size), from = n;
    if (kept) solver_->restore(*kept), at_ = from;
    else if (at_ > end) solver_->begin(), at_ = 0;
  }

  // How many moments in a row, up to the one before n, had the samples of the one before them and were given the same.
  const auto rested = [&](std::uint32_t n) { return n > 1 && names_.given[n] == names_.given[n - 1]; };
  const auto still_at = [&](std::uint32_t n) {  // by the list
    std::uint32_t k = 0;
    while (n > k + 1 && k < second) {
      const Entry &a = *list.find(names_.names[n - k - 1]), &b = *list.find(names_.names[n - k - 2]);
      if (a.samples.empty() || a.samples != b.samples || !rested(n - k - 1)) break;
      ++k;
    }
    return k;
  };

  // No solver runs where all has lain still for a second.
  std::vector<Entry::Sample> samples;
  if (at_ > 0) samples = list.find(names_.names[at_])->samples;

  // What follows the kept state is worked out a second time and compared: a test of the solver that costs nothing more.
  while (at_ < end) {
    const std::uint32_t n = at_ + 1;
    if (still_at(n) < second || !rested(n)) {
      solver_->step(plan_.given(n), {});
      if (n >= plan_.settle) {
        const std::vector<Block> blocks = solver_->samples();
        const Entry& e = *list.find(names_.names[n]);
        for (std::size_t i = 0; i < blocks.size(); ++i) {
          const Digest is = blocks[i].same ? samples.at(i).digest : curve::sha256(blocks[i].bytes);
          if (i >= e.samples.size() || is != e.samples[i].digest) {
            ++out.differed;
            break;
          }
        }
      }
      ++out.repeated;
    }
    samples = list.find(names_.names[n])->samples;
    at_ = n;
  }

  // From here on `behind` alone reads and writes the list, and what the last samples were.
  Behind behind;
  std::vector<Entry::Sample> now = samples;
  const auto note = [&](Entry e, std::vector<Block> blocks, Bytes state) {
    behind.then([this, &list, &now, first = plan_.settle, e = std::move(e), blocks = std::move(blocks), state = std::move(state)]() mutable {
      now.resize(std::max(now.size(), blocks.size()));
      for (std::size_t i = 0; i < blocks.size(); ++i)
        if (const Block& b = blocks[i]; !b.same) now[i] = {store_.put(b.bytes), b.bytes.size(), b.low, b.high, b.fastest};
      if (e.moment >= first) e.samples = now;
      if (!state.empty()) e.kept = store_.put(state), e.kept_size = state.size();
      list.add(e);
    });
  };
  std::uint32_t still = out.reached == 0 ? 0 : still_at(out.reached), since = 0;
  bool kept_here = out.reached > 0 && list.find(names_.names[end])->kept_size;
  for (std::uint32_t n = out.reached; n <= last; ++n) {
    const Stop leave = out.worked_out ? stop : Stop{};  // each call gets somewhere, however short its time
    if (leave && leave()) break;
    const auto began = Clock::now();
    Entry e;
    e.moment = n, e.name = names_.names[n], e.machine = machine_;
    std::vector<Block> blocks;
    const bool asleep = still >= second && rested(n);
    if (!asleep) {
      if (n > 0 && !solver_->step(plan_.given(n), leave)) break;
      if (n >= plan_.settle) blocks = solver_->samples();
      e.measures = solver_->measures();
    }
    at_ = n;
    e.measures.seconds = std::chrono::duration<double>(Clock::now() - began).count();
    const bool same = n > plan_.settle && std::all_of(blocks.begin(), blocks.end(), [](const Block& b) { return b.same; });
    still = same && rested(n) ? still + 1 : 0;
    Bytes state;
    if (!asleep && (++since >= often || n == last)) state = solver_->keep(), since = 0;
    kept_here = !state.empty();
    note(std::move(e), std::move(blocks), std::move(state));
    ++out.worked_out, out.slept += asleep;
    out.reached = n + 1;
  }
  behind.wait();
  // Who goes on in another process begins here.
  if (out.worked_out && !kept_here) {
    Entry e = *list.find(names_.names[out.reached - 1]);
    const Bytes state = solver_->keep();
    e.kept = store_.put(state), e.kept_size = state.size();
    list.add(e);
  }
  out.whole = out.reached > plan_.moments();
  return out;
}

}  // namespace palladion::sim
