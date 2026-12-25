// pld-client-probe: one call of the native client, for tests/py/test_native_client.py, which
// holds this client to the scenarios K3's suite holds the Python client to (contract Y8).
//
//   pld-client-probe [--socket P] [--daemon D] [--project DIR] [--raw-project DIR] [--hello S]
//                    [--stall S] [--start S] [--no-replay] [--daemon-arg A]... [--resource TEXT]...
//                    [--resource-zeros N]... [--payload-zeros N] [--progress DIR]
//                    [--progress-throw queued|started] [--notes] [--hold-after-throw FILE] [--go FILE]
//                    [--between DIR] [--at-stop-expiry DIR] [--out FILE] COMMAND...
//   COMMAND: connect | running | stop WAIT | call JOB PAYLOAD
//   pld-client-probe --build-id-of D
//
// --build-id-of prints cli::build_id_of(D) (the id, or `error: ` and the error) and exits 0,
// making no client: the remembered build id's parity with the Python client's.
//
// --raw-project sets the project root as given, not made absolute. --progress touches
// DIR/queued and DIR/started as the call reports them; --progress-throw throws from the
// progress callback at that report (the probe prints kind "Interrupted"), and with
// --hold-after-throw the probe then touches FILE.waiting and, with the client still alive,
// waits for FILE before it exits. --notes takes the daemon's notes, each among the report lines as
// "note: ...". --at-stop-expiry: when a stop's budget is spent with the
// connection open, the probe touches DIR/expired and waits for DIR/drain before the client
// takes what is waiting.
//
// It waits for --go's file to exist (a barrier for races), then runs the commands in order on
// one client; with --between, after command i (from 0) that is not the last it touches
// DIR/done-i and waits for DIR/go-i. It prints one JSON line (to --out's file, else stdout):
// ok, the error's kind and text, the last reply (payload in hex, resource sizes, resources in
// hex), the daemon pid it last spoke to, and every report line. Exit status 0 whatever the
// outcome.
#include <unistd.h>

#include <cstdio>
#include <fstream>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <vector>

#include "palladion/daemon/cli/client.h"
#include "testing.h"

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
  if (argc == 3 && std::string(argv[1]) == "--build-id-of") {
    try {
      std::printf("%s\n", cli::build_id_of(argv[2]).c_str());
    } catch (const cli::DaemonError& e) {
      std::printf("error: %s\n", e.what());
    }
    return 0;
  }
  cli::ClientOptions o;
  std::vector<std::string> events;
  o.report = [&](const std::string& line) { events.push_back(line); };
  std::vector<std::vector<std::uint8_t>> resources;
  std::filesystem::path go, progress_dir, hold_after_throw, between, at_stop_expiry, out;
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
    else if (a == "--raw-project") o.roots.project = next();
    else if (a == "--hold-after-throw") hold_after_throw = next();
    else if (a == "--between") between = next();
    else if (a == "--at-stop-expiry") at_stop_expiry = next();
    else if (a == "--out") out = next();
    else if (a == "--hello") o.hello_timeout = std::stod(next());
    else if (a == "--stall") o.stall_timeout = std::stod(next());
    else if (a == "--start") o.start_timeout = std::stod(next());
    else if (a == "--no-replay") o.replay = false;
    else if (a == "--notes") o.note = [&](const std::string& what) { events.push_back("note: " + what); };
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
  // The commands, each its words.
  std::vector<std::vector<std::string>> commands;
  for (std::size_t i = 0; i < pos.size();) {
    const std::size_t n = pos[i] == "stop" ? 2 : pos[i] == "call" ? 3 : 1;
    if ((pos[i] != "connect" && pos[i] != "running" && n == 1) || i + n > pos.size()) {
      std::fprintf(stderr, "usage: see the header of client_probe.cpp\n");
      return 2;
    }
    commands.emplace_back(pos.begin() + std::ptrdiff_t(i), pos.begin() + std::ptrdiff_t(i + n));
    i += n;
  }
  if (commands.empty()) {
    std::fprintf(stderr, "usage: see the header of client_probe.cpp\n");
    return 2;
  }
  auto touch = [](const std::filesystem::path& f) { std::fclose(std::fopen(f.c_str(), "w")); };
  auto await_file = [](const std::filesystem::path& f) {
    while (!std::filesystem::exists(f)) usleep(1000);
  };
  static const char* hex = "0123456789abcdef";
  bool ok = true;
  std::string kind, error, payload_hex, sizes, resources_hex;
  int pid = 0;
  try {
    cli::Client c(o);
    if (!at_stop_expiry.empty())
      cli::testing::on_stop_expired(c, [&] {
        std::fclose(std::fopen((at_stop_expiry / "expired").c_str(), "w"));
        while (!std::filesystem::exists(at_stop_expiry / "drain")) usleep(1000);
      });
    if (!go.empty()) await_file(go);
    try {
      for (std::size_t i = 0; i < commands.size(); ++i) {
        if (i > 0 && !between.empty()) {
          touch(between / ("done-" + std::to_string(i - 1)));
          await_file(between / ("go-" + std::to_string(i - 1)));
        }
        const std::vector<std::string>& cmd = commands[i];
        payload_hex.clear();
        sizes.clear();
        resources_hex.clear();
        if (cmd[0] == "connect") c.connect();
        else if (cmd[0] == "running") payload_hex = c.running() ? "01" : "00";
        else if (cmd[0] == "stop") c.stop(std::stod(cmd[1]));
        else {
          const std::string& p = cmd[2];
          const std::vector<std::uint8_t> payload =
              payload_zeros >= 0 ? std::vector<std::uint8_t>(std::size_t(payload_zeros), 0)
                                 : std::vector<std::uint8_t>(p.begin(), p.end());
          const cli::Reply r = c.call(cmd[1], payload, resources);
          for (std::uint8_t b : r.payload) payload_hex += {hex[b >> 4], hex[b & 15]};
          for (const auto& x : r.resources) {
            sizes += (sizes.empty() ? "" : ",") + std::to_string(x.size());
            std::string h;
            for (std::uint8_t b : x) h += {hex[b >> 4], hex[b & 15]};
            resources_hex += (resources_hex.empty() ? "" : ", ") + quote(h);
          }
        }
      }
    } catch (const Interrupted&) {
      pid = c.pid();
      if (!hold_after_throw.empty()) {  // the client is still alive: only its own close acted
        touch(hold_after_throw.string() + ".waiting");
        await_file(hold_after_throw);
      }
      throw;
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
  const std::string line = "{\"ok\": " + std::string(ok ? "true" : "false") + ", \"kind\": " + quote(kind) +
                           ", \"error\": " + quote(error) + ", \"payload\": " + quote(payload_hex) +
                           ", \"resources\": [" + sizes + "], \"resources_hex\": [" + resources_hex +
                           "], \"pid\": " + std::to_string(pid) + ", \"events\": [" + ev + "]}\n";
  if (out.empty()) std::fputs(line.c_str(), stdout);
  else std::ofstream(out) << line;
  return 0;
}
