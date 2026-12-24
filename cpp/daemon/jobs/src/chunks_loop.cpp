// Chunks drawn by the frame loop (chunk_path.h, loop_request.h): jobs in the daemon's engine, and the loop's sinks.
#include <algorithm>
#include <cerrno>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <deque>
#include <future>
#include <mutex>
#include <utility>
#include <vector>

#include "chunk_path.h"
#include "loop_request.h"
#include "mixed.h"
#include "palladion/media/loop_sinks.h"
#include "palladion/media/sink.h"
#include "palladion/render/frame/view_transform.h"
#include "palladion/render/loop/outputs.h"
#include "palladion/render/source/film.h"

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

// The scene opened last, for the sources that want one package beside each other or in turn: two encoders' jobs, and the
// lossless chunks' one after another. A film's other shots are held by the source that draws them.
class LastScene {
 public:
  using Workers = std::shared_ptr<source::SceneWorkers>;
  Workers get(std::uint32_t package, const ChunkPackage& from,
              const source::Brought& brought) {
    std::promise<Workers> opened;
    std::shared_future<Workers> scene;
    bool here = false;
    {
      std::lock_guard l(m_);
      if ((here = !scene_.valid() || package_ != package)) scene_ = opened.get_future().share(), package_ = package;
      scene = scene_;
    }
    if (here) try {
        opened.set_value(std::make_shared<source::SceneWorkers>(opened_scene(from.file), brought, scene_name(from.file.path)));
      } catch (...) {
        opened.set_exception(std::current_exception());
      }
    return scene.get();
  }

 private:
  std::mutex m_;
  std::uint32_t package_ = 0;
  std::shared_future<Workers> scene_;
};

class LoopChunks final : public ChunkPath {
 public:
  explicit LoopChunks(const ChunkAsk& a)
      : a_(a), by_(a.q, a.job, a.settings, LoopRequest::For::Video, nullptr,
                   std::ranges::any_of(a.packages, [](const ChunkPackage& p) { return p.facts.draws_3d; })), g_(by_.g) {
    m_.format = video_format(a.packages[0].facts.rate, *by_.preset->table.settings, a.job);
    m_.format.bits = a.bits, m_.format.output = output_name(a.settings);
    m_.stream = a.sink == "hardware" ? hardware_stream() : readback_stream();
    m_.render_epoch = by_.render_epoch;
    m_.preset_key = by_.preset->key;
    m_.shader_pack = by_.drawing.registry->content_hash();
    // The configuration that the present renderer's names is the loop's too. Its colour code is the build's, which is in
    // the epoch, and in engine_build where a chunk made elsewhere is judged.
    m_.colour_config = render::frame::colour_configuration_hash();
    m_.backend = gpu::backendName(g_.device->facts().backend);
    m_.device = by_.device;
    m_.blur = by_.blur;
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
    ChunkCounts out;
    for (bool again = false;; again = true) try {
        drawn(order, out);
        g_.last_video = std::chrono::steady_clock::now().time_since_epoch();
        return out;
      } catch (const LoopRefusal& e) {
        ended();
        if (errors()) by_.refuse(e);  // something did fail
        // It may be the daemon's own that holds the memory: its other renderer, or what earlier requests left in the engine.
        bool freed = false;
        if (!again) freed = drop_present_renderers(), freed |= by_.let_go();
        if (!freed) {
          LoopRefusal said(by_.in_job(e), e.package, e.of_bits);
          said.file = e.file;
          throw said;
        }
        std::fprintf(stderr, "palladiond: the frame loop tries again without what earlier jobs left: %s\n", e.what());
        if (out.frames) {  // as if it made room: the next request asks for the rest
          g_.last_video = std::chrono::steady_clock::now().time_since_epoch();
          return out;
        }
        for (ChunkFile& f : order.files) f.sources.clear();
      } catch (const std::runtime_error& e) {
        ended();
        by_.refuse(e);
      }
  }

