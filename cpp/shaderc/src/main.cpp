// pld-shaderc: the process that holds the Slang compiler for palladiond (C12 N6). It loads the compiler and the engine's
// modules once, then answers each request in a child of its own by fork(): the child begins with all of that loaded, and
// what a shader does to the compiler, a crash or an endless loop, ends the child and nothing else. Requests that arrive
// together are answered side by side.
//
// Its one argument is the socket's file descriptor. Messages on it, both ways: a size and an id of 4 bytes each, then
// that many bytes, a flatbuffer of shaderc.fbs. Id 0, once, when it is ready: the generator's 32 bytes and the compiler's
// version. It ends when the socket does, and when it has been idle.
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <sys/resource.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <thread>
#include <vector>

#include "check.h"
#include "compile.h"
#include "modules.h"

namespace {

using namespace palladion::shaderc;
constexpr int kSocket = 3;
constexpr auto kIdle = std::chrono::minutes(10);

int seconds_allowed() {
  if (const char* s = std::getenv("PALLADION_SHADER_LIMIT"))
    if (const int v = std::atoi(s); v > 0) return v;
  // Of the processor's time: against a compiler that hangs. A march of 64 steps has taken 24 to 30 s of an L4 machine's.
  return 120;
}

bool write_all(int fd, const char* at, std::size_t n) {
  while (n) {
    const ssize_t k = ::write(fd, at, n);
    if (k < 0 && errno == EINTR) continue;
    if (k <= 0) return false;
    at += k;
    n -= std::size_t(k);
  }
  return true;
}

void send(std::uint32_t id, std::string_view body) {
  const std::uint32_t head[2] = {std::uint32_t(body.size()), id};
  std::string all(reinterpret_cast<const char*>(head), sizeof head);
  all += body;
  if (!write_all(kSocket, all.data(), all.size())) ::_exit(0);  // palladiond has gone
}

std::string packed(const wire::ReplyT& r) {
  flatbuffers::FlatBufferBuilder b;
  b.Finish(wire::Reply::Pack(b, &r));
  return std::string(reinterpret_cast<const char*>(b.GetBufferPointer()), b.GetSize());
}

std::string answer(Compiler& compiler, const std::string& body) {
  // The tests' way to a fault no shader is known to cause.
  if (const char* f = std::getenv("PLD_SHADERC_FAULT")) {
    if (std::string_view(f) == "crash") std::abort();
    if (std::string_view(f) == "hang") for (volatile unsigned k = 0;; k = k + 1) {}
  }
  wire::ReplyT r;
  const auto q = std::unique_ptr<wire::RequestT>(flatbuffers::GetRoot<wire::Request>(body.data())->UnPack());
  if (q->compile) r.compiled = compiler.compile(*q->compile);
  if (q->check) r.checked = check(*q->check);
  return packed(r);
}

struct Child {
  pid_t pid;
  int from;
  std::uint32_t id;
  std::string body, reply;
  int tries;
};

Child start(Compiler& compiler, std::uint32_t id, std::string body, int tries) {
  int fd[2];
  if (::pipe(fd)) return {-1, -1, id, std::move(body), {}, tries};
  const pid_t parent = ::getpid(), pid = ::fork();
  if (pid == 0) {
    ::setpgid(0, 0);  // with the child it makes for Metal
    ::close(fd[0]);
    ::close(kSocket);
    answer_goes_to(fd[1]);
    const rlimit most = {rlim_t(seconds_allowed()), rlim_t(seconds_allowed()) + 2};
    ::setrlimit(RLIMIT_CPU, &most);
    const rlimit no_core = {0, 0};
    ::setrlimit(RLIMIT_CORE, &no_core);
    ::signal(SIGXCPU, SIG_DFL);
    // A parent that is killed can't end it: then it ends itself, with what it started.
    std::thread([parent] {
      while (::getppid() == parent) std::this_thread::sleep_for(std::chrono::milliseconds(200));
      ::kill(0, SIGKILL);
    }).detach();
    std::string out;
    try {
      out = answer(compiler, body);
    } catch (const std::exception& e) {
      std::fprintf(stderr, "pld-shaderc: %s\n", e.what());
      ::_exit(1);
    }
    ::_exit(write_all(fd[1], out.data(), out.size()) ? 0 : 1);
  }
  ::setpgid(pid, pid);
  ::close(fd[1]);
  return {pid, fd[0], id, std::move(body), {}, tries};
}

}  // namespace

