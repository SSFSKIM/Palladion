// Pictures drawn by the frame loop (picture_path.h, loop_request.h): one job, its frames read back in order.
#include <chrono>
#include <exception>
#include <map>
#include <mutex>
#include <utility>

#include "frame_keys.h"
#include "loop_request.h"
#include "palladion/daemon/ipc/frame_path.h"
#include "palladion/ir/keys.h"
#include "palladion/media/loop_sinks.h"
#include "picture_path.h"

namespace palladion::daemon::jobs::detail {
namespace {

namespace loop = palladion::render::loop;
namespace source = palladion::render::source;
using namespace std::chrono_literals;

class LoopPictures final : public PicturePath {
 public:
  explicit LoopPictures(const PictureAsk& a)
      : package_(a.package), by_(a.q, a.job, a.settings, LoopRequest::For::Pictures, a.laps) {
    if (a.entity) refuse_elsewhere(std::string(a.job) + ": the frame loop gives no entity ids yet");
    m_ = {by_.render_epoch, by_.preset->key, by_.device, by_.preset->table.settings->output_width,
          by_.preset->table.settings->output_height};
  }

  const PictureMaker& maker() const override { return m_; }
  std::uint32_t errors() const override { return by_.errors(); }

  std::optional<std::vector<ir::Hash>> keys(std::span<const std::int64_t> frames, ir::Diagnostics& d) override {
    eval::LooseCurves loose;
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
  [[noreturn]] static void refuse_elsewhere(const std::string& why) {
    const bool alone = ipc::frame_path_from_env() == ipc::FramePath::Loop;
    throw LoopRefusal(why + (alone ? "; without PALLADION_FRAME_PATH=loop the present renderer draws it" : ""));
  }

  // Opened at the first call.
  const std::shared_ptr<source::SceneWorkers>& scene() {
    if (!scene_) scene_ = std::make_shared<source::SceneWorkers>(opened_scene(package_));
    return scene_;
  }

  const LoopRequest::Making& making() {
    if (!making_) try {
        by_.warm();
        const source::Brought brought = scene()->brought;
        by_.lap("scene");
        making_ = by_.make(brought);
      } catch (const LoopRefusal& e) {
        if (!errors()) refuse_elsewhere(by_.in_job(e));
        by_.refuse(e);
      } catch (const std::runtime_error& e) {
        by_.refuse(e);
      }
    return *making_;
  }

  // One frame by the worker that then draws it, which has its values at hand.
  std::optional<std::vector<Shown>> describe(std::span<const std::int64_t> frames, ir::Diagnostics& d,
                                             eval::LooseCurves& loose) {
    if (frames.size() != 1) return describe_frames(scene()->scene, frames, by_.blur, d, loose);
    ir::Diagnostics said;
    const auto description = scene()->describe(frames[0], by_.blur, said);
    if (!description) {
      for (const ir::Diagnostic& i : said.items()) d.add(*i.code, {}) = i;
      return std::nullopt;
    }
    add_loose(*description, frames[0], loose);
    return std::vector{shown_by(*scene()->scene, *description)};
  }

  dl::RenderStats drawn(std::span<const std::int64_t> frames, const PictureOrder& order,
                        const std::function<void(const Picture&)>& deliver, ir::Diagnostics& d) {
    eval::LooseCurves loose;
    const auto shown = describe(frames, d, loose);
    if (!shown) {
      std::string why = "a frame has no description";
      for (const ir::Diagnostic& i : d.items()) why += "\n" + i.to_json();
      throw JobError(why);
    }
    report_loose(package_, loose, d);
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
    const auto s = std::make_shared<source::PackageSource>(scene(), std::move(drawn), by.registry, by.preset,
                                                           run.engine.residents(),
                                                           graph::TodayRoots{{graph::OutputKind::Rgba8}, false, false, by_.drawing.two_views},
                                                           source::ViewBounds::Whole, source::Positions::Frames,
                                                           std::span<const ir::Hash>{}, by_.g.overlay);
    by_.lap("engine");
    run.add(by_.job_of(by, s, s->positions(), sink, order.many ? loop::Class::Master : loop::Class::Edit));
    run.wait();  // the job calls nothing of this request's from here on; the engine lets go of it by itself
    if (thrown) std::rethrow_exception(thrown);
    run.refuse_failure();
    by_.refuse_on_errors();
    return stats;
  }

  const dl::PackageFrames& package_;
  LoopRequest by_;
  std::unique_lock<std::mutex> threads_{by_.g.threads_use, std::defer_lock};
  PictureMaker m_;
  std::shared_ptr<source::SceneWorkers> scene_;
  std::optional<LoopRequest::Making> making_;
};

}  // namespace

std::unique_ptr<PicturePath> loop_pictures(const PictureAsk& a) { return std::make_unique<LoopPictures>(a); }

}  // namespace palladion::daemon::jobs::detail
