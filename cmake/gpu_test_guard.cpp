// Linked into every GPU test binary (pld_test with LABELS gpu, and the RHI battery):
// on a machine whose tools/env sets a load limit (~/.config/palladion/machine.env),
// the binary refuses to start while the one-minute load is above
// PALLADION_LOAD_CEILING, and stops itself if the load rises above
// PALLADION_LOAD_STOP while it runs. A GPU watchdog under a loaded machine can
// restart the GPU, which on a shared desktop is the owner's whole screen; a test
// that refuses or stops is a failure to rerun. Neither variable set: no guard.
//
// On Linux, outside the sanitizer builds, it also installs a crash report (issue #342): on SIGSEGV,
// SIGBUS, SIGABRT, SIGILL or SIGFPE the binary writes to stderr the signal, the faulting address and
// pc, the faulting thread (id, name, main or not), whether the test program had ended, and the
// thread's frames as a module file name and an offset (never a path: the lines are quoted on GitHub;
// `addr2line -e <module> <offset>` resolves them), then dies of the same signal, so ctest records the
// crash as before. Nothing changes when nothing crashes. Only async-signal-safe calls, except
// backtrace(), whose unwinder is loaded at start. Modules come from /proc/self/maps read in the
// handler, not dladdr(), which takes the loader's lock (held by a dlclose on another thread, it would
// hang the handler). A pc in no executable mapping (on the L40S's NVIDIA 570 driver, the driver's
// "[vkps] Update" thread running libnvidia-eglcore after the driver's exit teardown unloaded it) is not
// unwound, since the unwinder reads the code at the pc; the report lists the stack words that point
// into code instead. The sanitizers keep their own reports.
//
// Also on Linux outside the sanitizer builds, the binary ends without running exit handlers or library
// finalizers once the test program is over (#342): on the L40S's NVIDIA 570 driver those include the
// driver's own teardown, which dlcloses libnvidia-eglcore while the driver's "[vkps] Update" thread
// still runs code in it, a SIGSEGV after every test passed in about 1 run in 5. When GoogleTest
// reports the end of the test program, a handler is registered with on_exit; registered last, it
// runs first when main returns, flushes every stdio stream and calls _exit with main's status. So the
// exit code is the binary's own (GoogleTest's, or a main's that does more after RUN_ALL_TESTS), and
// every result file and printed line is complete before the end. The process's end releases the GPU,
// as palladiond (crash-only) relies on. The cost: on Linux, GPU test binaries outside the sanitizer
// builds no longer exercise the exit-time teardown of our own statics or the driver's; the sanitize
// preset still does (its leak check is an exit handler).
#include <stdlib.h>  // getloadavg

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <thread>

#if defined(__SANITIZE_ADDRESS__) || defined(__SANITIZE_THREAD__)
#define PLD_GUARD_SANITIZED 1
#elif defined(__has_feature)
#if __has_feature(address_sanitizer) || __has_feature(thread_sanitizer)
#define PLD_GUARD_SANITIZED 1
#endif
#endif

#if defined(__linux__) && !defined(PLD_GUARD_SANITIZED)
#define PLD_GUARD_CRASH_REPORT 1
#include <execinfo.h>
#include <fcntl.h>
#include <signal.h>
#include <sys/syscall.h>
#include <ucontext.h>
#include <unistd.h>

#include <cstddef>
#include <cstring>

#include <gtest/gtest.h>
#endif