int main(int argc, char** argv) {
  if (argc != 2) {
    std::fprintf(stderr, "pld-shaderc is started by palladiond\n");
    return 2;
  }
  if (const int given = std::atoi(argv[1]); given != kSocket) {
    if (::dup2(given, kSocket) != kSocket) return 2;
    const int none = ::open("/dev/null", O_RDWR);
    ::dup2(none, given);
  }
  for (int fd = kSocket + 1; fd < 1024; ++fd) ::close(fd);  // palladiond's own
  ::signal(SIGPIPE, SIG_IGN);
  std::unique_ptr<Compiler> compiler;
  try {
    compiler = std::make_unique<Compiler>();
  } catch (const std::exception& e) {
    std::fprintf(stderr, "pld-shaderc: %s\n", e.what());
    return 1;
  }
  send(0, std::string(reinterpret_cast<const char*>(kGenerator.data()), kGenerator.size()) + compiler->version());

  const std::size_t side_by_side = std::clamp(std::thread::hardware_concurrency() / 2, 2u, 8u);
  std::string in;
  std::vector<Child> running;
  std::vector<std::pair<std::uint32_t, std::string>> waiting;
  const auto end = [&](int status) {
    for (const Child& c : running) ::kill(-c.pid, SIGKILL);
    ::_exit(status);
  };
  for (;;) {
    while (!waiting.empty() && running.size() < side_by_side) {
      // What a picture may be waiting for before Metal's text, which a package that is kept waits for.
      const auto first = [](const auto& w) {
        const auto* c = flatbuffers::GetRoot<wire::Request>(w.second.data())->compile();
        return !c || c->spirv();
      };
      const auto next = std::ranges::find_if(waiting, first), at = next == waiting.end() ? waiting.begin() : next;
      running.push_back(start(*compiler, at->first, std::move(at->second), 1));
      waiting.erase(at);
      if (running.back().pid < 0) end(1);
    }
    std::vector<pollfd> polled = {{kSocket, POLLIN, 0}};
    for (const Child& c : running) polled.push_back({c.from, POLLIN, 0});
    const int n = ::poll(polled.data(), nfds_t(polled.size()), running.empty() ? int(std::chrono::milliseconds(kIdle).count()) : -1);
    if (n < 0 && errno == EINTR) continue;
    if (n <= 0) end(0);
    char some[1 << 16];
    for (std::size_t k = running.size(); k-- > 0;) {
      if (!polled[k + 1].revents) continue;
      Child& c = running[k];
      const ssize_t got = ::read(c.from, some, sizeof some);
      if (got > 0) {
        c.reply.append(some, std::size_t(got));
        continue;
      }
      ::close(c.from);
      // What it left is ended while its number is still its own.
      siginfo_t gone{};
      while (::waitid(P_PID, id_t(c.pid), &gone, WEXITED | WNOWAIT) < 0 && errno == EINTR) {}
      ::kill(-c.pid, SIGKILL);
      int status = 0;
      ::waitpid(c.pid, &status, 0);
      Child done = std::move(c);
      running.erase(running.begin() + std::ptrdiff_t(k));
      if (status == 0) {
        send(done.id, done.reply);
        continue;
      }
      wire::ReplyT r;
      r.ended = WIFSIGNALED(status) && (WTERMSIG(status) == SIGXCPU || WTERMSIG(status) == SIGKILL) ? wire::Ended::OutOfTime : wire::Ended::Crashed;
      // Once more, unless it took all the time there is: the machine may have been at fault.
      if (r.ended == wire::Ended::Crashed && done.tries < 2) {
        running.push_back(start(*compiler, done.id, std::move(done.body), done.tries + 1));
        if (running.back().pid < 0) end(1);
        continue;
      }
      send(done.id, packed(r));
    }
    if (polled[0].revents) {
      const ssize_t got = ::read(kSocket, some, sizeof some);
      if (got < 0 && errno == EINTR) continue;
      if (got <= 0) end(0);
      in.append(some, std::size_t(got));
      std::size_t at = 0;
      while (in.size() - at >= 8) {
        std::uint32_t head[2];
        std::memcpy(head, in.data() + at, 8);
        if (in.size() - at - 8 < head[0]) break;
        waiting.emplace_back(head[1], in.substr(at + 8, head[0]));
        at += 8 + head[0];
      }
      in.erase(0, at);
    }
  }
}
