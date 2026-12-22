// The chunk jobs (C7): a video's plan, and chunks of it encoded into a directory by key. The client loops over
// chunk_encode, joins what is there and mixes the sound (cpp/daemon/cli's master).
#include "palladion/media/chunks.h"

#include <algorithm>
#include <atomic>
#include <filesystem>
#include <memory>
#include <mutex>
#include <thread>

#include "encode_seam.h"
#include "palladion/daemon/jobs/build.h"
#include "palladion/ir/keys.h"
#include "palladion/media/store.h"
#include "palladion/render/frame/view_transform.h"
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

// What the frames `ranges` name show, each frame's description digest (scene/description.h): equal digests are equal
// snapshots, so equal pictures. Shared out among threads in blocks, since a shot's frames cost many times another's; a
// worker describes a frame by what changed since its last one, so a block is long. Null when a frame has none.
std::optional<std::vector<ir::Hash>> describe_frames(const fs::path& package, const ir::Hash& hash,
                                                     std::span<const media::ChunkRange> ranges, std::uint32_t steps,
                                                     ir::Diagnostics& d) {
  constexpr std::int64_t kBlock = 128;
  const std::shared_ptr<const scene::OpenedScene> opened = scene::OpenedScene::open_file(package, d);
  if (!opened) return std::nullopt;
  if (opened->package_hash() != hash) throw JobError("the package at " + package.string() + " changed while it was read");
  struct Block {
    std::int64_t first, count;
    std::size_t at;
  };
  std::vector<Block> blocks;
  std::size_t total = 0;
  for (const media::ChunkRange& r : ranges)
    for (std::int64_t i = 0; i < r.count; i += kBlock) {
      blocks.push_back({r.first + i, std::min(kBlock, r.count - i), total});
      total += std::size_t(blocks.back().count);
    }
  std::vector<ir::Hash> keys(total);
  const std::size_t n = std::min<std::size_t>(blocks.size(), std::max(1u, std::thread::hardware_concurrency()));
  std::vector<std::exception_ptr> thrown(n);
  std::vector<ir::Diagnostics> said(n);
  std::atomic<std::size_t> next{0};
  std::atomic<bool> failed{false};
  std::vector<std::thread> threads;
  for (std::size_t t = 0; t < n; ++t)
    threads.emplace_back([&, t] {
      try {
        scene::Worker worker(opened, {.memo_entries = 1024, .memo_bytes = std::size_t(8) << 20});
        for (std::size_t b; !failed && (b = next++) < blocks.size();)
          for (std::int64_t i = 0; i < blocks[b].count && !failed; ++i) {
            const std::int64_t f = blocks[b].first + i;
            ir::Hash& key = keys[blocks[b].at + std::size_t(i)];
            if (i > 0 && opened->holds_between(f - 1, f, steps))
              key = keys[blocks[b].at + std::size_t(i) - 1];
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

// Every frame's, those of the last few packages remembered: they follow from the package and the shutter's steps alone,
// so a master run again, resumed, or made at another size does not describe a long video twice.
class KeptKeys {
public:
  FrameKeys find(const ir::Hash& package, std::uint32_t steps) {
    std::lock_guard lock(m_);
    for (auto it = kept_.begin(); it != kept_.end(); ++it)
      if (it->package == package && it->steps == steps) {
        std::rotate(kept_.begin(), it, it + 1);
        return kept_.front().keys;
      }
    return nullptr;
  }
  void keep(const ir::Hash& package, std::uint32_t steps, FrameKeys keys) {
    if (find(package, steps)) return;
    std::lock_guard lock(m_);
    kept_.insert(kept_.begin(), {package, steps, std::move(keys)});
    if (kept_.size() > 8) kept_.pop_back();
  }

private:
  struct Kept {
    ir::Hash package;
    std::uint32_t steps;
    FrameKeys keys;  // 32 bytes a frame
  };
  std::mutex m_;
  std::vector<Kept> kept_;  // the last used first
};
KeptKeys& kept_keys() {
  static KeptKeys k;
  return k;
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
  const std::uint32_t steps = std::max(1u, preset.table.settings->shutter_steps);
  const ir::Hash& package_hash = pkg->container().package_hash;
  FrameKeys keys = kept_keys().find(package_hash, steps);
  if (!keys) {
    const media::ChunkRange every{0, pkg->frame_count()};
    std::optional<std::vector<ir::Hash>> all =
        describe_frames(resolve(q, r.package(), "package"), package_hash, {&every, 1}, steps, d);
    if (all) kept_keys().keep(package_hash, steps, keys = std::make_shared<const std::vector<ir::Hash>>(std::move(*all)));
  }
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

  // A chunk under a key its frames do not have is never made: the plan's frames are described again unless remembered.
  if (!todo.empty()) {
    const std::uint32_t steps = std::max(1u, delegate.preset().table.settings->shutter_steps);
    const ir::Hash& package_hash = pkg->container().package_hash;
    const FrameKeys all = kept_keys().find(package_hash, steps);
    std::vector<media::ChunkRange> ranges;
    for (const Chunk* c : todo) ranges.push_back({c->first, c->count});
    std::optional<std::vector<ir::Hash>> some;
    if (!all) {
      some = describe_frames(resolve(q, r.package(), "package"), package_hash, ranges, steps, d);
      if (!some) throw JobError("chunk_encode: a frame of the package cannot be drawn");
    }
    std::size_t at = 0;
    for (const Chunk* c : todo) {
      const std::span<const ir::Hash> keys = std::span(all ? *all : *some).subspan(all ? std::size_t(c->first) : at, std::size_t(c->count));
      if (media::chunkKey(settings, delegate.preset().key, keys).hex() != c->key)
        throw JobError("chunk_encode: the frames from " + std::to_string(c->first) + " on are not those of chunk " + c->key);
      at += std::size_t(c->count);
    }
  }

  try {
    for (Chunk* c : todo) {
      std::optional<media::EntryDir::Staged> s = mine.stage(&error);
      if (!s) throw JobError("chunk_encode: " + error);
      c->staged = std::move(*s);
    }
    std::vector<std::int64_t> frames;
    for (std::size_t i = 0; i < todo.size(); ++i) {
      if (i > 0 && q.waiting && (*q.waiting)() && seconds_since(start) > kBeforeYielding) break;
      Chunk& c = *todo[i];
      if (!sink) open_sink(i, sink_kind == "hardware" ? todo.size() : i + 1);
      frames.resize(std::size_t(c.count));
      for (std::int64_t f = 0; f < c.count; ++f) frames[std::size_t(f)] = c.first + f;
      const dl::RenderStats s = dl::render_frames(delegate, *pkg, frames, [&](const dl::FrameResult& f) {
        c.sources.push_back(f.source == dl::FrameSource::Rendered ? W::ChunkFrameSource::Rendered
                            : f.source == dl::FrameSource::Reused ? W::ChunkFrameSource::Reused
                                                                  : W::ChunkFrameSource::Cached);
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
