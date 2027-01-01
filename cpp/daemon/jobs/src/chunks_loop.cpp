// Chunks drawn by the frame loop (chunk_path.h, loop_request.h): jobs in the daemon's engine, and the loop's sinks.
#include <algorithm>
#include <atomic>
#include <cerrno>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <deque>
#include <exception>
#include <future>
#include <mutex>
#include <thread>
#include <utility>
#include <vector>

#include "chunk_path.h"
#include "film_looks.h"
#include "loop_request.h"
#include "mixed.h"
#include "palladion/daemon/jobs/build.h"
#include "palladion/media/footage.h"
#include "palladion/media/loop_sinks.h"
#include "palladion/media/sink.h"
#include "palladion/render/frame/view_transform.h"
#include "palladion/render/coverage2d/on_processor.h"
#include "palladion/render/loop/outputs.h"
#include "palladion/render/loop/pipelines_ahead.h"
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
  ~PartFiles() {
    if (out_) std::fclose(out_);
  }
  void add(const std::filesystem::path& file) {
    std::lock_guard l(m_);
    files_.push_back(file);
  }
  void bytes(std::uint32_t part, std::span<const std::uint8_t> b) {
    if (failed_) return;
    if (!out_ && !(out_ = std::fopen(path(part).c_str(), "wb"))) return fail(part);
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
  std::filesystem::path path(std::uint32_t part) const {
    std::lock_guard l(m_);
    return files_[part];
  }
  void fail(std::uint32_t part) {
    const std::string why = std::strerror(errno);
    failed_ = true;
    std::lock_guard l(m_);
    failure_ = "writing " + files_[part].string() + ": " + why;
  }
  std::FILE* out_ = nullptr;
  bool failed_ = false;
  mutable std::mutex m_;
  std::vector<std::filesystem::path> files_;
  std::vector<std::uint32_t> whole_;
  std::string failure_;
};
#endif

// Between the engine and the encoder's sink: keeps what each picture is like when it is small, by the frames it stands for.
class KeepsSmall final : public loop::Sink {
 public:
  KeepsSmall(std::shared_ptr<loop::Sink> to, const media::VideoFormat& f)
      : to_(std::move(to)), across_(loop::places_across(f.width + f.width % 2)), down_(loop::row_bands(f.height + f.height % 2)) {}
  std::uint32_t ring() const override { return to_->ring(); }
  bool readsBytes() const override { return to_->readsBytes(); }
  loop::BytesLayout bytesLayout() const override { return to_->bytesLayout(); }
  bool takesCounts() const override { return to_->takesCounts(); }
  std::shared_ptr<gpu::Surface> surface(std::uint32_t index) override { return to_->surface(index); }
  std::array<std::uint32_t, 2> pictureSize() const override { return to_->pictureSize(); }
  void onRelease(std::function<void(std::uint32_t)> wake) override { to_->onRelease(std::move(wake)); }
  void commit(const loop::Output& o) override {
    {
      std::lock_guard l(m_);
      came_.push_back({o.small, o.count});
    }
    to_->commit(o);
  }
  bool drain() override { return to_->drain(); }
  std::uint32_t finish() override { return to_->finish(); }
  std::string failure() const override { return to_->failure(); }

  // The next `count` frames, which have all been committed. None where one's picture is not known: a picture that the loop
  // shows again says nothing, and is the one before.
  media::SmallFrames take(std::int64_t count) {
    std::lock_guard l(m_);
    media::SmallFrames out(across_, down_);
    bool known = true;
    while (count > 0 && !came_.empty()) {
      Came& c = came_.front();
      const bool again = !c.small;
      if (!again) last_ = c.small;
      const std::uint32_t n = std::uint32_t(std::min<std::int64_t>(c.count, count));
      known &= last_ && last_->size() == out.size();
      if (known) out.add(again && out.frames() ? std::span<const std::uint8_t>() : std::span<const std::uint8_t>(*last_), n);
      count -= n;
      if ((c.count -= n) == 0) came_.pop_front();
    }
    return known && !count ? std::move(out) : media::SmallFrames();
  }

 private:
  struct Came {
    std::shared_ptr<const loop::SmallPicture> small;
    std::uint32_t count = 0;
  };
  const std::shared_ptr<loop::Sink> to_;
  const std::uint32_t across_, down_;
  std::mutex m_;
  std::deque<Came> came_;
  std::shared_ptr<const loop::SmallPicture> last_;
};

// The files of a request that names all of them.
class Listed final : public ChunkSupply {
 public:
  explicit Listed(const ChunkOrder& order) : order_(order) {}
  std::vector<Stretch> film() const override {
    std::vector<Stretch> out;
    for (const ChunkFile& f : order_.files) out.push_back({f.package, f.first, f.count, f.mixed});
    return out;
  }
  std::vector<source::Brought> brought() override {
    std::vector<source::Brought> out;
    for (const PackagePlan& p : order_.plans) out.push_back(p ? p->brought : source::Brought{});
    return out;
  }
  std::vector<ChunkFile*> take(std::chrono::milliseconds) override {
    std::vector<ChunkFile*> out;
    for (; given_ < order_.files.size(); ++given_) out.push_back(&order_.files[given_]);
    return out;
  }
  bool over() const override { return given_ == order_.files.size(); }
  void to_draw(std::size_t) override {}
  std::shared_ptr<const scene::FrameDescription> description(std::uint32_t, std::int64_t) override { return nullptr; }
  void whole(ChunkFile& f) override { order_.whole(std::size_t(&f - order_.files.data())); }
  bool make_room() override { return order_.make_room(); }

 private:
  const ChunkOrder& order_;
  std::size_t given_ = 0;
};

// Takes frames that are drawn for nobody.
class Nowhere final : public loop::Sink {
 public:
  std::uint32_t ring() const override { return 0; }
  std::shared_ptr<gpu::Surface> surface(std::uint32_t) override { return nullptr; }
  void onRelease(std::function<void(std::uint32_t)>) override {}
  void commit(const loop::Output& o) override { done_ += o.count; }
  bool drain() override { return false; }
  std::uint32_t finish() override { return done_; }

