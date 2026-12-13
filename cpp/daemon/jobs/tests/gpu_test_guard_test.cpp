// What cmake/gpu_test_guard.cpp adds to every GPU test binary on Linux outside the sanitizer builds
// (issue #342), in a binary that links the guard and needs no GPU. The crash report, in forked children
// that fault: it names the signal and the faulting thread (a name that is not plain is withheld), gives
// the stack's words that point into code as a module file name and an offset, never a path, comes
// once and whole when two threads fault at once, and the child still dies of its own signal. The end
// without exit handlers, in this binary run again as a child: its exit code, its last printed line and
// its XML results are complete, and an exit handler registered in a test never runs. The guard says
// whether it is active (pld_gpu_test_guard_active); where it is not, the tests skip.
#include <gtest/gtest.h>

extern "C" bool pld_gpu_test_guard_active();

#if defined(__linux__)

#include <fcntl.h>
#include <poll.h>
#include <pthread.h>
#include <signal.h>
#include <sys/mman.h>
#include <sys/resource.h>
#include <sys/wait.h>
#include <unistd.h>

#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <regex>
#include <sstream>
#include <string>
#include <cstring>
#include <thread>
#include <vector>

namespace {

#define SKIP_UNLESS_ACTIVE() \
  if (!pld_gpu_test_guard_active()) GTEST_SKIP() << "the guard's crash report and exit are not active in this build"

struct Child {
  int status = 0;
  std::string err;
};

// Runs `body` in a child whose stderr is captured.
template <class F>
Child run_child(F body) {
  int fds[2];
  EXPECT_EQ(::pipe(fds), 0);
  const pid_t pid = ::fork();
  if (pid == 0) {
    const rlimit no_core{0, 0};
    ::setrlimit(RLIMIT_CORE, &no_core);  // the child's crash leaves no core file
    ::dup2(fds[1], 2);
    ::close(fds[0]);
    ::close(fds[1]);
    body();
    std::_Exit(0);
  }
  ::close(fds[1]);
  Child c;
  char buf[4096];
  for (ssize_t n; (n = ::read(fds[0], buf, sizeof buf)) > 0;) c.err.append(buf, static_cast<std::size_t>(n));
  ::close(fds[0]);
  ::waitpid(pid, &c.status, 0);
  return c;
}

[[gnu::noinline]] void fault() { *static_cast<int volatile*>(nullptr) = 1; }

volatile int after_call = 0;

int count(const std::string& s, const std::string& what) {
  int n = 0;
  for (std::size_t at = s.find(what); at != std::string::npos; at = s.find(what, at + what.size())) ++n;
  return n;
}

// One whole report: one header, one end, stack-word lines of the form "sp+0x<hex> <file>+0x<hex>", and
// no '/' in any captured byte.
void expect_report_form(const std::string& err) {
  EXPECT_EQ(err.find('/'), std::string::npos) << "a path in: " << err;
  EXPECT_EQ(count(err, "pld crash report: signal "), 1) << err;
  EXPECT_EQ(count(err, "pld crash report: end\n"), 1) << err;
  std::istringstream in(err);
  int words = 0;
  const std::regex word(R"(pld crash report:   sp\+0x[0-9a-f]+ [^ ]+\+0x[0-9a-f]+)");
  for (std::string line; std::getline(in, line);) {
    if (line.rfind("pld crash report:   ", 0) != 0) continue;
    ++words;
    EXPECT_TRUE(std::regex_match(line, word)) << line;
  }
  EXPECT_GT(words, 0) << err;
}

// The frame form is a stack scan for a mapped pc too: the unwinder is not async-signal-safe.
TEST(CrashReport, AFaultOnTheMainThreadIsReportedByAStackScanAndStillKillsTheProcess) {
  SKIP_UNLESS_ACTIVE();
  const Child c = run_child([] { fault(); });
  ASSERT_TRUE(WIFSIGNALED(c.status)) << c.status;
  EXPECT_EQ(WTERMSIG(c.status), SIGSEGV);
  EXPECT_NE(c.err.find("signal 11 (SIGSEGV) code 1, address 0x0, pc pld_daemon_gpu_test_guard_test+0x"),
            std::string::npos) << c.err;
  EXPECT_NE(c.err.find(", the main thread; the test program had not ended"), std::string::npos) << c.err;
  EXPECT_NE(c.err.find("pld crash report: stack words that point into code (return addresses among them):\n"),
            std::string::npos) << c.err;
  EXPECT_EQ(c.err.find("#0 "), std::string::npos) << "an unwound frame: " << c.err;
  expect_report_form(c.err);
}

TEST(CrashReport, AFaultOnAnotherThreadSaysWhichThread) {
  SKIP_UNLESS_ACTIVE();
  const Child c = run_child([] {
    std::thread t([] { fault(); });
    t.join();
  });
  ASSERT_TRUE(WIFSIGNALED(c.status)) << c.status;
  EXPECT_EQ(WTERMSIG(c.status), SIGSEGV);
  EXPECT_NE(c.err.find(", not the main thread"), std::string::npos) << c.err;
  expect_report_form(c.err);
}

// A thread whose code is unmapped under it (the shape of #342 on the L40S).
TEST(CrashReport, APcInNoMappingIsReported) {
  SKIP_UNLESS_ACTIVE();
  const Child c = run_child([] {
    void* page = ::mmap(nullptr, 4096, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    ::munmap(page, 4096);
    std::thread t([page] {
      reinterpret_cast<void (*)()>(page)();
      after_call = 1;  // not a tail call: the return address stays on the stack
    });
    t.join();
  });
  ASSERT_TRUE(WIFSIGNALED(c.status)) << c.status;
  EXPECT_EQ(WTERMSIG(c.status), SIGSEGV);
  EXPECT_NE(c.err.find(", pc ? (in no executable mapping: code unloaded under this thread, or a jump through a bad "
                       "pointer)\n"),
            std::string::npos) << c.err;
  // the call into the page left its return address, in the test binary, on the stack
  EXPECT_NE(c.err.find(" pld_daemon_gpu_test_guard_test+0x"), std::string::npos) << c.err;
  expect_report_form(c.err);
}

TEST(CrashReport, AnAbortIsReportedAndStillAborts) {
  SKIP_UNLESS_ACTIVE();
  const Child c = run_child([] { std::abort(); });
  ASSERT_TRUE(WIFSIGNALED(c.status)) << c.status;
  EXPECT_EQ(WTERMSIG(c.status), SIGABRT);
  EXPECT_NE(c.err.find("signal 6 (SIGABRT)"), std::string::npos) << c.err;
  expect_report_form(c.err);
}

// Driver threads can fault together (the L40S's two driver threads both run unloaded code). One report,
// whole, from whichever thread claims it; the process dies of the signal.
TEST(CrashReport, TwoThreadsFaultingAtOnceGiveOneWholeReport) {
  SKIP_UNLESS_ACTIVE();
  for (int round = 0; round < 20; ++round) {
    const Child c = run_child([] {
      static std::atomic<int> ready{0};
      auto both = [] {
        ready.fetch_add(1);
        while (ready.load() < 2) {
        }
        fault();
      };
      std::thread a(both), b(both);
      a.join();
      b.join();
    });
    ASSERT_TRUE(WIFSIGNALED(c.status)) << "round " << round << ": " << c.status;
    EXPECT_EQ(WTERMSIG(c.status), SIGSEGV) << "round " << round;
    expect_report_form(c.err);
    if (testing::Test::HasFailure()) break;
  }
}

// A thread's name is free-form: one that is not plain (here path-like) is not printed.
TEST(CrashReport, AThreadNameThatIsNotPlainIsWithheld) {
  SKIP_UNLESS_ACTIVE();
  const Child c = run_child([] {
    std::thread t([] {
      ::pthread_setname_np(::pthread_self(), "x/y.so");
      fault();
    });
    t.join();
  });
  ASSERT_TRUE(WIFSIGNALED(c.status)) << c.status;
  EXPECT_NE(c.err.find(" (name withheld), not the main thread"), std::string::npos) << c.err;
  EXPECT_EQ(c.err.find("x/y"), std::string::npos) << c.err;
  expect_report_form(c.err);
}

TEST(CrashReport, APlainThreadNameIsPrinted) {
  SKIP_UNLESS_ACTIVE();
  const Child c = run_child([] {
    std::thread t([] {
      ::pthread_setname_np(::pthread_self(), "[vkps] Update");
      fault();
    });
    t.join();
  });
  ASSERT_TRUE(WIFSIGNALED(c.status)) << c.status;
  EXPECT_NE(c.err.find(" ([vkps] Update), not the main thread"), std::string::npos) << c.err;
}

// Frames of 16 KiB whose first touch is their lowest byte, so that sp can move into the guard before
// anything faults. Built here it faults on a push with sp still on the readable stack (palladion-cpu,
// 2026-12-13), so this test does not show the unreadable-sp case; it checks that an overflow still gives
// one whole report and dies of SIGSEGV. The guard's scan reads only readable mappings for that case.
[[gnu::noinline]] int recurse(int depth) {
  volatile char* frame = static_cast<volatile char*>(__builtin_alloca(16 * 1024));
  frame[0] = static_cast<char>(depth);
  return recurse(depth + 1) + frame[0];
}

// A stack overflow on a thread with its own signal stack and a wide guard: one whole report, and the
// signal is the overflow's (a fault in the guard, SEGV_ACCERR).
TEST(CrashReport, AStackOverflowIsReportedWithoutReadingTheGuard) {
  SKIP_UNLESS_ACTIVE();
  const Child c = run_child([] {
    pthread_attr_t attr;
    ::pthread_attr_init(&attr);
    ::pthread_attr_setstacksize(&attr, 256 * 1024);
    ::pthread_attr_setguardsize(&attr, 64 * 1024);  // wider than a frame: sp lands in it, not past it
    pthread_t t;
    ::pthread_create(
        &t, &attr,
        [](void*) -> void* {
          static char alt[64 * 1024];  // the handler needs a stack of its own on an overflowed thread
          stack_t ss{};
          ss.ss_sp = alt;
          ss.ss_size = sizeof alt;
          ::sigaltstack(&ss, nullptr);
          recurse(0);
          return nullptr;
        },
        nullptr);
    ::pthread_join(t, nullptr);
  });
  ASSERT_TRUE(WIFSIGNALED(c.status)) << c.status;
  EXPECT_EQ(WTERMSIG(c.status), SIGSEGV);
  EXPECT_EQ(c.err.find('/'), std::string::npos) << c.err;
  EXPECT_EQ(count(c.err, "pld crash report: signal "), 1) << c.err;
  EXPECT_EQ(count(c.err, "pld crash report: end\n"), 1) << c.err;
  EXPECT_NE(c.err.find("code 2,"), std::string::npos) << "not a guard fault (SEGV_ACCERR): " << c.err;
}

// stderr a pipe that is full and not read until the child has ended: the report gives up within its
// budget and the child still dies of its signal, within a bound.
TEST(CrashReport, AFullStderrDoesNotHoldTheProcess) {
  SKIP_UNLESS_ACTIVE();
  int fds[2];
  ASSERT_EQ(::pipe(fds), 0);
  const int flags = ::fcntl(fds[1], F_GETFL);
  ::fcntl(fds[1], F_SETFL, flags | O_NONBLOCK);
  const char fill[4096] = {};
  while (::write(fds[1], fill, sizeof fill) > 0) {
  }
  ::fcntl(fds[1], F_SETFL, flags);  // the child's stderr blocks, as a real one does
  const pid_t pid = ::fork();
  if (pid == 0) {
    const rlimit no_core{0, 0};
    ::setrlimit(RLIMIT_CORE, &no_core);
    ::dup2(fds[1], 2);
    ::close(fds[0]);
    ::close(fds[1]);
    fault();
    std::_Exit(0);
  }
  ::close(fds[1]);
  int status = 0;
  const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(15);
  pid_t done = 0;
  while ((done = ::waitpid(pid, &status, WNOHANG)) == 0 && std::chrono::steady_clock::now() < until)
    ::poll(nullptr, 0, 50);
  if (done == 0) {
    ::kill(pid, SIGKILL);
    ::waitpid(pid, &status, 0);
  }
  ::close(fds[0]);
  ASSERT_NE(done, 0) << "the child was still writing its report after 15 s";
  ASSERT_TRUE(WIFSIGNALED(status)) << status;
  EXPECT_EQ(WTERMSIG(status), SIGSEGV);
}

TEST(CrashReport, NothingIsWrittenWhenNothingCrashes) {
  SKIP_UNLESS_ACTIVE();
  const Child c = run_child([] {});
  ASSERT_TRUE(WIFEXITED(c.status));
  EXPECT_EQ(WEXITSTATUS(c.status), 0);
  EXPECT_EQ(c.err, "");
}

// Run only as children of the ExitAfterTests tests (disabled otherwise).
void register_exit_handler() {
  std::atexit([] {
    std::puts("exit handler ran after the tests");
    std::fflush(stdout);
  });
}
TEST(ExitChild, DISABLED_RegistersAnExitHandlerAndPasses) { register_exit_handler(); }
TEST(ExitChild, DISABLED_RegistersAnExitHandlerAndFails) {
  register_exit_handler();
  ADD_FAILURE() << "deliberate";
}

struct SelfRun {
  int status = 0;
  std::string out, xml;
};

// This binary again, running one ExitChild test with XML output under fixed GoogleTest settings, whatever
// the parent's (no colour, one repeat, no shuffle, no sharding); stdout and stderr captured (a pipe:
// fully buffered, so an unflushed line would be lost).
SelfRun run_self(const std::string& test) {
  const std::string xml = testing::TempDir() + "pld_guard_exit_" + std::to_string(::getpid()) + ".xml";
  std::remove(xml.c_str());
  const std::string filter = "--gtest_filter=ExitChild." + test, output = "--gtest_output=xml:" + xml;
  int fds[2];
  EXPECT_EQ(::pipe(fds), 0);
  const pid_t pid = ::fork();
  if (pid == 0) {
    ::dup2(fds[1], 1);
    ::dup2(fds[1], 2);
    ::close(fds[0]);
    ::close(fds[1]);
    std::vector<std::string> gtest;  // every GTEST_* variable, by prefix (copied: unsetenv changes environ)
    for (char** e = environ; *e != nullptr; ++e)
      if (std::strncmp(*e, "GTEST_", 6) == 0) gtest.emplace_back(*e, std::strcspn(*e, "="));
    for (const std::string& v : gtest) ::unsetenv(v.c_str());
    ::execl("/proc/self/exe", "pld_daemon_gpu_test_guard_test", filter.c_str(), "--gtest_also_run_disabled_tests",
            output.c_str(), "--gtest_color=no", "--gtest_repeat=1", "--gtest_shuffle=0", "--gtest_brief=0",
            static_cast<char*>(nullptr));
    std::_Exit(127);
  }
  ::close(fds[1]);
  SelfRun r;
  char buf[4096];
  for (ssize_t n; (n = ::read(fds[0], buf, sizeof buf)) > 0;) r.out.append(buf, static_cast<std::size_t>(n));
  ::close(fds[0]);
  ::waitpid(pid, &r.status, 0);
  std::ifstream in(xml);
  r.xml.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
  std::remove(xml.c_str());
  return r;
}

// The last line of the output that starts with "[" (GoogleTest's own lines).
std::string last_bracket_line(const std::string& out) {
  std::istringstream in(out);
  std::string line, last;
  while (std::getline(in, line))
    if (!line.empty() && line[0] == '[') last = line;
  return last;
}

void expect_passing_run(const SelfRun& r) {
  ASSERT_TRUE(WIFEXITED(r.status)) << r.out;
  EXPECT_EQ(WEXITSTATUS(r.status), 0) << r.out;
  EXPECT_EQ(r.out.find("exit handler ran"), std::string::npos) << r.out;
  EXPECT_EQ(last_bracket_line(r.out), "[  PASSED  ] 1 test.") << r.out;
  ASSERT_FALSE(r.out.empty());
  EXPECT_EQ(r.out.back(), '\n') << r.out;
  EXPECT_NE(r.xml.find("name=\"DISABLED_RegistersAnExitHandlerAndPasses\""), std::string::npos) << r.xml;
  ASSERT_GE(r.xml.size(), 14u) << r.xml;
  EXPECT_EQ(r.xml.substr(r.xml.size() - 14), "</testsuites>\n") << r.xml;
}

TEST(ExitAfterTests, APassingRunEndsWithItsResultsCompleteAndNoExitHandlerRun) {
  SKIP_UNLESS_ACTIVE();
  expect_passing_run(run_self("DISABLED_RegistersAnExitHandlerAndPasses"));
}

TEST(ExitAfterTests, AFailingRunKeepsItsExitCodeAndItsResults) {
  SKIP_UNLESS_ACTIVE();
  const SelfRun r = run_self("DISABLED_RegistersAnExitHandlerAndFails");
  ASSERT_TRUE(WIFEXITED(r.status)) << r.out;
  EXPECT_EQ(WEXITSTATUS(r.status), 1) << r.out;
  EXPECT_EQ(r.out.find("exit handler ran"), std::string::npos) << r.out;
  EXPECT_EQ(last_bracket_line(r.out), "[  FAILED  ] ExitChild.DISABLED_RegistersAnExitHandlerAndFails") << r.out;
  EXPECT_NE(r.out.find(" 1 FAILED TEST\n"), std::string::npos) << r.out;
  EXPECT_NE(r.xml.find("deliberate"), std::string::npos) << r.xml;
  ASSERT_GE(r.xml.size(), 14u) << r.xml;
  EXPECT_EQ(r.xml.substr(r.xml.size() - 14), "</testsuites>\n") << r.xml;
}

// The parent's GoogleTest environment (ctest or a gate job may set sharding, colour, repeats) does not
// reach the child run.
TEST(ExitAfterTests, TheChildRunIgnoresTheParentsGoogleTestEnvironment) {
  SKIP_UNLESS_ACTIVE();
  ::setenv("GTEST_TOTAL_SHARDS", "7", 1);
  ::setenv("GTEST_SHARD_INDEX", "6", 1);
  ::setenv("GTEST_COLOR", "yes", 1);
  ::setenv("GTEST_REPEAT", "2", 1);
  ::setenv("GTEST_BREAK_ON_FAILURE", "1", 1);
  ::setenv("GTEST_THROW_ON_FAILURE", "1", 1);
  const SelfRun r = run_self("DISABLED_RegistersAnExitHandlerAndPasses");
  const SelfRun f = run_self("DISABLED_RegistersAnExitHandlerAndFails");
  for (const char* v : {"GTEST_TOTAL_SHARDS", "GTEST_SHARD_INDEX", "GTEST_COLOR", "GTEST_REPEAT", "GTEST_BREAK_ON_FAILURE",
                        "GTEST_THROW_ON_FAILURE"})
    ::unsetenv(v);
  expect_passing_run(r);
  EXPECT_EQ(r.out.find("\033["), std::string::npos) << "colour codes: " << r.out;
  // a failure neither traps nor throws: the run ends with GoogleTest's own failing status
  ASSERT_TRUE(WIFEXITED(f.status)) << f.status << ": " << f.out;
  EXPECT_EQ(WEXITSTATUS(f.status), 1) << f.out;
}

}  // namespace

#else
TEST(CrashReport, LinuxOnly) {
  EXPECT_FALSE(pld_gpu_test_guard_active());
  GTEST_SKIP() << "the crash report and the exit are installed on Linux only";
}
#endif