namespace {

double limit(const char* name) {
  const char* text = std::getenv(name);
  if (text == nullptr || *text == '\0') return 0;
  char* end = nullptr;
  double value = std::strtod(text, &end);
  if (*end != '\0' || !(value > 0)) {
    std::fprintf(stderr, "GPU test not started: %s=%s is not a positive number (tools/env, machine.env)\n", name, text);
    std::_Exit(3);
  }
  return value;
}

double load() {
  double l[1] = {0};
  return getloadavg(l, 1) == 1 ? l[0] : 0;
}

struct Guard {
  Guard() {
    double ceiling = limit("PALLADION_LOAD_CEILING");
    double stop = limit("PALLADION_LOAD_STOP");
    if (ceiling > 0 && load() > ceiling) {
      std::fprintf(stderr, "GPU test not started: the one-minute load is %.1f, above PALLADION_LOAD_CEILING=%g "
                           "(this machine's machine.env); rerun when the machine is quieter\n", load(), ceiling);
      std::_Exit(3);
    }
    if (stop > 0) {
      std::thread([stop] {
        for (;;) {
          std::this_thread::sleep_for(std::chrono::seconds(3));
          if (double l = load(); l > stop) {
            std::fprintf(stderr, "GPU test stopped: the one-minute load rose to %.1f, above PALLADION_LOAD_STOP=%g "
                                 "(this machine's machine.env); rerun when the machine is quieter\n", l, stop);
            std::_Exit(3);
          }
        }
      }).detach();
    }
  }
} guard;

}  // namespace

