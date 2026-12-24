#include "palladion/render/source/film.h"

#include <algorithm>
#include <stdexcept>
#include <utility>

#include "palladion/render/loop/mix.h"
#include "palladion/render/regions/context.h"
#include "planned.h"

namespace palladion::render::source {

FilmSource::FilmSource(std::vector<Shot> shots, With with, std::vector<Passage> passages)
    : shots_(std::move(shots)), with_(std::move(with)), passages_(std::move(passages)) {
  if (with_.roots.ids) throw std::invalid_argument("a film's source gives no entity ids");
  asked_.resize(shots_.size());
  left_.resize(shots_.size());
  open_.resize(shots_.size());
  for (Passage& p : passages_) {
    if (p.before > shots_.size() || (&p != passages_.data() && p.before < (&p)[-1].before))
      throw std::invalid_argument("a film's passages stand in its order, each before a shot or after the last");
    auto& places = places_.emplace_back();
    for (Mix& m : p.frames) {
      if (!m.weight || m.weight > m.of) throw std::invalid_argument("a mix weighs its second picture by more than 0 and at most 1");
      if (m.weight == m.of) m.first.reset();  // nothing of it would show
      auto& at = places.emplace_back();
      for (const int side : {0, 1}) {
        const std::optional<Mix::Frame>& shown = side ? m.second : m.first;
        if (!shown) continue;
        if (shown->shot >= shots_.size()) throw std::invalid_argument("a mix shows shot " + std::to_string(shown->shot) + ", which the film has not");
        at[side] = std::uint32_t(asked_[shown->shot].size());
        asked_[shown->shot].push_back(shown->frame), ++left_[shown->shot];
      }
    }
  }
  needed_.assign(shots_.size(), ~0u);
  const auto needs = [&](std::size_t shot) { needed_[shot] = std::min(needed_[shot], std::uint32_t(lengths_.size())); };
  // The shots in 3D that the last position showed, each as a whole frame or in a mix.
  std::vector<std::pair<std::size_t, bool>> in_3d;
  const auto shows = [&](std::initializer_list<std::optional<std::size_t>> of, bool mix) {
    std::vector<std::pair<std::size_t, bool>> now;
    for (const auto& shot : of)
      if (shot && shots_[*shot].draws_3d) now.emplace_back(*shot, mix);
    const bool fresh = std::ranges::any_of(now, [&](const auto& s) { return std::ranges::find(in_3d, s) == in_3d.end(); });
    if (fresh && !lengths_.empty()) starts_.push_back(std::uint32_t(lengths_.size()));
    in_3d = std::move(now);
  };
  auto passage = passages_.begin();
  const auto put = [&](Part part) { parts_.push_back(part), ends_.push_back(std::uint32_t(lengths_.size())); };
  for (std::size_t i = 0; i <= shots_.size(); ++i) {
    for (; passage != passages_.end() && passage->before == i; ++passage) {
      for (const Mix& m : passage->frames) {
        if (m.first) needs(m.first->shot);
        if (m.second) needs(m.second->shot);
        const auto shot = [](const std::optional<Mix::Frame>& f) { return f ? std::optional<std::size_t>(f->shot) : std::nullopt; };
        shows({shot(m.first), shot(m.second)}, m.weight < m.of);
        lengths_.push_back(1);
      }
      put({true, std::uint32_t(passage - passages_.begin())});
    }
    if (i == shots_.size()) break;
    const Shot& s = shots_[i];
    if (!s.open || (s.frames.empty() && asked_[i].empty()))
      throw std::invalid_argument(s.name + " has no frames, or no way to open it");
    const auto runs = PackageSource::runs_of(s.frames, s.keys, s.duration);
    if (!runs.empty()) needs(i), shows({i}, false);
    for (const auto& run : runs) lengths_.push_back(std::uint32_t(run.length));
    left_[i] += std::uint32_t(runs.size());
    put({false, std::uint32_t(i)});
  }
}

FilmSource::~FilmSource() = default;  // a future of std::async's waits for its thread

std::uint32_t FilmSource::frames(std::uint32_t stream, std::uint32_t pos) const {
  return stream == 0 && pos < lengths_.size() ? lengths_[pos] : 1;
}

FilmSource::At FilmSource::at(std::uint32_t pos) const {
  const std::size_t part = std::size_t(std::ranges::upper_bound(ends_, pos) - ends_.begin());
  return {parts_[part], pos - (part ? ends_[part - 1] : 0)};
}

std::size_t FilmSource::shot_at(std::uint32_t pos) const {
  const At a = at(pos);
  if (!a.part.passage) return a.part.index;
  const Passage& p = passages_[a.part.index];
  const Mix& m = p.frames[a.place];
  if (m.first || m.second) return (m.first ? m.first : m.second)->shot;
  return shots_.empty() ? 0 : std::min<std::size_t>(p.before, shots_.size() - 1);
}

FilmSource::Opened FilmSource::open(std::size_t shot) const {
  const Shot& s = shots_[shot];
  const std::shared_ptr<SceneWorkers> workers = s.open();
  if (!workers || workers->scene->duration() != s.duration)
    throw std::runtime_error("its package is not the one that its " + std::to_string(s.duration) + " frames were planned from");
  // What its two sources keep is one, where the caller keeps nothing.
  const OverlayStores kept = with_.kept.outlines || asked_[shot].empty() ? with_.kept : OverlayStores::make();
  const auto source = [&](const std::vector<std::int64_t>& frames, Positions positions, std::span<const ir::Hash> keys) {
    return frames.empty() ? nullptr
                          : std::make_shared<PackageSource>(workers, frames, with_.registry, with_.preset, with_.store, with_.roots,
                                                            ViewBounds::Whole, positions, keys, kept, plans_, with_.flat, with_.whose);
  };
  return {source(s.frames, Positions::Runs, s.keys), source(asked_[shot], Positions::Frames, {})};
}

FilmSource::Opening FilmSource::opening(std::size_t shot) {
  if (!open_[shot].valid()) open_[shot] = std::async(std::launch::async, [this, shot] { return open(shot); }).share();
  return open_[shot];
}

void FilmSource::open_ahead(std::uint32_t pos, std::size_t next) {
  // One that is let go already has nothing left to describe.
  for (const std::size_t end = std::min(shots_.size(), next + with_.shots); next < end; ++next)
    if (left_[next] && needed_[next] <= pos + with_.ahead) opening(next);
}

std::shared_ptr<loop::Described> FilmSource::frame_of(std::size_t shot, bool mixed, std::uint32_t place, std::uint32_t pos) {
  Opening source;
  {
    std::lock_guard l(m_);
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
  if (const std::string& name = shots_[shot].name; !name.empty()) {
    out->name = name + ", " + out->name;
    if (!out->refusal.empty()) out->refusal = name + ": " + out->refusal;
  }
  Opening gone;  // closed outside the lock, and by whoever describes a frame of it last
  std::lock_guard l(m_);
  if (left_[shot] && --left_[shot] == 0) gone = std::exchange(open_[shot], {});
  return out;
}

std::shared_ptr<loop::Described> FilmSource::mixed(const Passage& p, std::uint32_t place, std::uint32_t pos) {
  const Mix& m = p.frames[place];
  const auto& places = places_[std::size_t(&p - passages_.data())][place];
  if (m.second && !m.first && m.weight == m.of) return frame_of(m.second->shot, true, places[1], pos);  // it is all that shows
  auto out = std::make_shared<loop::Described>();
  // The shots' own pictures, whole, each a context of its own; the mix over them, and the outputs over that.
  graph::GraphBuilder b(*with_.registry);
  std::array<graph::Input, 2> pictures{graph::Input::absent(), graph::Input::absent()};
  std::vector<std::shared_ptr<const loop::ResidentSet>> residents;
  std::array<bool, 2> flat{};  // by context: nothing of it is in 3D
  for (const int side : {0, 1}) {
    const std::optional<Mix::Frame>& shown = side ? m.second : m.first;
    if (!shown) continue;
    const auto frame = frame_of(shown->shot, true, places[side], pos);
    out->name += (out->name.empty() ? "" : " and ") + frame->name;
    if (!frame->refusal.empty()) {
      if (out->refusal.empty()) out->refusal = frame->refusal, out->fault = frame->fault;
      continue;  // the second is described all the same: its shot is let go of after its last frame
    }
    pictures[side] = graph::Input::of(b.graft(*frame->graph, std::uint32_t(out->contexts.size())));
    flat[out->contexts.size()] = frame->preset != nullptr;
    out->contexts.push_back(frame->contexts.at(0));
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
  // One preset for both pictures. A flat one beside one in 3D is still through the shutter, as it is in a job of steps.
  const std::size_t shown = out->contexts.size();
  if (with_.flat && std::size_t(std::ranges::count(flat, true)) == shown) out->preset = with_.flat;
  for (std::size_t i = 0; i < shown && !out->preset; ++i)
    if (const regions::FrameContext& c = *out->contexts[i]; flat[i])
      out->contexts[i] = std::make_shared<const regions::FrameContext>(c.description, *with_.preset->table.settings, c.resources,
                                                                       c.producers, regions::Footprint{}, true);
  out->refusal = plan_into(*out, b.build(), *plans_, out->preset ? *out->preset : *with_.preset, *with_.registry);
  if (!out->refusal.empty()) out->refusal = out->name + ": " + out->refusal;
  return out;
}

std::shared_ptr<const loop::Described> FilmSource::describe(std::uint32_t stream, std::uint32_t pos) {
  if (stream != 0 || pos >= positions()) {
    auto none = std::make_shared<loop::Described>();
    none->refusal = "no frame of the film at stream " + std::to_string(stream) + ", position " + std::to_string(pos);
    return none;
  }
  const At a = at(pos);
  return a.part.passage ? mixed(passages_[a.part.index], a.place, pos) : frame_of(a.part.index, false, a.place, pos);
}

}  // namespace palladion::render::source
