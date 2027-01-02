// frame_keys.h.
#include "frame_keys.h"

#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <exception>
#include <functional>
#include <list>
#include <mutex>
#include <string_view>
#include <thread>
#include <utility>

#include "opened_packages.h"
#include "palladion/graph/today.h"
#include "palladion/ir/light.h"
#include "palladion/daemon/ipc/frame_path.h"
#include "palladion/eval/watch.h"
#include "palladion/eval/reads.h"
#include "palladion/eval/view_scene.h"
#include "palladion/ir/container.h"
#include "palladion/render/source/package.h"
#include "palladion/render/view3d/plain.h"
#include "palladion/scene/scene_cache.h"

namespace palladion::daemon::jobs::detail {

namespace {

// Its bound is memory_share(): a film's shots beside a few authors'
// scenes. A heavy flat scene of 15,000 nodes holds some 230 MB, a lesson's shot some 10. Once nobody has asked for one in
// ten minutes, it keeps 256 MB of them.
std::atomic<std::chrono::steady_clock::duration> scenes_asked{};  // when one was last
scene::SceneCache& scenes() {
  static scene::SceneCache& cache = []() -> scene::SceneCache& {
    auto& made = *new scene::SceneCache(1024, memory_share());  // never destroyed: a package may be being opened at the process's end
    // Ahead of the request only where the loop draws the pictures too: elsewhere few builds are followed by a video.
    if (ipc::frame_path_from_env() == ipc::FramePath::Loop)
      opened_packages().ahead([&made](const std::shared_ptr<const eval::OpenedPackage>& next) {
        ir::Diagnostics said;
        made.open(next, said);
      });
    // The process's end does not wait for it, and destroys nothing it reads.
    std::thread([&made] {
      constexpr auto kIdle = std::chrono::minutes(10);
      for (;;) {
        std::this_thread::sleep_for(kIdle);
        if (std::chrono::steady_clock::now().time_since_epoch() - scenes_asked.load() >= kIdle) made.trim(std::size_t(256) << 20);
      }
    }).detach();
    return made;
  }();
  return cache;
}

std::shared_ptr<const scene::OpenedScene> opened(const std::shared_ptr<const eval::OpenedPackage>& package, ir::Diagnostics& d) {
  scenes_asked = std::chrono::steady_clock::now().time_since_epoch();
  if (package)
    if (auto scene = scenes().open(package, d)) return scene;
  std::string why = "the package's scene cannot be opened";
  for (const ir::Diagnostic& i : d.items()) why += "\n" + i.to_json();
  throw JobError(why);
}

}  // namespace

std::shared_ptr<const scene::OpenedScene> opened_scene(const dl::PackageFrames& package) {
  ir::Diagnostics d;
  return opened(package.package(), d);
}

std::shared_ptr<const scene::OpenedScene> opened_scene(const PackageFile& file) {
  // By the plan's hash: no file is read, and none need be there any more.
  if (auto open = scenes().find(file.hash)) {
    scenes_asked = std::chrono::steady_clock::now().time_since_epoch();
    return open;
  }
  ir::Diagnostics d;
  const std::shared_ptr<const eval::OpenedPackage> package = opened_packages().open(file.path, d);
  if (package && package->container().package_hash != file.hash)
    throw JobError("the package at " + file.path.string() + " is another one than its video was planned from");
  return opened(package, d);
}

std::size_t memory_share() {
  const std::size_t memory = std::size_t(sysconf(_SC_PHYS_PAGES)) * std::size_t(sysconf(_SC_PAGESIZE));
  return std::clamp(memory / 32, std::size_t(512) << 20, std::size_t(4) << 30);
}

void PlannedFrames::add(const eval::LooseCurves& more) {
  std::lock_guard l(m_);
  loose_.add(more);
}

eval::LooseCurves PlannedFrames::loose() const {
  std::lock_guard l(m_);
  return loose_;
}

void PlannedFrames::tell_as_before(std::size_t frame, const Shown& before) {
  {
    std::lock_guard l(m_);
    if (!loose_.empty()) loose_.add_as(std::int64_t(frame), std::int64_t(frame) - 1);
  }
  tell(frame, before);
}

void PlannedFrames::tell(std::size_t frame, const Shown& shown, std::span<const eval::IncompleteDraw> loose) {
  if (!loose.empty()) {
    std::lock_guard l(m_);
    for (const eval::IncompleteDraw& x : loose) loose_.add(std::int64_t(frame), x.node, x.loose);
  }
  std::uint8_t was = kUnknown;
  if (!told_[frame].compare_exchange_strong(was, kTelling)) return;
  shown_[frame] = shown;
  told_[frame].store(kKnown);
  // Of two threads that tell the last two of what a third frame reads, at least one sees both.
  name(frame);
  for (const std::int32_t o : graph::kRecordOffsets)
    if (const std::int64_t reader = std::int64_t(frame) - o; reader >= 0 && reader < std::int64_t(keys_.size())) name(std::size_t(reader));
}

void PlannedFrames::name(std::size_t frame) {
  if (!told(frame)) return;
  Near near{};
  if (shown_[frame].beside) {
    const auto from = graph::frames_beside(std::int64_t(frame), std::int64_t(keys_.size()), jumps_);
    for (std::size_t k = 0; k < near.size(); ++k) {
      if (from[k] == graph::kNoFrame) continue;
      if (!told(std::size_t(from[k]))) return;
      near[k] = &shown_[std::size_t(from[k])];
    }
  }
  std::uint8_t was = kUnknown;
  if (!state_[frame].compare_exchange_strong(was, kTelling)) return;
  keys_[frame] = named(shown_[frame], near, sets_.around(std::int64_t(frame)));
  state_[frame].store(kKnown, std::memory_order_release);
  known_.fetch_add(1, std::memory_order_acq_rel);
}

std::string scene_name(const std::filesystem::path& package) {
  constexpr std::string_view kFirst = ".frame.pldn";
  const std::string file = package.filename().string();
  if (file.starts_with('.') && file.ends_with(kFirst)) {
    const std::string_view rest = std::string_view(file).substr(1, file.size() - 1 - kFirst.size());  // <stem>.<process>
    const std::size_t dot = rest.rfind('.');
    if (dot != rest.npos && dot && dot + 1 < rest.size() && rest.find_first_not_of("0123456789", dot + 1) == rest.npos)
      return (package.parent_path() / (std::string(rest.substr(0, dot)) + ".pldn")).string();
  }
  return package.string();
}

namespace {

// A frame, or a view that it shows, is true of `is`.
template <class F>
bool any_of(const scene::FrameDescription& d, const F& is) {
  if (is(d)) return true;
  const auto shown = [&](const std::shared_ptr<const scene::OverlayStep>& step) {
    return graph::shows_views(*step) && std::ranges::any_of(step->draws, [&](const scene::Draw2* x) { return x->picture && x->picture->view && any_of(*x->picture->view->frame, is); });
  };
  return std::ranges::any_of(d.overlay, shown) || (d.finish && d.finish->fixed && shown(d.finish->fixed));
}

}  // namespace

ir::Hash named(const Shown& own, const Near& near, const std::array<std::uint32_t, 5>& sets) {
  if (!own.beside) return own.key;
  constexpr std::string_view kDomain = "palladion.beside.v3";
  std::vector<std::uint8_t> all(kDomain.begin(), kDomain.end());
  const auto add = [&](const ir::Hash& h) { all.insert(all.end(), h.bytes.begin(), h.bytes.end()); };
  add(own.key);
  bool still = true;
  for (const Shown* n : near) {
    const ir::Hash& key = n && n->beside ? n->key : own.key;
    add(key), still = still && key == own.key;
  }
  if (!still) {
    all.push_back(std::uint8_t(sets[0]));
    for (std::size_t k = 0; k < near.size(); ++k) all.push_back(near[k] && near[k]->beside ? std::uint8_t(sets[k + 1]) : 0xff);
  }
  return ir::blake3(all);
}

Shown shown_by(const scene::OpenedScene& scene, const scene::FrameDescription& d, const render::source::Blur& blur) {
  ir::Hash key = scene::sections_digest(d);
  // What the engine that built the package wrote round its shaders (package.fbs, ShaderBuild): the picture does not say it.
  if (any_of(d, [](const auto& x) { return !x.effects.empty() || (x.scene3 && std::ranges::any_of(x.scene3->runs, [](const auto& p) { return p.run->shaded; })); })) {
    std::vector<std::uint8_t> both(key.bytes.begin(), key.bytes.end());
    for (const schema::ScenePackage* p : scene.packages())  // the scene's, and those of others that it shows
      if (const auto* build = p->baked() ? p->baked()->shader_build() : nullptr) {
        const auto* generator = build->generator()->bytes();
        if (both.size() < 64 || !std::equal(generator->begin(), generator->end(), both.end() - 32)) both.insert(both.end(), generator->begin(), generator->end());
      }
    key = ir::blake3(both);
  }
  // Which light a scene has under a request for plain light follows from all of it, and an edit at its end can change it.
  if (blur.plain) {
    const std::string text = key.hex() + " by plain light";
    key = ir::blake3({reinterpret_cast<const std::uint8_t*>(text.data()), text.size()});
  }
  return {key, any_of(d, render::source::has_3d), render::source::reads_beside(d, blur)};
}

// Shared out among threads in blocks, since a shot's frames cost many times another's; a worker describes a frame by what
// changed since its last one, so a block's first frame costs the most: about four blocks for each thread, and none under 8
// frames. A sheet's lie far apart: each is a block of its own.
static std::optional<std::vector<Shown>> describe_each(const std::shared_ptr<const scene::OpenedScene>& scene,
                                                  std::span<const std::int64_t> frames, const render::source::Blur& asked,
                                                  ir::Diagnostics& d, eval::LooseCurves& loose) {
  const render::source::Blur blur = render::source::for_scene(asked, *scene);
  const std::size_t threads = std::max(1u, std::thread::hardware_concurrency());
  const bool apart = !frames.empty() && std::size_t(frames.back() - frames.front()) >= 2 * frames.size();
  const std::size_t block = apart ? 1 : std::clamp<std::size_t>(frames.size() / (4 * threads), 8, 128);
  std::vector<Shown> out(frames.size());
  const std::size_t n = std::clamp<std::size_t>((frames.size() + block - 1) / block, 1, threads);
  std::vector<std::exception_ptr> thrown(n);
  std::vector<ir::Diagnostics> said(n);
  std::vector<eval::LooseCurves> drawn(n);
  std::atomic<std::size_t> next{0};
  std::atomic<bool> failed{false};
  // Of frames that need not all be under it, the shutter proves what the frame's start alone would.
  const eval::Shutter shutter = blur.only_3d && !scene->shows_3d() && !scene->has_world() ? eval::Shutter{} : blur.shutter;
  const auto describe = [&](std::size_t t) {
    try {
      render::source::Describer worker(scene, {.memo_entries = 1024, .memo_bytes = std::size_t(8) << 20, .all_light = blur.all_light});
      for (std::size_t first; !failed && (first = next.fetch_add(block)) < frames.size();)
        for (std::size_t i = first; i < std::min(first + block, frames.size()) && !failed; ++i) {
          if (i > first && scene->holds_between(frames[i - 1], frames[i], shutter)) {
            out[i] = out[i - 1];
            drawn[t].add_as(frames[i], frames[i - 1]);
          } else if (const auto description = worker.describe(frames[i], blur, said[t])) {
            out[i] = shown_by(*scene, *description, blur);
            add_loose(*description, frames[i], drawn[t]);
          } else {
            failed = true;
          }
        }
    } catch (...) {
      thrown[t] = std::current_exception();
      failed = true;
    }
  };
  std::vector<std::thread> others;
  for (std::size_t t = 1; t < n; ++t) others.emplace_back(describe, t);
  describe(0);
  for (std::thread& t : others) t.join();
  for (const std::exception_ptr& e : thrown)
    if (e) std::rethrow_exception(e);
  if (!failed) {
    for (const eval::LooseCurves& x : drawn) loose.add(x);
    return out;
  }
  for (const ir::Diagnostics& x : said)
    for (const ir::Diagnostic& i : x.items())
      if (i.severity() == ir::Severity::Error) d.add(*i.code, {}) = i;
  return std::nullopt;
}

std::optional<std::vector<Shown>> describe_frames(const std::shared_ptr<const scene::OpenedScene>& scene,
                                                  std::span<const std::int64_t> frames, const render::source::Blur& blur,
                                                  ir::Diagnostics& d, eval::LooseCurves& loose) {
  auto out = describe_each(scene, frames, blur, d, loose);
  if (!out || std::ranges::none_of(*out, &Shown::beside)) return out;
  std::map<std::int64_t, Shown> shown;
  for (std::size_t i = 0; i < frames.size(); ++i) shown.emplace(frames[i], (*out)[i]);
  std::set<std::int64_t> read;
  for (std::size_t i = 0; i < frames.size(); ++i)
    if ((*out)[i].beside)
      for (const std::int64_t at : render::source::frames_beside(*scene, frames[i]))
        if (at != graph::kNoFrame && !shown.contains(at)) read.insert(at);
  if (!read.empty()) {
    const std::vector<std::int64_t> more(read.begin(), read.end());
    eval::LooseCurves theirs;  // of frames that nobody asked for
    const auto there = describe_each(scene, more, blur, d, theirs);
    if (!there) return std::nullopt;
    for (std::size_t i = 0; i < more.size(); ++i) shown.emplace(more[i], (*there)[i]);
  }
  const render::source::RecordSets sets(*scene);
  for (std::size_t i = 0; i < frames.size(); ++i) {
    Near near{};
    if ((*out)[i].beside) {
      const auto from = render::source::frames_beside(*scene, frames[i]);
      for (std::size_t k = 0; k < near.size(); ++k)
        if (from[k] != graph::kNoFrame) near[k] = &shown.at(from[k]);
    }
    (*out)[i].key = named(shown.at(frames[i]), near, sets.around(frames[i]));
  }
  return out;
}

void add_loose(const scene::FrameDescription& description, std::int64_t frame, eval::LooseCurves& to) {
  for (const eval::IncompleteDraw& x : description.loose) to.add(frame, x.node, x.loose);
}

void report_loose(const dl::PackageFrames& package, const eval::LooseCurves& loose, ir::Diagnostics& d, std::int64_t first,
                  std::int64_t end) {
  if (!loose.empty()) loose.report(*package.container().package()->composition(), package.evaluator().grid(), d, first, end);
}

void report_loose(const scene::OpenedScene& scene, const eval::LooseCurves& loose, ir::Diagnostics& d, std::int64_t first,
                  std::int64_t end) {
  if (!loose.empty()) loose.report(*scene.container().package()->composition(), scene.evaluator().grid(), d, first, end);
}

void report_loose(const PackageFile& file, const eval::LooseCurves& loose, ir::Diagnostics& d, std::int64_t first, std::int64_t end) {
  if (!loose.empty() && first < end) report_loose(*opened_scene(file), loose, d, first, end);
}

namespace {

constexpr std::size_t kFramesKept = std::size_t(1) << 20;  // nearly five hours at 60 a second, a film's shots among them
constexpr std::size_t kPackagesKept = 4096;
constexpr std::size_t kFormulaFrames = 256;  // what a formula counts for: 8 kB

struct Facts {
  std::mutex m;
  std::list<std::pair<ir::Hash, PackageFacts>> kept;  // the last planned first
};
Facts& facts() {
  static Facts f;
  return f;
}

struct Plans {
  struct Kept {
    ir::Hash package;
    render::source::Blur blur;
    std::shared_ptr<PlannedFrames> plan;
    std::size_t frames() const { return plan->keys().size() + kFormulaFrames * plan->brought.formulas->surfaces().size(); }
  };
  std::mutex m;
  std::vector<Kept> kept;  // the last used first
  std::shared_ptr<PlannedFrames> find(const ir::Hash& package, const render::source::Blur& blur) {
    const auto it = std::ranges::find_if(kept, [&](const Kept& k) { return k.package == package && k.blur == blur; });
    if (it == kept.end()) return nullptr;
    std::rotate(kept.begin(), it, it + 1);
    return kept.front().plan;
  }
};
Plans& plans() {
  static Plans p;
  return p;
}

using Opener = std::function<std::shared_ptr<const scene::OpenedScene>()>;

std::shared_ptr<PlannedFrames> begun(const ir::Hash& package, const Opener& open, const render::source::Blur& blur) {
  Plans& p = plans();
  {
    std::lock_guard lock(p.m);
    if (auto plan = p.find(package, blur)) return plan;
  }
  const std::shared_ptr<const scene::OpenedScene> scene = open();
  auto plan = std::make_shared<PlannedFrames>(scene);
  std::lock_guard lock(p.m);
  if (auto other = p.find(package, blur)) return other;
  p.kept.insert(p.kept.begin(), {package, blur, std::move(plan)});
  std::size_t remembered = 0;
  std::erase_if(p.kept, [&](const Plans::Kept& k) { return (remembered += k.frames()) > kFramesKept && k.package != package; });
  return p.kept.front().plan;
}

PackagePlan plan_of(const ir::Hash& package, const Opener& open, const render::source::Blur& blur, ir::Diagnostics& d) {
  const std::shared_ptr<PlannedFrames> plan = begun(package, open, blur);
  if (plan->whole()) return plan;
  std::vector<std::int64_t> frames;
  for (std::size_t i = 0; i < plan->keys().size(); ++i)
    if (!plan->told(i)) frames.push_back(std::int64_t(i));
  eval::LooseCurves loose;
  const std::optional<std::vector<Shown>> shown = describe_each(open(), frames, blur, d, loose);
  if (!shown) return nullptr;
  plan->add(loose);
  for (std::size_t i = 0; i < frames.size(); ++i) plan->tell(std::size_t(frames[i]), (*shown)[i]);
  while (!plan->whole()) std::this_thread::yield();  // another request's thread is writing the same key
  return plan;
}

// The solved edges of the intervals that hold no others.
std::vector<std::int64_t> beats_of(const schema::ScenePackage& p) {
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

}  // namespace

std::string loop_only(const schema::ScenePackage& package) {
  const auto* nodes = package.composition() ? package.composition()->nodes() : nullptr;
  const auto it = [&](std::uint32_t i, const std::string& does) {
    const schema::Node& n = *nodes->Get(i);
    return "node " + std::to_string(i) + (n.key() ? " ('" + n.key()->str().substr(0, 60) + "')" : "") + does +
           ", which only the frame loop draws";
  };
  const auto finish = [](schema::PropertyId id) { return id == schema::PropertyId::LightSpecular || id == schema::PropertyId::LightDiffuse || (id >= schema::PropertyId::Specular && id <= schema::PropertyId::SheenRoughness); };
  const std::string parts = " states its gloss by itself", shines = " has a brightness", fades = " fades what it holds as one picture";
  const auto is_one = [](const schema::Property& p) {  // and makes no group (ir::isolates)
    const auto* c = p.value_as_Constant();
    return c && c->values() && c->values()->size() == 1 && c->values()->Get(0) == 1;
  };
  for (std::uint32_t i = 0; nodes && i < nodes->size(); ++i) {
    const schema::Node& n = *nodes->Get(i);
    if (n.kind_as_FrameFinish()) return it(i, " finishes the picture");
    if (n.blend() != schema::BlendMode::Normal) return it(i, std::string(" blends by ") + schema::EnumNameBlendMode(n.blend()));
    if (n.part() != schema::Part::Content || n.isolate()) return it(i, " is of a group that shows as one picture");
    if (const auto* l = n.kind_as_Light(); l && l->kind() == schema::LightKind::Rectangle) return it(i, " is a rectangle that shines");
    if (const auto* l = n.kind_as_Light(); l && l->kind() == schema::LightKind::Ball) return it(i, " is a lamp at a place");
    if (const auto* l = n.kind_as_Light(); l && (l->lights() || l->casts())) return it(i, " is a lamp for some things and not for others");
    if (const auto* l = n.kind_as_Light(); l && l->picture()) return it(i, " is a sky with a picture");
    if (n.kind_as_Path2D() && eval::uses_paint(n))
      return it(i, " is painted by a gradient or a picture");
    if (const auto* s = n.kind_as_Surface(); s && s->maps() && s->maps()->size()) return it(i, " has an image on it");
    if (const auto* s = n.kind_as_Surface(); s && s->bend()) return it(i, " is bent");
    if (n.kind_as_SurfaceMark()) return it(i, " is painted onto surfaces");
    if (n.kind_as_Density()) return it(i, " is light or mist in the air");
    if (n.kind_as_Lines()) return it(i, " is lines in space");
    if (const auto* s = n.kind_as_Surface(); s && s->shader() != 0xFFFFFFFFu) return it(i, " wears a shader");
    if (const auto* s = n.kind_as_Surface(); s && s->clear()) return it(i, " is a clear solid");
    if (n.kind_as_Copies()) return it(i, " draws copies");
    if (n.kind_as_ColorScale()) return it(i, " is a scale from value to colour");
    if (const auto* s = n.kind_as_Surface(); s && s->color_by() && s->color_by()->value() > schema::SurfaceValue::Z)
      return it(i, " has a colour by a number of its own");
    if (const auto* s = n.kind_as_Surface(); s && s->lines()) return it(i, " has lines drawn on it");
    if (n.cut_by() && n.cut_by()->size()) return it(i, " is cut open");
    if (n.properties())
      for (const schema::Property* p : *n.properties()) {
        if (p->id() == schema::PropertyId::LayerOpacity && !is_one(*p)) return it(i, fades);
        if (p->id() == schema::PropertyId::Brightness && !is_one(*p)) return it(i, shines);
        if (finish(p->id()) && !is_one(*p)) return it(i, parts);
      }
    if (n.world() && n.world()->size()) return it(i, " stands before the camera in a way of its own");
  }
  if (nodes && package.composition()->effects() && package.composition()->effects()->size())
    return it(package.composition()->effects()->Get(0), " is a shader done to the frame");
  if (const auto* tracks = nodes ? package.composition()->tracks() : nullptr)
    for (const schema::Track* t : *tracks)
      if (t->node() < nodes->size()) {
        if (t->property() == schema::PropertyId::LayerOpacity) return it(t->node(), fades);
        if (t->property() == schema::PropertyId::Brightness) return it(t->node(), shines);
        if (finish(t->property())) return it(t->node(), parts);
      }
  return {};
}

std::string lamp_that_casts(const schema::ScenePackage& package) {
  const auto* nodes = package.composition() ? package.composition()->nodes() : nullptr;
  const auto ink = [&](const schema::Node& of) {
    const schema::Node* n = &of;
    while (n->domain() == schema::RadiometricDomain::Inherit && n->parent() >= 0) n = nodes->Get(std::uint32_t(n->parent()));
    return n->domain() == schema::RadiometricDomain::DisplayReferred;
  };
  bool surface = false, caster = false;
  for (std::uint32_t i = 0; nodes && i < nodes->size() && !caster; ++i)
    if (const auto* s = nodes->Get(i)->kind_as_Surface(); s && !ink(*nodes->Get(i))) surface = true, caster = s->casts_shadows();
  if (!surface) return {};
  bool fill = false;
  for (const schema::Node* n : *nodes)
    if (const auto* l = n->kind_as_Light()) fill = fill || l->kind() == schema::LightKind::Fill;
  for (std::uint32_t i = 0; i < nodes->size(); ++i) {
    const schema::Node& n = *nodes->Get(i);
    const schema::Light* l = n.kind_as_Light();
    if (!l) continue;
    const bool sun = l->kind() == schema::LightKind::Directional, lamps = ir::is_lamp(l->kind());
    const char* what = !lamps ? (fill || l->casts_shadows() ? " is light from all round, darker where things stand in its way" : nullptr)
                       : caster && l->casts_shadows() ? " is a lamp that casts shadows"
                       : sun && l->width() != 0 ? " is a window far away"
                       : sun && l->angular_size() != 0 && l->angular_size() != ir::kSunAngularSize ? " is a sun of a stated width" : nullptr;
    if (what) return "node " + std::to_string(i) + (n.key() ? " ('" + n.key()->str().substr(0, 60) + "')" : "") + what;
  }
  return {};
}

std::string wears_a_shader(const schema::ScenePackage& package) {
  const auto* nodes = package.composition() ? package.composition()->nodes() : nullptr;
  for (std::uint32_t i = 0; nodes && i < nodes->size(); ++i) {
    const schema::Node& n = *nodes->Get(i);
    if (n.kind_as_Surface() && !eval::shaders_worn(*package.composition(), i).empty())
      return "node " + std::to_string(i) + (n.key() ? " ('" + n.key()->str().substr(0, 60) + "')" : "") + " wears a shader";
  }
  return {};
}

std::string bends_light(const schema::ScenePackage& package) {
  const auto* nodes = package.composition() ? package.composition()->nodes() : nullptr;
  for (std::uint32_t i = 0; nodes && i < nodes->size(); ++i) {
    const schema::Node& n = *nodes->Get(i);
    if (const auto* s = n.kind_as_Surface(); s && s->clear() && !s->clear()->thin())
      return "node " + std::to_string(i) + (n.key() ? " ('" + n.key()->str().substr(0, 60) + "')" : "") + " is a clear solid";
  }
  return {};
}

std::string the_loops_alone(const PackageFacts& f, const std::function<bool()>& traces_rays) {
  if (!f.loop_only.empty() || f.casts.empty() || !traces_rays()) return f.loop_only;
  return f.casts + ", which only the frame loop draws";
}

Layers3D layers_3d(const schema::ScenePackage& package) {
  Layers3D n;
  const auto* nodes = package.composition() ? package.composition()->nodes() : nullptr;
  if (!nodes) return n;
  // Whether it is 0 or 1: an opacity that is one of these before and after rests only where nothing or all shows.
  const auto ends = [](const schema::Constant* c) {
    return c && c->values() && c->values()->size() == 1 && (c->values()->Get(0) <= 0 || c->values()->Get(0) >= 1);
  };
  // By node, its own and then its ancestors' too: whether its opacity rests between the two, or may; whether it is on a card.
  std::vector<bool> dims(nodes->size()), card(nodes->size());
  if (const auto* tracks = package.composition()->tracks())
    for (const schema::Track* t : *tracks) {
      if (t->property() != schema::PropertyId::Opacity || t->node() >= dims.size() || !t->clips()) continue;
      for (const schema::Clip* c : *t->clips()) {
        const schema::Tween* fade = c->mode() == schema::ClipMode::Absolute ? c->content_as_Tween() : nullptr;
        const bool from = fade && (fade->from_type() == schema::Value::FromCurrent || ends(fade->from_as_Constant()));
        if (!from || !ends(fade->to_as_Constant())) dims[t->node()] = true;
      }
    }
  for (std::uint32_t i = 0; i < nodes->size(); ++i) {
    const schema::Node& node = *nodes->Get(i);
    if (node.properties())
      for (const schema::Property* p : *node.properties())
        if (p->id() == schema::PropertyId::Opacity && !ends(p->value_as_Constant())) dims[i] = true;
    card[i] = node.embedding() == schema::Embedding::PlanarInWorld;
    if (const std::int64_t up = node.parent(); up >= 0 && up < std::int64_t(i)) {
      if (dims[std::size_t(up)]) dims[i] = true;
      if (card[std::size_t(up)]) card[i] = true;
    }
    if (const schema::Surface* s = node.kind_as_Surface()) {
      if (dims[i]) ++n.see_through;
      if (s->source_type() == schema::SurfaceSource::ParametricSurface) ++n.formulas;
    } else if (const schema::NodeKind k = node.kind_type();
               card[i] && (k == schema::NodeKind::Path2D || k == schema::NodeKind::Text || k == schema::NodeKind::Equation ||
                           k == schema::NodeKind::SoftPicture)) {
      ++n.see_through;
    }
  }
  return n;
}

bool sooner_by_present([[maybe_unused]] const schema::ScenePackage& package) {
#ifdef __APPLE__
  const Layers3D n = layers_3d(package);
  return n.see_through >= 20 && 4 * n.see_through > 5 * n.formulas;
#else
  return false;
#endif
}

// Whether a view of the package may show 3D: of what stands beside its scene, which that has none of itself, or of another scene.
static bool views_show_3d(const ir::Container& package) {
  const auto solid = [](const schema::ScenePackage& p) {
    return p.composition() && p.composition()->nodes() && std::ranges::any_of(*p.composition()->nodes(), [](const schema::Node* n) {
      return n->kind_as_Surface() || n->kind_as_Density() || n->kind_as_Lines() || n->embedding() == schema::Embedding::PlanarInWorld || (n->kind_as_Light() && n->kind_as_Light()->picture());
    });
  };
  const schema::Composition* comp = package.package()->composition();
  bool any = false;
  for (std::uint32_t i = 0; comp && comp->nodes() && i < comp->nodes()->size() && !any; ++i) any = eval::view_of(*comp, i) != nullptr;
  if (!any) return false;
  any = solid(*package.package());
  eval::each_shot(package, [&](const ir::Container& shot) { any = any || solid(*shot.package()); });
  return any;
}

PackageFacts facts_of(const dl::PackageFrames& package) {
  const schema::ScenePackage& scene = *package.container().package();
  PackageFacts out{package.frame_count(), package.frame_size(),
                   rate_of(package), beats_of(scene), loop_only(scene), lamp_that_casts(scene), wears_a_shader(scene), /*sooner_by_present=*/{},
                   package.evaluator().draws_3d() || views_show_3d(package.container()), package.evaluator().has_world(),
                   media::pictureFiles(package.container())};
  out.bends = bends_light(scene), out.beyond_plain = render::view3d::beyond_plain(scene), out.beyond_plain_lamp = render::view3d::beyond_plain_lamp(scene);
  eval::each_shot(package.container(), [&](const ir::Container& shot) {
    for (media::PictureFile& f : media::pictureFiles(shot)) out.pictures.push_back(std::move(f));
    const auto first = [&](std::string& of, std::string (*find)(const schema::ScenePackage&)) {
      if (!of.empty()) return;
      of = find(*shot.package());
      if (!of.empty()) of = "in another scene that a view shows, " + of;
    };
    first(out.wears, wears_a_shader), first(out.bends, bends_light);
    first(out.beyond_plain, render::view3d::beyond_plain), first(out.beyond_plain_lamp, render::view3d::beyond_plain_lamp);
  });
  const auto jumps = eval::jumps(scene);
  out.jumps.assign(jumps.begin(), jumps.end());
  if (const std::int32_t at = package.evaluator().colored_by_vertices(); out.loop_only.empty() && at >= 0)
    out.loop_only = "node " + std::to_string(at) + " has a colour at each vertex, which only the frame loop draws";
  out.sooner_by_present = out.loop_only.empty() && sooner_by_present(scene);
  if (const auto* nodes = scene.composition() ? scene.composition()->nodes() : nullptr)
    for (const schema::Node* n : *nodes)
      if (const schema::Bake* b = n->kind_as_Bake()) {
        const std::string called = n->type_name() ? n->type_name()->str() : "a simulation";
        if (b->draft() && out.draft.empty()) out.draft = called;
        if (b->done() <= b->steps() && out.unfinished.empty()) out.unfinished = called + " is worked out to sample " + std::to_string(b->done()) + " of " + std::to_string(b->steps() + 1);
      }
  const ir::Hash hash = package.container().package_hash;
  Facts& f = facts();
  std::lock_guard lock(f.m);
  std::erase_if(f.kept, [&](const auto& k) { return k.first == hash; });
  f.kept.emplace_front(hash, out);
  if (f.kept.size() > kPackagesKept) f.kept.pop_back();
  return out;
}

std::optional<PackageFacts> facts_of(const ir::Hash& package) {
  Facts& f = facts();
  std::lock_guard lock(f.m);
  const auto it = std::ranges::find(f.kept, package, &std::pair<ir::Hash, PackageFacts>::first);
  return it == f.kept.end() ? std::nullopt : std::optional(it->second);
}

PackagePlan planned(const ir::Hash& package, const render::source::Blur& blur) {
  Plans& p = plans();
  std::lock_guard lock(p.m);
  const PackagePlan plan = p.find(package, blur);
  return plan && plan->whole() ? plan : nullptr;
}

std::shared_ptr<PlannedFrames> begun_plan(const PackageFile& file, const render::source::Blur& blur) {
  return begun(file.hash, [&] { return opened_scene(file); }, blur);
}

PackagePlan plan_of(const dl::PackageFrames& package, const render::source::Blur& blur, ir::Diagnostics& d) {
  return plan_of(package.container().package_hash, [&] { return opened_scene(package); }, blur, d);
}

PackagePlan plan_of(const PackageFile& file, const render::source::Blur& blur, ir::Diagnostics& d) {
  return plan_of(file.hash, [&] { return opened_scene(file); }, blur, d);
}

}  // namespace palladion::daemon::jobs::detail
