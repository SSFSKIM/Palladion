#include "palladion/render/source/film.h"

#include <algorithm>
#include <stdexcept>
#include <utility>

#include "palladion/render/coverage2d/on_processor.h"
#include "palladion/render/loop/mix.h"
#include "palladion/render/regions/context.h"
#include "planned.h"
#include "views.h"

namespace palladion::render::source {

namespace {
constexpr std::uint32_t kOwnScene = 1u << 31;  // beside the shot's index, where it names none (Shot::scene)
}

FilmSource::FilmSource(With with) : with_(std::move(with)) {
  if (with_.roots.ids) throw std::invalid_argument("a film's source gives no entity ids");
}

FilmSource::FilmSource(std::vector<Shot> shots, With with, std::vector<Passage> passages) : FilmSource(std::move(with)) {
  append(std::move(shots), std::move(passages));
}

std::uint32_t FilmSource::append(std::vector<Shot> shots, std::vector<Passage> passages) {
  const std::lock_guard l(m_);
  const std::size_t had = shots_.size(), all = had + shots.size();
  std::vector<std::vector<std::int64_t>> asked(shots.size());
  std::vector<std::vector<std::array<std::uint32_t, 2>>> places;
  for (Passage& p : passages) {
    if (p.before < had || p.before > all || (&p != passages.data() && p.before < (&p)[-1].before))
      throw std::invalid_argument("a film's passages stand in its order, each before a shot or after the last");
    auto& its = places.emplace_back();
    for (Mix& m : p.frames) {
      if (!m.weight || m.weight > m.of) throw std::invalid_argument("a mix weighs its second picture by more than 0 and at most 1");
      if (m.weight == m.of) m.first.reset();  // nothing of it would show
      auto& at = its.emplace_back();
      for (const int side : {0, 1}) {
        const std::optional<Mix::Frame>& shown = side ? m.second : m.first;
        if (!shown) continue;
        if (shown->shot < had || shown->shot >= all)
          throw std::invalid_argument("a mix shows shot " + std::to_string(shown->shot) + ", which did not come with it");
        at[side] = std::uint32_t(asked[shown->shot - had].size());
        asked[shown->shot - had].push_back(shown->frame);
      }
    }
  }
  std::vector<std::vector<scene::OpenedScene::Run>> runs;
  for (std::size_t i = 0; i < shots.size(); ++i) {
    const Shot& s = shots[i];
    if (!s.open || (s.frames.empty() && asked[i].empty()))
      throw std::invalid_argument(s.name + " has no frames, or no way to open it");
    runs.push_back(PackageSource::runs_of(s.frames, s.keys, s.duration));
  }

  for (const auto& its : asked) left_.push_back(std::uint32_t(its.size()));
  for (auto& its : asked) asked_.push_back(std::move(its));
  for (auto& its : places) places_.push_back(std::move(its));
  open_.resize(all);
  needed_.resize(all, ~0u);
  const auto needs = [&](std::size_t shot) { needed_[shot] = std::min(needed_[shot], std::uint32_t(lengths_.size())); };
  // `of` this call's shots and those before it.
  const auto shows = [&](std::initializer_list<std::optional<std::size_t>> of, bool mix) {
    std::vector<std::pair<std::uint32_t, bool>> now;
    for (const auto& n : of) {
      const Shot* const shot = !n ? nullptr : *n < shots_.size() ? &shots_[*n] : &shots[*n - had];
      if (shot && shot->draws_3d) now.emplace_back(shot->scene.value_or(kOwnScene | std::uint32_t(*n)), mix);
    }
    const bool fresh = std::ranges::any_of(now, [&](const auto& s) { return std::ranges::find(in_3d_, s) == in_3d_.end(); });
    if (fresh && !lengths_.empty()) starts_.push_back(std::uint32_t(lengths_.size()));
    in_3d_ = std::move(now);
  };
  const auto put = [&](Part part) { parts_.push_back(part), ends_.push_back(std::uint32_t(lengths_.size())); };
  auto passage = passages.begin();
  for (std::size_t i = had; i <= all; ++i) {
    for (; passage != passages.end() && passage->before == i; ++passage) {
      for (const Mix& m : passage->frames) {
        if (m.first) needs(m.first->shot);
        if (m.second) needs(m.second->shot);
        const auto shot = [](const std::optional<Mix::Frame>& f) { return f ? std::optional<std::size_t>(f->shot) : std::nullopt; };
        shows({shot(m.first), shot(m.second)}, m.weight < m.of);
        lengths_.push_back(1);
      }
      passages_.push_back(std::move(*passage));
      put({true, std::uint32_t(passages_.size() - 1)});
    }
    if (i == all) break;
    const auto& its = runs[i - had];
    if (!its.empty()) needs(i), shows({i}, false);
    shots_.push_back(std::move(shots[i - had]));
    for (const auto& run : its) lengths_.push_back(std::uint32_t(run.length));
    left_[i] += std::uint32_t(its.size());
    put({false, std::uint32_t(i)});
  }
  return std::uint32_t(lengths_.size());
}

FilmSource::~FilmSource() = default;  // a future of std::async's waits for its thread

std::uint32_t FilmSource::positions() const {
  const std::lock_guard l(m_);
  return std::uint32_t(lengths_.size());
}

std::vector<std::uint32_t> FilmSource::starts() const {
  const std::lock_guard l(m_);
  return starts_;
}

std::uint32_t FilmSource::frames(std::uint32_t stream, std::uint32_t pos) const {
  const std::lock_guard l(m_);
  return stream == 0 && pos < lengths_.size() ? lengths_[pos] : 1;
}

FilmSource::At FilmSource::at(std::uint32_t pos) const {
  const std::size_t part = std::size_t(std::ranges::upper_bound(ends_, pos) - ends_.begin());
  return {parts_[part], pos - (part ? ends_[part - 1] : 0)};
}

std::size_t FilmSource::shot_at(std::uint32_t pos) const {
  const std::lock_guard l(m_);
  const At a = at(pos);
  if (!a.part.passage) return a.part.index;
  const Passage& p = passages_[a.part.index];
  const Mix& m = p.frames[a.place];
  if (m.first || m.second) return (m.first ? m.first : m.second)->shot;
  return shots_.empty() ? 0 : std::min<std::size_t>(p.before, shots_.size() - 1);
}

FilmSource::Opened FilmSource::open(const Shot& s, const std::vector<std::int64_t>& asked) const {
  const std::shared_ptr<SceneWorkers> workers = s.open();
  if (!workers || workers->scene->duration() != s.duration)
    throw std::runtime_error("its package is not the one that its " + std::to_string(s.duration) + " frames were planned from");
  // What its two sources keep is one, where the caller keeps nothing.
  OverlayStores kept = with_.kept.outlines || asked.empty() ? with_.kept : OverlayStores::make();
  kept.refused = with_.kept.refused;
  const auto in_steps = with_.in_steps ? std::make_shared<InSteps>(with_.in_steps, s.name) : nullptr;
  const auto source = [&](const std::vector<std::int64_t>& frames, Positions positions, std::span<const ir::Hash> keys, std::uint32_t beside) {
    return frames.empty() ? nullptr
                          : std::make_shared<PackageSource>(workers, frames, with_.registry, with_.preset, with_.store, with_.roots,
                                                            ViewBounds::Whole, positions, keys, kept, plans_, with_.flat, with_.whose, in_steps, beside);
  };
  return {source(s.frames, Positions::Runs, s.keys, 1), source(asked, Positions::Frames, {}, 2)};  // two shots in one frame of a passage share the device
}

FilmSource::Opening FilmSource::opening(std::size_t shot) {
  if (!open_[shot].valid())
    open_[shot] = std::async(std::launch::async, [this, &s = shots_[shot], &asked = asked_[shot]] { return open(s, asked); }).share();
  return open_[shot];
}

void FilmSource::open_ahead(std::uint32_t pos, std::size_t next) {
  // One that is let go already has nothing left to describe.
  for (const std::size_t end = std::min(shots_.size(), next + with_.shots); next < end; ++next)
    if (left_[next] && needed_[next] <= pos + with_.ahead) opening(next);
}

std::shared_ptr<loop::Described> FilmSource::frame_of(std::size_t shot, bool mixed, std::uint32_t place, std::uint32_t pos) {
  Opening source;
  const Shot* s = nullptr;
  {
    std::lock_guard l(m_);
    s = &shots_[shot];
    source = opening(shot);
    open_ahead(pos, shot + 1);
  }
  auto out = std::make_shared<loop::Described>();
  try {
    const Opened& opened = source.get();
    *out = *(mixed ? opened.mixed : opened.own)->describe(0, place);
  } catch (const std::exception& e) {
    out->refusal = e.what();
    out->fault = true;  // a package that does not open is nobody's to draw
  }
  if (const std::string& name = s->name; !name.empty()) {
    out->name = name + ", " + out->name;
    if (!out->refusal.empty()) out->refusal = name + ": " + out->refusal;
  }
  Opening gone;  // closed outside the lock, and by whoever describes a frame of it last
  std::lock_guard l(m_);
  if (left_[shot] && --left_[shot] == 0) gone = std::exchange(open_[shot], {});
  return out;
}

std::shared_ptr<loop::Described> FilmSource::mixed(const Passage& p, const std::array<std::uint32_t, 2>& places, std::uint32_t place,
                                                   std::uint32_t pos) {
  const Mix& m = p.frames[place];
  if (m.second && !m.first && m.weight == m.of) return frame_of(m.second->shot, true, places[1], pos);  // it is all that shows
  auto out = std::make_shared<loop::Described>();
  // The shots' own pictures, whole, each a context of its own; the mix over them, and the outputs over that.
  graph::GraphBuilder b(*with_.registry);
  std::array<graph::Input, 2> pictures{graph::Input::absent(), graph::Input::absent()};
  std::vector<std::shared_ptr<const loop::ResidentSet>> residents;
  std::vector<bool> flat;  // by context: nothing of it is in 3D
  for (const int side : {0, 1}) {
    const std::optional<Mix::Frame>& shown = side ? m.second : m.first;
    if (!shown) continue;
    const auto frame = frame_of(shown->shot, true, places[side], pos);
    out->name += (out->name.empty() ? "" : " and ") + frame->name;
    if (!frame->refusal.empty()) {
      if (out->refusal.empty()) out->refusal = frame->refusal, out->fault = frame->fault;
      continue;  // the second is described all the same: its shot is let go of after its last frame
    }
    const std::size_t first = std::max(out->contexts.size(), out->neighbours.size());  // a frame beside the first's may show more views than it
    out->contexts.resize(first);
    pictures[side] = graph::Input::of(b.graft(*frame->graph, std::uint32_t(first)));
    out->contexts.insert(out->contexts.end(), frame->contexts.begin(), frame->contexts.end());  // its own, and those of the views in it
    flat.resize(out->contexts.size(), frame->preset != nullptr);
    out->neighbours.resize(first + std::max(frame->contexts.size(), frame->neighbours.size()));  // of its own alone
    std::ranges::copy(frame->neighbours, out->neighbours.begin() + std::ptrdiff_t(first));
    // By the nodes' hashes, which a graft keeps; a node that both have is one, made from either's.
    out->others.insert(frame->others.begin(), frame->others.end());
    // Two pictures are sized as a pair. Their views are drawn in turn, and the pool of see-through layers is one memory for
    // both only where it has one size: so both take the larger need, which is no size for either shot alone.
    if (out->sizedAs != frame->sizedAs) out->sizedAs += (out->sizedAs.empty() ? "" : "\n") + frame->sizedAs;
    residents.push_back(frame->residents);
  }
  if (!out->refusal.empty()) return out;
  if (residents.size() > 1) out->residents = with_.store->join(residents);
  else if (!residents.empty()) out->residents = residents[0];
  if (!m.first || !m.second) out->name += out->name.empty() ? "a passage's colour" : ", mixed with a colour";
  if (!m.first && !m.second) {
    std::lock_guard l(m_);
    open_ahead(pos, p.before);
  }
  const std::uint32_t whole = !m.first && !m.second;  // the colour alone, whatever its weight
  const graph::NodeRef mix = b.add(loop::kMix, loop::mix_params(whole ? 1 : m.weight, whole ? 1 : m.of, m.first && m.second ? std::array<float, 3>{} : m.colour),
                                   {{pictures[0]}, {pictures[1]}});
  b.picture(mix);
  graph::add_roots(b, mix, with_.roots);
  if (out->contexts.size() == 2)
    if (const auto& a = out->contexts[0]->producers.on_processor, &b = out->contexts[1]->producers.on_processor; a && b) b->of_one_frame_with(*a);
  // One preset for both pictures. A flat one beside one in 3D is still through the shutter, as it is in a job of steps.
  const std::size_t shown = out->contexts.size();
  if (with_.flat && std::size_t(std::ranges::count(flat, true)) == shown) out->preset = with_.flat;
  for (std::size_t i = 0; i < shown && !out->preset; ++i)
    if (flat[i] && out->contexts[i]) out->contexts[i] = through_shutter(out->contexts[i], *with_.preset->table.settings);
  out->refusal = plan_into(*out, b.build(), *plans_, out->preset ? *out->preset : *with_.preset, *with_.registry);
  if (!out->refusal.empty()) out->refusal = out->name + ": " + out->refusal;
  return out;
}

std::shared_ptr<const loop::Described> FilmSource::describe(std::uint32_t stream, std::uint32_t pos) {
  At a;
  const Passage* passage = nullptr;
  std::array<std::uint32_t, 2> places = {};
  {
    std::lock_guard l(m_);
    if (stream != 0 || pos >= lengths_.size()) {
      auto none = std::make_shared<loop::Described>();
      none->refusal = "no frame of the film at stream " + std::to_string(stream) + ", position " + std::to_string(pos);
      return none;
    }
    a = at(pos);
    if (a.part.passage) passage = &passages_[a.part.index], places = places_[a.part.index][a.place];
  }
  return passage ? mixed(*passage, places, a.place, pos) : frame_of(a.part.index, false, a.place, pos);
}

}  // namespace palladion::render::source
