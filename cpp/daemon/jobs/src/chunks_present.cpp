// Chunks drawn by the present renderer (chunk_path.h): dl::render_frames into a sink of cpp/media.
#include <algorithm>
#include <mutex>
#include <optional>

#include "chunk_path.h"
#include "encode_seam.h"
#include "palladion/media/sink.h"
#include "palladion/render/frame/view_transform.h"

namespace palladion::daemon::jobs::detail {
namespace {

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

class PresentChunks final : public ChunkPath {
 public:
  explicit PresentChunks(const ChunkAsk& a)
      : a_(a), g_(gpu()), errors_(backend_errors(g_)), preset_(resolve_preset(g_, a.settings)) {
    if (a.packages.size() != 1) throw JobError(std::string(a.job) + ": the present renderer draws one package's chunks at a time");
    m_.format = video_format(a.packages[0].facts.rate, *preset_.table.settings, a.job);
    m_.format.bits = a.bits;  // the stream's: its pictures have 8
    m_.stream = a.sink == "hardware" ? media::streamSettings(g_.device->caps().backend, hardware(m_.format))
                                     : media::streamSettings(lossless(m_.format));
    m_.render_epoch = dl::render_epoch(build_id(a.q), g_.device->caps());
    m_.preset_key = preset_.key;
    m_.shader_pack = dl::shader_pack_hash();
    m_.colour_config = render::frame::colour_configuration_hash();
    m_.backend = rhi::backendName(g_.device->caps().backend);
    m_.device = device_name(*g_.device);
    m_.blur.shutter = eval::Shutter::of(*preset_.table.settings);
  }

  const ChunkMaker& maker() const override { return m_; }
  std::uint32_t errors() const override { return backend_errors(g_) - errors_; }

  ChunkCounts draw(const ChunkOrder& order, ir::Diagnostics& d) override {
    const bool hard = a_.sink == "hardware";
    const std::unique_ptr<dl::PackageFrames> package = dl::PackageFrames::open(a_.packages[0].file.path, d);
    if (!package || package->container().package_hash != a_.packages[0].file.hash)
      throw JobError(std::string(a_.job) + ": the package at " + a_.packages[0].file.path.string() +
                     (package ? " is another one than its video was planned from" : " cannot be opened"));
    const std::lock_guard alone(g_.use);
    const KeepsPipelines keeps{g_};
    dl::RenderDelegate& delegate = delegate_for(g_, preset_, d);
    const std::optional<dl::FrameCache> cache = cache_of(a_.q, order.cache, m_.render_epoch);
    dl::RenderOptions opts = render_options(g_, errors_, m_.render_epoch, cache);
    opts.cache_write = order.cache_write;

    const auto whole = [&](std::size_t i) {
      refuse_on_backend_errors(g_, errors_, a_.job);
      order.whole(i);
    };
    // The parts the hardware sink has finished, told on its thread. Outlives the sink.
    std::mutex m;
    std::vector<std::size_t> parts;
    const auto whole_parts = [&] {
      std::vector<std::size_t> now;
      {
        std::lock_guard lock(m);
        now.swap(parts);
      }
      for (const std::size_t i : now) whole(i);
    };

    dl::RenderStats total;
    ChunkCounts out;
    const std::uint64_t cpu_bytes = media::frameBytesReadOnCpu();
    const std::uint64_t host_barriers = g_.device->syncCounters().hostBarriers;
    std::string error;
    std::unique_ptr<media::FrameSink> sink;
    SinkFeed feed(g_, m_.format);
    const auto open_sink = [&](std::size_t from, std::size_t to) {
      if (hard) {
        media::HardwareSinkOptions o = hardware(m_.format);
        for (std::size_t i = from; i < to; ++i)
          o.parts.push_back({std::uint64_t(order.files[i].count), order.files[i].path.string()});
        o.written = [&, from](std::size_t part) {
          std::lock_guard lock(m);
          parts.push_back(from + part);
        };
        sink = media::createHardwareSink(*g_.device, o, &error);
      } else {
        media::ReadbackSinkOptions o = lossless(m_.format);
        o.output = order.files[from].path.string();
        sink = media::createReadbackSink(*g_.device, o, &error);
      }
      if (sink && encode_sink_wrapper()) sink = encode_sink_wrapper()(std::move(sink));
      if (sink) return;
      const std::string why = std::string(a_.job) + ": no " + a_.sink + " sink on this device: " + error;
      if (m_.format.bits == 10) throw LoopRefusal(why, 0, true);  // one of 8 bits may open
      throw JobError(why);
    };
    const auto close_sink = [&] {
      const bool finished = sink->finish();
      const media::SinkStats ss = sink->stats();
      const std::string why = sink->error();
      sink.reset();
      feed.release();
      out.bitstream_bytes += ss.bitstreamBytes;
      if (!finished) throw JobError(std::string(a_.job) + ": the " + a_.sink + " sink failed: " + why);
    };

    try {
      std::vector<std::int64_t> frames;
      for (std::size_t i = 0; i < order.files.size(); ++i) {
        if (i > 0 && order.make_room()) break;
        ChunkFile& c = order.files[i];
        if (!sink) open_sink(i, hard ? order.files.size() : i + 1);
        frames.resize(std::size_t(c.count));
        for (std::int64_t f = 0; f < c.count; ++f) frames[std::size_t(f)] = c.first + f;
        const dl::RenderStats s = dl::render_frames(delegate, *package, frames, [&](const dl::FrameResult& f) {
          c.sources.push_back(f.source == dl::FrameSource::Rendered ? W::ChunkFrameSource::Rendered
                              : f.source == dl::FrameSource::Reused ? W::ChunkFrameSource::Reused
                                                                    : W::ChunkFrameSource::Cached);
          feed.feed(*sink, f, a_.job);
          if (f.source == dl::FrameSource::Rendered && opts.cache && opts.cache_write) ++out.readbacks;
        }, opts);
        out.frames += s.frames;
        out.rendered += s.rendered;
        out.reused += s.reused;
        out.cached += s.cached;
        out.cache_readback_bytes += s.readback_bytes;
        if (s.store_errors && !total.store_errors) total.store_error = s.store_error;
        total.store_errors += s.store_errors;
        if (hard) {
          whole_parts();
        } else {
          close_sink();
          whole(i);
        }
      }
      if (sink) close_sink();
      whole_parts();
    } catch (const std::runtime_error& e) {
      // (render::frame::Refused among them.) What was published stays.
      sink.reset();
      feed.release();
      drop_renderers_on_backend_errors(g_, errors_);
      if (const auto* refusal = dynamic_cast<const LoopRefusal*>(&e)) throw LoopRefusal(refusal->what(), refusal->package, refusal->of_bits);
      throw JobError(e.what());
    }
    refuse_on_backend_errors(g_, errors_, a_.job);
    report_store_errors(total, d);
    out.frame_bytes_read_on_cpu = media::frameBytesReadOnCpu() - cpu_bytes;
    out.host_barriers = g_.device->syncCounters().hostBarriers - host_barriers;
    return out;
  }

 private:
  const ChunkAsk a_;
  Gpu& g_;
  const std::uint32_t errors_;
  const rhi::ResolvedPreset preset_;
  ChunkMaker m_;
};

}  // namespace

std::unique_ptr<ChunkPath> present_chunks(const ChunkAsk& a) { return std::make_unique<PresentChunks>(a); }

}  // namespace palladion::daemon::jobs::detail
