// palladiond's `session.build` job (C3's bake session; Y8 as amended for the Python stepped
// bake): the build of `build`, as a job that may call its client (Calls::Yes), under its own
// name and Replay::No (a builder process that has sent its first turn never submits it again).
// Its payloads are SessionBuildRequest and SessionBuildReply in schema/jobs.fbs; what this layer
// adds to the daemon's session is in session_build.h.
//
// Until the step stage carries the callout (V1, at integration; cpp/ir's build.h is the
// stage page's), this job builds as `build` does and calls nobody. Its publication is the
// session's commit point: Session::check_open() just before the atomic rename, so a session
// that ended before it publishes nothing, and one that ends after it may leave one complete
// package, never a partial one.
//
// Its own object library, linked into pld_daemon_jobs, so palladiond's whole-archive link of
// that library carries its registration (as `solve`'s).
#include "session_build.h"

#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <random>
#include <chrono>
#include <filesystem>
#include <string>
#include <utility>

#include <flatbuffers/flatbuffers.h>

#include "palladion/daemon/jobs/build.h"
#include "palladion/daemon/jobs/schema_id.h"
#include "palladion/daemon/jobs/wire/jobs_generated.h"
#include "palladion/eval/reads.h"
#include "palladion/ir/build.h"
#include "palladion/ir/container.h"
#include "palladion/ir/diagnostics.h"
#include "bake_progress.h"
#include "hang_report.h"
#include "opened_packages.h"
#include "publish_order.h"

namespace palladion::daemon::jobs {

namespace W = palladion::daemon::jobs::wire;
namespace S = palladion::schema;
namespace fs = std::filesystem;

namespace {

constexpr auto kDefaultCallTimeout = std::chrono::seconds(30);  // Y8's default per call

template <class T>
void put(std::uint8_t*& at, T v) {
  for (std::size_t i = 0; i < sizeof(T); ++i) *at++ = static_cast<std::uint8_t>(std::uint64_t(v) >> (8 * i));
}

template <class T>
T get(const std::uint8_t*& at) {
  std::uint64_t v = 0;
  for (std::size_t i = 0; i < sizeof(T); ++i) v |= std::uint64_t(*at++) << (8 * i);
  return static_cast<T>(v);
}


// A name of this job's own for the staged package, beside `out` (so the rename that publishes
// stays on one file system): this process, a counter and a random word.
fs::path staging_path(const fs::path& out) {
  static std::atomic<std::uint64_t> counter{0};
  static const std::uint64_t salt = [] {
    std::random_device rd;
    return (std::uint64_t{rd()} << 32) ^ rd();
  }();
  char name[96];
  std::snprintf(name, sizeof name, ".pld-stage.%d.%llu.%016llx", static_cast<int>(::getpid()),
                static_cast<unsigned long long>(counter.fetch_add(1)), static_cast<unsigned long long>(salt));
  return out.parent_path() / name;
}

// Whether `s` is UTF-8 with no NUL: a refusal's name goes into a Result's message as text.
bool printable_utf8(std::span<const std::uint8_t> s) {
  for (std::size_t i = 0; i < s.size();) {
    const std::uint8_t c = s[i];
    std::size_t n = 0;
    std::uint32_t cp = 0;
    if (c == 0) return false;
    if (c < 0x80) {
      ++i;
      continue;
    }
    if ((c & 0xE0) == 0xC0) n = 1, cp = c & 0x1F;
    else if ((c & 0xF0) == 0xE0) n = 2, cp = c & 0x0F;
    else if ((c & 0xF8) == 0xF0) n = 3, cp = c & 0x07;
    else return false;
    if (i + n >= s.size()) return false;  // cut short
    for (std::size_t k = 1; k <= n; ++k) {
      if ((s[i + k] & 0xC0) != 0x80) return false;
      cp = (cp << 6) | (s[i + k] & 0x3F);
    }
    const std::uint32_t least[] = {0, 0x80, 0x800, 0x10000};
    if (cp < least[n] || cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF)) return false;  // overlong, out of range, surrogate
    i += n + 1;
  }
  return true;
}
std::string node_label(const S::Composition& c, std::uint32_t n) {
  std::string s = "node " + std::to_string(n);
  if (c.nodes() && n < c.nodes()->size()) {
    const S::Node& node = *c.nodes()->Get(n);
    if (node.type_name()) s += " (" + node.type_name()->str() + (node.key() ? "[" + node.key()->str() + "]" : "") + ")";
  }
  return s;
}

}  // namespace

