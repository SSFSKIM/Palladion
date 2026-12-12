// The fake daemon-side driver of the bake's session (C3, contract Y8 as amended for the
// Python stepped bake): `test.session`, a Calls::Yes job that calls its client as the step
// stage will, with a codec of its own, so the session is proved with no stage. Linked
// only into pld-session-testd (this directory's CMakeLists.txt), never into palladiond.
//
// Its payload is a script, one directive per line:
//
//   timeout_ms <n>          the per-call timeout (Session::set_call_timeout)
//   stall_ms <n>            the stall bound on a frame to the client
//   started <path>          a file it appends a line to each time it runs (on the worker)
//   hold <path>             before its first call, waits until this file exists
//   states <tag>...         the closed set of state tags; a query with another is refused
//   serve <hex read> <tag>  a (read, state) it can serve; any other is "an unsupported read"
//   serve_ms <n>            how long serving a query takes (the job's own time)
//   value_bytes <n>         pads each value to at least n bytes
//   call <hex payload>      a call; `call @<n>` sends n bytes
//   work_ms <n>             the job's own time between calls
//   answered <path>         a file it creates once its last call is answered
//   after_hold <path>       then waits until this file exists before its commit
//   publish <path> <bytes>  once every call is answered with writes, publishes a file of
//                           that many bytes through ir::write_file_atomic, unless the
//                           session has ended by then (Session::check_open)
//
// An answer is the stage's envelope in miniature: its first byte is the kind, from a closed
// set of three, and the rest opaque: 'W' writes, 'R' rebuild (the rest its moves), 'X' a
// named refusal (the rest its name). Anything else is STEP_REPLY_INVALID. A value is
// "value <hex read> <state>" (padded). The reply is a transcript, one line per call
// ("call <n> answer <hex> queries <k>"), then "outcome built", or "outcome rebuild <hex
// moves>" with nothing published.
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <set>
#include <sstream>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "palladion/daemon/core/jobs.h"
#include "palladion/ir/container.h"

