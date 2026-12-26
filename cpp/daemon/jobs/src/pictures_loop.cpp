// Pictures drawn by the frame loop (picture_path.h, loop_request.h): one job, its frames read back in order.
#include <algorithm>
#include <bit>
#include <chrono>
#include <cstring>
#include <exception>
#include <map>
#include <mutex>
#include <utility>

#include "frame_keys.h"
#include "loop_request.h"
#include "mixed.h"
#include "palladion/daemon/jobs/build.h"
#include "palladion/daemon/ipc/frame_path.h"
#include "palladion/ir/keys.h"
#include "palladion/media/footage.h"
#include "palladion/media/loop_sinks.h"
#include "palladion/render/source/film.h"
#include "picture_path.h"

namespace palladion::daemon::jobs::detail {
namespace {

namespace loop = palladion::render::loop;
namespace source = palladion::render::source;
using namespace std::chrono_literals;

std::string tenth(double x) {
  char t[32];
  std::snprintf(t, sizeof t, "%.1f", x);
  return t;
}

class LoopPictures final : public PicturePath {
 public:
  explicit LoopPictures(const PictureAsk& a)
      : mixed_(a.mixed), blobs_(jobs::blobs_at(a.q.roots.blobs)), clips_(a.q.roots.blobs), entity_(a.entity), opening_(a.opening), measured_(a.measured),
        by_(a.q, a.job, a.settings, a.opening ? LoopRequest::For::Openings : LoopRequest::For::Pictures, a.laps) {
    if (entity_ && !mixed_.empty()) throw JobError(std::string(a.job) + ": a picture made of two has no entity ids");
    if (a.mixed.empty()) packages_.push_back({&a.package, {}, nullptr});
    for (const auto& p : a.packages) packages_.push_back({p.get(), {}, nullptr});
    for (std::size_t i = 0; i < std::min(packages_.size(), a.files.size()); ++i) packages_[i].name = scene_name(a.files[i]);
    // How good a picture is to be is in no product's key: a better one goes on from where that ended.
    ir::Hash epoch = by_.render_epoch;
    if (by_.light) {
      const std::string text = epoch.hex() + " light within " + std::to_string(std::bit_cast<std::uint32_t>(by_.light.codes)) + " or by samples " + std::to_string(by_.light.samples);
      epoch = ir::blake3({reinterpret_cast<const std::uint8_t*>(text.data()), text.size()});
    }
    m_ = {epoch, by_.preset->key, by_.device, by_.preset->table.settings->output_width,
          by_.preset->table.settings->output_height};
  }

  const PictureMaker& maker() const override { return m_; }
  std::uint32_t errors() const override { return by_.errors(); }

  std::optional<std::vector<ir::Hash>> keys(std::span<const std::int64_t> frames, ir::Diagnostics& d) override {
    Loose loose;
    const auto shown = describe(frames, d, loose);
    if (!shown) return std::nullopt;
    std::vector<ir::Hash> out;
    for (const Shown& s : *shown) out.push_back(s.key);
    return out;
  }

  void ready(ir::Diagnostics&) override {
    making();
    // The request's own thread takes the workers, and gives them back at its end: a delivery is on another.
    if (!threads_.owns_lock()) threads_.lock();
    if (!by_.g.threads) by_.g.threads = std::make_unique<render::tier0::ThreadPool>(int(loop::usableCpus()));
  }

  render::tier0::ThreadPool& threads() override { return *by_.g.threads; }

  dl::RenderStats draw(std::span<const std::int64_t> frames, const PictureOrder& order,
                       const std::function<void(const Picture&)>& deliver, ir::Diagnostics& d) override {
    return refusing([&] { return drawn(frames, order, deliver, d); });
  }

  std::vector<std::uint32_t> pick(std::int64_t frame, std::span<const std::uint64_t> pixels, ir::Diagnostics&) override {
    std::vector<std::uint32_t> out;
    making();
    refusing([&] {
      run({frame}, {}, kIds, media::BytesLayout::Ids, loop::Class::Edit, [&](std::uint32_t, std::span<const std::uint8_t> bytes) {
        for (const std::uint64_t at : pixels) std::memcpy(&out.emplace_back(), bytes.data() + 4 * at, 4);
      });
      by_.refuse_on_errors();
    });
    return out;
  }

