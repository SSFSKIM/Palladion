// Pictures drawn by the frame loop (picture_path.h, loop_request.h): one job, its frames read back in order.
#include <algorithm>
#include <chrono>
#include <exception>
#include <map>
#include <mutex>
#include <utility>

#include "frame_keys.h"
#include "loop_request.h"
#include "mixed.h"
#include "palladion/daemon/ipc/frame_path.h"
#include "palladion/ir/keys.h"
#include "palladion/media/loop_sinks.h"
#include "palladion/render/source/film.h"
#include "picture_path.h"

namespace palladion::daemon::jobs::detail {
namespace {

namespace loop = palladion::render::loop;
namespace source = palladion::render::source;
using namespace std::chrono_literals;

class LoopPictures final : public PicturePath {
 public:
  explicit LoopPictures(const PictureAsk& a)
      : mixed_(a.mixed), by_(a.q, a.job, a.settings, LoopRequest::For::Pictures, a.laps) {
    if (a.mixed.empty()) packages_.push_back({&a.package, {}, nullptr});
    for (const auto& p : a.packages) packages_.push_back({p.get(), {}, nullptr});
    for (std::size_t i = 0; i < std::min(packages_.size(), a.files.size()); ++i) packages_[i].name = scene_name(a.files[i]);
    if (a.entity) refuse_elsewhere(std::string(a.job) + ": the frame loop gives no entity ids yet");
    m_ = {by_.render_epoch, by_.preset->key, by_.device, by_.preset->table.settings->output_width,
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
    try {
      return drawn(frames, order, deliver, d);
    } catch (const LoopRefusal& e) {
      if (!errors()) refuse_elsewhere(by_.in_job(e));
      by_.refuse(e);
    } catch (const std::runtime_error& e) {
      by_.refuse(e);
    }
  }

 private:
  // The daemon of the loop alone has no other renderer: it says who has.
  [[noreturn]] void refuse_elsewhere(const std::string& why) const {
    const bool alone = mixed_.empty() && ipc::frame_path_from_env() == ipc::FramePath::Loop;
    if (!alone && mixed_.empty() && by_.g.device->facts().rays.enabled && !lamp_that_casts(*packages_[0].package->container().package()).empty())
      throw JobError(why + "; the present renderer would leave out the shadows of its lights, so it draws it only by name");
    LoopRefusal said(why + (alone ? "; without PALLADION_FRAME_PATH=loop the present renderer draws it" : ""));
    said.of_mixed = !mixed_.empty();
    throw said;
  }

  // Opened at the first call.
  const std::shared_ptr<source::SceneWorkers>& scene(std::uint32_t package = 0) {
    auto& [of, name, scene] = packages_[package];
    if (!scene) scene = std::make_shared<source::SceneWorkers>(opened_scene(*of), source::Brought{}, name);
    return scene;
  }

  const LoopRequest::Making& making() {
    if (!making_) try {
        by_.warm();
        std::vector<source::Brought> brought;
        for (std::uint32_t i = 0; i < packages_.size(); ++i) brought.push_back(scene(i)->brought);
        by_.lap("scene");
        making_ = by_.make(source::join(brought));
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

  // What the engine draws them from, and how many positions that has.
  std::pair<std::shared_ptr<loop::JobSource>, std::uint32_t> source_of(std::vector<std::int64_t> frames, const LoopRequest::Making& by,
                                                                       const std::shared_ptr<loop::ResidentStore>& store) {
    const graph::TodayRoots roots{{graph::OutputKind::Rgba8}, false, false, by_.drawing.two_views};
    if (mixed_.empty()) {
      auto s = std::make_shared<source::PackageSource>(scene(), std::move(frames), by.registry, by.preset, store, roots,
                                                       source::ViewBounds::Whole, source::Positions::Frames,
                                                       std::span<const ir::Hash>{}, by_.g.overlay, nullptr, by.flat, by.kept);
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
    source::FilmSource::With with{.registry = by.registry, .preset = by.preset, .flat = by.flat, .store = store, .roots = roots, .kept = by_.g.overlay, .whose = by.kept};
    auto s = std::make_shared<source::FilmSource>(std::move(shots), std::move(with), std::vector{std::move(all)});
    const std::uint32_t positions = s->positions();
    return {std::move(s), positions};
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
    // The frames the engine draws, and which picture each is; the ones between two of them repeat an earlier one.
    std::vector<std::int64_t> drawn, repeats(frames.size(), -1);
    std::vector<std::size_t> at;
    std::map<ir::Hash, std::int64_t> first;
    for (std::size_t i = 0; i < frames.size(); ++i) {
      const ir::Hash& key = (*shown)[i].key;
      if (order.reuse && i && key == (*shown)[i - 1].key && repeats[i - 1] < 0) continue;
      if (order.reuse && order.repeat)
        if (const auto [it, fresh] = first.emplace(key, frames[i]); !fresh) {
          repeats[i] = it->second;
          continue;
        }
      drawn.push_back(frames[i]);
      at.push_back(i);
    }

    dl::RenderStats stats;
    std::exception_ptr thrown;
    media::LoopRawSinkOptions o;
    o.format = {m_.width, m_.height, {1, 1}};
    o.deliver = [&](std::uint32_t position, std::span<const std::uint8_t> rgba8) {  // on the stream's thread
      try {
        const std::size_t from = at[position], to = position + 1 < at.size() ? at[position + 1] : frames.size();
        for (std::size_t i = from; i < to; ++i) {
          Picture p;
          p.frame = frames[i];
          p.frame_key = (*shown)[i].key;
          p.render_key = ir::render_key(p.frame_key, m_.preset_key, m_.render_epoch);
          p.source = i == from ? dl::FrameSource::Rendered : dl::FrameSource::Reused;
          p.repeats = repeats[i];
          p.has_3d = (*shown)[i].has_3d;
          p.pixels = [&] { return Pixels{m_.width, m_.height, rgba8, {}}; };
          ++(i == from ? stats.rendered : stats.reused);
          ++stats.frames;
          deliver(p);
        }
        stats.readback_bytes += rgba8.size();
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
    if (drawn.empty()) return stats;
    Running run(by_);
    const auto [s, positions] = source_of(std::move(drawn), by, run.engine.residents());
    by_.lap("engine");
    run.add(by_.job_of(by, s, positions, sink, order.many ? loop::Class::Master : loop::Class::Edit));
    run.wait();  // the job calls nothing of this request's from here on; the engine lets go of it by itself
    if (thrown) std::rethrow_exception(thrown);
    run.refuse_failure();
    by_.refuse_on_errors();
    return stats;
  }

  struct Of {
    const dl::PackageFrames* package = nullptr;
    std::string name;
    std::shared_ptr<source::SceneWorkers> scene;
  };
  std::vector<Of> packages_;
  const std::span<const W::MixedFrame> mixed_;  // PictureAsk's
  LoopRequest by_;
  std::unique_lock<std::mutex> threads_{by_.g.threads_use, std::defer_lock};
  PictureMaker m_;
  std::optional<LoopRequest::Making> making_;
};

}  // namespace

std::unique_ptr<PicturePath> loop_pictures(const PictureAsk& a) { return std::make_unique<LoopPictures>(a); }

}  // namespace palladion::daemon::jobs::detail
