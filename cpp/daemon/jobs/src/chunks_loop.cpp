// Chunks drawn by the frame loop (chunk_path.h, loop_request.h): jobs in the daemon's engine, and the loop's sinks.
#include <algorithm>
#include <cerrno>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <utility>

#include "chunk_path.h"
#include "loop_request.h"
#include "palladion/media/loop_sinks.h"
#include "palladion/media/sink.h"

namespace palladion::daemon::jobs::detail {
namespace {

namespace loop = palladion::render::loop;
namespace source = palladion::render::source;
using namespace std::chrono_literals;

#ifdef PLD_LOOP_ENCODER
// The encoder's bytes, into a file for each chunk. bytes() and written() are its collecting thread's.
class PartFiles {
 public:
  explicit PartFiles(std::span<const ChunkFile> files) : files_(files) {}
  ~PartFiles() {
    if (out_) std::fclose(out_);
  }
  void bytes(std::uint32_t part, std::span<const std::uint8_t> b) {
    if (failed_) return;
    if (!out_ && !(out_ = std::fopen(files_[part].path.c_str(), "wb"))) return fail(part);
    if (std::fwrite(b.data(), 1, b.size(), out_) != b.size()) fail(part);
  }
  void written(std::uint32_t part) {
    if (failed_) return;
    if (std::fclose(std::exchange(out_, nullptr)) != 0) return fail(part);
    std::lock_guard l(m_);
    whole_.push_back(part);
  }
  // From any thread: the parts whole since the last call, and why one could not be written.
  std::vector<std::uint32_t> take() {
    std::lock_guard l(m_);
    return std::exchange(whole_, {});
  }
  std::string failure() const {
    std::lock_guard l(m_);
    return failure_;
  }

 private:
  void fail(std::uint32_t part) {
    const std::string why = std::strerror(errno);
    failed_ = true;
    std::lock_guard l(m_);
    failure_ = "writing " + files_[part].path.string() + ": " + why;
  }
  const std::span<const ChunkFile> files_;
  std::FILE* out_ = nullptr;
  bool failed_ = false;
  mutable std::mutex m_;
  std::vector<std::uint32_t> whole_;
  std::string failure_;
};
#endif

class LoopChunks final : public ChunkPath {
 public:
  explicit LoopChunks(const ChunkAsk& a) : a_(a), by_(a.q, a.job, a.package, a.settings), g_(by_.g) {
    m_.format = video_format(a.package, *by_.preset->table.settings, a.job);
    m_.stream = a.sink == "hardware" ? hardware_stream() : readback_stream();
    m_.render_epoch = by_.render_epoch;
    m_.preset_key = by_.preset->key;
    m_.shader_pack = by_.drawing.registry->content_hash();
    m_.colour_config = build_id(a.q);  // source::render_epoch says why
    m_.backend = gpu::backendName(g_.device->facts().backend);
    m_.device = by_.device;
    m_.shutter = by_.shutter;
    by_.warm();  // a plan's, beside the frames' keys
#ifdef PLD_LOOP_ENCODER
    std::string later;  // a draw asks again, and says why there is none
    if (a.sink == "hardware") open_encoder(&later);  // its sessions open beside the plan, too
#endif
  }

  const ChunkMaker& maker() const override { return m_; }
  std::uint32_t errors() const override { return by_.errors(); }

  ChunkCounts draw(const ChunkOrder& order, ir::Diagnostics& d) override {
    if (order.cache_write)
      d.add(ir::code("FRAME_CACHE_UNUSED"), "the frame loop keeps no frames yet, so none was stored or looked up");
    try {
      return drawn(order);
    } catch (const std::runtime_error& e) {
#ifdef PLD_LOOP_ENCODER
      g_.encoder.reset();  // one that failed takes no other stream
      if (g_.host && !g_.host->opened().empty()) g_.host.reset();
#endif
      by_.refuse(e);
    }
  }