 private:
  std::uint32_t done_ = 0;
};

// The scene opened last, for the sources that want one package beside each other or in turn: two encoders' jobs, and the
// lossless chunks' one after another. A film's other shots are held by the source that draws them.
class LastScene {
 public:
  using Workers = std::shared_ptr<source::SceneWorkers>;
  explicit LastScene(std::filesystem::path blobs) : blobs_(std::move(blobs)) {}
  Workers get(std::uint32_t package, const ChunkPackage& from,
              const source::Brought& brought, source::SceneWorkers::Ahead ahead) {
    std::promise<Workers> opened;
    std::shared_future<Workers> scene;
    bool here = false;
    {
      std::lock_guard l(m_);
      if ((here = !scene_.valid() || package_ != package)) scene_ = opened.get_future().share(), package_ = package;
      scene = scene_;
    }
    if (here) try {
        auto open = opened_scene(from.file);
        auto footage = media::openFootage(open->packages(), blobs_);
        opened.set_value(std::make_shared<source::SceneWorkers>(std::move(open), brought, scene_name(from.file.path), std::move(ahead), std::move(footage)));
      } catch (...) {
        opened.set_exception(std::current_exception());
      }
    return scene.get();
  }

 private:
  const std::filesystem::path blobs_;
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
    m_.format.codec = a.sink == "x264" ? media::Codec::H264 : media::Codec::Hevc;
    m_.stream = coded(a.sink) ? coded_stream() : readback_stream();
    m_.render_epoch = by_.as_good(by_.render_epoch);
    m_.preset_key = by_.as_good(by_.preset->key);  // a chunk's name has no epoch
    m_.shader_pack = by_.drawing.registry->content_hash();
    // The configuration that the present renderer's names is the loop's too. Its colour code is the build's, which is in
    // the epoch, and in engine_build where a chunk made elsewhere is judged.
    m_.colour_config = render::frame::colour_configuration_hash();
    m_.backend = gpu::backendName(g_.device->facts().backend);
    m_.device = by_.device;
    m_.blur = by_.blur;
    if (by_.how.only_3d && by_.steps() > 1) m_.unasked = by_.steps();
    by_.warm();  // a plan's, beside the frames' keys
#ifdef PLD_LOOP_ENCODER
    std::string later;  // a draw asks again, and says why there is none
    if (coded(a.sink)) open_encoder(&later);  // its sessions open beside the plan, too
#endif
  }

  const ChunkMaker& maker() const override { return m_; }
  std::uint32_t errors() const override { return by_.errors(); }

  ChunkCounts draw(const ChunkOrder& order, ir::Diagnostics& d) override {
    if (order.cache_write)
      d.add(ir::code("FRAME_CACHE_UNUSED"), "the frame loop keeps no frames yet, so none was stored or looked up");
    if (coded(a_.sink)) {
      Listed files(order);
      return draw_planned(files, d);
    }
    Listed files(order);  // the scenes that are kept from one try to the next ask it for descriptions
    const ChunkCounts made = tried([&](ChunkCounts& out) {
      for (ChunkFile& f : order.files) f.sources.clear();
      readback(order, files, out);
    });
    by_.in_steps->tell_rest(d), grain_.tell(d, by_.light, "frame");
    return made;
  }

  ChunkCounts draw_planned(ChunkSupply& from, ir::Diagnostics& d) override {
    if (!coded(a_.sink)) throw JobError(std::string(a_.job) + ": only a sink of one stream takes chunks as they are planned");
    std::vector<ChunkFile*> left;  // that came, and are not whole
    const ChunkCounts made = tried([&](ChunkCounts& out) { as_stream(from, left, out); });
    by_.in_steps->tell_rest(d), grain_.tell(d, by_.light, "frame");
    return made;
  }

 private:
  // Draws, and once more where it was memory that the daemon itself held: its other renderer, or what earlier requests left
  // in the engine.
  template <class F>
  ChunkCounts tried(F&& drawn) {
    ChunkCounts out;
    for (bool again = false;; again = true) try {
        drawn(out);
        g_.last_video = std::chrono::steady_clock::now().time_since_epoch();
        tell_refused(out);
        return out;
      } catch (const LoopRefusal& e) {
        ended();
        if (errors()) refused_for_good(e);  // something did fail
        bool freed = false;
        if (!again) freed = drop_present_renderers(), freed |= by_.let_go();
        if (!freed) {
          if (m_.unasked && !e.of_bits) sharp_instead(e, e.needs, e.where);
          std::string why = by_.in_job(e);
          if (e.needs && by_.steps() > 1) why += "; " + (by_.less(e.needs).empty() ? "" : by_.less(e.needs) + ", ") + "--shutter-steps 1 draws it sharp";
          LoopRefusal said(why, e.package, e.of_bits);
          said.file = e.file;
          tell_refused(said);
          throw said;
        }
        std::fprintf(stderr, "palladiond: the frame loop tries again without what earlier jobs left: %s\n", e.what());
        if (out.frames) {  // as if it made room: the next request asks for the rest
          g_.last_video = std::chrono::steady_clock::now().time_since_epoch();
          tell_refused(out);
          return out;
        }
        refused_->take();  // they are drawn again
      } catch (const std::runtime_error& e) {
        ended();
        refused_for_good(e);
      }
  }

  [[noreturn]] void refused_for_good(const std::runtime_error& e) const {
    try {
      by_.refuse(e);
    } catch (const JobError& said) {
      if (m_.unasked) sharp_instead(said, 0, {});
      throw;
    }
  }
  // A blur that nobody asked for fails no video: whatever ended it, it is asked for again without, whole. `needs`: as LoopRefusal has it.
  [[noreturn]] void sharp_instead(const std::runtime_error& e, std::uint64_t needs, const std::string& where) const {
    std::string why = by_.in_job(e);
    if (needs) {
      const auto room = [](std::uint64_t bytes) {
        char said[32];
        const double mb = double(bytes) / (1u << 20);
        std::snprintf(said, sizeof said, mb < 1000 ? "%.0f MB" : "%.1f GB", mb < 1000 ? mb : mb / 1024);
        return std::string(said);
      };
      const std::string less = by_.less(needs);
      why = "a blurred frame needs " + room(needs) + ", and frames have " + room(g_.device->frameBudget().limit()) + " here" + (where.empty() ? "" : " (" + where + ")") + (less.empty() ? "" : "; " + less);
    } else if (!where.empty()) {
      why += " (" + where + ")";
    }
    LoopRefusal said(why);
    said.of_blur = true;
    tell_refused(said);
    throw said;
  }

  template <class To>  // ChunkCounts, LoopRefusal
  void tell_refused(To& out) const {
    auto [frames, draws, why] = refused_->take();
    out.processor_frames = frames, out.processor_draws = draws, out.processor_why = std::move(why);
  }

  // After a draw that did not end well.
  void ended() {
#ifdef PLD_LOOP_ENCODER
    for (auto& encoder : g_.encoders) encoder.reset();  // one that failed takes no other stream
    if (g_.host && !g_.host->opened().empty()) g_.host.reset();
#endif
  }

  std::string coded_stream() {
#ifdef PLD_LOOP_ENCODER
    std::string why;
    if (!has_host()) return media::streamSettings(session());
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
  bool has_host() const { return m_.format.codec == media::Codec::Hevc; }  // x264 asks nothing of the host
  // The one the daemon keeps. Cells would pay there: their sessions, opened once, serve every video that follows.
  media::LoopEncoderOptions session() const {
    constexpr std::uint32_t kEncoderDepth = 16;  // what the encoder may hold beside the job's window
    constexpr std::uint32_t kCellsRing = 32;     // the least with which every host's cells are chosen alike
    constexpr std::uint32_t kRead = 4;           // x264 holds none, so these wait to be read
    media::LoopEncoderOptions o;
    o.format = m_.format;
    o.ring = std::max(LoopRequest::widest_window() + kEncoderDepth, kCellsRing);
    // Off: with the decoder's filter across the cells' edges a block beside what moves drifts from its frames, and without it soft
    // light is cut there (docs/doperpowers/plans/2026-12-25-c12-n4-cells.md, "Off since the 52nd"). On, they serve from 1080p up.
    o.cells = false;
    o.host = g_.host;
    if (!has_host()) o.ring = LoopRequest::widest_window() + kRead, o.host = nullptr;
    return o;
  }
  // Makes the first encoder, or keeps the last one, and the second, where they are of this video's kind and nothing refused
  // them: what refused a session then may be over.
  bool open_encoder(std::string* why) {
    const auto same = [&](const media::LoopEncoder& e, const media::LoopEncoderOptions& o) {
      const media::VideoFormat& f = e.format();
      return f.width == o.format.width && f.height == o.format.height && f.rate.num == o.format.rate.num &&
             f.rate.den == o.format.rate.den && f.bits == o.format.bits &&
             f.codec == o.format.codec && f.output == o.format.output && e.ring() == o.ring;
    };
    bool refused = false;
    for (auto& e : g_.encoders)
      if (e && !e->refused().empty()) refused = true, e.reset();
    if (refused && g_.host && !g_.host->opened().empty()) g_.host.reset();
    if (has_host() && !g_.host) g_.host = media::createLoopEncoderHost(*g_.device, why);  // or a draw that failed left none
    if (has_host() && !g_.host) return false;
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
  // Has a second encoder opened beside the first, where the card codes a video faster with two. After open_encoder(), and
  // before the job: its surfaces are made here. The first is waited for: a card with no room for a second session still
  // makes the video, and the first has the room there is.
  void open_second() {
    if (!has_host() || g_.encoders[1] || !g_.encoders[0]->opened().empty() || g_.host->sessions(m_.format) < 2) return;
    std::string why;
    if (!(g_.encoders[1] = media::createLoopEncoder(*g_.device, session(), &why))) one_alone(why);
  }
  // Whether it is there to be used, without waiting for it.
  bool second() {
    if (!g_.encoders[1] || !g_.encoders[1]->ready()) return false;
    const std::string why = g_.encoders[1]->opened();
    if (why.empty()) return true;
    one_alone(why);
    g_.encoders[1].reset();
    return false;
  }
  void one_alone(const std::string& why) const {
    std::fprintf(stderr, "palladiond: %s: one encoder session, which is slower: no second one: %s\n", a_.job, why.c_str());
  }
#endif
  // The loop's command line is the present sink's (cpp/media's readback_args.h), and so is its name.
  std::string readback_stream() const {
    media::ReadbackSinkOptions o;
    o.format = m_.format;
    o.layout = media::FrameLayout::Rgba8;
    return media::streamSettings(o);
  }

  using Bring = std::vector<source::Brought>;  // by package, as ChunkSupply has them

  // Files as one stream, and whose they are.
  struct Film {
    std::shared_ptr<source::FilmSource> source;
    std::vector<std::uint32_t> packages;  // of each of its shots
    std::vector<const ChunkFile*> files;  // by position, the one that its first frame is in
    std::function<std::string(std::uint32_t package)> called;
    std::string place(std::uint32_t at) const {
      const ChunkFile& f = *files.at(at);
      std::int64_t frame = f.first;
      for (std::uint32_t p = at; p > 0 && files[p - 1] == &f;) frame += source->frames(0, --p);
      return f.mixed.empty() ? "frame " + std::to_string(frame) + " of " + called(f.package) : "a frame of two pictures";
    }
    // As Running's; a refusal is about the package of the position that met it.
    void refuse_failure(const Running& run, loop::JobId id) const {
      try {
        run.refuse_failure(id);
      } catch (const LoopRefusal& e) {
        const std::optional<std::uint32_t> at = run.engine.failedAt(id);
        const std::size_t shot = at ? source->shot_at(*at) : 0;
        LoopRefusal said(e.what(), shot < packages.size() ? packages[shot] : 0, e.of_bits);  // a colour alone is of none
        said.needs = e.needs;
        if (at) said.file = files.at(*at), said.where = place(*at);
        throw said;
      }
    }
  };
  // With no file yet.
  Film film(const LoopRequest::Making& by, const loop::Engine& engine, graph::OutputKind kind, std::shared_ptr<source::InSteps> in_steps,
            std::uint32_t sums = 0, std::shared_ptr<graph::PlanMemo> plans = {}) const {
    source::FilmSource::With with;
    with.registry = by.registry, with.preset = by.preset, with.flat = by.flat, with.store = engine.residents();
    with.roots = {{kind}, false, false, by_.drawing.two_views};
    with.roots.sums = sums;
    with.kept = g_.overlay, with.kept.refused = refused_, with.whose = by.kept, with.in_steps = std::move(in_steps), with.plans = std::move(plans);
    return {std::make_shared<source::FilmSource>(std::move(with)), {}, {}, [this](std::uint32_t package) { return called(package); }};
  }
  std::string called(std::uint32_t package) const { return a_.packages[package].file.path.filename().string(); }

  // Where nobody asked for the blur, before the first frame of a film: a few frames, each the heaviest seen of its kind of work, drawn for
  // nobody. How much one needs is only known when it is drawn, and a film that is refused in its middle has drawn all before in vain. Of
  // packages that had room before nothing is tried again.
  void try_blur(const LoopRequest::Making& by, const ChunkSupply& from, const Bring& brought) {
    constexpr std::size_t kMost = 12;
    constexpr std::int64_t kFor = 50, kLooks = 120;  // one for so many of the film's frames; and about how many are weighed
    if (!m_.unasked) return;
    std::vector<ir::Hash> names;
    for (const ChunkPackage& p : a_.packages) {
      std::vector<std::uint8_t> all(m_.preset_key.bytes.begin(), m_.preset_key.bytes.end());
      for (const ir::Hash& h : {m_.render_epoch, p.file.hash}) all.insert(all.end(), h.bytes.begin(), h.bytes.end());
      names.push_back(ir::blake3(all));
    }
    const auto fresh = [&](std::uint32_t package) {
      const std::lock_guard l(g_.m);
      return (a_.packages[package].facts.draws_3d || a_.packages[package].facts.in_world) && std::ranges::find(g_.tried, names[package]) == g_.tried.end();
    };
    std::vector<ChunkSupply::Stretch> film_of = from.film();
    std::erase_if(film_of, [&](const ChunkSupply::Stretch& s) {
      return s.mixed.empty() ? !fresh(s.package) : std::ranges::none_of(s.mixed, [&](const W::MixedFrame& m) {
        return fresh(m.package()) || (m.over() == W::Over::Picture && fresh(m.over_package()));
      });
    });
    std::int64_t frames = 0;
    for (const ChunkSupply::Stretch& s : film_of) frames += s.count;
    const std::size_t most = std::min<std::size_t>(kMost, std::size_t(frames / kFor));
    if (!most) return;
    const std::int64_t second = m_.format.rate.num / std::int64_t(m_.format.rate.den);
    const auto scenes = std::make_shared<LastScene>(a_.q.roots.blobs);
    const FilmLooks looks = film_looks(film_of, std::max(second, frames / kLooks), [&](std::uint32_t package) { return shot_of(package, brought, scenes, {}); });
    const auto nowhere = std::make_shared<Nowhere>();
    Running run(by_);
    std::vector<std::optional<loop::Engine::Weight>> weights;
    {
      const Film looked = film(by, run.engine, graph::OutputKind::Rgba8, nullptr);
      looked.source->append(looks.shots, looks.passages);
      weights.resize(looked.source->positions());
      const loop::EngineJob like = job_of(by, looked, looked.source->positions(), nowhere);
      std::atomic<std::uint32_t> next{0};
      std::vector<std::future<void>> threads;
      for (std::uint32_t t = std::max(std::thread::hardware_concurrency() / 2, 1u); t-- > 0;)
        threads.push_back(std::async(std::launch::async, [&] {
          for (std::uint32_t pos; (pos = next++) < weights.size();) weights[pos] = run.engine.weigh(like, pos);
        }));
      for (auto& t : threads) t.get();
    }
    const Chosen chosen = only(looks, heaviest(weights, most), [&](std::uint32_t package) { return called(package); });
    if (chosen.places.empty()) return;
    std::uint64_t needs = 0;
    for (const auto& w : weights) needs = std::max(needs, w ? w->bytes : 0);
    by_.note("tries the blur at " + std::to_string(chosen.places.size()) + " of the film's heaviest frames before it begins; the heaviest takes " +
             std::to_string(needs >> 20) + " MB of the " + std::to_string(g_.device->frameBudget().limit() >> 20) + " that frames may have");
    const Film few = film(by, run.engine, graph::OutputKind::Rgba8, nullptr);
    few.source->append(chosen.looks.shots, chosen.looks.passages);
    const loop::JobId id = run.add(job_of(by, few, few.source->positions(), nowhere));
    run.wait();
    try {
      run.refuse_failure(id);
    } catch (LoopRefusal& e) {
      if (const std::optional<std::uint32_t> at = run.engine.failedAt(id); at && *at < chosen.places.size()) e.where = chosen.places[*at] + ", tried before the first";
      throw;
    }
    by_.refuse_on_errors();
    const std::lock_guard l(g_.m);
    if (g_.tried.size() > 4096) g_.tried.clear();
    g_.tried.insert(g_.tried.end(), names.begin(), names.end());
  }
  // A frame's description by who has it, or null.
  using Described = std::function<std::shared_ptr<const scene::FrameDescription>(std::uint32_t package, std::int64_t frame)>;
  static Described described_by(ChunkSupply& from) {
    return [&from](std::uint32_t package, std::int64_t frame) { return from.description(package, frame); };
  }
  // A shot of a package, with no frame yet.
  source::Shot shot_of(std::uint32_t package, const Bring& brought, const std::shared_ptr<LastScene>& scenes, const Described& described) const {
    const ChunkPackage& of = a_.packages[package];
    source::Shot s;
    if (a_.packages.size() > 1) s.name = of.file.path.string();
    s.duration = of.facts.frames;
    s.draws_3d = of.facts.draws_3d, s.scene = package;
    source::SceneWorkers::Ahead ahead;
    if (described) ahead = [described, package](std::int64_t frame) { return described(package, frame); };
    source::Brought brings = brought[package];
    brings.blobs = jobs::blobs_at(a_.q.roots.blobs);
    s.open = [scenes, package, of, brought = std::move(brings), ahead = std::move(ahead)] { return scenes->get(package, of, brought, ahead); };
    return s;
  }
  // One more, a shot of its own, or a passage with the shots whose pictures it shows; the film's positions now.
  std::uint32_t append(Film& film, ChunkFile& f, const Bring& brought, const std::shared_ptr<LastScene>& scenes, const Described& described) const {
    std::vector<source::Shot> shots;
    std::vector<source::Passage> passages;
    const std::size_t shots_before = film.packages.size();
    const auto shot = [&](std::uint32_t package) {
      for (std::size_t i = shots_before; i < film.packages.size(); ++i)
        if (film.packages[i] == package) return std::uint32_t(i);
      shots.push_back(shot_of(package, brought, scenes, described));
      film.packages.push_back(package);
      return std::uint32_t(film.packages.size() - 1);
    };
    if (f.mixed.empty()) {
      shot(f.package);
      for (std::int64_t k = 0; k < f.count; ++k) shots[0].frames.push_back(f.first + k);
      shots[0].keys.assign(f.keys.begin(), f.keys.end());
    } else {
      source::Passage& p = passages.emplace_back(std::uint32_t(shots_before));
      for (const W::MixedFrame& m : f.mixed) p.frames.push_back(mix_of(m, shot));
    }
    const std::uint32_t had = film.source->positions();
    const std::uint32_t now = film.source->append(std::move(shots), std::move(passages));
    // A run of equal frames is drawn at its first.
    f.sources.clear();
    film.files.resize(now, &f);
    for (std::uint32_t pos = had; pos < now; ++pos)
      for (std::uint32_t k = 0; k < film.source->frames(0, pos); ++k)
        f.sources.push_back(k ? W::ChunkFrameSource::Reused : W::ChunkFrameSource::Rendered);
    return now;
  }

#ifdef PLD_LOOP_ENCODER
  // Has what the film will draw with made beside its first frames, where its set isn't there yet: no kind of picture that
  // comes later in it is waited for then. Of each stretch, frames are looked at that lie a sixth of a second apart at most,
  // and of a passage one. They are described anew, for a plan's description is there once, and is the film's to draw from.
  std::unique_ptr<loop::PipelinesAhead> look_ahead(const LoopRequest::Making& by, const loop::Engine& engine, graph::OutputKind kind,
                                                   const ChunkSupply& from, const Bring& brought, const std::shared_ptr<loop::Sink>& sink) const try {
    if (by.pipelines->complete()) return nullptr;
    const std::int64_t closest = m_.format.rate.num / std::int64_t(m_.format.rate.den) / 6;
    const auto scenes = std::make_shared<LastScene>(a_.q.roots.blobs);
    const FilmLooks looks = film_looks(from.film(), closest, [&](std::uint32_t package) { return shot_of(package, brought, scenes, {}); });
    const Film looked = film(by, engine, kind, nullptr);
    looked.source->append(looks.shots, looks.passages);
    const std::uint32_t positions = looked.source->positions();
    return std::make_unique<loop::PipelinesAhead>(engine, job_of(by, looked, positions, sink), positions,
                                                  std::max(std::thread::hardware_concurrency() / 4, 1u));
  } catch (const std::exception& e) {  // the film is drawn without it, and says itself what is wrong with a frame
    std::fprintf(stderr, "palladiond: %s: its pipelines are made as its frames ask for them: %s\n", a_.job, e.what());
    return nullptr;
  }
#endif

  loop::EngineJob job_of(const LoopRequest::Making& by, const Film& film, std::uint32_t positions, const std::shared_ptr<loop::Sink>& sink) const {
    loop::EngineJob out = by_.job_of(by, film.source, positions, sink);
    out.spec.streams.at(0).starts = film.source->starts();
    return out;
  }

  // For the one registry that a job has.
  LoopRequest::Making made_with(Bring brought) {
    std::erase_if(brought, [](const source::Brought& b) { return !b.formulas; });
    return by_.make(source::join(brought));
  }

  // Said of a file once it is whole.
  void say_steps(ChunkFile& f) const {
    const auto add = [&](std::uint32_t package, std::int64_t frame, std::int64_t at) {
      for (const media::BlurSteps& s : by_.in_steps->of({a_.packages.size() > 1 ? a_.packages[package].file.path.string() : std::string(), frame}, at))
        media::addSteps(f.in_steps, s);
    };
    f.in_steps.clear();
    for (std::int64_t k = 0; k < f.count; ++k) {
      if (f.mixed.empty()) {
        add(f.package, f.first + k, k);
        continue;
      }
      const W::MixedFrame& m = f.mixed[std::size_t(k)];
      if (m.weight_num() < m.weight_den()) add(m.package(), m.frame(), k);  // else nothing of it shows (mix_of)
      if (m.over() == W::Over::Picture) add(m.over_package(), m.over_frame(), k);
    }
  }

  static void count(const ChunkFile& f, ChunkCounts& out) {
    out.frames += std::uint64_t(f.count);
    out.rendered += std::uint64_t(std::ranges::count(f.sources, W::ChunkFrameSource::Rendered));
    out.reused = out.frames - out.rendered;
  }

  // A file with all its light, into a sink of its own: each frame is made one sum of samples after another until it is good enough
  // (source/sums.h). A frame takes seconds, so nothing is won by the next file's being there already.
  void lit(const LoopRequest::Making& by, Running& run, ChunkFile& f, const Bring& brought, graph::OutputKind kind, const std::shared_ptr<loop::Sink>& sink) try {
    if (!f.mixed.empty()) throw LoopRefusal("ALL_LIGHT_UNSUPPORTED: all the light isn't followed yet in a passage between two shots");
    Film first = film(by, run.engine, kind, nullptr, 1);
    const std::uint32_t count = append(first, f, brought, scenes_, {});
    const auto of = [&by, &engine = run.engine, &brought, this, file = f, plans = source::plans_of_sums()](graph::OutputKind kind) {
      return [&by, &engine, &brought, this, file, kind, plans](std::uint32_t sums) -> std::shared_ptr<loop::JobSource> {
        ChunkFile own = file;
        Film one = film(by, engine, kind, by_.in_steps, sums, plans);
        append(one, own, brought, scenes_, {});
        return one.source;
      };
    };
    std::vector<bool> has;  // by position, whether it has 3D
    const auto scene = shot_of(f.package, brought, scenes_, {}).open();
    for (std::int64_t k = 0; k < f.count; ++k) {
      if (f.sources[std::size_t(k)] != W::ChunkFrameSource::Rendered) continue;
      ir::Diagnostics d;
      const auto shown = scene->describe(f.first + k, by_.blur, d);
      has.push_back(shown && source::has_3d(*shown));  // what can't be described says so where it is drawn
    }
    if (has.size() != count) throw std::logic_error("a file's frames are not its positions");

    // A sink with surfaces of its own has none for a sum: its frames are a job beside the sums'.
    loop::JobId into = 0;
    std::shared_ptr<source::SummedSource> shown;
    std::shared_ptr<loop::Sink> summed = sink;
    if (sink->ring()) {
      const auto id = std::make_shared<loop::JobId>(0);
      shown = std::make_shared<source::SummedSource>(of(kind), count, [&run, id](loop::StreamMore more) { run.extend(*id, more.positions - 1, std::move(more)); });
      loop::EngineJob job = by_.job_of(by, shown, 0, sink);
      job.spec.window = by_.window(), job.spec.streams[0].open = true;
      into = *id = run.add(std::move(job));
      media::LoopRawSinkOptions o;
      o.format = m_.format, o.format.bits = 8, o.layout = media::BytesLayout::Rgba8;  // whatever the video has: nobody looks at these
      o.deliver = [](std::uint32_t, std::span<const std::uint8_t>) { return true; };
      std::string why;
      if (!(summed = media::createLoopRawSink(o, &why))) throw JobError(why);
      kind = graph::OutputKind::Rgba8;
    }
    const auto sums = by_.by_sums(by, of(kind), std::move(has), run.engine,
                                  shown ? [shown](std::uint32_t frame, std::uint32_t n) { shown->whole(frame, n); } : std::function<void(std::uint32_t, std::uint32_t)>());
    loop::EngineJob job = by_.job_of(by, sums, sums->positions(), summed);
    job.spec.window = by_.window(), job.spec.streams[0].open = true;
    const loop::JobId made = run.add(std::move(job));
    sums->begin([&run, made](loop::StreamMore more) { run.engine.extend(made, 0, std::move(more)); });
    while (!run.engine.wait(into ? into : made, 200ms)) {
      run.look();
      if (into && run.engine.wait(made, 0ms) && run.engine.failure(made) != loop::Failure::None) run.engine.cancel(into);
    }
    run.refuse_failure(made);
    if (into) run.refuse_failure(into);
    grain_.add(*sums, count);
    if (sink->finish() != f.count || !sink->failure().empty()) throw JobError("the sink failed: " + sink->failure());
  } catch (const LoopRefusal& e) {
    LoopRefusal said(e.what(), f.package, e.of_bits);
    said.file = &f;
    throw said;
  }

  // Losslessly, one job a chunk, each into a file of its own muxer.
  void readback(const ChunkOrder& order, Listed& files, ChunkCounts& out) {
    const Bring brought = files.brought();
    const LoopRequest::Making by = made_with(brought);
    try_blur(by, files, brought);
    Running run(by_);
    for (std::size_t i = 0; i < order.files.size() && (i == 0 || !order.make_room()); ++i) {
      media::LoopReadbackSinkOptions o;
      o.format = m_.format;
      o.output = order.files[i].path.string();
      std::string why;
      const std::shared_ptr<loop::Sink> sink = media::createLoopReadbackSink(o, &why);
      if (!sink) throw JobError("no readback sink: " + why);
      if (by_.light) {
        lit(by, run, order.files[i], brought, graph::OutputKind::Rgba8, sink);
      } else {
        Film one = film(by, run.engine, graph::OutputKind::Rgba8, by_.in_steps);
        const std::uint32_t positions = append(one, order.files[i], brought, scenes_, described_by(files));
        const loop::JobId id = run.add(job_of(by, one, positions, sink));
        run.wait();
        one.refuse_failure(run, id);
        if (sink->finish() != order.files[i].count || !sink->failure().empty())
          throw JobError("the readback sink failed: " + sink->failure());
      }
      by_.refuse_on_errors();
      say_steps(order.files[i]);
      order.whole(i);
      const std::uint64_t before = out.rendered;
      count(order.files[i], out);
      out.frame_bytes_read_on_cpu += (out.rendered - before) * media::frameBytes(m_.format, media::BytesLayout::Rgba8);
    }
  }

#ifdef PLD_LOOP_ENCODER
  // What one encoder makes: one job and one stream, the files its parts. So no session is opened between two chunks.
  struct Share {
    explicit Share(media::LoopEncoder& by) : encoder(by) {}
    media::LoopEncoder& encoder;
    PartFiles parts;  // before the sink, which calls it until it has finished
    std::shared_ptr<media::LoopEncoderSink> sink;
    std::shared_ptr<KeepsSmall> through;  // what the engine is given in its place
    Film film;
    std::vector<ChunkFile*> files;
    loop::JobId id = 0;
    std::uint32_t positions = 0;
  };

  // How many of its frames are drawn: not one like the one before.
  static std::size_t pictures(const ChunkFile& f) {
    std::size_t n = 1;
    for (std::size_t k = 1; k < f.keys.size(); ++k) n += f.keys[k] != f.keys[k - 1];
    return n;
  }
  // Some windows of the engine's: more than it draws before it is given the next file.
  static constexpr std::size_t kLittle = 128;

  // The same with all the light, one file after another.
  void lit_files(const LoopRequest::Making& by, ChunkSupply& from, std::vector<ChunkFile*> files, std::vector<ChunkFile*>& left, const Bring& brought, ChunkCounts& out) {
    std::deque<ChunkFile*> next;
    const auto add = [&](const std::vector<ChunkFile*>& more) {
      for (ChunkFile* f : more) {
        next.push_back(f);
        if (std::ranges::find(left, f) == left.end()) left.push_back(f);
      }
    };
    add(files);
    std::deque<PartFiles> parts;  // the sinks call them until the engine has let go of its jobs
    Running run(by_);
    for (;; add(from.take(next.empty() ? 50ms : 0ms))) {
      std::size_t rest = 0;
      for (const ChunkFile* f : next) rest += pictures(*f);
      from.to_draw(rest);
      if (next.empty()) {
        if (from.over() || from.make_room()) return;
        continue;
      }
      ChunkFile& f = *next.front();
      next.pop_front();
      PartFiles& part = parts.emplace_back();
      part.add(f.path);
      media::LoopEncoderSinkOptions o;
      o.parts = {std::uint32_t(f.count)};
      o.bytes = [&part](std::uint32_t k, std::span<const std::uint8_t> b) { part.bytes(k, b); };
      o.written = [&part](std::uint32_t k) { part.written(k); };
      std::string why;
      const auto sink = media::createLoopEncoderSink(g_.encoders[0], o, &why);
      if (!sink) throw JobError("no " + a_.sink + " sink on this device: " + why);
      lit(by, run, f, brought, m_.format.bits == 10 ? graph::OutputKind::Surface10 : graph::OutputKind::Surface, sink);
      if (const std::string failure = part.failure(); !failure.empty()) throw JobError(failure);
      if (part.take().empty()) throw JobError("the " + a_.sink + " sink ended before its file was whole");
      by_.refuse_on_errors();
      const media::LoopEncoderStats stats = sink->stats();
      out.bitstream_bytes += stats.bitstreamBytes, out.frame_bytes_read_on_cpu += stats.cpuFrameBytes;
      from.whole(f);
      count(f, out);
      std::erase(left, &f);
      if (from.make_room()) return;
    }
  }

  // The files come while it draws. The jobs' streams stay open until none will.
  void as_stream(ChunkSupply& from, std::vector<ChunkFile*>& left, ChunkCounts& out) {
    for (ChunkFile* f : left) f->sources.clear();
    std::vector<ChunkFile*> files = left;
    if (files.empty()) files = from.take(100ms);
    // By then it is a video not planned before, so most likely there will be something to draw.
    Bring brought;
    std::future<LoopRequest::Making> making;  // after what it writes
    const auto make = [&] { return made_with(brought = from.brought()); };
    if (files.empty() && !from.over()) making = std::async(std::launch::async, make);
    while (files.empty()) {
      if (from.over() || from.make_room()) return;
      files = from.take(50ms);
    }
    left = files;  // `from` gives each once: where this is refused, tried() draws them
    const LoopRequest::Making by = making.valid() ? making.get() : make();
    try_blur(by, from, brought);

    std::string why;
    by_.engine();
    if (!open_encoder(&why)) {  // where the engine's idle memory has the room it needs
      by_.let_go();
      if (!open_encoder(&why)) throw LoopRefusal("no " + a_.sink + " sink on this device: " + why, 0, a_.bits == 10);
    }
    if (by_.light) return lit_files(by, from, std::move(files), left, brought, out);
    if (files.size() > 1 || !from.over()) open_second();
    std::deque<ChunkFile*> next;  // that no encoder has yet
    const auto add = [&](const std::vector<ChunkFile*>& more) {
      for (ChunkFile* f : more) {
        next.push_back(f);
        if (std::ranges::find(left, f) == left.end()) left.push_back(f);
      }
    };
    add(files);
    std::deque<Share> shares;  // at one place, for the sinks' callbacks
    Running run(by_);
    const auto surface = m_.format.bits == 10 ? graph::OutputKind::Surface10 : graph::OutputKind::Surface;
    const auto share = [&](std::size_t encoder) -> Share& {
      Share& s = shares.emplace_back(*g_.encoders[encoder]);
      media::LoopEncoderSinkOptions o;
      o.growing = true;
      o.bytes = [&s](std::uint32_t part, std::span<const std::uint8_t> b) { s.parts.bytes(part, b); };
      o.written = [&s](std::uint32_t part) { s.parts.written(part); };
      s.sink = media::createLoopEncoderSink(g_.encoders[encoder], o, &why);
      if (!s.sink) throw JobError("no " + a_.sink + " sink on this device: " + why);
      s.through = std::make_shared<KeepsSmall>(s.sink, m_.format);
      s.film = film(by, run.engine, surface, by_.in_steps);
      return s;
    };
    const auto undrawn = [&](const Share& s) {
      std::uint32_t committed = 0;
      if (s.id) run.engine.read([&](const loop::Core& c) { committed = c.committed(s.id, 0); });
      return std::size_t(s.positions - std::min(s.positions, committed));
    };
    const auto give = [&](Share& s, ChunkFile* f) {
      s.files.push_back(f);
      s.parts.add(f->path);
      s.sink->addPart(std::uint32_t(f->count));
      const std::uint32_t had = std::exchange(s.positions, append(s.film, *f, brought, scenes_, described_by(from)));
      if (s.id) {
        std::vector<std::uint32_t> starts = s.film.source->starts();
        starts.erase(starts.begin(), std::ranges::lower_bound(starts, had));
        return run.extend(s.id, had, {.positions = s.positions, .starts = std::move(starts)});
      }
      loop::EngineJob job = job_of(by, s.film, s.positions, s.through);
      job.spec.window = by_.window();
      job.spec.begun = by_.begun();
      job.spec.streams[0].open = true;
      s.id = run.add(std::move(job));
    };

    // The next file is an encoder's once that has little left, so that both have work to the end. While it has the first
    // one's, the second may still be opening.
    const auto deal = [&] {
      while (!next.empty()) {
        if (shares.empty()) share(0);
        else if (shares.size() == 1 && undrawn(shares[0]) && second()) share(1);
        Share& s = shares.size() > 1 && undrawn(shares[1]) < undrawn(shares[0]) ? shares[1] : shares[0];
        if (undrawn(s) >= kLittle) return;
        give(s, next.front());
        next.pop_front();
      }
    };

    deal();
    std::unique_ptr<loop::PipelinesAhead> ahead;  // goes before the engine's jobs and the sinks do
    if (!shares.empty()) ahead = look_ahead(by, run.engine, surface, from, brought, shares[0].sink);

    std::size_t made = 0;
    const auto take = [&] {
      for (Share& s : shares) {
        for (const std::uint32_t part : s.parts.take()) {
          by_.refuse_on_errors();
          ChunkFile* const f = s.files[part];
          f->small = s.through->take(f->count);  // the parts come in the stream's order
          say_steps(*f);
          from.whole(*f);
          count(*f, out);
          std::erase(left, f);
          ++made;
        }
        if (const std::string failure = s.parts.failure(); !failure.empty()) throw JobError(failure);
      }
    };
    bool all = false, stopped = false, closed = false;
    const auto stop = [&] {
      for (const Share& s : shares)
        if (s.id) run.engine.cancel(s.id);
      stopped = true;
    };
    const auto running = [&] {
      std::size_t n = 0;
      const auto most = closed || stopped ? 10ms : all ? 2ms : 0ms;  // else it has waited for files
      for (const Share& s : shares) {
        if (!s.id) continue;
        if (!run.engine.wait(s.id, n ? 0ms : most)) ++n;
        else if (!stopped && run.engine.failure(s.id) != loop::Failure::None) stop();  // the other's work is for nothing
      }
      return n > 0;
    };
    do {
      if (!closed && !stopped) {
        deal();
        std::size_t rest = 0;
        for (const Share& s : shares) rest += undrawn(s);
        for (const ChunkFile* f : next) rest += pictures(*f);
        from.to_draw(rest);
        if (from.over()) all = true;
        else add(from.take(next.empty() ? 10ms : 2ms));
        if (all && next.empty() && (closed = true))
          for (const Share& s : shares)
            if (s.id) run.engine.extend(s.id, 0, {.positions = s.positions, .last = true});
      }
      const std::size_t before = made;
      take();
      if (!run.look() && !stopped) stop();
      // After a file, so the first is the least it makes, and asking again gets on; or while it waits for one.
      if (stopped || (left.empty() ? closed : made == before) || !from.make_room()) continue;
      stop();  // just past a cut, so what is lost is what was drawn of the next chunk, and of the other encoder's
    } while (running());
    ahead.reset();
    run.settle();
    for (const Share& s : shares) s.sink->finish();  // the engine's own call came first, or the job was stopped: nothing is
    take();                                          // collected from here on
    for (const Share& s : shares) {
      if (!s.id) continue;
      const loop::Failure failure = run.engine.failure(s.id);
      if (failure == loop::Failure::Sink && !s.encoder.opened().empty())
        throw LoopRefusal(run.engine.failureText(s.id), s.film.packages.empty() ? 0 : s.film.packages[0], a_.bits == 10);
      if (!stopped || failure != loop::Failure::Cancelled) s.film.refuse_failure(run, s.id);
    }
    for (const Share& s : shares) {
      if (!s.sink->failure().empty()) throw JobError("the " + a_.sink + " sink failed: " + s.sink->failure());
      const media::LoopEncoderStats stats = s.sink->stats();
      if (!stats.cellsRefused.empty())
        std::fprintf(stderr, "palladiond: %s: whole pictures alone, which is slower: no sessions for cells: %s\n", a_.job,
                     stats.cellsRefused.c_str());
      out.bitstream_bytes += stats.bitstreamBytes, out.frame_bytes_read_on_cpu += stats.cpuFrameBytes;
      // The engine holds a position's bytes for the CPU where its sink says that it reads them, and nowhere else.
      if (s.sink->readsBytes())
        out.frame_bytes_read_on_cpu += std::uint64_t(s.positions) * media::frameBytes(m_.format, s.sink->bytesLayout());
    }
    if (!stopped && !left.empty())
      throw JobError("the " + a_.sink + " sink ended after " + std::to_string(made) + " of " + std::to_string(made + left.size()) + " chunks");
    by_.refuse_on_errors();
  }
#else
  void as_stream(ChunkSupply&, std::vector<ChunkFile*>&, ChunkCounts&) {}  // coded_stream() refused it
#endif

  const ChunkAsk a_;
  LoopRequest by_;
  LoopGpu& g_;
  const std::shared_ptr<LastScene> scenes_ = std::make_shared<LastScene>(a_.q.roots.blobs);
  ChunkMaker m_;
  LightGrain grain_;
  // What its frames had the processor draw, since it was last told.
  const std::shared_ptr<render::coverage2d::ProcessorTally> refused_ = std::make_shared<render::coverage2d::ProcessorTally>();
};

}  // namespace

std::unique_ptr<ChunkPath> loop_chunks(const ChunkAsk& a) { return std::make_unique<LoopChunks>(a); }

}  // namespace palladion::daemon::jobs::detail