std::array<std::uint8_t, kReadRecordSize> encode_read(const StepRead& r) {
  std::array<std::uint8_t, kReadRecordSize> out{};
  std::uint8_t* at = out.data();
  put<std::uint32_t>(at, r.node);
  put<std::uint8_t>(at, static_cast<std::uint8_t>(r.channel));
  put<std::uint16_t>(at, static_cast<std::uint16_t>(r.property));
  put<std::uint32_t>(at, r.component);
  put<std::uint32_t>(at, r.frame);
  return out;
}

std::variant<StepRead, std::string> decode_read(std::span<const std::uint8_t> record, const S::Composition& comp) {
  if (record.size() != kReadRecordSize) {
    return "a read record of " + std::to_string(record.size()) + " bytes, where the canonical record has " +
           std::to_string(kReadRecordSize);
  }
  const std::uint8_t* at = record.data();
  StepRead r;
  r.node = get<std::uint32_t>(at);
  const auto channel = get<std::uint8_t>(at);
  const auto property = get<std::uint16_t>(at);
  r.component = get<std::uint32_t>(at);
  r.frame = get<std::uint32_t>(at);
  if (channel > static_cast<std::uint8_t>(S::ReadChannel::MAX)) return "channel " + std::to_string(channel) + " is not one";
  if (property > static_cast<std::uint16_t>(S::PropertyId::MAX)) {
    return "property " + std::to_string(property) + " is not one";
  }
  r.channel = static_cast<S::ReadChannel>(channel);
  r.property = static_cast<S::PropertyId>(property);
  // As validation refuses a declared read (eval's facts_through_reads), in its words.
  const std::uint32_t nodes = comp.nodes() ? comp.nodes()->size() : 0;
  if (r.channel != S::ReadChannel::Property && r.property != S::PropertyId::Translation) {
    return "only a Property read names a property (Translation otherwise)";
  }
  const std::uint32_t n = eval::read_components(r.channel, r.property);
  if (r.component >= n) return "component " + std::to_string(r.component) + " of " + std::to_string(n);
  if (r.node >= nodes) return "node " + std::to_string(r.node) + " does not exist";
  if (r.frame != eval::kWorldFrame) {
    if (r.channel == S::ReadChannel::Property) {
      return "a Property read of " + node_label(comp, r.node) + " names a frame (" + std::to_string(r.frame) +
             "); only a World or box read answers in a frame";
    }
    if (r.frame >= nodes) return "its frame, node " + std::to_string(r.frame) + ", does not exist";
    bool ancestor = false;
    std::int32_t m = std::int32_t(r.node);
    for (std::uint32_t steps = 0; m >= 0 && std::uint32_t(m) < nodes && steps <= nodes && !ancestor; ++steps) {
      ancestor = std::uint32_t(m) == r.frame;
      m = comp.nodes()->Get(std::uint32_t(m))->parent();
    }
    if (!ancestor) {
      return "its frame (" + node_label(comp, r.frame) + ") is not " + node_label(comp, r.node) + " or an ancestor of it";
    }
  }
  // The one canonical form: what does not encode back to its own bytes names no read.
  const auto again = encode_read(r);
  if (!std::equal(again.begin(), again.end(), record.begin())) return "the record is not the canonical form of its read";
  return r;
}

Callout::Callout(Session& session, const S::Composition& composition, StepStage& stage)
    : session_(session), composition_(composition), stage_(stage) {}

Bytes Callout::call(std::span<const std::uint8_t> payload) {
  ++calls_;
  const Bytes answer = session_.call(payload, [this](const SessionQuery& q) { return serve(q); });
  return answer_of(answer, calls_);
}

Bytes Callout::serve(const SessionQuery& q) {
  const std::string at = "query " + std::to_string(q.index) + " of call " + std::to_string(calls_);
  auto decoded = decode_read(q.read, composition_);
  if (const std::string* why = std::get_if<std::string>(&decoded)) {
    throw JobError("STEP_READ_INVALID: " + at + " names no read: " + *why);
  }
  const StepRead& read = std::get<StepRead>(decoded);
  if (!stage_.knows(q.state)) {
    throw JobError("STEP_STATE_UNKNOWN: " + at + " names state \"" + std::string(q.state) +
                   "\", which is not a tag of the stage's set");
  }
  if (const auto why = stage_.unservable(read, q.state)) {
    throw JobError("STEP_QUERY_UNSERVABLE: " + at + " (state \"" + std::string(q.state) + "\"): " + *why);
  }
  return stage_.value(read, q.state);
}