namespace palladion::daemon {
namespace {

std::string hex(std::span<const std::uint8_t> bytes) {
  static constexpr char digits[] = "0123456789abcdef";
  std::string out;
  for (std::uint8_t b : bytes) {
    out += digits[b >> 4];
    out += digits[b & 15];
  }
  return out;
}

Bytes unhex(const std::string& text) {
  if (text.size() % 2) throw JobError("test.session: odd hex " + text);
  Bytes out;
  for (std::size_t i = 0; i < text.size(); i += 2) out.push_back(static_cast<std::uint8_t>(std::stoi(text.substr(i, 2), nullptr, 16)));
  return out;
}

struct Script {
  std::chrono::milliseconds timeout{30000}, stall{30000}, serve_time{0}, work{0};
  std::string started, hold, publish, answered, after_hold;
  std::size_t publish_bytes = 0, value_bytes = 0;
  std::set<std::string> states;
  std::set<std::pair<Bytes, std::string>> servable;
  std::vector<Bytes> calls;
};

Script parse(std::span<const std::uint8_t> payload) {
  Script s;
  std::istringstream in(std::string(payload.begin(), payload.end()));
  std::string line;
  while (std::getline(in, line)) {
    std::istringstream words(line);
    std::string what;
    if (!(words >> what)) continue;
    long long n = 0;
    if (what == "timeout_ms" && words >> n) s.timeout = std::chrono::milliseconds(n);
    else if (what == "stall_ms" && words >> n) s.stall = std::chrono::milliseconds(n);
    else if (what == "serve_ms" && words >> n) s.serve_time = std::chrono::milliseconds(n);
    else if (what == "work_ms" && words >> n) s.work = std::chrono::milliseconds(n);
    else if (what == "value_bytes" && words >> n) s.value_bytes = static_cast<std::size_t>(n);
    else if (what == "started") words >> s.started;
    else if (what == "hold") words >> s.hold;
    else if (what == "answered") words >> s.answered;
    else if (what == "after_hold") words >> s.after_hold;
    else if (what == "publish") words >> s.publish >> s.publish_bytes;
    else if (what == "states") {
      for (std::string tag; words >> tag;) s.states.insert(tag);
    } else if (what == "serve") {
      std::string read, state;
      words >> read >> state;
      s.servable.emplace(unhex(read), state);
    } else if (what == "call") {
      std::string body;
      words >> body;
      if (!body.empty() && body[0] == '@') s.calls.emplace_back(std::stoull(body.substr(1)), std::uint8_t('c'));
      else s.calls.push_back(unhex(body));
    } else {
      throw JobError("test.session: cannot read the line \"" + line + "\"");
    }
  }
  return s;
}

void touch(const std::string& path) {
  if (path.empty()) return;
  const std::string tmp = path + ".part";
  std::ofstream(tmp) << "1\n";
  std::filesystem::rename(tmp, path);
}

void append_line(const std::string& path) {
  if (!path.empty()) std::ofstream(path, std::ios::app) << "1\n";
}

void wait_for(const std::string& path) {
  if (path.empty()) return;
  while (!std::filesystem::exists(path)) std::this_thread::sleep_for(std::chrono::milliseconds(5));
}

// A file a reader can check whole: its length, then bytes that are a function of the
// answers and of their position, so two publications differ and a torn file shows.
Bytes package(const std::string& transcript, std::size_t size) {
  Bytes out(size);
  std::uint64_t h = 1469598103934665603ull;
  for (char c : transcript) h = (h ^ static_cast<std::uint8_t>(c)) * 1099511628211ull;
  for (std::size_t i = 0; i < size; ++i) out[i] = static_cast<std::uint8_t>((h >> ((i % 8) * 8)) ^ (i * 131));
  return out;
}

JobReply run(const JobRequest& q) {
  if (!q.session) throw JobError("test.session needs a session");
  const Script s = parse(q.payload);
  q.session->set_call_timeout(s.timeout);
  q.session->set_stall_bound(s.stall);
  append_line(s.started);
  wait_for(s.hold);
  const auto serve = [&](const SessionQuery& query) {
    const std::string state(query.state);
    if (!s.states.contains(state)) throw JobError("query " + std::to_string(query.index) + ": the state tag \"" + state + "\" is not one of this job's");
    const Bytes read(query.read.begin(), query.read.end());
    if (!s.servable.contains({read, state})) {
      throw JobError("query " + std::to_string(query.index) + ": an unsupported read " + hex(read) + " in state " + state);
    }
    std::this_thread::sleep_for(s.serve_time);
    std::string value = "value " + hex(read) + " " + state;
    if (value.size() < s.value_bytes) value.resize(s.value_bytes, '.');
    return Bytes(value.begin(), value.end());
  };
  std::string transcript;
  for (std::size_t i = 0; i < s.calls.size(); ++i) {
    if (i > 0) std::this_thread::sleep_for(s.work);
    const Bytes answer = q.session->call(s.calls[i], serve);
    const auto counts = q.session->queries_per_call();
    if (answer.empty()) throw JobError("STEP_REPLY_INVALID: call " + std::to_string(i + 1) + " answered nothing");
    const std::span<const std::uint8_t> rest(answer.data() + 1, answer.size() - 1);
    switch (answer[0]) {
      case 'W':
        transcript += "call " + std::to_string(i + 1) + " answer " + hex(rest) + " queries " +
                      std::to_string(counts.back()) + "\n";
        break;
      case 'R': {
        JobReply reply;
        const std::string text = transcript + "outcome rebuild " + hex(rest) + "\n";
        reply.payload.assign(text.begin(), text.end());
        return reply;  // a rebuild was asked: nothing is committed
      }
      case 'X':
        throw JobError("the builder refused call " + std::to_string(i + 1) + ": " + std::string(rest.begin(), rest.end()));
      default:
        throw JobError("STEP_REPLY_INVALID: call " + std::to_string(i + 1) + " answered with kind " +
                       std::to_string(answer[0]));
    }
  }
  touch(s.answered);
  wait_for(s.after_hold);
  q.session->check_open();  // the commit point: a session already over commits nothing
  if (!s.publish.empty()) {
    std::string error;
    if (!ir::write_file_atomic(s.publish, package(transcript, s.publish_bytes), error)) throw JobError(error);
  }
  JobReply reply;
  const std::string text = transcript + "outcome built\n";
  reply.payload.assign(text.begin(), text.end());
  return reply;
}

// Waits for a file while the loop is not reading (its payload verifier runs in the loop):
// "<path>", or "<path> <ms>" to sleep that long once the file exists. The session tests
// stall the daemon's reader with it.
bool stall_loop(std::span<const std::uint8_t> payload) {
  std::istringstream in(std::string(payload.begin(), payload.end()));
  std::string path;
  long long ms = 0;
  in >> path >> ms;
  append_line(path + ".entered");  // the loop is stalled from here
  while (!std::filesystem::exists(path)) std::this_thread::sleep_for(std::chrono::milliseconds(2));
  std::this_thread::sleep_for(std::chrono::milliseconds(ms));
  return true;
}

void register_session_test_jobs(JobRegistry& r) {
  r.add("test.session", Replay::No, any_payload, run, Calls::Yes);
  r.add("test.stall_loop", Replay::No, stall_loop, [](const JobRequest&) { return JobReply{}; });
}

}  // namespace
}  // namespace palladion::daemon

PALLADION_DAEMON_JOBS(palladion::daemon::register_session_test_jobs);