 private:
  // A frame of ids has nothing else in it, and draws what they need itself: they are of no store, nor another frame's, which
  // may look the same and be of other entities.
  static inline const graph::TodayRoots kIds{.outputs = {}, .ids = true, .ids_alone = true};

  template <class F>
  auto refusing(F&& f) -> decltype(f()) {
    try {
      return f();
    } catch (const LoopRefusal& e) {
      if (!errors()) refuse_elsewhere(by_.in_job(e));
      by_.refuse(e);
    } catch (const std::runtime_error& e) {
      by_.refuse(e);
    }
  }

  // The daemon of the loop alone has no other renderer: it says who has. Which entity is where, no shadow changes.
  [[noreturn]] void refuse_elsewhere(std::string why) const {
    if (by_.light) throw JobError(why);
    if (why.find("could ever hold") != why.npos) why += "; fewer steps of the shutter take less (--shutter-steps 4), and so does a smaller picture";
    const bool alone = mixed_.empty() && ipc::frame_path_from_env() == ipc::FramePath::Loop;
    if (!alone && !opening_ && mixed_.empty() && by_.g.device->facts().rays.enabled && !lamp_that_casts(*packages_[0].package->container().package()).empty())
      throw JobError(why + "; the present renderer is not taken in its place, as it draws no shadows of lamps (PALLADION_FRAME_PATH=present takes it)");
    LoopRefusal said(why + (alone ? "; without PALLADION_FRAME_PATH=loop the present renderer draws it" : ""));
    said.of_mixed = !mixed_.empty();
    throw said;
  }

  // Opened at the first call.
  const std::shared_ptr<source::SceneWorkers>& scene(std::uint32_t package = 0) {
    auto& [of, name, scene] = packages_[package];
    if (!scene) {
      source::Brought brings;
      brings.blobs = blobs_;
      auto open = opened_scene(*of);
      auto footage = media::openFootage(*open->container().package(), clips_);
      scene = std::make_shared<source::SceneWorkers>(std::move(open), std::move(brings), name, source::SceneWorkers::Ahead{}, std::move(footage));
    }
    return scene;
  }

  const LoopRequest::Making& making() {
    if (!making_) try {
        by_.warm();
        std::vector<source::Brought> brought;
        for (std::uint32_t i = 0; i < packages_.size(); ++i) brought.push_back(scene(i)->brought);
        by_.lap("scene");
        source::Brought all = source::join(brought);
        all.measured = measured_;
        making_ = by_.make(all);
      } catch (const LoopRefusal& e) {
        if (!errors()) refuse_elsewhere(by_.in_job(e));
        by_.refuse(e);
      } catch (const std::runtime_error& e) {
        by_.refuse(e);
      }
    return *making_;
  }

  using Loose = std::vector<eval::LooseCurves>;  // by the package

  // One frame under its name.
  std::optional<Shown> describe(std::uint32_t package, std::int64_t frame, ir::Diagnostics& d, Loose& loose) {
    std::optional<Shown> out = own(package, frame, d, &loose);
    if (!out || !out->beside) return out;
    std::array<std::optional<Shown>, graph::kRecordOffsets.size()> read;
    Near near{};
    for (std::size_t k = 0; k < near.size(); ++k) {
      const std::int64_t at = frame + graph::kRecordOffsets[k];
      if (at < 0 || at >= scene(package)->scene->duration()) continue;
      if (!(read[k] = own(package, at, d, nullptr))) return std::nullopt;
      near[k] = &*read[k];
    }
    out->key = named(*out, near, frame);
    return out;
  }

  // By what it shows itself, from the worker that then draws it, which has its values at hand.
  std::optional<Shown> own(std::uint32_t package, std::int64_t frame, ir::Diagnostics& d, Loose* loose) {
    ir::Diagnostics said;
    const auto description = scene(package)->describe(frame, by_.blur, said);
    if (!description) {
      for (const ir::Diagnostic& i : said.items()) d.add(*i.code, {}) = i;
      return std::nullopt;
    }
    if (loose) add_loose(*description, frame, (*loose)[package]);
    return shown_by(*scene(package)->scene, *description, by_.blur);
  }

