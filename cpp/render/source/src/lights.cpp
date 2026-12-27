#include "palladion/render/source/lights.h"

#include <algorithm>
#include <mutex>
#include <stdexcept>
#include <string>
#include <utility>

#include "palladion/graph/today.h"
#include "palladion/render/cuts/in_frame.h"
#include "palladion/render/exprnodes/frame_data.h"
#include "palladion/render/exprnodes/package.h"
#include "palladion/render/rays/rays.h"
#include "palladion/render/rows/rows.h"
#include "palladion/render/shapes/shapes.h"
#include "palladion/render/sky/sky.h"
#include "palladion/render/view3d/copies.h"
#include "palladion/render/view3d/lit.h"
#include "palladion/render/view3d/view.h"
#include "points.h"
#include "reads3.h"
#include "views.h"

namespace palladion::render::source {

struct LitScenes::Impl {
  static constexpr std::size_t kKept = 24;
  std::shared_ptr<const graph::RegistrySnapshot> registry;
  std::shared_ptr<const graph::ResolvedPreset> preset;
  std::shared_ptr<loop::ResidentStore> store;
  std::shared_ptr<cuts::Faced> cuts;
  view3d::DrawSets sets;
  struct Entry {
    ir::Hash seen;
    std::uint32_t margin = 0;
    const void* formulas = nullptr;
    scene::LightOf what = scene::LightOf::Shares;
    std::shared_ptr<const LitAt> made;
  };
  std::mutex mutex;
  std::vector<Entry> kept;                                                            // the last used last
  std::vector<std::pair<std::uint32_t, std::shared_ptr<const graph::ResolvedPreset>>> sized;  // by the margin

