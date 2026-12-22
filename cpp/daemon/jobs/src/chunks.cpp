// The chunk jobs (C7): a video's plan, and chunks of it encoded into a directory by key. The client loops over
// chunk_encode, joins what is there and mixes the sound (cpp/daemon/cli's master).
#include "palladion/media/chunks.h"

#include <algorithm>
#include <atomic>
#include <deque>
#include <memory>
#include <mutex>
#include <thread>

#include "encode_seam.h"
#include "palladion/daemon/jobs/build.h"
#include "palladion/ir/keys.h"
#include "palladion/media/store.h"
#include "palladion/render/frame/view_transform.h"
#include "render_job.h"

namespace palladion::daemon::jobs {

namespace S = palladion::schema;
namespace media = palladion::media;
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

media::HardwareSinkOptions hardware(const media::VideoFormat& format) {
  media::HardwareSinkOptions o;
  o.format = format;
  return o;
}
media::ReadbackSinkOptions lossless(const media::VideoFormat& format) {
  media::ReadbackSinkOptions o;
  o.format = format;
  o.layout = media::FrameLayout::Rgba8;
  return o;
}
std::string settings_of(Gpu& g, const std::string& sink, const media::VideoFormat& format) {
  return sink == "hardware" ? media::streamSettings(g.device->caps().backend, hardware(format))
                            : media::streamSettings(lossless(format));
}

// Every frame's frame key. A snapshot is a pure function of the package, so the frames are shared out among threads, a
// block at a time: a frame costs what its shot reads, which differs many times over along a video.
std::optional<std::vector<ir::Hash>> take_frame_keys(const dl::PackageFrames& pkg, std::uint32_t steps, ir::Diagnostics& d) {
  constexpr std::int64_t kBlock = 32;
  const std::int64_t count = pkg.frame_count();
  std::vector<ir::Hash> keys(static_cast<std::size_t>(count));
  const std::int64_t n = std::clamp<std::int64_t>(count / kBlock, 1, std::max(1u, std::thread::hardware_concurrency()));
  std::vector<std::exception_ptr> thrown(static_cast<std::size_t>(n));
  std::atomic<std::int64_t> next{0}, failed{-1};
  std::vector<std::thread> threads;
  for (std::int64_t t = 0; t < n; ++t)
    threads.emplace_back([&, t] {
      std::int64_t f = 0;
      try {
        ir::Diagnostics own;
        for (std::int64_t first; failed < 0 && (first = next.fetch_add(kBlock)) < count;)
          for (f = first; f < std::min(first + kBlock, count) && failed < 0; ++f) {
            const std::optional<std::vector<std::uint8_t>> snap = pkg.snapshot(f, steps, own);
            if (snap) keys[std::size_t(f)] = *ir::frame_key(*snap);
            else failed = f;
          }
      } catch (...) {
        thrown[std::size_t(t)] = std::current_exception();
        failed = f;
      }
    });
  for (std::thread& t : threads) t.join();
  for (const std::exception_ptr& e : thrown)
    if (e) std::rethrow_exception(e);
  if (failed < 0) return keys;
  pkg.snapshot(failed, steps, d);  // again, for what it says
  return std::nullopt;
}

using FrameKeys = std::shared_ptr<const std::vector<ir::Hash>>;

// The same, those of the last few packages remembered: they follow from the package and the shutter's steps alone, so a
// master run again, resumed, or made at another size does not evaluate a long video twice. Null when a frame has none.
FrameKeys frame_keys(const dl::PackageFrames& pkg, std::uint32_t steps, ir::Diagnostics& d) {
  struct Kept {
    ir::Hash package;
    std::uint32_t steps;
    FrameKeys keys;
  };
  static std::mutex m;
  static std::deque<Kept> kept;  // the last used first; 32 bytes a frame
  const ir::Hash package = pkg.container().package_hash;
  const auto keep = [&](FrameKeys keys) {  // under the lock
    std::erase_if(kept, [&](const Kept& k) { return k.package == package && k.steps == steps; });
    kept.push_front({package, steps, keys});
    if (kept.size() > 8) kept.pop_back();
    return keys;
  };
  {
    std::lock_guard lock(m);
    for (const Kept& k : kept)
      if (k.package == package && k.steps == steps) return keep(k.keys);
  }
  std::optional<std::vector<ir::Hash>> taken = take_frame_keys(pkg, steps, d);
  if (!taken) return nullptr;
  std::lock_guard lock(m);
  return keep(std::make_shared<const std::vector<ir::Hash>>(std::move(*taken)));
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
  require_output_aspect(r.settings(), *pkg);
  Gpu& g = gpu();
  const rhi::ResolvedPreset preset = resolve_preset(g, r.settings());
  const media::VideoFormat format = video_format(*pkg, preset, "chunk_plan");
  const FrameKeys keys =
      frame_keys(*pkg, std::max(1u, preset.table.settings->shutter_steps), d);
  if (!keys) return refused();
  const std::string settings = settings_of(g, sink, format);
  const std::vector<std::int64_t> beats = beats_of(*pkg->container().package());
  std::vector<flatbuffers::Offset<W::ChunkSpec>> specs;
  for (const media::ChunkRange& c : media::chunkRanges(*keys, beats, media::CutRule::at(format.rate)))
    specs.push_back(W::CreateChunkSpecDirect(
        fbb, c.first, c.count,
        media::chunkKey(settings, preset.key, std::span(*keys).subspan(std::size_t(c.first), std::size_t(c.count))).hex().c_str()));
  std::uint8_t* raw = nullptr;
  const auto kv = fbb.CreateUninitializedVector(keys->size() * 32, &raw);
  for (std::size_t i = 0; i < keys->size(); ++i) std::copy((*keys)[i].bytes.begin(), (*keys)[i].bytes.end(), raw + i * 32);
  const auto cv = fbb.CreateVector(specs);
  const auto oc = outcome(fbb, true, d);
  const auto ep = fbb.CreateString(dl::render_epoch(build_id(q), g.device->caps()).hex());
  const auto pk = fbb.CreateString(preset.key.hex());
  const auto dev = fbb.CreateString(device_name(*g.device));
  const auto be = fbb.CreateString(rhi::backendName(g.device->caps().backend));
  const auto sp = fbb.CreateString(dl::shader_pack_hash().hex());
  const auto cc = fbb.CreateString(render::frame::colour_configuration_hash().hex());
  W::ChunkPlanReplyBuilder b(fbb);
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
  require_output_aspect(r.settings(), *pkg);
  std::vector<Chunk> chunks;
  for (std::uint32_t i = 0; r.chunks() && i < r.chunks()->size(); ++i) {
    const W::ChunkSpec& c = *r.chunks()->Get(i);
    chunks.push_back({c.first(), c.count(), c.key() ? c.key()->str() : "", false, false, {}, {}});
    if (c.first() < 0 || c.count() <= 0 || c.count() > pkg->frame_count() - c.first() ||
        !ir::Hash::from_hex(chunks.back().key))
      throw JobError("chunk_encode: chunk " + std::to_string(i) + " is not of this package's plan");
  }
  Gpu& g = gpu();
  const std::uint32_t errors = backend_errors(g);
  const ir::Hash epoch = dl::render_epoch(build_id(q), g.device->caps());
  if (!r.render_epoch() || r.render_epoch()->str() != epoch.hex())
    throw JobError("chunk_encode: the plan was made under render epoch " +
                   (r.render_epoch() ? r.render_epoch()->str() : "(none)") + ", and this daemon's is " + epoch.hex());

  const media::EntryDir mine(resolve(q, r.out(), "output directory"), false);
  std::optional<media::EntryDir> kept;
  if (r.store() && r.store()->size()) kept = media::chunkStore(resolve(q, r.store(), "store"), epoch.hex());
  std::string error, store_error;
  std::vector<Chunk*> todo;
  for (Chunk& c : chunks) {
    c.found = mine.find(c.key) || (kept && mine.link(*kept, c.key, nullptr));
    if (!c.found) todo.push_back(&c);
  }

  dl::RenderDelegate& delegate = delegate_for(g, resolve_preset(g, r.settings()), d);
  const media::VideoFormat format = video_format(*pkg, delegate.preset(), "chunk_encode");
  const std::string settings = settings_of(g, sink_kind, format);
  const std::string file = sink_kind == "hardware" ? "stream.hevc" : "stream.mkv";
  const std::optional<dl::FrameCache> cache = cache_of(q, r.cache(), epoch);
  dl::RenderOptions opts = render_options(g, errors, epoch, cache);
  opts.cache_write = r.cache_write();

  const auto publish = [&](Chunk& c) {
    refuse_on_backend_errors(g, errors, "chunk_encode");
    const auto n = [](auto v) { return std::to_string(v); };
    media::Facts facts = {{"frames", n(c.count)},
                          {"size", n(format.width) + "x" + n(format.height)},
                          {"rate", format.rate.str()},
                          {"settings", settings},
                          {"preset_key", delegate.preset().key.hex()},
                          {"render_epoch", epoch.hex()},
                          {"engine_build", std::string(q.build_id)},
                          {"shader_pack", dl::shader_pack_hash().hex()},
                          {"colour_config", render::frame::colour_configuration_hash().hex()},
                          {"backend", rhi::backendName(g.device->caps().backend)},
                          {"device", device_name(*g.device)}};
    if (!mine.publish(std::move(c.staged), c.key, file, std::move(facts), &error))
      throw JobError("chunk_encode: " + error);
    c.published = true;
    std::string why;
    if (kept && !kept->link(mine, c.key, &why) && store_error.empty()) store_error = c.key + ": " + why;
  };

  // The parts the hardware sink has finished, told on its thread. Outlives the sink.
  std::mutex m;
  std::vector<std::size_t> whole;
  const auto publish_whole = [&] {
    std::vector<std::size_t> now;
    {
      std::lock_guard lock(m);
      now.swap(whole);
    }
    for (std::size_t i : now) publish(*todo[i]);
  };

  dl::RenderStats total;
  std::uint64_t bitstream = 0, readbacks = 0;
  const std::uint64_t cpu_bytes = media::frameBytesReadOnCpu();
  const std::uint64_t host_barriers = g.device->syncCounters().hostBarriers;
  std::unique_ptr<media::FrameSink> sink;
  SinkFeed feed(g, format);
  const auto open_sink = [&](std::size_t from, std::size_t to) {
    if (sink_kind == "hardware") {
      media::HardwareSinkOptions o = hardware(format);
      for (std::size_t i = from; i < to; ++i)
        o.parts.push_back({std::uint64_t(todo[i]->count), (todo[i]->staged.path() / file).string()});
      o.written = [&, from](std::size_t part) {
        std::lock_guard lock(m);
        whole.push_back(from + part);
      };
      sink = media::createHardwareSink(*g.device, o, &error);
    } else {
      media::ReadbackSinkOptions o = lossless(format);
      o.output = (todo[from]->staged.path() / file).string();
      sink = media::createReadbackSink(*g.device, o, &error);
    }
    if (sink && encode_sink_wrapper()) sink = encode_sink_wrapper()(std::move(sink));
    if (!sink) throw JobError("chunk_encode: no " + sink_kind + " sink on this device: " + error);
  };
  const auto close_sink = [&] {
    const bool finished = sink->finish();
    const media::SinkStats ss = sink->stats();
    const std::string why = sink->error();
    sink.reset();
    feed.release();
    bitstream += ss.bitstreamBytes;
    if (!finished) throw JobError("chunk_encode: the " + sink_kind + " sink failed: " + why);
  };

  try {
    for (Chunk* c : todo) {
      std::optional<media::EntryDir::Staged> s = mine.stage(&error);
      if (!s) throw JobError("chunk_encode: " + error);
      c->staged = std::move(*s);
    }
    std::vector<ir::Hash> keys;
    std::vector<std::int64_t> frames;
    for (std::size_t i = 0; i < todo.size(); ++i) {
      if (i > 0 && q.waiting && (*q.waiting)() && seconds_since(start) > kBeforeYielding) break;
      Chunk& c = *todo[i];
      if (!sink) open_sink(i, sink_kind == "hardware" ? todo.size() : i + 1);
      frames.resize(std::size_t(c.count));
      for (std::int64_t f = 0; f < c.count; ++f) frames[std::size_t(f)] = c.first + f;
      keys.clear();
      const dl::RenderStats s = dl::render_frames(delegate, *pkg, frames, [&](const dl::FrameResult& f) {
        keys.push_back(f.frame_key);
        c.sources.push_back(f.source == dl::FrameSource::Rendered ? W::ChunkFrameSource::Rendered
                            : f.source == dl::FrameSource::Reused ? W::ChunkFrameSource::Reused
                                                                  : W::ChunkFrameSource::Cached);
        // Before its last frame reaches the encoder: a chunk under a key its frames do not have is never whole.
        if (keys.size() == frames.size() && media::chunkKey(settings, delegate.preset().key, keys).hex() != c.key)
          throw JobError("chunk_encode: the frames from " + std::to_string(c.first) + " on are not those of chunk " + c.key);
        feed.feed(*sink, f, "chunk_encode");
        if (f.source == dl::FrameSource::Rendered && opts.cache && opts.cache_write) ++readbacks;
      }, opts);
      total.frames += s.frames;
      total.rendered += s.rendered;
      total.reused += s.reused;
      total.cached += s.cached;
      total.readback_bytes += s.readback_bytes;
      if (s.store_errors && !total.store_errors) total.store_error = s.store_error;
      total.store_errors += s.store_errors;
      if (sink_kind == "hardware") {
        publish_whole();
      } else {
        close_sink();
        publish(c);
      }
    }
    if (sink) close_sink();
    publish_whole();
  } catch (const std::runtime_error& e) {
    // (render::frame::Refused among them.) What was published stays.
    sink.reset();
    feed.release();
    drop_renderers_on_backend_errors(g, errors);
    throw JobError(e.what());
  }
  refuse_on_backend_errors(g, errors, "chunk_encode");
  report_store_errors(total, d);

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
  b.add_frames(total.frames);
  b.add_rendered(total.rendered);
  b.add_reused(total.reused);
  b.add_cached(total.cached);
  b.add_bitstream_bytes(bitstream);
  b.add_frame_bytes_read_on_cpu(media::frameBytesReadOnCpu() - cpu_bytes);
  b.add_host_barriers(g.device->syncCounters().hostBarriers - host_barriers);
  b.add_readbacks(readbacks);
  b.add_cache_readback_bytes(total.readback_bytes);
  b.add_typeset_calls(typeset_calls() - calls);
  b.add_backend_errors(backend_errors(g) - errors);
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