  std::optional<std::vector<Shown>> describe(std::span<const std::int64_t> frames, ir::Diagnostics& d, Loose& loose) {
    loose.resize(packages_.size());
    if (mixed_.empty() && frames.size() != 1) return describe_frames(scene()->scene, frames, by_.blur, d, loose[0]);
    std::vector<Shown> out;
    for (const std::int64_t i : frames) {
      if (mixed_.empty()) {
        const std::optional<Shown> one = describe(0, i, d, loose);
        if (!one) return std::nullopt;
        out.push_back(*one);
        continue;
      }
      const W::MixedFrame& m = mixed_[std::size_t(i)];
      const std::optional<Shown> first = describe(m.package(), m.frame(), d, loose);
      const std::optional<Shown> second = m.over() == W::Over::Picture ? describe(m.over_package(), m.over_frame(), d, loose) : Shown{};
      if (!first || !second) return std::nullopt;
      out.push_back({mixed_key(m, first->key, second->key), first->has_3d || second->has_3d});
    }
    return out;
  }

  // What the engine draws them from, and how many positions that has: at first, where they are sums of light.
  struct Source {
    std::shared_ptr<loop::JobSource> source;
    std::uint32_t positions = 0;
    std::shared_ptr<source::SumsSource> sums{};
  };
  // `has_3d`: by frame.
  Source source_of(std::vector<std::int64_t> frames, std::vector<bool> has_3d, const graph::TodayRoots& roots,
                                                                       const LoopRequest::Making& by,
                                                                       loop::Engine& engine) {
    const std::shared_ptr<loop::ResidentStore> store = engine.residents();
    if (roots.sums) {
      if (!mixed_.empty()) throw LoopRefusal("ALL_LIGHT_UNSUPPORTED: all the light isn't followed yet in a picture made of two");
      // It asks for them while it runs, when this call is over; `by` lasts as long as the request.
      auto s = by_.by_sums(by, [this, frames, roots, store, &by](std::uint32_t sums) -> std::shared_ptr<loop::JobSource> {
        graph::TodayRoots first = roots;
        first.sums = sums;
        return std::make_shared<source::PackageSource>(scene(), frames, by.registry, by.preset, store, first, source::ViewBounds::Whole, source::Positions::Frames,
                                                       std::span<const ir::Hash>{}, by_.g.overlay, nullptr, by.flat, by.kept, by_.in_steps);
      }, std::move(has_3d), engine);
      return {s, s->positions(), s};
    }
    if (mixed_.empty()) {
      auto s = std::make_shared<source::PackageSource>(scene(), std::move(frames), by.registry, by.preset, store, roots,
                                                       source::ViewBounds::Whole, source::Positions::Frames,
                                                       std::span<const ir::Hash>{}, by_.g.overlay, nullptr, by.flat, by.kept, by_.in_steps);
      const std::uint32_t positions = s->positions();
      return {std::move(s), positions};
    }
    std::vector<source::Shot> shots;
    std::map<std::uint32_t, std::uint32_t> by_package;
    source::Passage all;
    for (const std::int64_t i : frames)
      all.frames.push_back(mix_of(mixed_[std::size_t(i)], [&](std::uint32_t package) {
        const auto [it, fresh] = by_package.emplace(package, std::uint32_t(shots.size()));
        if (fresh) {
          const auto workers = scene(package);
          shots.push_back({.name = packages_.size() > 1 ? "package " + std::to_string(package + 1) : "", .duration = workers->scene->duration(),
                           .frames = {}, .keys = {}, .open = [workers] { return workers; }});
        }
        return it->second;
      }));
    source::FilmSource::With with{.registry = by.registry, .preset = by.preset, .flat = by.flat, .store = store, .roots = roots, .kept = by_.g.overlay, .whose = by.kept, .in_steps = by_.in_steps};
    auto s = std::make_shared<source::FilmSource>(std::move(shots), std::move(with), std::vector{std::move(all)});
    const std::uint32_t positions = s->positions();
    return {std::move(s), positions};
  }