Bytes answer_of(std::span<const std::uint8_t> answer, std::uint32_t call) {
  const std::string at = "the answer to call " + std::to_string(call);
  flatbuffers::Verifier v(answer.data(), answer.size());
  if (answer.empty() || !v.VerifyBuffer<W::StepAnswer>(nullptr)) {
    throw JobError("STEP_REPLY_INVALID: " + at + " is not a StepAnswer");
  }
  const W::StepAnswer& a = *flatbuffers::GetRoot<W::StepAnswer>(answer.data());
  const auto* bytes = a.bytes();
  Bytes out = bytes ? Bytes(bytes->begin(), bytes->end()) : Bytes();
  switch (a.kind()) {
    case W::StepAnswerKind::Writes: return out;
    case W::StepAnswerKind::Rebuild: throw RebuildAsked(std::move(out));
    case W::StepAnswerKind::Refusal:
      if (out.empty()) throw JobError("STEP_REPLY_INVALID: " + at + " is a refusal with no name");
      if (!printable_utf8(out)) {
        throw JobError("STEP_REPLY_INVALID: " + at + " is a refusal whose name is not UTF-8 text without NUL");
      }
      throw JobError("STEP_REFUSED: the builder refused call " + std::to_string(call) + ": " +
                     std::string(out.begin(), out.end()));
    default:
      throw JobError("STEP_REPLY_INVALID: " + at + " is of kind " + std::to_string(int(a.kind())) +
                     ", not writes, rebuild or a refusal");
  }
}