  std::shared_ptr<const graph::ResolvedPreset> preset_of(std::uint32_t margin) {
    const std::lock_guard lock(mutex);
    if (const auto it = std::ranges::find(sized, margin, [](const auto& s) { return s.first; }); it != sized.end()) return it->second;
    auto out = std::make_shared<graph::ResolvedPreset>(*preset);
    auto& s = *out->table.settings;
    s.output_width += 2 * margin, s.output_height += 2 * margin, s.shutter_steps = 1;
    return sized.emplace_back(margin, std::move(out)).second;
  }
  std::shared_ptr<const LitAt> find(const Entry& what) {
    const auto it = std::ranges::find_if(kept, [&](const Entry& e) { return e.seen == what.seen && e.margin == what.margin && e.formulas == what.formulas && e.what == what.what; });
    if (it == kept.end()) return nullptr;
    std::rotate(it, it + 1, kept.end());
    return kept.back().made;
  }
  std::shared_ptr<const LitAt> make(const scene::LightScene& scene, std::uint32_t margin, regions::ResourceFn resources, const Brought& brought, scene::LightOf what);
};

std::shared_ptr<const LitAt> LitScenes::Impl::make(const scene::LightScene& scene, std::uint32_t margin, regions::ResourceFn resources, const Brought& brought, scene::LightOf what) {
  auto out = std::make_shared<LitAt>();
  out->origin = scene.origin, out->margin = margin, out->preset = preset_of(margin);
  const schema::PresetSettingsT& settings = *out->preset->table.settings;
  out->size = {settings.output_width, settings.output_height};
  auto faced = cuts->of(scene.seen, std::move(resources), preset->table.settings->output_height,
                        [&](const scene::Kernel& k, std::size_t step) { return points_of(*brought.formulas, k, step); });
  resources = std::move(faced.resources);
  {
    const scene::View& v = *faced.description->view;
    const double w = preset->table.settings->output_width, h = preset->table.settings->output_height;
    out->description = part_of(*faced.description, v.middle, {float(v.frame_size[0] * (w + 2 * margin) / w), float(v.frame_size[1] * (h + 2 * margin) / h)});
  }
  const auto& d = out->description;
  const auto mesh_bytes = [&](const ir::Hash& mesh) { return resources(mesh).size(); };
  const bool shares = what == scene::LightOf::Shares;
  if (!shares) {
    out->things = traced::Things::of(d, mesh_bytes, true);
    if (!out->things->seen) out->things.reset();
  }
  if (shares && shadows::casts(*d) && registry->kind(shadows::kLampSharesKind)) {
    rays::Casters::Choice choice;
    choice.bytes = mesh_bytes;
    out->casters = shadows::scenes_of(d, 1, choice);
    if (std::ranges::none_of(out->casters, [](const rays::Scenes& s) { return s.opaque || s.translucent; })) out->casters.clear();
  }
  if (shares && d->around && registry->kind(sky::kSkyLight)) out->sky = sky::Lit::of(d, *out->preset, mesh_bytes);
  if (out->sky && !out->sky->asks()) out->sky.reset();

  regions::Producers data;
  std::shared_ptr<const shapes::Residents> samples;
  if (has_shapes(*d)) {
    if (const std::string why = shapes::refusal(*d, brought.blobs != nullptr); !why.empty()) throw std::invalid_argument("SHAPE_UNSUPPORTED: " + why);
    samples = shapes_of(*d, *store, resources, brought.blobs, true);
  }
  std::vector<loop::ResidentRequest> also;
  const auto works = tables_of(*d);
  std::shared_ptr<rows::Residents> tables;
  if (!works.empty()) {
    tables = std::make_shared<rows::Residents>(works, d);
    also.insert(also.end(), tables->requests().begin(), tables->requests().end());
  }
  if (auto faces = other_faces(*d, resources)) also.push_back(std::move(*faces));
  data.view = std::make_shared<const view3d::FrameData>(d, settings, resources, *store, also, nullptr, &sets);
  if (tables) {
    tables->found(data.view->residents(), data.view->first_also());
    data.rows = std::make_shared<const rows::FrameData>(rows::FrameData{brought.rows, works, tables});
  }
  if (!data.view->view3d.list->copied.empty()) data.copies = view3d::Copies::of(data.view, 0);
  if (std::ranges::any_of(d->scene3->runs, [](const auto& p) { return p.run->formula; })) data.expressions = exprnodes::FrameData::make(*d, brought.formulas);
  if (samples) data.shapes = shapes::FrameData::make(*d->scene3, samples);
  std::vector<std::shared_ptr<const rays::Casters>> all;
  const auto add = [&](const std::shared_ptr<const rays::Casters>& c) {
    if (c && std::ranges::find(all, c) == all.end()) all.push_back(c);
  };
  if (out->things) all = out->things->all();
  for (const rays::Scenes& s : out->casters)
    for (const auto& c : s.all()) add(c);
  if (!all.empty())
    data.rays = std::make_shared<const rays::FrameData>(std::move(all), data.view->residents(), [&](std::uint32_t draw) {
      const auto& m = data.view->mesh(draw);
      return rays::FrameData::Mesh{m, m.place};
    });
  const std::array read_by{data.view->residents(), samples ? samples->set() : nullptr};
  out->formulas = brought.formulas, out->samples = samples;
  out->residents = store->join(read_by);
  out->context = std::make_shared<const regions::FrameContext>(d, settings, std::move(resources), std::move(data));
  return out;
}

LitScenes::LitScenes(std::shared_ptr<const graph::RegistrySnapshot> registry, std::shared_ptr<const graph::ResolvedPreset> preset,
                     std::shared_ptr<loop::ResidentStore> store, std::shared_ptr<cuts::Faced> cuts)
    : i_(std::make_unique<Impl>()) {
  i_->registry = std::move(registry), i_->preset = std::move(preset), i_->store = std::move(store);
  i_->cuts = cuts ? std::move(cuts) : std::make_shared<cuts::Faced>();
  if (!i_->registry || !i_->preset || !i_->preset->table.settings || !i_->store) throw std::invalid_argument("light's scenes are made with a registry, preset settings and a resident store");
  i_->sets.beside(4);
}
LitScenes::~LitScenes() = default;

std::shared_ptr<const LitAt> LitScenes::of(const std::shared_ptr<const scene::LightScene>& scene, std::uint32_t margin,
                                           const regions::ResourceFn& resources, const Brought& brought, scene::LightOf of) const {
  if (!scene) return nullptr;
  Impl::Entry what{scene->seen->digest, margin, brought.formulas.get(), of, nullptr};
  {
    const std::lock_guard lock(i_->mutex);
    if (auto held = i_->find(what)) return held;
  }
  what.made = i_->make(*scene, margin, resources, brought, of);  // by two threads at once now and then: the same
  const std::lock_guard lock(i_->mutex);
  if (auto held = i_->find(what)) return held;
  if (i_->kept.size() == Impl::kKept) i_->kept.erase(i_->kept.begin());
  i_->kept.push_back(what);
  return what.made;
}

std::span<const graph::Input> Instants::formulas(const std::shared_ptr<const LitAt>& at) {
  Of& of = made_[at];
  if (!of.formulas) {
    const graph::Sized of_no_picture(b_);
    const Mark mark(*this, at);
    of.formulas = graph::formula_surfaces(b_, *at->description->scene3);
    if (std::ranges::any_of(at->description->scene3->runs, [](const auto& p) { return p.run->copied; })) {
      of.copies = view3d::add_copies(b_, *at->description, at->size[0], at->size[1], 0);
      of.formulas->push_back(graph::Input::of(*of.copies));
    }
  }
  return *of.formulas;
}

std::optional<graph::NodeRef> Instants::copies(const std::shared_ptr<const LitAt>& at) {
  formulas(at);
  return made_[at].copies;
}

graph::NodeRef Instants::surfaces(const std::shared_ptr<const LitAt>& at) {
  const auto reads = formulas(at);
  Of& of = made_[at];
  if (!of.surfaces)
    of.surfaces = within(at, [&] {
      return b_.add("engine.surfaces", {graph::Value::of(at->description->view->hash), graph::Value::of(at->description->scene3->hash), graph::Value::u32(0)},
                    {std::vector<graph::Input>(reads.begin(), reads.end())});
    });
  return *of.surfaces;
}

std::span<const shadows::CastScenes> Instants::scenes(const std::shared_ptr<const LitAt>& at) {
  formulas(at);  // its copies first
  Of& of = made_[at];
  if (!of.scenes) {
    const graph::Sized of_no_picture(b_);
    const Mark mark(*this, at);
    of.scenes.emplace();
    for (const rays::Scenes& s : at->casters) of.scenes->push_back(shadows::add_scenes(b_, s)), of.scenes->back().copies = of.copies;
  }
  return *of.scenes;
}

void Instants::give(const graph::Graph& g, std::map<ir::Hash, std::shared_ptr<const regions::FrameContext>>& others,
                    std::vector<std::shared_ptr<const loop::ResidentSet>>& residents) const {
  for (const auto& [node, at] : of_) {
    others.emplace(g.nodes()[g.resolved({node})].hash, at->context);
    if (at->residents && std::ranges::find(residents, at->residents) == residents.end()) residents.push_back(at->residents);
  }
}

}  // namespace palladion::render::source