  // One job of these frames, in order, each frame's bytes delivered on the stream's thread.
  void run(std::vector<std::int64_t> frames, std::vector<bool> has_3d, const graph::TodayRoots& roots, media::BytesLayout layout, loop::Class as,
           const std::function<void(std::uint32_t position, std::span<const std::uint8_t>)>& deliver, dl::RenderStats* stats = nullptr) {
    const std::size_t count = frames.size();
    std::exception_ptr thrown;
    media::LoopRawSinkOptions o;
    o.format = {m_.width, m_.height, {1, 1}};
    o.layout = layout;
    o.deliver = [&](std::uint32_t position, std::span<const std::uint8_t> bytes) {
      try {
        deliver(position, bytes);
        return true;
      } catch (...) {
        thrown = std::current_exception();
        return false;
      }
    };
    std::string why;
    const std::shared_ptr<loop::Sink> sink = media::createLoopRawSink(o, &why);
    if (!sink) throw JobError(why);
    const LoopRequest::Making& by = making();
    Running run(by_);
    const Source from = source_of(std::move(frames), std::move(has_3d), roots, by, run.engine);
    by_.lap("engine");
    loop::EngineJob job = by_.job_of(by, from.source, from.positions, sink, as);
    job.spec.streams[0].open = from.sums != nullptr;
    const loop::JobId id = run.add(std::move(job));
    if (from.sums) from.sums->begin([&engine = run.engine, id](loop::StreamMore more) { engine.extend(id, 0, std::move(more)); });
    run.wait();  // the job calls nothing of this request's from here on; the engine lets go of it by itself
    if (thrown) std::rethrow_exception(thrown);
    run.refuse_failure();
    for (std::uint32_t k = 0; from.sums && stats && k < count; ++k) {
      const auto light = from.sums->state(k);
      if (!light) continue;
      stats->light_grain = std::max(stats->light_grain, light->worst), stats->light_samples = std::max(stats->light_samples, light->samples);
      if (const auto met = from.sums->met(k); met != source::SumsSource::Met::Yes) (met == source::SumsSource::Met::Ended ? ended_ : found_late_).add(*light);
    }
  }