 private:
  std::string hardware_stream() {
#ifdef PLD_LOOP_ENCODER
    std::string why;
    // Opens beside the plan: most of what a first session costs.
    if (!g_.host) g_.host = media::createLoopEncoderHost(*g_.device, &why);
    if (!g_.host) throw JobError(std::string(a_.job) + ": no hardware sink on this device: " + why);
    return media::streamSettings(session());
#else
    throw JobError(std::string(a_.job) + ": the frame loop has no hardware encoder on this platform yet; --sink readback "
                   "makes a lossless video");
#endif
  }
#ifdef PLD_LOOP_ENCODER
  // The one the daemon keeps. Strips pay there: their sessions, opened once, serve every video that follows.
  media::LoopEncoderOptions session() const {
    constexpr std::uint32_t kEncoderDepth = 16;  // what the encoder may hold beside the job's window
    constexpr std::uint32_t kStripsRing = 32;    // the least with which every host's strips are chosen alike
    media::LoopEncoderOptions o;
    o.format = m_.format;
    o.ring = std::max(LoopRequest::window() + kEncoderDepth, kStripsRing);
    o.strips = true;  // of a 4K picture; a smaller one stays whole
    o.host = g_.host;
    return o;
  }
  // Makes the encoder, or keeps the last one where it is of this video's kind and nothing refused it: what refused a
  // session then may be over.
  bool open_encoder(std::string* why) {
    if (g_.encoder && !g_.encoder->refused().empty()) {
      g_.encoder.reset();
      if (!g_.host->opened().empty()) g_.host = media::createLoopEncoderHost(*g_.device, why);
      if (!g_.host) return false;
    }
    const media::LoopEncoderOptions o = session();
    const auto same = [&](const media::VideoFormat& f) {
      return f.width == o.format.width && f.height == o.format.height && f.rate.num == o.format.rate.num &&
             f.rate.den == o.format.rate.den;
    };
    if (g_.encoder && !(same(g_.encoder->format()) && g_.encoder->ring() == o.ring)) g_.encoder.reset();
    if (!g_.encoder) g_.encoder = media::createLoopEncoder(*g_.device, o, why);
    return g_.encoder != nullptr;
  }
#endif
  // The loop's command line is the present sink's (cpp/media's readback_args.h), and so is its name.
  std::string readback_stream() const {
    media::ReadbackSinkOptions o;
    o.format = m_.format;
    o.layout = media::FrameLayout::Rgba8;
    return media::streamSettings(o);
  }

  // Where each file's frames came from: a run of equal frames is drawn at its first.
  static void tell_sources(const source::PackageSource& s, std::span<ChunkFile> files) {
    std::size_t file = 0;
    for (std::uint32_t pos = 0; pos < s.positions(); ++pos)
      for (std::uint32_t k = 0; k < s.frames(0, pos); ++k) {
        while (std::int64_t(files[file].sources.size()) == files[file].count) ++file;
        files[file].sources.push_back(k ? W::ChunkFrameSource::Reused : W::ChunkFrameSource::Rendered);
      }
  }

  std::shared_ptr<source::PackageSource> source_of(const LoopRequest::Making& by, const loop::Engine& engine,
                                                   std::span<ChunkFile> files, graph::OutputKind kind,
                                                   source::Rows rows = source::Rows::None) {
    std::vector<std::int64_t> frames;
    std::vector<ir::Hash> keys;
    for (const ChunkFile& f : files) {
      for (std::int64_t k = 0; k < f.count; ++k) frames.push_back(f.first + k);
      keys.insert(keys.end(), f.keys.begin(), f.keys.end());
    }
    auto s = std::make_shared<source::PackageSource>(by_.scene(), std::move(frames), by.registry, by.preset,
                                                     engine.residents(),
                                                     graph::TodayRoots{{kind}, false, false}, source::ViewBounds::Whole,
                                                     source::Positions::Runs, keys, rows, g_.overlay);
    tell_sources(*s, files);
    return s;
  }

  ChunkCounts drawn(const ChunkOrder& order) {
    const LoopRequest::Making by = by_.make();
    ChunkCounts out;
    const std::size_t made = a_.sink == "hardware" ? hardware(order, by, out) : readback(order, by, out);
    for (const ChunkFile& f : order.files.first(made)) {
      out.frames += std::uint64_t(f.count);
      out.rendered += std::uint64_t(std::ranges::count(f.sources, W::ChunkFrameSource::Rendered));
    }
    out.reused = out.frames - out.rendered;
    return out;
  }

