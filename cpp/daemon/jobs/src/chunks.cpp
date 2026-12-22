// The chunk jobs (C7): a video's plan, and chunks of it encoded into a directory by key. The client loops over
// chunk_encode, joins what is there and mixes the sound (cpp/daemon/cli's master).
#include "palladion/media/chunks.h"

#include <algorithm>
#include <atomic>
#include <filesystem>
#include <memory>
#include <mutex>
#include <thread>

#include "chunk_path.h"
#include "palladion/daemon/ipc/frame_path.h"
#include "palladion/daemon/jobs/build.h"
#include "palladion/ir/keys.h"
#include "palladion/media/store.h"
#include "palladion/scene/frame_program.h"
#include "render_job.h"

namespace palladion::daemon::jobs {

namespace S = palladion::schema;
namespace media = palladion::media;
namespace fs = std::filesystem;
namespace scene = palladion::scene;
using namespace detail;

namespace {

using Clock = std::chrono::steady_clock;

// While others wait, a job works this long before it makes room: opening an encoder takes a third of a second on the L4,
// so two masters taking turns at every chunk would spend their time on that.
constexpr double kBeforeYielding = 1.5;

std::string sink_of(const flatbuffers::String* s, const char* job) {
  const std::string kind = s && s->size() ? s->str() : "hardware";
  if (kind != "hardware" && kind != "readback")
    throw JobError(std::string(job) + ": sink " + kind + " is not \"hardware\" or \"readback\"");
  return kind;
}

constexpr const char* kLoop = "loop";
constexpr const char* kPresent = "present";

// Who draws a request's chunks, by jobs.fbs's `renderer`.
struct Drawn {
  std::unique_ptr<ChunkPath> path;
  const char* by = kPresent;
  bool may_refuse = false;  // it is the loop by the daemon's choice, so what it refuses is the present renderer's
  std::string refused;      // why the loop does not draw it, where it was asked first
};

// Into the log, one line for each video: a run over many scenes counts them.
void tell_refusal(const std::string& why) {
  std::fprintf(stderr, "palladiond: FRAME_LOOP_REFUSED: the present renderer draws this video: %s\n", why.c_str());
}

Drawn path_of(const ChunkAsk& a, const flatbuffers::String* asked, bool cache_write) {
  const std::string by = asked ? asked->str() : "";
  if (!by.empty() && by != kLoop && by != kPresent)
    throw JobError(std::string(a.job) + ": renderer " + by.substr(0, 40) + " is not \"loop\" or \"present\"");
  Drawn out;
  const bool loop_alone = ipc::frame_path_from_env() == ipc::FramePath::Loop;
  const std::string overlay = overlay_name(a.settings);
  // The frame cache is the present renderer's.
  if (by == kLoop || loop_alone || (by.empty() && ipc::kVideosByLoop && !cache_write)) {
    require_drawable(a.settings, a.package, true);
    out.by = kLoop;
    // A 2D function that was asked for by name is the loop's or nobody's.
    out.may_refuse = by.empty() && !loop_alone && (overlay.empty() || overlay == ipc::kTodaysOverlay);
    try {
      out.path = loop_chunks(a);
      return out;
    } catch (const LoopRefusal& e) {
      if (!out.may_refuse) throw;
      tell_refusal(out.refused = e.what());
    }
  }
  out.by = kPresent, out.may_refuse = false;
  require_drawable(a.settings, a.package);
  try {
    out.path = present_chunks(a);
  } catch (const JobError& e) {
    if (out.refused.empty()) throw;
    throw JobError(std::string(e.what()) + "; and the frame loop: " + out.refused);
  }
  return out;
}

// What every frame shows: its description's digest (scene/description.h). Frames share one when their pictures are the
// same; their snapshots then differ at most in the last place of a product (scene/compose.h). Shared out among threads in
// blocks, since a shot's frames cost many times another's; a worker describes a frame by what changed since its last
// one, so a block is long. Nothing when a frame has none.
std::optional<std::vector<ir::Hash>> describe_frames(const fs::path& package, const ir::Hash& hash, std::uint32_t steps,
                                                     ir::Diagnostics& d) {
  constexpr std::int64_t kBlock = 128;
  const std::shared_ptr<const scene::OpenedScene> opened = scene::OpenedScene::open_file(package, d);
  if (!opened) return std::nullopt;
  if (opened->package_hash() != hash) throw JobError("the package at " + package.string() + " changed while it was read");
  const std::int64_t count = opened->duration();
  std::vector<ir::Hash> keys(static_cast<std::size_t>(count));
  const std::size_t n = std::size_t(std::clamp<std::int64_t>((count + kBlock - 1) / kBlock, 1,
                                                             std::max(1u, std::thread::hardware_concurrency())));
  std::vector<std::exception_ptr> thrown(n);
  std::vector<ir::Diagnostics> said(n);
  std::atomic<std::int64_t> next{0};
  std::atomic<bool> failed{false};
  std::vector<std::thread> threads;
  for (std::size_t t = 0; t < n; ++t)
    threads.emplace_back([&, t] {
      try {
        scene::Worker worker(opened, {.memo_entries = 1024, .memo_bytes = std::size_t(8) << 20});
        for (std::int64_t first; !failed && (first = next.fetch_add(kBlock)) < count;)
          for (std::int64_t f = first; f < std::min(first + kBlock, count) && !failed; ++f) {
            ir::Hash& key = keys[std::size_t(f)];
            if (f > first && opened->holds_between(f - 1, f, steps))
              key = keys[std::size_t(f) - 1];
            else if (const auto shown = worker.describe(f, steps, said[t]))
              key = scene::sections_digest(*shown);
            else
              failed = true;
          }
      } catch (...) {
        thrown[t] = std::current_exception();
        failed = true;
      }
    });
  for (std::thread& t : threads) t.join();
  for (const std::exception_ptr& e : thrown)
    if (e) std::rethrow_exception(e);
  if (!failed) return keys;
  for (const ir::Diagnostics& x : said)
    for (const ir::Diagnostic& i : x.items()) d.add(*i.code, i.message);
  return std::nullopt;
}

using FrameKeys = std::shared_ptr<const std::vector<ir::Hash>>;

constexpr std::size_t kFramesKept = std::size_t(1) << 20;  // nearly five hours at 60 a second, a film's shots among them

// The same, those of the last few packages remembered: they follow from the package and the shutter's steps alone, so a
// master run again, resumed, or made at another size does not describe a long video twice.
FrameKeys frame_keys(const fs::path& path, const ir::Hash& package, std::uint32_t steps, ir::Diagnostics& d) {
  struct Kept {
    ir::Hash package;
    std::uint32_t steps;
    FrameKeys keys;  // 32 bytes a frame
  };
  static std::mutex m;
  static std::vector<Kept> kept;  // the last used first
  const auto find = [&]() -> FrameKeys {
    const auto it = std::ranges::find_if(kept, [&](const Kept& k) { return k.package == package && k.steps == steps; });
    if (it == kept.end()) return nullptr;
    std::rotate(kept.begin(), it, it + 1);
    return kept.front().keys;
  };
  {
    std::lock_guard lock(m);
    if (FrameKeys keys = find()) return keys;
  }
  std::optional<std::vector<ir::Hash>> all = describe_frames(path, package, steps, d);
  if (!all) return nullptr;
  std::lock_guard lock(m);
  if (FrameKeys keys = find()) return keys;
  kept.insert(kept.begin(), {package, steps, std::make_shared<const std::vector<ir::Hash>>(std::move(*all))});
  std::size_t frames = 0;
  std::erase_if(kept, [&](const Kept& k) { return (frames += k.keys->size()) > kFramesKept && k.package != package; });
  return kept.front().keys;
}

// The frames where a beat starts or ends: the solved edges of the intervals that hold no others.
std::vector<std::int64_t> beats_of(const S::ScenePackage& p) {
  std::vector<std::int64_t> out;
  const auto* timing = p.composition() ? p.composition()->timing() : nullptr;
  const auto* solved = p.baked() ? p.baked()->solved() : nullptr;
  if (!timing || !timing->intervals() || !solved) return out;
  for (std::uint32_t i = 0; i < std::min(timing->intervals()->size(), solved->size()); ++i) {
    const auto* children = timing->intervals()->Get(i)->children();
    if (children && children->size()) continue;
    out.push_back(solved->Get(i)->start());
    out.push_back(solved->Get(i)->end());
  }
  return out;
}

JobReply chunk_plan_job(const JobRequest& q) {
  const auto start = Clock::now();
  const W::ChunkPlanRequest& r = request<W::ChunkPlanRequest>(q);
  ir::Diagnostics d;
  flatbuffers::FlatBufferBuilder fbb;
  const auto refused = [&] {
    const auto oc = outcome(fbb, false, d);
    W::ChunkPlanReplyBuilder b(fbb);
    b.add_outcome(oc);
    return reply_of(fbb, b.Finish());
  };
  const std::unique_ptr<dl::PackageFrames> pkg = open_package(q, r, d);
  if (!pkg) return refused();
  require_frames(*pkg, "chunk_plan");
  const std::string sink = sink_of(r.sink(), "chunk_plan");
  const std::int64_t first = r.first(), end = r.end() ? r.end() : pkg->frame_count();
  if (first < 0 || first >= end || end > pkg->frame_count())
    throw JobError("chunk_plan: the frames from " + std::to_string(first) + " to " + std::to_string(end) +
                   " are not all of this package, which has " + std::to_string(pkg->frame_count()));
  const fs::path file = resolve(q, r.package(), "package");
  const Drawn drawn = path_of({q, "chunk_plan", *pkg, file, r.settings(), sink}, r.renderer(), r.cache_write());
  if (!drawn.refused.empty()) d.add(ir::code("FRAME_LOOP_REFUSED"), drawn.refused);
  const ChunkMaker& maker = drawn.path->maker();
  const media::VideoFormat& format = maker.format;
  const FrameKeys all = frame_keys(file, pkg->container().package_hash, maker.shutter_steps, d);
  if (!all) return refused();
  const std::span<const ir::Hash> keys = std::span(*all).subspan(std::size_t(first), std::size_t(end - first));
  std::vector<std::int64_t> beats = beats_of(*pkg->container().package());
  for (std::int64_t& b : beats) b -= first;
  std::vector<flatbuffers::Offset<W::ChunkSpec>> specs;
  for (const media::ChunkRange& c : media::chunkRanges(keys, beats, media::CutRule::at(format.rate)))
    specs.push_back(W::CreateChunkSpecDirect(
        fbb, first + c.first, c.count,
        media::chunkKey(maker.stream, maker.preset_key, keys.subspan(std::size_t(c.first), std::size_t(c.count))).hex().c_str()));
  std::uint8_t* raw = nullptr;
  const auto kv = fbb.CreateUninitializedVector(keys.size() * 32, &raw);
  for (std::size_t i = 0; i < keys.size(); ++i) std::copy(keys[i].bytes.begin(), keys[i].bytes.end(), raw + i * 32);
  const auto cv = fbb.CreateVector(specs);
  const auto oc = outcome(fbb, true, d);
  const auto ep = fbb.CreateString(maker.render_epoch.hex());
  const auto pk = fbb.CreateString(maker.preset_key.hex());
  const auto dev = fbb.CreateString(maker.device);
  const auto be = fbb.CreateString(maker.backend);
  const auto sp = fbb.CreateString(maker.shader_pack.hex());
  const auto cc = fbb.CreateString(maker.colour_config.hex());
  const auto by = fbb.CreateString(drawn.by);
  const auto why = fbb.CreateString(drawn.refused);
  W::ChunkPlanReplyBuilder b(fbb);
  b.add_renderer(by);
  b.add_refused(why);
  b.add_backend(be);
  b.add_shader_pack(sp);
  b.add_colour_config(cc);
  b.add_outcome(oc);
  b.add_render_epoch(ep);
  b.add_preset_key(pk);
  b.add_width(format.width);
  b.add_height(format.height);
  b.add_rate_num(format.rate.num);
  b.add_rate_den(format.rate.den);
  b.add_device(dev);
  b.add_frame_keys(kv);
  b.add_chunks(cv);
  b.add_job_seconds(seconds_since(start));
  return reply_of(fbb, b.Finish());
}

struct Chunk {
  std::int64_t first = 0, count = 0;
  std::string key;
  bool found = false, published = false;
  std::vector<W::ChunkFrameSource> sources;
  media::EntryDir::Staged staged;
};

JobReply chunk_encode_job(const JobRequest& q) {
  const auto start = Clock::now();
  const W::ChunkEncodeRequest& r = request<W::ChunkEncodeRequest>(q);
  const std::uint64_t calls = typeset_calls();
  ir::Diagnostics d;
  flatbuffers::FlatBufferBuilder fbb;
  const std::unique_ptr<dl::PackageFrames> pkg = open_package(q, r, d);
  if (!pkg) {
    const auto oc = outcome(fbb, false, d);
    W::ChunkEncodeReplyBuilder b(fbb);
    b.add_outcome(oc);
    return reply_of(fbb, b.Finish());
  }
  const std::string sink_kind = sink_of(r.sink(), "chunk_encode");
  std::vector<Chunk> chunks;
  for (std::uint32_t i = 0; r.chunks() && i < r.chunks()->size(); ++i) {
    const W::ChunkSpec& c = *r.chunks()->Get(i);
    chunks.push_back({c.first(), c.count(), c.key() ? c.key()->str() : "", false, false, {}, {}});
    if (c.first() < 0 || c.count() <= 0 || c.count() > pkg->frame_count() - c.first() ||
        !ir::Hash::from_hex(chunks.back().key))
      throw JobError("chunk_encode: chunk " + std::to_string(i) + " is not of this package's plan");
  }
  const fs::path package = resolve(q, r.package(), "package");
  const Drawn drawn = path_of({q, "chunk_encode", *pkg, package, r.settings(), sink_kind}, r.renderer(), r.cache_write());
  // The loop, a plan's choice, refuses: the client asks for the present renderer's plan.
  const auto refused = [&](const std::string& why) {
    d.add(ir::code("FRAME_LOOP_REFUSED"), why);
    const auto oc = outcome(fbb, false, d);
    const auto text = fbb.CreateString(why);
    W::ChunkEncodeReplyBuilder b(fbb);
    b.add_outcome(oc);
    b.add_refused(text);
    return reply_of(fbb, b.Finish());
  };
  if (!drawn.refused.empty()) return refused(drawn.refused);
  ChunkPath* const path = drawn.path.get();
  const ChunkMaker& maker = path->maker();
  const std::string epoch = maker.render_epoch.hex();
  if (!r.render_epoch() || r.render_epoch()->str() != epoch)
    throw JobError("chunk_encode: the plan was made under render epoch " +
                   (r.render_epoch() ? r.render_epoch()->str() : "(none)") + ", and this daemon's is " + epoch);

  const media::EntryDir mine(resolve(q, r.out(), "output directory"), false);
  std::optional<media::EntryDir> kept;
  if (r.store() && r.store()->size()) kept = media::chunkStore(resolve(q, r.store(), "store"), epoch);
  std::string error, store_error;
  std::vector<Chunk*> todo;
  for (Chunk& c : chunks) {
    c.found = mine.find(c.key) || (kept && mine.link(*kept, c.key, nullptr));
    if (!c.found) todo.push_back(&c);
  }

  const media::VideoFormat& format = maker.format;
  const std::string file = sink_kind == "hardware" ? "stream.hevc" : "stream.mkv";
  const auto publish = [&](Chunk& c) {
    const auto n = [](auto v) { return std::to_string(v); };
    media::Facts facts = {{"frames", n(c.count)},
                          {"size", n(format.width) + "x" + n(format.height)},
                          {"rate", format.rate.str()},
                          {"settings", maker.stream},
                          {"preset_key", maker.preset_key.hex()},
                          {"render_epoch", epoch},
                          {"engine_build", std::string(q.build_id)},
                          {"shader_pack", maker.shader_pack.hex()},
                          {"colour_config", maker.colour_config.hex()},
                          {"backend", maker.backend},
                          {"device", maker.device}};
    if (!mine.publish(std::move(c.staged), c.key, file, std::move(facts), &error))
      throw JobError("chunk_encode: " + error);
    c.published = true;
    std::string why;
    if (kept && !kept->link(mine, c.key, &why) && store_error.empty()) store_error = c.key + ": " + why;
  };

  ChunkCounts counts;
  if (!todo.empty()) {
    const FrameKeys keys = frame_keys(package, pkg->container().package_hash, maker.shutter_steps, d);
    if (!keys) throw JobError("chunk_encode: the package has a frame that cannot be drawn");
    const auto keys_of = [&](const Chunk& c) { return std::span(*keys).subspan(std::size_t(c.first), std::size_t(c.count)); };
    // A chunk under a key its frames do not have is never made.
    for (const Chunk* c : todo)
      if (media::chunkKey(maker.stream, maker.preset_key, keys_of(*c)).hex() != c->key)
        throw JobError("chunk_encode: the frames from " + std::to_string(c->first) + " on are not those of chunk " + c->key);

    std::vector<ChunkFile> files;
    for (Chunk* c : todo) {
      std::optional<media::EntryDir::Staged> s = mine.stage(&error);
      if (!s) throw JobError("chunk_encode: " + error);
      c->staged = std::move(*s);
      files.push_back({c->first, c->count, c->staged.path() / file, keys_of(*c), {}});
    }
    try {
      counts = path->draw({.files = files,
                           .cache = r.cache(),
                           .cache_write = r.cache_write(),
                           .whole = [&](std::size_t i) { publish(*todo[i]); },
                           .make_room = [&] { return q.waiting && (*q.waiting)() && seconds_since(start) > kBeforeYielding; }},
                          d);
    } catch (const LoopRefusal& e) {
      if (!drawn.may_refuse) throw;
      tell_refusal(e.what());
      return refused(e.what());
    }
    for (std::size_t i = 0; i < files.size(); ++i) todo[i]->sources = std::move(files[i].sources);
  }

  std::vector<flatbuffers::Offset<W::ChunkDone>> done;
  for (const Chunk& c : chunks) {
    if (!c.found && !c.published) break;
    done.push_back(W::CreateChunkDoneDirect(fbb, c.key.c_str(), c.found, &c.sources));
  }
  const auto dv = fbb.CreateVector(done);
  const auto oc = outcome(fbb, true, d);
  const auto se = fbb.CreateString(store_error);
  W::ChunkEncodeReplyBuilder b(fbb);
  b.add_outcome(oc);
  b.add_done(dv);
  b.add_frames(counts.frames);
  b.add_rendered(counts.rendered);
  b.add_reused(counts.reused);
  b.add_cached(counts.cached);
  b.add_bitstream_bytes(counts.bitstream_bytes);
  b.add_frame_bytes_read_on_cpu(counts.frame_bytes_read_on_cpu);
  b.add_host_barriers(counts.host_barriers);
  b.add_readbacks(counts.readbacks);
  b.add_cache_readback_bytes(counts.cache_readback_bytes);
  b.add_typeset_calls(typeset_calls() - calls);
  b.add_backend_errors(path->errors());
  b.add_store_error(se);
  b.add_job_seconds(seconds_since(start));
  return reply_of(fbb, b.Finish());
}

}  // namespace

namespace detail {

void register_chunk_jobs(JobRegistry& registry) {
  registry.add_flatbuffer<W::ChunkPlanRequest>("chunk_plan", Replay::Yes, chunk_plan_job);
  registry.add_flatbuffer<W::ChunkEncodeRequest>("chunk_encode", Replay::Yes, chunk_encode_job);
}

}  // namespace detail

}  // namespace palladion::daemon::jobs