namespace detail {

JobReply session_build(const JobRequest& q, const StepHook& hook) {
  const auto job_start = std::chrono::steady_clock::now();
  auto seconds_since = [](std::chrono::steady_clock::time_point t) {
    return std::chrono::duration<double>(std::chrono::steady_clock::now() - t).count();
  };
  if (q.session == nullptr) throw JobError("session.build runs only as a job that may call its client");
  const W::SessionBuildRequest& r = *flatbuffers::GetRoot<W::SessionBuildRequest>(q.payload.data());
  const std::string_view id = r.jobs_schema() ? r.jobs_schema()->string_view() : std::string_view();
  if (id != kJobsSchemaId)  // the refusal every job of this schema gives (jobs.cpp's request())
    throw JobError("the request was written for jobs schema " + std::string(id.empty() ? "(none)" : id) +
                   "; this daemon reads " + std::string(kJobsSchemaId) +
                   ": the client's source tree and the daemon come from different builds");
  if (q.resources.size() != 1) throw JobError("session.build takes the wire container as its one resource");
  if (r.package() == nullptr || r.package()->size() == 0) throw JobError("the request names no package");
  fs::path out(r.package()->str());
  if (out.is_relative()) {
    if (q.roots.output.empty()) throw JobError("package is relative and the request has no output root");
    out = q.roots.output / out;
  }
  Session& session = *q.session;
  session.set_call_timeout(r.call_timeout_ms() ? std::chrono::milliseconds(r.call_timeout_ms())
                                               : std::chrono::milliseconds(kDefaultCallTimeout));
  const std::uint64_t typeset0 = typeset_calls_on_this_thread();

  flatbuffers::FlatBufferBuilder fbb;
  auto per_call = [&] {
    const std::vector<std::uint32_t> counts = session.queries_per_call();
    return fbb.CreateVector(counts);
  };

  ir::Diagnostics d;
  std::optional<ir::BuiltPackage> built;
  std::vector<std::pair<std::string, double>> stage_seconds;
  std::vector<BakeState> bakes;
  try {
    if (hook) {
      ir::Diagnostics hd;  // the build reports the wire's refusals itself
      if (std::optional<ir::PackageBuild> wire = ir::PackageBuild::from_wire(q.resources[0], hd)) hook(session, wire->view());
    }
    BuildOptions o;
    o.threads = r.threads();
    o.blob_root = q.roots.blobs, o.kept_light = &kept_sent_light();
    o.stage_seconds = &stage_seconds;
    o.bakes = &bakes;
    const HangReport hang(q.hung);
    built = build_package(q.resources[0], d, o);
  } catch (const RebuildAsked& asked) {
    session.check_open();  // a turn refused meanwhile ends the job as that refusal, not as this outcome
    // The named outcome: nothing is committed.
    const auto moves = fbb.CreateVector(asked.moves);
    const auto counts = per_call();
    W::SessionBuildReplyBuilder b(fbb);
    b.add_rebuild_asked(true);
    b.add_rebuild_moves(moves);
    b.add_queries_per_call(counts);
    fbb.Finish(b.Finish());
    JobReply reply;
    reply.payload.assign(fbb.GetBufferPointer(), fbb.GetBufferPointer() + fbb.GetSize());
    return reply;
  }

  if (!built) session.check_open();  // as for a rebuild: a refused turn wins over this outcome
  std::vector<std::string> diagnostics;
  for (const ir::Diagnostic& x : d.items()) diagnostics.push_back(x.to_json());
  const auto oc = W::CreateOutcome(fbb, built.has_value(), fbb.CreateVectorOfStrings(diagnostics));
  std::vector<flatbuffers::Offset<W::StageTime>> st;
  for (const auto& [name, seconds] : stage_seconds) st.push_back(W::CreateStageTimeDirect(fbb, name.c_str(), seconds));
  const auto stages = fbb.CreateVector(st);
  flatbuffers::Offset<flatbuffers::String> path, ph, ih;
  double write_seconds = 0;
  std::int64_t frames = 0, num = 0, den = 1;
  if (built) {
    // The bytes are staged whole first (an atomic write to a name of this job's own beside
    // the destination), then the commit point: the session is checked just before the rename
    // that publishes, so a session over by then publishes nothing, and the staged file is
    // removed. So it is when a later request's package is there already (publish_in_order).
    const auto opened = opened_packages().built(std::move(built->file));
    const auto write_start = std::chrono::steady_clock::now();
    std::error_code ec;
    fs::create_directories(out.parent_path(), ec);
    const fs::path staged = staging_path(out);
    if (std::string error; !ir::write_file_atomic(staged, opened->container().file, error)) {
      throw JobError("writing " + out.string() + ": " + error);
    }
    try {
      const bool published = publish_in_order(q.arrival, out, [&] {
        session.check_open();
        const auto put = OpenedPackages::file_at(staged);
        if (!ir::move_over(staged, out))
          throw JobError("writing " + out.string() + ": cannot rename " + staged.string() + " to it: " + std::strerror(errno));
        opened_packages().written(out, put, opened);
      });
      if (!published) {
        ::unlink(staged.c_str());
        session.check_open();
      }
    } catch (...) {
      ::unlink(staged.c_str());
      throw;
    }
    write_seconds = seconds_since(write_start);
    const schema::ScenePackage& package = *opened->container().package();
    if (package.frame_rate()) {
      num = package.frame_rate()->num();
      den = package.frame_rate()->den();
    }
    if (const auto* b = package.baked(); b && b->solved() && package.composition() && package.composition()->timing()) {
      const std::uint32_t root = package.composition()->timing()->root();
      if (root < b->solved()->size()) frames = b->solved()->Get(root)->end();
    }
    path = fbb.CreateString(out.string());
    ph = fbb.CreateString(built->package_hash.hex());
    ih = fbb.CreateString(built->ir_hash.hex());
  }
  const auto progress = detail::progress_of(fbb, bakes);
  W::BuildReplyBuilder br(fbb);
  br.add_bakes(progress);
  br.add_outcome(oc);
  br.add_stages(stages);
  if (built) {
    br.add_package(path);
    br.add_package_hash(ph);
    br.add_ir_hash(ih);
    br.add_frames(frames);
    br.add_rate_num(num);
    br.add_rate_den(den);
    br.add_write_seconds(write_seconds);
  }
  br.add_typeset_calls(typeset_calls_on_this_thread() - typeset0);
  br.add_job_seconds(seconds_since(job_start));
  const auto build = br.Finish();
  const auto counts = per_call();
  W::SessionBuildReplyBuilder b(fbb);
  b.add_build(build);
  b.add_queries_per_call(counts);
  fbb.Finish(b.Finish());
  JobReply reply;
  reply.payload.assign(fbb.GetBufferPointer(), fbb.GetBufferPointer() + fbb.GetSize());
  return reply;
}

}  // namespace detail

namespace {

void register_session_build_job(JobRegistry& registry) {
  // No: a builder process that has sent its first turn never submits the build again (Y8),
  // and the bytes may depend on the builder's answers, which a replay could not fix.
  registry.add_flatbuffer<W::SessionBuildRequest>(
      "session.build", Replay::No, [](const JobRequest& q) { return detail::session_build(q, nullptr); }, Calls::Yes,
      Patient::No, Lane::Processor);
}

}  // namespace

PALLADION_DAEMON_JOBS(register_session_build_job);

}  // namespace palladion::daemon::jobs
