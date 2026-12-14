// testkit's process-wide setting (pld_gpu_battery_flow): a test binary's stdout is unbuffered.
#include <gtest/gtest.h>

#include <cstdio>
#include <csignal>
#include <unistd.h>

namespace {

// Prints a line and then part of one to stdout, sent where the death test reads (stderr's pipe), and ends by a signal
// that flushes nothing: SIGKILL, as the gate's bound or a person ends a process, and as a trap ends one. (std::abort
// flushes stdio on macOS and not on Linux: an abort alone would pass here on macOS whatever the buffering.)
void printThenDie() {
    dup2(STDERR_FILENO, STDOUT_FILENO);
    std::printf("[flow] a whole line\n[flow] and a partial one");
    kill(getpid(), SIGKILL);
}

}  // namespace

// A battery process's stdout is unbuffered from before main (testkit.cpp), so what a case printed to it is in the log
// when the process dies, however it dies, a line still without its newline included.
TEST(TestkitDeathTest, WhatACasePrintedToStdoutIsInTheLogWhenTheProcessDies) {
    GTEST_FLAG_SET(death_test_style, "threadsafe");
    EXPECT_DEATH(printThenDie(), "\\[flow\\] a whole line\n\\[flow\\] and a partial one");
}
