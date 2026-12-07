// pld-client-probe: one call of the native client, for tests/py/test_native_client.py, which
// holds this client to the scenarios K3's suite holds the Python client to (contract Y8).
//
//   pld-client-probe [--socket P] [--daemon D] [--project DIR] [--hello S] [--stall S] [--start S]
//                    [--no-replay] [--daemon-arg A]... [--resource TEXT]... [--resource-zeros N]...
//                    [--payload-zeros N] [--progress DIR] [--progress-throw queued|started]
//                    [--go FILE] connect | running | stop WAIT | call JOB PAYLOAD
//
// --progress touches DIR/queued and DIR/started as the call reports them; --progress-throw
// throws from the progress callback at that report (the probe prints kind "Interrupted").
//
// It waits for --go's file to exist (a barrier for races), runs the command and prints one JSON
// line: ok, the error's kind and text, the reply (payload in hex, resource sizes), the daemon
// pid it last spoke to, and every report line. Exit status 0 whatever the outcome.
#include <unistd.h>

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <vector>

#include "palladion/daemon/cli/client.h"

namespace cli = palladion::daemon::cli;

namespace {

std::string quote(const std::string& s) {
  std::string o = "\"";
  for (unsigned char ch : s) {
    if (ch == '"' || ch == '\\') {
      o += '\\';
      o += char(ch);
    } else if (ch < 0x20 || ch >= 0x7f) {
      char b[8];
      std::snprintf(b, sizeof b, "\\u%04x", ch);
      o += b;
    } else {
      o += char(ch);
    }
  }
  return o + "\"";
}

const char* kind_name(cli::DaemonError::Kind k) {
  using K = cli::DaemonError::Kind;
  switch (k) {
    case K::General: return "DaemonError";
    case K::BuildMismatch: return "BuildMismatch";
    case K::JobFailed: return "JobFailed";
    case K::DaemonDied: return "DaemonDied";
    case K::OutcomeUnknown: return "OutcomeUnknown";
    case K::AnswerStalled: return "AnswerStalled";
    case K::Protocol: return "ProtocolError";
  }
  return "?";
}

}  // namespace

int main(int argc, char** argv) {
  cli::ClientOptions o;
  std::vector<std::string> events;
  o.report = [&](const std::string& line) { events.push_back(line); };
  std::vector<std::vector<std::uint8_t>> resources;
  std::filesystem::path go, progress_dir;
  std::string progress_throw;
  long long payload_zeros = -1;
  struct Interrupted {};
  std::vector<std::string> pos;
  for (int i = 1; i < argc; ++i) {
    const std::string a = argv[i];
    auto next = [&]() -> std::string {
      if (i + 1 >= argc) {
        std::fprintf(stderr, "%s needs a value\n", a.c_str());
        std::exit(2);
      }
      return argv[++i];
    };
    if (a == "--socket") o.socket = next();
    else if (a == "--daemon") o.daemon = next();
    else if (a == "--project") o.roots = cli::Roots::for_project(next());
    else if (a == "--hello") o.hello_timeout = std::stod(next());
    else if (a == "--stall") o.stall_timeout = std::stod(next());
    else if (a == "--start") o.start_timeout = std::stod(next());
    else if (a == "--no-replay") o.replay = false;
    else if (a == "--daemon-arg") o.daemon_args.push_back(next());
    else if (a == "--resource") {
      const std::string t = next();
      resources.emplace_back(t.begin(), t.end());
    } else if (a == "--resource-zeros") resources.emplace_back(std::stoull(next()), 0);
    else if (a == "--go") go = next();
    else if (a == "--progress") progress_dir = next();
    else if (a == "--progress-throw") progress_throw = next();
    else if (a == "--payload-zeros") payload_zeros = std::stoll(next());
    else pos.push_back(a);
  }
  if (!progress_dir.empty() || !progress_throw.empty())
    o.progress = [&](const std::string& what, std::uint64_t) {
      if (!progress_dir.empty()) std::fclose(std::fopen((progress_dir / what).c_str(), "w"));
      if (what == progress_throw) throw Interrupted{};
    };
  bool ok = true;
  std::string kind, error, payload_hex, sizes;
  int pid = 0;
  try {
    cli::Client c(o);
    while (!go.empty() && !std::filesystem::exists(go)) usleep(1000);
    const std::string cmd = pos.empty() ? "" : pos[0];
    try {
      if (cmd == "connect") c.connect();
      else if (cmd == "running") payload_hex = c.running() ? "01" : "00";
      else if (cmd == "stop" && pos.size() == 2) c.stop(std::stod(pos[1]));
      else if (cmd == "call" && pos.size() == 3) {
        const std::string& p = pos[2];
        const std::vector<std::uint8_t> payload =
            payload_zeros >= 0 ? std::vector<std::uint8_t>(std::size_t(payload_zeros), 0)
                               : std::vector<std::uint8_t>(p.begin(), p.end());
        const cli::Reply r = c.call(pos[1], payload, resources);
        static const char* hex = "0123456789abcdef";
        for (std::uint8_t b : r.payload) payload_hex += {hex[b >> 4], hex[b & 15]};
        for (const auto& x : r.resources) sizes += (sizes.empty() ? "" : ",") + std::to_string(x.size());
      } else {
        std::fprintf(stderr, "usage: see the header of client_probe.cpp\n");
        return 2;
      }
    } catch (...) {
      pid = c.pid();
      throw;
    }
    pid = c.pid();
  } catch (const cli::DaemonError& e) {
    ok = false;
    kind = kind_name(e.kind);
    error = e.what();
  } catch (const Interrupted&) {
    ok = false;
    kind = "Interrupted";
  }
  std::string ev;
  for (const std::string& e : events) ev += (ev.empty() ? "" : ", ") + quote(e);
  std::printf("{\"ok\": %s, \"kind\": %s, \"error\": %s, \"payload\": %s, \"resources\": [%s], \"pid\": %d, "
              "\"events\": [%s]}\n",
              ok ? "true" : "false", quote(kind).c_str(), quote(error).c_str(), quote(payload_hex).c_str(),
              sizes.c_str(), pid, ev.c_str());
  return 0;
}
