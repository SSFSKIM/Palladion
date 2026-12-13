// What cmake/gpu_test_guard.cpp adds to every GPU test binary on Linux outside the sanitizer builds
// (issue #342), in a binary that links the guard and needs no GPU: the crash report, checked in forked
// children that fault (the report names the signal and the faulting thread, gives every frame as a
// module file name and an offset, no path anywhere, and the child still dies of its own signal), and
// the end without exit handlers, checked in this binary run again as a child: its exit code, its last
// printed line and its XML results are complete, and an exit handler registered in a test never runs.
#include <gtest/gtest.h>

#if defined(__SANITIZE_ADDRESS__) || defined(__SANITIZE_THREAD__)
#define PLD_GUARD_SANITIZED 1
#elif defined(__has_feature)
#if __has_feature(address_sanitizer) || __has_feature(thread_sanitizer)
#define PLD_GUARD_SANITIZED 1
#endif
#endif

#if defined(__linux__) && !defined(PLD_GUARD_SANITIZED)

#include <signal.h>
#include <sys/mman.h>
#include <sys/resource.h>
#include <sys/wait.h>
#include <unistd.h>

#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <regex>
#include <sstream>
#include <string>
#include <thread>

namespace {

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

// Every report line, and that each frame line is "<file name>+0x<hex>" or "?".
void expect_report_form(const std::string& err) {
  std::istringstream in(err);
  std::string line;
  int frames = 0;
  const std::regex frame(R"(pld crash report:   #\d+ (\?|[^/ ]+\+0x[0-9a-f]+))");
  for (; std::getline(in, line);) {
    if (line.rfind("pld crash report:", 0) != 0) continue;
    EXPECT_EQ(line.find('/'), std::string::npos) << "a path in: " << line;
    if (line.rfind("pld crash report:   #", 0) == 0) {
      ++frames;
      EXPECT_TRUE(std::regex_match(line, frame)) << line;
    }
  }
  EXPECT_GT(frames, 2) << err;
  EXPECT_NE(err.find("pld crash report: end"), std::string::npos) << err;
}

TEST(CrashReport, AFaultOnTheMainThreadIsReportedAndStillKillsTheProcess) {
  const Child c = run_child([] { fault(); });
  RecordProperty("report", c.err);  // the report itself, in --gtest_output=xml
  ASSERT_TRUE(WIFSIGNALED(c.status)) << c.status;
  EXPECT_EQ(WTERMSIG(c.status), SIGSEGV);
  EXPECT_NE(c.err.find("signal 11 (SIGSEGV) code 1, address 0x0, pc pld_daemon_gpu_test_guard_test+0x"),
            std::string::npos) << c.err;
  EXPECT_NE(c.err.find(", the main thread; the test program had not ended"), std::string::npos) << c.err;
  expect_report_form(c.err);
}

TEST(CrashReport, AFaultOnAnotherThreadSaysWhichThread) {
  const Child c = run_child([] {
    std::thread t([] { fault(); });
    t.join();
  });
  ASSERT_TRUE(WIFSIGNALED(c.status)) << c.status;
  EXPECT_EQ(WTERMSIG(c.status), SIGSEGV);
  EXPECT_NE(c.err.find(", not the main thread"), std::string::npos) << c.err;
  expect_report_form(c.err);
}

// A thread whose code is unmapped under it (the shape of #342 on the L40S): no unwinding, a stack scan.
TEST(CrashReport, APcInNoMappingIsReportedWithoutUnwinding) {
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
  EXPECT_NE(c.err.find(", pc ?\n"), std::string::npos) << c.err;
  EXPECT_NE(c.err.find(", not the main thread"), std::string::npos) << c.err;
  EXPECT_NE(c.err.find("the pc is in no executable mapping"), std::string::npos) << c.err;
  // the call into the page left its return address, in the test binary, on the stack
  EXPECT_NE(c.err.find(" pld_daemon_gpu_test_guard_test+0x"), std::string::npos) << c.err;
  EXPECT_NE(c.err.find("pld crash report: end"), std::string::npos) << c.err;
  std::istringstream in(c.err);
  for (std::string line; std::getline(in, line);)
    if (line.rfind("pld crash report:", 0) == 0) EXPECT_EQ(line.find('/'), std::string::npos) << line;
}

TEST(CrashReport, AnAbortIsReportedAndStillAborts) {
  const Child c = run_child([] { std::abort(); });
  ASSERT_TRUE(WIFSIGNALED(c.status)) << c.status;
  EXPECT_EQ(WTERMSIG(c.status), SIGABRT);
  EXPECT_NE(c.err.find("signal 6 (SIGABRT)"), std::string::npos) << c.err;
  expect_report_form(c.err);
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

// This binary again, running one ExitChild test with XML output; stdout and stderr captured (a pipe:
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
    ::execl("/proc/self/exe", "pld_daemon_gpu_test_guard_test", filter.c_str(), "--gtest_also_run_disabled_tests",
            output.c_str(), static_cast<char*>(nullptr));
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

// The last line of the output that starts with "[" (GoogleTest's own lines), and whether the output ends
// with a whole line.
std::string last_bracket_line(const std::string& out) {
  std::istringstream in(out);
  std::string line, last;
  while (std::getline(in, line))
    if (!line.empty() && line[0] == '[') last = line;
  return last;
}

TEST(ExitAfterTests, APassingRunEndsWithItsResultsCompleteAndNoExitHandlerRun) {
  const SelfRun r = run_self("DISABLED_RegistersAnExitHandlerAndPasses");
  ASSERT_TRUE(WIFEXITED(r.status)) << r.out;
  EXPECT_EQ(WEXITSTATUS(r.status), 0) << r.out;
  EXPECT_EQ(r.out.find("exit handler ran"), std::string::npos) << r.out;
  EXPECT_EQ(last_bracket_line(r.out), "[  PASSED  ] 1 test.") << r.out;
  EXPECT_EQ(r.out.back(), '\n') << r.out;
  EXPECT_NE(r.xml.find("name=\"DISABLED_RegistersAnExitHandlerAndPasses\""), std::string::npos) << r.xml;
  ASSERT_GE(r.xml.size(), 14u) << r.xml;
  EXPECT_EQ(r.xml.substr(r.xml.size() - 14), "</testsuites>\n") << r.xml;
}

TEST(ExitAfterTests, AFailingRunKeepsItsExitCodeAndItsResults) {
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

TEST(CrashReport, NothingIsWrittenWhenNothingCrashes) {
  const Child c = run_child([] {});
  ASSERT_TRUE(WIFEXITED(c.status));
  EXPECT_EQ(WEXITSTATUS(c.status), 0);
  EXPECT_EQ(c.err, "");
}

}  // namespace

#else
TEST(CrashReport, LinuxOutsideTheSanitizersOnly) { GTEST_SKIP() << "the crash report is installed only there"; }
#endif
