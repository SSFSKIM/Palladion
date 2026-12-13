// A program run with no shell (posix_spawnp: argv as given, the program found on PATH), its
// standard output read through a pipe: for the tests that run pld-scene or nm.
#pragma once
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>

#include <cerrno>
#include <string>
#include <vector>

extern char** environ;

namespace palladion::scene::test {

struct Ran {
  bool started = false;
  int exit_code = -1;  // the exit status when it exited, else -1 (a signal: `signal` names it)
  int signal = 0;
  std::string out;
  bool ok() const { return started && exit_code == 0; }
};

inline Ran run_program(const std::vector<std::string>& argv) {
  Ran r;
  int fd[2];
  if (argv.empty() || ::pipe(fd) != 0) return r;
  posix_spawn_file_actions_t actions;
  posix_spawn_file_actions_init(&actions);
  posix_spawn_file_actions_adddup2(&actions, fd[1], 1);
  posix_spawn_file_actions_addclose(&actions, fd[0]);
  posix_spawn_file_actions_addclose(&actions, fd[1]);
  std::vector<char*> args;
  for (const std::string& a : argv) args.push_back(const_cast<char*>(a.c_str()));
  args.push_back(nullptr);
  pid_t pid = 0;
  const int e = posix_spawnp(&pid, args[0], &actions, nullptr, args.data(), environ);
  posix_spawn_file_actions_destroy(&actions);
  ::close(fd[1]);
  if (e == 0) {
    char buf[4096];
    for (;;) {
      const ssize_t k = ::read(fd[0], buf, sizeof buf);
      if (k > 0) r.out.append(buf, std::size_t(k));
      else if (k == 0 || errno != EINTR) break;
    }
  }
  ::close(fd[0]);
  if (e != 0) return r;
  r.started = true;
  int status = 0;
  while (::waitpid(pid, &status, 0) < 0 && errno == EINTR) {
  }
  if (WIFEXITED(status)) r.exit_code = WEXITSTATUS(status);
  if (WIFSIGNALED(status)) r.signal = WTERMSIG(status);
  return r;
}

}  // namespace palladion::scene::test