  // Losslessly, one job a chunk, each into a file of its own muxer. How many files were made.
  std::size_t readback(const ChunkOrder& order, const LoopRequest::Making& by, ChunkCounts& out) {
    Running run(by_);
    std::size_t i = 0;
    for (; i < order.files.size() && (i == 0 || !order.make_room()); ++i) {
      media::LoopReadbackSinkOptions o;
      o.format = m_.format;
      o.output = order.files[i].path.string();
      std::string why;
      const std::shared_ptr<loop::Sink> sink = media::createLoopReadbackSink(o, &why);
      if (!sink) throw JobError("no readback sink: " + why);
      const auto s = source_of(by, run.engine, order.files.subspan(i, 1), graph::OutputKind::Rgba8);
      const loop::JobId id = run.add(by_.job_of(by, s, sink));
      run.wait();
      by_.refuse_failure(id);
      if (sink->finish() != order.files[i].count || !sink->failure().empty())
        throw JobError("the readback sink failed: " + sink->failure());
      by_.refuse_on_errors();
      out.frame_bytes_read_on_cpu += std::uint64_t(s->positions()) * media::frameBytes(m_.format, media::BytesLayout::Rgba8);
      order.whole(i);
    }
    return i;
  }

#ifdef PLD_LOOP_ENCODER
  // One job and one stream for the whole request, its chunks the stream's parts: a run of equal frames over a cut is drawn
  // once, and no session is opened between two chunks. How many files were made.
  std::size_t hardware(const ChunkOrder& order, const LoopRequest::Making& by, ChunkCounts& out) {
    std::string why;
    by_.engine();
    if (!open_encoder(&why)) {  // where the engine's idle memory has the room it needs
      by_.let_go();
      if (!open_encoder(&why)) throw JobError("no hardware sink on this device: " + why);
    }

    PartFiles parts(order.files);  // before the sink, which calls it until it has finished
    media::LoopEncoderSinkOptions o;
    for (const ChunkFile& f : order.files) o.parts.push_back(std::uint32_t(f.count));
    o.bytes = [&](std::uint32_t part, std::span<const std::uint8_t> b) { parts.bytes(part, b); };
    o.written = [&](std::uint32_t part) { parts.written(part); };
    const std::shared_ptr<media::LoopEncoderSink> sink = media::createLoopEncoderSink(g_.encoder, o, &why);
    if (!sink) throw JobError("no hardware sink on this device: " + why);

    Running run(by_);
    std::size_t made = 0;
    const auto take = [&] {
      for (const std::uint32_t part : parts.take()) {
        by_.refuse_on_errors();
        order.whole(part);
        ++made;
      }
      if (const std::string failure = parts.failure(); !failure.empty()) throw JobError(failure);
    };
    const source::Rows rows = g_.encoder->takesRows() ? source::Rows::Hashed : source::Rows::None;
    const loop::JobId id = run.add(by_.job_of(by, source_of(by, run.engine, order.files, graph::OutputKind::Surface, rows), sink));
    bool stopped = false;
    while (!run.engine.wait(id, 10ms)) {
      const std::size_t before = made;
      take();
      if (stopped || made == before || made == order.files.size() || !order.make_room()) continue;
      // Just past a cut, so what is lost is what was drawn of the next chunk.
      run.engine.cancel(id);
      stopped = true;
    }
    run.settle();
    sink->finish();  // the engine's own call came first, or the job was stopped: nothing is collected from here on
    take();
    if (!stopped || run.engine.failure(id) != loop::Failure::Cancelled) by_.refuse_failure(id);
    if (!sink->failure().empty()) throw JobError("the hardware sink failed: " + sink->failure());
    if (!stopped && made != order.files.size())
      throw JobError("the hardware sink ended after " + std::to_string(made) + " of " + std::to_string(order.files.size()) +
                     " chunks");
    by_.refuse_on_errors();
    const media::LoopEncoderStats stats = sink->stats();
    if (g_.encoder->takesRows() && !stats.stripsRefused.empty())
      std::fprintf(stderr, "palladiond: %s: whole pictures alone, which is slower: no sessions for strips: %s\n", a_.job,
                   stats.stripsRefused.c_str());
    out.bitstream_bytes = stats.bitstreamBytes;
    return made;
  }
#else
  std::size_t hardware(const ChunkOrder&, const LoopRequest::Making&, ChunkCounts&) { return 0; }  // hardware_stream() refused it
#endif

  const ChunkAsk a_;
  LoopRequest by_;
  LoopGpu& g_;
  ChunkMaker m_;
};

}  // namespace

std::unique_ptr<ChunkPath> loop_chunks(const ChunkAsk& a) { return std::make_unique<LoopChunks>(a); }

}  // namespace palladion::daemon::jobs::detail