#if defined(PLD_GUARD_CRASH_REPORT)
namespace {
namespace crash_report {

volatile sig_atomic_t program_ended = 0;

void put(const char* s) {
  std::size_t n = std::strlen(s);
  while (n > 0) {
    ssize_t w = ::write(2, s, n);
    if (w <= 0) return;
    s += w;
    n -= static_cast<std::size_t>(w);
  }
}

void put_hex(unsigned long v) {
  char b[19];
  int i = 18;
  b[i] = '\0';
  do {
    b[--i] = "0123456789abcdef"[v & 15];
    v >>= 4;
  } while (v != 0);
  b[--i] = 'x';
  b[--i] = '0';
  put(b + i);
}

void put_dec(long v) {
  char b[24];
  int i = 23;
  b[i] = '\0';
  unsigned long u = v < 0 ? 0UL - static_cast<unsigned long>(v) : static_cast<unsigned long>(v);
  do {
    b[--i] = static_cast<char>('0' + u % 10);
    u /= 10;
  } while (u != 0);
  if (v < 0) b[--i] = '-';
  put(b + i);
}

// The process's file mappings, parsed from /proc/self/maps in the handler (static storage: no
// allocation). base is the lowest start of any mapping of the same file.
struct Mapping {
  unsigned long start, end;
  bool exec;
  int name;  // offset of the file name (no directory) in names, or -1
};
constexpr int kMaxMappings = 4096;
Mapping mappings[kMaxMappings];
int mapping_count = 0;
char names[1 << 16];
int names_used = 0;
char maps_text[1 << 20];

unsigned long parse_hex(const char*& p) {
  unsigned long v = 0;
  for (;; ++p) {
    char c = *p;
    int d = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
    if (d < 0) return v;
    v = v * 16 + static_cast<unsigned long>(d);
  }
}

void read_maps() {
  int fd = ::open("/proc/self/maps", O_RDONLY | O_CLOEXEC);
  if (fd < 0) return;
  std::size_t used = 0;
  for (ssize_t n; used + 1 < sizeof maps_text && (n = ::read(fd, maps_text + used, sizeof maps_text - 1 - used)) > 0;)
    used += static_cast<std::size_t>(n);
  ::close(fd);
  maps_text[used] = '\0';
  for (const char* p = maps_text; *p != '\0' && mapping_count < kMaxMappings;) {
    const char* eol = p;
    while (*eol != '\0' && *eol != '\n') ++eol;
    Mapping m{};
    m.start = parse_hex(p);
    if (*p == '-') ++p;
    m.end = parse_hex(p);
    m.name = -1;
    while (p < eol && *p == ' ') ++p;
    m.exec = eol - p > 2 && p[2] == 'x';
    // five fields (perms, offset, dev, inode) then the path, if any
    int field = 0;
    while (p < eol && field < 4) {
      while (p < eol && *p == ' ') ++p;
      while (p < eol && *p != ' ') ++p;
      ++field;
    }
    while (p < eol && *p == ' ') ++p;
    if (p < eol && *p == '/') {
      const char* base = p;
      for (const char* q = p; q < eol; ++q)
        if (*q == '/') base = q + 1;
      std::size_t len = static_cast<std::size_t>(eol - base);
      // a later mapping of the same file shares the earlier name
      for (int i = mapping_count - 1; i >= 0 && m.name < 0; --i)
        if (mappings[i].name >= 0 && std::strlen(names + mappings[i].name) == len &&
            std::memcmp(names + mappings[i].name, base, len) == 0)
          m.name = mappings[i].name;
      if (m.name < 0 && names_used + static_cast<int>(len) + 1 <= static_cast<int>(sizeof names)) {
        std::memcpy(names + names_used, base, len);
        names[names_used + static_cast<int>(len)] = '\0';
        m.name = names_used;
        names_used += static_cast<int>(len) + 1;
      }
    }
    mappings[mapping_count++] = m;
    p = *eol == '\n' ? eol + 1 : eol;
  }
}

int mapping_of(unsigned long a) {
  for (int i = 0; i < mapping_count; ++i)
    if (a >= mappings[i].start && a < mappings[i].end) return i;
  return -1;
}

// "<file>+0x<offset from the file's base>", or "?" outside every file mapping.
void put_place(unsigned long a) {
  for (int i = 0; i < mapping_count; ++i) {
    if (a < mappings[i].start || a >= mappings[i].end) continue;
    if (mappings[i].name < 0) break;
    unsigned long base = mappings[i].start;
    for (int j = 0; j < mapping_count; ++j)
      if (mappings[j].name == mappings[i].name && mappings[j].start < base) base = mappings[j].start;
    put(names + mappings[i].name);
    put("+");
    put_hex(a - base);
    return;
  }
  put("?");
}

void put_thread_name(long tid) {
  char path[64] = "/proc/self/task/";
  char digits[24];
  int i = 23;
  digits[i] = '\0';
  do {
    digits[--i] = static_cast<char>('0' + tid % 10);
    tid /= 10;
  } while (tid != 0);
  std::strcat(path, digits + i);
  std::strcat(path, "/comm");
  char name[32] = {};
  int fd = ::open(path, O_RDONLY | O_CLOEXEC);
  if (fd < 0) return;
  ssize_t n = ::read(fd, name, sizeof name - 1);
  ::close(fd);
  if (n <= 0) return;
  if (name[n - 1] == '\n') name[n - 1] = '\0';
  put(" (");
  put(name);
  put(")");
}

const char* signal_name(int s) {
  switch (s) {
    case SIGSEGV: return "SIGSEGV";
    case SIGBUS: return "SIGBUS";
    case SIGABRT: return "SIGABRT";
    case SIGILL: return "SIGILL";
    case SIGFPE: return "SIGFPE";
  }
  return "?";
}

constexpr int kSignals[] = {SIGSEGV, SIGBUS, SIGABRT, SIGILL, SIGFPE};
volatile sig_atomic_t reporting = 0;

void on_crash(int s, siginfo_t* info, void* context) {
  const long tid = ::syscall(SYS_gettid);
  const pid_t pid = ::getpid();
  if (reporting == 0) {  // a second fault while reporting: just the default action
    reporting = 1;
    ::alarm(5);
    read_maps();
    put("\npld crash report: signal ");
    put_dec(s);
    put(" (");
    put(signal_name(s));
    put(") code ");
    put_dec(info->si_code);
    put(", address ");
    put_hex(reinterpret_cast<unsigned long>(info->si_addr));
#if defined(__x86_64__)
    const unsigned long pc = static_cast<unsigned long>(static_cast<ucontext_t*>(context)->uc_mcontext.gregs[REG_RIP]);
#elif defined(__aarch64__)
    const unsigned long pc = static_cast<ucontext_t*>(context)->uc_mcontext.pc;
#else
    const unsigned long pc = 0;
#endif
    put(", pc ");
    put_place(pc);
    put("\npld crash report: thread ");
    put_dec(tid);
    put_thread_name(tid);
    put(tid == pid ? ", the main thread" : ", not the main thread");
    put(program_ended != 0 ? "; the test program had ended (exit was under way)\n"
                           : "; the test program had not ended\n");
#if defined(__x86_64__)
    const unsigned long sp = static_cast<unsigned long>(static_cast<ucontext_t*>(context)->uc_mcontext.gregs[REG_RSP]);
#elif defined(__aarch64__)
    const unsigned long sp = static_cast<ucontext_t*>(context)->uc_mcontext.sp;
#else
    const unsigned long sp = 0;
#endif
    const int at = mapping_of(pc);
    if (at < 0 || !mappings[at].exec) {
      // The unwinder reads the code at the pc (to recognize a signal frame) and would fault again. In its place,
      // the words on this thread's stack that point into a module's code: return addresses among them.
      put("pld crash report: the pc is in no executable mapping (code unloaded under this thread, or a jump through a "
          "bad pointer); not unwound. Stack words that point into code:\n");
      const int st = mapping_of(sp);
      const unsigned long end = st < 0 ? sp : mappings[st].end;
      int shown = 0;
      for (unsigned long w = sp; w + sizeof(unsigned long) <= end && w < sp + 4096 * sizeof(unsigned long) && shown < 32;
           w += sizeof(unsigned long)) {
        const unsigned long v = *reinterpret_cast<const unsigned long*>(w);
        const int m = mapping_of(v);
        if (m < 0 || !mappings[m].exec || mappings[m].name < 0) continue;
        put("pld crash report:   sp+");
        put_hex(w - sp);
        put(" ");
        put_place(v);
        put("\n");
        ++shown;
      }
      put("pld crash report: end\n");
      ::signal(s, SIG_DFL);
      ::syscall(SYS_tgkill, pid, tid, s);
      return;
    }
    void* frames[64];
    const int n = ::backtrace(frames, 64);
    for (int i = 0; i < n; ++i) {
      put("pld crash report:   #");
      put_dec(i);
      put(" ");
      put_place(reinterpret_cast<unsigned long>(frames[i]));
      put("\n");
    }
    put("pld crash report: end\n");
  }
  (void)context;
  ::signal(s, SIG_DFL);
  ::syscall(SYS_tgkill, pid, tid, s);  // delivered as the handler returns (the signal is blocked until then)
}

void end_without_exit_handlers(int status, void*) {
  std::fflush(nullptr);
  ::_exit(status);
}

struct EndListener : testing::EmptyTestEventListener {
  void OnTestProgramEnd(const testing::UnitTest&) override {
    program_ended = 1;
    ::on_exit(end_without_exit_handlers, nullptr);  // after every exit handler registered so far: it runs first
  }
};

struct Install {
  Install() {
    void* warm[2];
    ::backtrace(warm, 2);  // loads the unwinder now, not in the handler
    static char stack[1 << 16];
    stack_t alt{};
    alt.ss_sp = stack;
    alt.ss_size = sizeof stack;
    ::sigaltstack(&alt, nullptr);  // this (the main) thread's; other threads report on their own stacks
    struct sigaction sa{};
    sa.sa_sigaction = on_crash;
    sa.sa_flags = SA_SIGINFO | SA_ONSTACK;
    sigemptyset(&sa.sa_mask);
    for (int s : kSignals) ::sigaction(s, &sa, nullptr);
    testing::UnitTest::GetInstance()->listeners().Append(new EndListener);
  }
} install;

}  // namespace crash_report
}  // namespace
#endif