 private:
  // After a draw that did not end well.
  void ended() {
#ifdef PLD_LOOP_ENCODER
    for (auto& encoder : g_.encoders) encoder.reset();  // one that failed takes no other stream
    if (g_.host && !g_.host->opened().empty()) g_.host.reset();
#endif
  }

  std::string hardware_stream() {
#ifdef PLD_LOOP_ENCODER
    std::string why;
    // Opens beside the plan: most of what a first session costs.
    if (!g_.host) g_.host = media::createLoopEncoderHost(*g_.device, &why);
    if (!g_.host) throw LoopRefusal(std::string(a_.job) + ": no hardware sink on this device: " + why);
    return media::streamSettings(session());
#else
    throw LoopRefusal(std::string(a_.job) + ": the frame loop has no hardware encoder on this platform yet; --sink readback "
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
    o.strips = true;  // from 1080p up; a smaller picture stays whole
    o.host = g_.host;
    return o;
  }
  // Makes the first encoder, or keeps the last one, and the second, where they are of this video's kind and nothing refused
  // them: what refused a session then may be over.
  bool open_encoder(std::string* why) {
    const auto same = [&](const media::LoopEncoder& e, const media::LoopEncoderOptions& o) {
      const media::VideoFormat& f = e.format();
      return f.width == o.format.width && f.height == o.format.height && f.rate.num == o.format.rate.num &&
             f.rate.den == o.format.rate.den && f.bits == o.format.bits &&
             f.output == o.format.output && e.ring() == o.ring;
    };
    bool refused = false;
    for (auto& e : g_.encoders)
      if (e && !e->refused().empty()) refused = true, e.reset();
    if (refused && !g_.host->opened().empty()) g_.host.reset();
    if (!g_.host) g_.host = media::createLoopEncoderHost(*g_.device, why);  // or a draw that failed left none
    if (!g_.host) return false;
    const media::LoopEncoderOptions o = session();
    // Room for two rings by name, for two encoders or for one that takes another's place: the default is a share of the
    // device's memory, which a small device's would not fit.
    const std::uint64_t surface = loop::linear_surface_bytes(o.format.width, o.format.height, o.format.bits) + (1u << 20);
    gpu::Budget& surfaces = g_.device->surfaceBudget();
    const std::uint64_t most = std::strtoull(setting("PALLADION_LOOP_RINGS_MB").c_str(), nullptr, 10) << 20;
    surfaces.setLimit(most ? most : std::max(surfaces.limit(), 2 * o.ring * surface));
    for (auto& e : g_.encoders)
      if (e && !same(*e, o)) e.reset();
    if (!g_.encoders[0]) g_.encoders[0] = media::createLoopEncoder(*g_.device, o, why);
    return g_.encoders[0] != nullptr;
  }
  // Whether to code these files with two encoders side by side. After open_encoder().
  bool two(std::span<const ChunkFile> files) {
    if (files.size() < 2 || g_.host->sessions(m_.format) < 2) return false;
    std::string why;
    // Both are waited for, which costs a daemon's first video alone: a card with no room for a second session still makes
    // the video, and the first encoder has the room there is.
    if (!g_.encoders[0]->opened().empty()) return false;  // the job says why
    if (!g_.encoders[1]) g_.encoders[1] = media::createLoopEncoder(*g_.device, session(), &why);
    if (g_.encoders[1] && (why = g_.encoders[1]->opened()).empty()) return true;
    std::fprintf(stderr, "palladiond: %s: one encoder session, which is slower: no second one: %s\n", a_.job, why.c_str());
    return false;
  }
#endif
  // The loop's command line is the present sink's (cpp/media's readback_args.h), and so is its name.
  std::string readback_stream() const {
    media::ReadbackSinkOptions o;
    o.format = m_.format;
    o.layout = media::FrameLayout::Rgba8;
    return media::streamSettings(o);
  }

  // The frames of some files as one stream, and whose they are.
  struct Film {
    std::shared_ptr<source::FilmSource> source;
    std::vector<std::uint32_t> packages;  // of each of its shots
    std::vector<std::size_t> file;        // by position, which of the order's files its first frame is in
    // As Running's; a refusal is about the package of the position that met it.
    void refuse_failure(const Running& run, loop::JobId id) const {
      try {
        run.refuse_failure(id);
      } catch (const LoopRefusal& e) {
        const std::optional<std::uint32_t> at = run.engine.failedAt(id);
        const std::size_t shot = at ? source->shot_at(*at) : 0;
        LoopRefusal said(e.what(), shot < packages.size() ? packages[shot] : 0, e.of_bits);  // a colour alone is of none
        if (at) said.file = file.at(*at);
        throw said;
      }
    }
  };

  Film film_of(const ChunkOrder& order, const LoopRequest::Making& by, const loop::Engine& engine, std::span<ChunkFile> files,
               graph::OutputKind kind) {
    Film out;
    std::vector<source::Shot> shots;
    std::vector<source::Passage> passages;
    // The shot at `from` or after it that is of the package, or one more: a passage takes its pictures from the shots it
    // stands between.
    const auto shot = [&](std::uint32_t package, std::size_t from) {
      for (std::size_t i = from; i < shots.size(); ++i)
        if (out.packages[i] == package) return std::uint32_t(i);
      const ChunkPackage& of = a_.packages[package];
      source::Shot& s = shots.emplace_back();
      if (a_.packages.size() > 1) s.name = of.file.path.string();
      s.duration = of.facts.frames;
      s.draws_3d = of.facts.draws_3d;
      s.open = [scenes = scenes_, package, of, brought = order.plans[package]->brought] {
        return scenes->get(package, of, brought);
      };
      out.packages.push_back(package);
      return std::uint32_t(shots.size() - 1);
    };
    std::size_t end = 0;    // of the shots, those that have frames so far
    bool passage = false;   // the last file is one's
    for (const ChunkFile& f : files) {
      const std::size_t last = end ? end - 1 : 0;
      if (!f.mixed.empty()) {
        source::Passage& p = passages.emplace_back(std::uint32_t(end));
        for (const W::MixedFrame& m : f.mixed) p.frames.push_back(mix_of(m, [&](std::uint32_t package) { return shot(package, last); }));
        passage = true;
        continue;
      }
      const std::uint32_t i = shot(f.package, passage ? end : last);
      for (std::int64_t k = 0; k < f.count; ++k) shots[i].frames.push_back(f.first + k);
      shots[i].keys.insert(shots[i].keys.end(), f.keys.begin(), f.keys.end());
      end = i + 1, passage = false;
    }
    source::FilmSource::With with;
    with.registry = by.registry, with.preset = by.preset, with.flat = by.flat, with.store = engine.residents();
    with.roots = {{kind}, false, false, by_.drawing.two_views};
    with.kept = g_.overlay, with.whose = by.kept;
    out.source = std::make_shared<source::FilmSource>(std::move(shots), std::move(with), std::move(passages));
    // Where each file's frames came from: a run of equal frames is drawn at its first.
    std::size_t file = 0;
    for (std::uint32_t pos = 0; pos < out.source->positions(); ++pos) {
      for (std::uint32_t k = 0; k < out.source->frames(0, pos); ++k) {
        while (std::int64_t(files[file].sources.size()) == files[file].count) ++file;
        if (!k) out.file.push_back(std::size_t(&files[file] - order.files.data()));
        files[file].sources.push_back(k ? W::ChunkFrameSource::Reused : W::ChunkFrameSource::Rendered);
      }
    }
    return out;
  }

  loop::EngineJob job_of(const LoopRequest::Making& by, const Film& film, const std::shared_ptr<loop::Sink>& sink) const {
    loop::EngineJob out = by_.job_of(by, film.source, film.source->positions(), sink);
    out.spec.streams.at(0).starts = film.source->starts();
    return out;
  }

  // What every package that files are made of brings, for the one registry a job has.
  static source::Brought brought_by(const ChunkOrder& order) {
    std::vector<source::Brought> all;
    for (const PackagePlan& p : order.plans)
      if (p) all.push_back(p->brought);
    return source::join(all);
  }

  void drawn(const ChunkOrder& order, ChunkCounts& out) {
    const LoopRequest::Making by = by_.make(brought_by(order));
    if (a_.sink == "hardware") hardware(order, by, out);
    else readback(order, by, out);
  }

  static void whole(const ChunkOrder& order, std::size_t file, ChunkCounts& out) {
    order.whole(file);
    const ChunkFile& f = order.files[file];
    out.frames += std::uint64_t(f.count);
    out.rendered += std::uint64_t(std::ranges::count(f.sources, W::ChunkFrameSource::Rendered));
    out.reused = out.frames - out.rendered;
  }

  // Losslessly, one job a chunk, each into a file of its own muxer.
  void readback(const ChunkOrder& order, const LoopRequest::Making& by, ChunkCounts& out) {
    Running run(by_);
    for (std::size_t i = 0; i < order.files.size() && (i == 0 || !order.make_room()); ++i) {
      media::LoopReadbackSinkOptions o;
      o.format = m_.format;
      o.output = order.files[i].path.string();
      std::string why;
      const std::shared_ptr<loop::Sink> sink = media::createLoopReadbackSink(o, &why);
      if (!sink) throw JobError("no readback sink: " + why);
      const Film film = film_of(order, by, run.engine, order.files.subspan(i, 1), graph::OutputKind::Rgba8);
      const std::uint32_t positions = film.source->positions();
      const loop::JobId id = run.add(job_of(by, film, sink));
      run.wait();
      film.refuse_failure(run, id);
      if (sink->finish() != order.files[i].count || !sink->failure().empty())
        throw JobError("the readback sink failed: " + sink->failure());
      by_.refuse_on_errors();
      out.frame_bytes_read_on_cpu += std::uint64_t(positions) * media::frameBytes(m_.format, media::BytesLayout::Rgba8);
      whole(order, i, out);
    }
  }

#ifdef PLD_LOOP_ENCODER
  // Files that one encoder makes: one job and one stream, the files its parts. So a run of equal frames over a cut is
  // drawn once, and no session is opened between two chunks.
  struct Share {
    Share(std::size_t first_file, std::span<ChunkFile> its, media::LoopEncoder& by)
        : first(first_file), files(its), encoder(by), parts(its) {}
    const std::size_t first;  // of the request's
    const std::span<ChunkFile> files;
    media::LoopEncoder& encoder;
    PartFiles parts;  // before the sink, which calls it until it has finished
    std::shared_ptr<media::LoopEncoderSink> sink;
    Film film;
    loop::JobId id = 0;
    std::size_t made = 0;
  };
  // Where to cut the files in two that take as long: as many pictures to draw on either side.
  static std::size_t middle(std::span<const ChunkFile> files) {
    std::vector<std::int64_t> pictures{0};  // before each file, and after the last
    for (const ChunkFile& f : files) {
      std::int64_t n = 1;
      for (std::size_t k = 1; k < f.keys.size(); ++k) n += f.keys[k] != f.keys[k - 1];
      pictures.push_back(pictures.back() + n);
    }
    std::size_t best = 1;
    const auto longer = [&](std::size_t cut) { return std::max(pictures[cut], pictures.back() - pictures[cut]); };
    for (std::size_t cut = 2; cut < files.size(); ++cut)
      if (longer(cut) < longer(best)) best = cut;
    return best;
  }

  void hardware(const ChunkOrder& order, const LoopRequest::Making& by, ChunkCounts& out) {
    std::string why;
    by_.engine();
    if (!open_encoder(&why)) {  // where the engine's idle memory has the room it needs
      by_.let_go();
      if (!open_encoder(&why)) throw LoopRefusal("no hardware sink on this device: " + why, 0, a_.bits == 10);
    }
    std::deque<Share> shares;  // at one place, for the sinks' callbacks
    const std::size_t cut = two(order.files) ? middle(order.files) : order.files.size();
    shares.emplace_back(0, order.files.first(cut), *g_.encoders[0]);
    if (cut < order.files.size()) shares.emplace_back(cut, order.files.subspan(cut), *g_.encoders[1]);
    for (std::size_t i = 0; i < shares.size(); ++i) {
      Share& s = shares[i];
      media::LoopEncoderSinkOptions o;
      for (const ChunkFile& f : s.files) o.parts.push_back(std::uint32_t(f.count));
      o.bytes = [&s](std::uint32_t part, std::span<const std::uint8_t> b) { s.parts.bytes(part, b); };
      o.written = [&s](std::uint32_t part) { s.parts.written(part); };
      s.sink = media::createLoopEncoderSink(g_.encoders[i], o, &why);
      if (!s.sink) throw JobError("no hardware sink on this device: " + why);
    }

    Running run(by_);
    std::size_t made = 0;
    const auto take = [&] {
      for (Share& s : shares) {
        for (const std::uint32_t part : s.parts.take()) {
          by_.refuse_on_errors();
          whole(order, s.first + part, out);
          ++s.made, ++made;
        }
        if (const std::string failure = s.parts.failure(); !failure.empty()) throw JobError(failure);
      }
    };
    const auto surface = m_.format.bits == 10 ? graph::OutputKind::Surface10 : graph::OutputKind::Surface;
    for (Share& s : shares) {
      s.film = film_of(order, by, run.engine, s.files, surface);
      s.id = run.add(job_of(by, s.film, s.sink));
    }
    bool stopped = false;
    const auto stop = [&] {
      for (const Share& s : shares) run.engine.cancel(s.id);
      stopped = true;
    };
    const auto running = [&] {
      std::size_t n = 0;
      for (const Share& s : shares) {
        if (!run.engine.wait(s.id, n ? 0ms : 10ms)) ++n;
        else if (!stopped && run.engine.failure(s.id) != loop::Failure::None) stop();  // the other's work is for nothing
      }
      return n > 0;
    };
    while (running()) {
      const std::size_t before = made;
      take();
      // The request's first file is the least it makes, so that asking again gets on.
      if (stopped || made == before || !shares[0].made || made == order.files.size() || !order.make_room()) continue;
      stop();  // just past a cut, so what is lost is what was drawn of the next chunk, and of the other encoder's
    }
    run.settle();
    for (const Share& s : shares) s.sink->finish();  // the engine's own call came first, or the job was stopped: nothing is
    take();                                          // collected from here on
    for (const Share& s : shares) {
      const loop::Failure failure = run.engine.failure(s.id);
      if (failure == loop::Failure::Sink && !s.encoder.opened().empty())
        throw LoopRefusal(run.engine.failureText(s.id), s.film.packages.empty() ? 0 : s.film.packages[0], a_.bits == 10);
      if (!stopped || failure != loop::Failure::Cancelled) s.film.refuse_failure(run, s.id);
    }
    for (const Share& s : shares) {
      if (!s.sink->failure().empty()) throw JobError("the hardware sink failed: " + s.sink->failure());
      const media::LoopEncoderStats stats = s.sink->stats();
      if (!stats.stripsRefused.empty())
        std::fprintf(stderr, "palladiond: %s: whole pictures alone, which is slower: no sessions for strips: %s\n", a_.job,
                     stats.stripsRefused.c_str());
      out.bitstream_bytes += stats.bitstreamBytes;
    }
    if (!stopped && made != order.files.size())
      throw JobError("the hardware sink ended after " + std::to_string(made) + " of " + std::to_string(order.files.size()) +
                     " chunks");
    by_.refuse_on_errors();
  }
#else
  void hardware(const ChunkOrder&, const LoopRequest::Making&, ChunkCounts&) {}  // hardware_stream() refused it
#endif

  const ChunkAsk a_;
  LoopRequest by_;
  LoopGpu& g_;
  const std::shared_ptr<LastScene> scenes_ = std::make_shared<LastScene>();
  ChunkMaker m_;
};

}  // namespace

std::unique_ptr<ChunkPath> loop_chunks(const ChunkAsk& a) { return std::make_unique<LoopChunks>(a); }

}  // namespace palladion::daemon::jobs::detail