  dl::RenderStats drawn(std::span<const std::int64_t> frames, const PictureOrder& order,
                        const std::function<void(const Picture&)>& deliver, ir::Diagnostics& d) {
    Loose loose;
    const auto shown = describe(frames, d, loose);
    if (!shown) {
      std::string why = "a frame has no description";
      for (const ir::Diagnostic& i : d.items()) why += "\n" + i.to_json();
      throw JobError(why);
    }
    for (std::uint32_t i = 0; i < loose.size(); ++i)
      if (!loose[i].empty()) report_loose(*scene(i)->scene, loose[i], d);
    by_.lap("description");
    // Frames that look the same may be of other entities, which their key leaves out.
    const bool reuse = order.reuse && !entity_;
    // The frames the engine draws, and which picture each is; the ones between two of them repeat an earlier one.
    std::vector<std::int64_t> drawn, repeats(frames.size(), -1);
    std::vector<std::size_t> at;
    std::map<ir::Hash, std::int64_t> first;
    for (std::size_t i = 0; i < frames.size(); ++i) {
      const ir::Hash& key = (*shown)[i].key;
      if (reuse && i && key == (*shown)[i - 1].key && repeats[i - 1] < 0) continue;
      if (reuse && order.repeat)
        if (const auto [it, fresh] = first.emplace(key, frames[i]); !fresh) {
          repeats[i] = it->second;
          continue;
        }
      drawn.push_back(frames[i]);
      at.push_back(i);
    }

    dl::RenderStats stats;
    graph::TodayRoots picture{{graph::OutputKind::Rgba8}, false, false, by_.drawing.two_views};
    picture.measured = measured_, picture.sums = by_.light && !measured_ ? 1 : 0;
    const loop::Class as = order.many ? loop::Class::Master : loop::Class::Edit;
    // With ids, so many frames at a time that the ids waiting for their pictures take 256 MB.
    const std::size_t pixels = std::size_t(m_.width) * m_.height;
    const std::size_t batch = entity_ ? std::max<std::size_t>(1, (std::size_t{64} << 20) / pixels) : std::max<std::size_t>(1, drawn.size());
    std::vector<std::uint32_t> ids;
    for (std::size_t begin = 0; begin < drawn.size(); begin += batch) {
      const std::vector<std::int64_t> now(drawn.begin() + begin, drawn.begin() + std::min(begin + batch, drawn.size()));
      if (entity_) {
        ids.resize(now.size() * pixels);
        run(now, {}, kIds, media::BytesLayout::Ids, as,
            [&](std::uint32_t position, std::span<const std::uint8_t> bytes) { std::memcpy(&ids[position * pixels], bytes.data(), bytes.size()); });
      }
      std::vector<bool> has_3d;
      for (std::size_t k = 0; k < now.size(); ++k) has_3d.push_back((*shown)[at[begin + k]].has_3d);
      run(now, std::move(has_3d), picture, media::BytesLayout::Rgba8, as, [&](std::uint32_t position, std::span<const std::uint8_t> rgba8) {
        const std::size_t place = begin + position, from = at[place], to = place + 1 < at.size() ? at[place + 1] : frames.size();
        for (std::size_t i = from; i < to; ++i) {
          Picture p;
          p.frame = frames[i];
          p.frame_key = (*shown)[i].key;
          p.render_key = ir::render_key(p.frame_key, m_.preset_key, m_.render_epoch);
          p.source = i == from ? dl::FrameSource::Rendered : dl::FrameSource::Reused;
          p.repeats = repeats[i];
          p.has_3d = (*shown)[i].has_3d;
          p.pixels = [&] {
            return Pixels{m_.width, m_.height, rgba8, entity_ ? std::span<const std::uint32_t>(ids).subspan(position * pixels, pixels) : std::span<const std::uint32_t>{}};
          };
          ++(i == from ? stats.rendered : stats.reused);
          ++stats.frames;
          deliver(p);
        }
        stats.readback_bytes += rgba8.size() * (entity_ ? 2 : 1);
      }, &stats);
    }
    const auto left = [&](const Left& l, const char* why) {
      if (!l.pictures) return;
      const std::string codes = tenth(by_.light.codes) + " codes", samples = std::to_string(by_.light.samples) + " samples a pixel";
      d.add(ir::code("LIGHT_GRAIN_LEFT"), std::to_string(l.pictures) + (l.pictures == 1 ? " picture was" : " pictures were") + " given out with places that are off by up to " + tenth(l.worst) + " codes, after " +
                                              std::to_string(std::lround(l.samples)) + " samples a pixel" + (l.pictures == 1 ? "" : " at the least") + ", where " +
                                              (by_.light.codes > 0 && by_.light.samples ? codes + " or " + samples : by_.light.codes > 0 ? codes : samples) + " were asked for: " + why);
    };
    left(ended_, "a picture of this size gets no more");
    left(found_late_, "the last of them met light that none before had; asked for with less grain, it goes on from there");
    by_.refuse_on_errors();
    by_.in_steps->tell(d);
    return stats;
  }

  struct Of {
    const dl::PackageFrames* package = nullptr;
    std::string name;
    std::shared_ptr<source::SceneWorkers> scene;
  };
  std::vector<Of> packages_;
  const std::span<const W::MixedFrame> mixed_;  // PictureAsk's
  const std::shared_ptr<const ir::Blobs> blobs_;
  const std::filesystem::path clips_;
  const bool entity_, opening_;
  const bool measured_;
  // Pictures with all of their light that aren't what was asked for: how many, the furthest off and the fewest samples.
  struct Left {
    std::uint32_t pictures = 0;
    float worst = 0, samples = 0;
    void add(const render::traced::State& s) { samples = pictures++ ? std::min(samples, s.samples) : s.samples, worst = std::max(worst, s.worst); }
  };
  Left ended_, found_late_;
  LoopRequest by_;
  std::unique_lock<std::mutex> threads_{by_.g.threads_use, std::defer_lock};
  PictureMaker m_;
  std::optional<LoopRequest::Making> making_;
};

}  // namespace

std::unique_ptr<PicturePath> loop_pictures(const PictureAsk& a) { return std::make_unique<LoopPictures>(a); }

}  // namespace palladion::daemon::jobs::detail
