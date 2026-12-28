#include "palladion/render/view3d/view.h"
#include "palladion/render/view3d/copies.h"

#include <algorithm>
#include <array>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstring>
#include <span>
#include <limits>
#include <numeric>
#include <optional>
#include <stdexcept>
#include <unordered_map>
#include <utility>

#include "palladion/graph/forms.h"
#include "palladion/graph/graph.h"
#include "palladion/graph/preset.h"
#include "palladion/render/exprnodes/form.h"
#include "palladion/render/shapes/faces.h"
#include "palladion/render/regions/counters.h"
#include "palladion/render/pictures/map.h"
#include "palladion/render/pictures/pictures.h"
#include "palladion/render/regions/worker.h"
#include "edge_step.h"
#include "id_step.h"
#include "images_step.h"
#include "palladion/render/coverage2d/layer.h"
#include "lit_step.h"
#include "tile_step.h"
#include "light_step.h"
#include "palladion/render/view3d/abi.h"
#include "palladion/render/view3d/sent_grid.h"
#include "palladion/render/view3d/air.h"
#include "palladion/render/view3d/bodies.h"
#include "palladion/render/view3d/lines.h"
#include "palladion/render/view3d/lines_halo.h"
#include "palladion/render/view3d/solids.h"
#include "palladion/render/view3d/lit.h"
#include "palladion/render/view3d/raster_step.h"
#include "palladion/render/view3d/shutter.h"
#include "palladion/render/view3d/surfaces.h"
#include "palladion/shaders/pld_view3d_exact_shaders.h"
#include "palladion/shaders/pld_view3d_shaders.h"
#include "palladion/scene/stop_colours.h"
#include "glass_step.h"
#include "pool_bounds.h"

namespace palladion::render::view3d {

namespace {
const scene::Scene3& scene_of(const std::shared_ptr<const scene::FrameDescription>& d) {
  if (!d || !d->view || !d->scene3) throw std::invalid_argument("view3d: missing frame");
  return *d->scene3;
}
std::vector<ir::Hash> named_meshes(const scene::Scene3& s) {
  std::vector<ir::Hash> named;
  for (const auto& placed : s.runs) named.insert(named.end(), placed.run->meshes.begin(), placed.run->meshes.end());
  std::ranges::sort(named);
  named.erase(std::ranges::unique(named).begin(), named.end());
  return named;
}
std::uint64_t word(const ir::Hash& h) {
  std::uint64_t w;
  std::memcpy(&w, h.bytes.data(), sizeof w);
  return w;
}
}  // namespace

std::vector<ir::Hash> coarser_meshes(const scene::Scene3& s, std::uint32_t picture_height) {
  std::vector<ir::Hash> out;
  for (const auto& placed : s.runs)
    if (picture_height && placed.run->copied)
      for (const scene::Draw3& d : placed.run->draws)
        if (scene::coarsens(d)) out.push_back(d.mesh);
  std::ranges::sort(out);
  out.erase(std::ranges::unique(out).begin(), out.end());
  return out;
}

std::shared_ptr<const DrawSet> DrawSet::of(const scene::Scene3& s, std::uint32_t steps3d, const loop::ResidentSet* residents) {
  auto out = std::make_shared<DrawSet>();
  const auto list = std::make_shared<const DrawList>(DrawList::of(s, steps3d));
  out->list = list;
  if (list->runs.size() + 1 > abi::kMostRuns) throw std::invalid_argument("view3d: more than " + std::to_string(abi::kMostRuns) + " runs of draws");
  struct Hashed {
    std::size_t operator()(const ir::Hash& h) const { return word(h); }
  };
  std::unordered_map<ir::Hash, std::uint32_t, Hashed> which;
  if (const auto named = named_meshes(s); !named.empty()) {
    std::unordered_map<ir::Hash, std::uint32_t, Hashed> places;
    for (std::uint32_t p = 0, n = residents ? std::uint32_t(residents->size()) : 0; p < n; ++p)
      if (residents->layout(p).texture.format == gpu::Format::Undefined) places.emplace(residents->key(p).content, p);
    which.reserve(named.size()), out->meshes.reserve(named.size());
    for (const ir::Hash& name : named) {
      const auto at = places.find(name);
      if (at == places.end()) throw std::invalid_argument("view3d: mesh " + name.hex() + " is none of the frame's");
      which.emplace(name, std::uint32_t(out->meshes.size()));
      out->meshes.push_back({name, packed_mesh(residents->layout(at->second))});
    }
  }
  out->mesh_of.assign(s.draw_count, kFormula);
  s.each_draw([&](std::uint32_t i, const scene::Draw3& draw) {
    if (draw.kind == scene::Draw3::Kind::Mesh) out->mesh_of[i] = which.at(draw.mesh);
  });
  std::vector<std::pair<std::uint32_t, std::uint32_t>> triangles;
  triangles.reserve(list->order.size());
  for (const std::uint32_t draw : list->order) triangles.emplace_back(draw, out->index_count(draw) / 3);
  std::vector<std::pair<std::uint32_t, std::uint32_t>> copied;
  for (const DrawList::Copied& c : list->copied) copied.emplace_back(out->index_count(c.draw) / 3, c.rows);
  const TriangleIds& ids = out->ids = number_triangles(triangles, s.draw_count, copied);

  std::vector<std::uint32_t> run_of(s.draw_count);
  for (std::uint32_t r = 0; r < s.runs.size(); ++r) std::fill_n(run_of.begin() + s.runs[r].first, s.runs[r].run->draws.size(), r);
  std::vector<abi::Chunk>& chunks = out->chunks;
  chunks.reserve(ids.chunks);
  const std::array starts{list->fading, list->films, list->glass, list->films_end, list->clear, list->others, list->other_films};
  std::size_t part = 0;
  for (std::uint32_t k = 0; k < list->order.size(); ++k) {
    for (; part < starts.size() && k == starts[part]; ++part) out->parts[1 + part] = std::uint32_t(chunks.size());
    const std::uint32_t draw = list->order[k], run = run_of[draw] << abi::kRunFrom | list->flags[draw];
    abi::Chunk chunk{draw, draw, run, run, 0, 0, 0, 0};
    if (const auto at = std::uint32_t(chunks.size()), n = std::uint32_t((triangles[k].second + (std::uint64_t(1) << ids.bits) - 1) >> ids.bits); n && list->images(draw) != DrawList::Images::None) {
      auto& all = out->imaged;
      if (all.empty() || all.back().chunks.first + all.back().chunks.count != at || all.back().images != list->images(draw)) all.push_back({{at, 0}, list->images(draw)});
      all.back().chunks.count += n;
    }
    if (const auto at = std::uint32_t(chunks.size()), n = std::uint32_t((triangles[k].second + (std::uint64_t(1) << ids.bits) - 1) >> ids.bits); n && (list->flags[draw] & kFlagDoubleSided)) {
      if (auto& all = out->two_sided; !all.empty() && all.back().first + all.back().count == at) all.back().count += n;
      else all.push_back({at, n});
    }
    const auto* surface = list->surface(draw);
    chunk.mesh = surface ? std::uint32_t(out->meshes.size() + (surface - list->surfaces.data())) : out->mesh_of[draw];
    for (std::uint64_t t = 0, n = triangles[k].second; t < n; t += std::uint64_t(1) << ids.bits) {
      chunk.triangles = std::uint32_t(std::min(n - t, std::uint64_t(1) << ids.bits));
      chunks.push_back(chunk);
      chunk.indices += std::uint32_t(3) << ids.bits;
    }
  }
  for (; part <= starts.size(); ++part) out->parts[1 + part] = std::uint32_t(chunks.size());
  const auto bytes = std::as_bytes(std::span(chunks));
  out->name = ir::blake3({reinterpret_cast<const std::uint8_t*>(bytes.data()), bytes.size()});
  return out;
}

namespace {
// What is kept on the device of the scene itself: the chunks of a DrawSet, and runs that hold still, each its looks and
// then its places.
const std::string kChunksLayout = "view3d.chunks", kRunLayout = "view3d.run";
class ChunkLoader final : public loop::ResidentLoader {
 public:
  explicit ChunkLoader(std::shared_ptr<const DrawSet> set) : set_(std::move(set)) {}
  loop::ResidentLayout measure(const ir::Hash&) const override {
    loop::ResidentLayout out;
    out.bytes = std::as_bytes(std::span(set_->chunks)).size();
    return out;
  }
  void write(const ir::Hash&, const loop::ResidentLayout&, std::span<std::byte> to) const override { std::ranges::copy(std::as_bytes(std::span(set_->chunks)), to.begin()); }

 private:
  const std::shared_ptr<const DrawSet> set_;
};
struct ByName {
  std::size_t operator()(const ir::Hash& h) const { return word(h); }
};
class RunLoader final : public loop::ResidentLoader {
 public:
  void add(std::shared_ptr<const scene::Run3> run) { runs_.emplace(run->hash, std::move(run)); }
  loop::ResidentLayout measure(const ir::Hash& id) const override {
    loop::ResidentLayout out;
    out.bytes = runs_.at(id)->draws.size() * (sizeof(abi::Look) + sizeof(abi::Place));
    return out;
  }
  void write(const ir::Hash& id, const loop::ResidentLayout&, std::span<std::byte> dst) const override {
    std::byte* to = dst.data();
    const auto put = [&](const auto& x) { std::memcpy(to, &x, sizeof x), to += sizeof x; };
    for (const scene::Draw3& d : runs_.at(id)->draws) put(look_of(d));
    for (const scene::Draw3& d : runs_.at(id)->draws) put(place_of(d.model.front()));
  }

 private:
  std::unordered_map<ir::Hash, std::shared_ptr<const scene::Run3>, ByName> runs_;
};
// Whether a run's looks say all of its draws' (prepare.h, look_of).
bool looks_whole(const scene::Run3& r) { return !r.coloured && !r.images && !r.cut; }
// scene::Run3::serial of a run whose places hold, which can be kept; 0 of any other. Its shaders' numbers are none of its looks.
std::uint64_t still(const scene::Run3& r) { return r.places == 1 ? r.serial : 0; }

// What of a set is found by what it is: a texture, or a mesh's faces.
void find_place(Residence& r, std::uint32_t p) {
  const loop::ResidentKey& key = r.residents->key(p);
  if (r.residents->layout(p).texture.format != gpu::Format::Undefined) r.textures.emplace(std::pair{key.layout, key.content}, p);
  else if (key.layout == shapes::kFacesLayout) r.faces.emplace(key.content, p);
}
// Where everything is in `residents`, which was asked for the meshes and then for `also` contents.
void find_places(Residence& r, std::size_t also) {
  r.first_also = r.set->meshes.size(), r.also = also;
  std::map<ir::Hash, std::uint32_t> of;  // asked for in two parts, each in the names' order
  for (std::size_t i = 0; i < r.first_also; ++i) of.emplace(r.residents->key(r.residents->place(i)).content, r.residents->place(i));
  for (const DrawSet::Mesh& m : r.set->meshes) r.meshes.push_back(of.at(m.name));
  for (std::size_t i = r.first_also; i < r.first_also + also; ++i) find_place(r, r.residents->place(i));
}
std::size_t contents_of(std::span<const loop::ResidentRequest> asked) {
  std::size_t n = 0;
  for (const auto& r : asked) n += r.contents.size();
  return n;
}
std::shared_ptr<const loop::ResidentSet> request(loop::ResidentStore& store, std::vector<ir::Hash> meshes, const ResourceFn& resources,
                                                 std::vector<loop::ResidentRequest> also, const std::vector<ir::Hash>& coarser) {
  if (!coarser.empty()) {
    std::erase_if(meshes, [&](const ir::Hash& m) { return std::ranges::binary_search(coarser, m); });
    also.insert(also.begin(), rung_request(coarser, resources));
  }
  if (!meshes.empty()) return resident_meshes(store, std::move(meshes), resources, std::move(also));
  return also.empty() ? nullptr : store.request(also);
}
std::shared_ptr<Residence> residence_of(const scene::Scene3& s, std::uint32_t steps3d, const ResourceFn& resources, loop::ResidentStore& store,
                                        std::vector<loop::ResidentRequest> also, std::uint32_t picture_height) {
  auto out = std::make_shared<Residence>();
  const std::size_t more = contents_of(also);
  out->coarser = coarser_meshes(s, picture_height);
  out->residents = request(store, named_meshes(s), resources, std::move(also), out->coarser);
  out->set = DrawSet::of(s, steps3d, out->residents.get());
  find_places(*out, more);
  return out;
}
}  // namespace

std::shared_ptr<const Residence> Residence::in(std::shared_ptr<const loop::ResidentSet> residents, std::shared_ptr<const DrawSet> set) {
  auto out = std::make_shared<Residence>();
  out->residents = std::move(residents), out->set = std::move(set);
  const std::uint32_t there = out->residents ? std::uint32_t(out->residents->size()) : 0;
  std::unordered_map<ir::Hash, std::uint32_t, ByName> places;
  for (std::uint32_t p = 0; p < there; ++p) {
    if (out->residents->layout(p).texture.format == gpu::Format::Undefined && out->residents->key(p).layout != shapes::kFacesLayout) places.emplace(out->residents->key(p).content, p);
    find_place(*out, p);
  }
  for (const DrawSet::Mesh& m : out->set->meshes) out->meshes.push_back(places.at(m.name));
  out->first_also = out->meshes.size();
  return out;
}

std::shared_ptr<const Residence> DrawSets::of(const scene::Scene3& s, std::uint32_t steps3d, const ResourceFn& resources, loop::ResidentStore& store,
                                              std::vector<loop::ResidentRequest> also, std::uint32_t picture_height) {
  const std::vector<ir::Hash> coarser = coarser_meshes(s, picture_height);
  const auto surfaces = DrawList::surfaces_of(s, steps3d);
  std::vector<std::shared_ptr<const Kept>> kept;
  {
    std::lock_guard l(m_);
    kept = kept_;
  }
  std::shared_ptr<const Kept> found;
  for (auto it = kept.rbegin(); it != kept.rend() && !found; ++it) {
    const DrawList& list = *(*it)->residence->set->list;
    if (list.meshes.size() != s.draw_count || list.surfaces != surfaces || list.films_taken != DrawList::takes_films(s) || list.lines != !s.lines.empty() || (*it)->residence->coarser != coarser) continue;
    if (!std::ranges::equal(list.runs, s.runs, {}, {}, &scene::Scene3::Placed::first)) continue;
    if (!std::ranges::equal((*it)->also, also, [](const loop::ResidentRequest& a, const loop::ResidentRequest& b) {
          return a.version == b.version && a.usage == b.usage && a.layout == b.layout && a.contents == b.contents;
        }))
      continue;
    bool same = true;
    for (std::size_t r = 0; same && r < s.runs.size(); ++r) {
      const scene::Run3& run = *s.runs[r].run;
      same = (still(run) && still(run) == (*it)->serials[r]) || list.holds(s.runs[r].first, run.draws);
    }
    if (same) found = *it;
  }
  std::vector<std::uint64_t> serials;
  serials.reserve(s.runs.size());
  for (const auto& p : s.runs) serials.push_back(still(*p.run));
  // What a second frame reads goes to the device, the chunks and the runs that both have, once that is worth a set of its own.
  std::uint64_t unkept = 0;
  if (found) {
    if (found->residence->chunks == Residence::kNowhere) unkept += found->residence->set->chunks.size() * sizeof(abi::Chunk);
    for (std::size_t r = 0; r < serials.size(); ++r)
      if (serials[r] && serials[r] == found->serials[r] && (found->residence->runs.empty() || found->residence->runs[r].serial != serials[r]))
        unkept += s.runs[r].run->draws.size() * (sizeof(abi::Look) + sizeof(abi::Place));
  }
  const bool asks = unkept >= kWorthKeeping;
  if (found && !asks && found == kept.back() && found->serials == serials) return found->residence;

  auto now = std::make_shared<Kept>();
  if (!found) {
    now->residence = residence_of(s, steps3d, resources, store, also, picture_height);
  } else if (!asks) {
    now->residence = found->residence;
  } else {
    auto made = std::make_shared<Residence>();
    made->set = found->residence->set, made->coarser = coarser;
    std::vector<ir::Hash> meshes;
    for (const DrawSet::Mesh& m : made->set->meshes) meshes.push_back(m.name);
    auto all = also;
    const std::size_t more = contents_of(also), chunks = meshes.size() + more;
    if (!made->set->chunks.empty()) all.push_back({kChunksLayout, 1, gpu::ResidentUsage::Bytes, {made->set->name}, std::make_shared<ChunkLoader>(made->set)});
    const auto loader = std::make_shared<RunLoader>();
    loop::ResidentRequest runs{kRunLayout, 1, gpu::ResidentUsage::Bytes, {}, loader};
    made->runs.resize(s.runs.size());
    for (std::size_t r = 0; r < s.runs.size(); ++r) {
      const std::uint64_t there = found->residence->runs.empty() ? 0 : found->residence->runs[r].serial;
      if (!serials[r] || (serials[r] != found->serials[r] && serials[r] != there)) continue;
      loader->add(s.runs[r].run);
      made->runs[r] = {serials[r], std::uint32_t(runs.contents.size()), std::ranges::any_of(s.runs[r].run->draws, [](const scene::Draw3& d) { return place_of(d.model.front()).word & abi::kMirrors; })};
      runs.contents.push_back(s.runs[r].run->hash);
    }
    const std::size_t first = chunks + !made->set->chunks.empty();
    if (!runs.contents.empty()) all.push_back(std::move(runs));
    made->residents = request(store, std::move(meshes), resources, std::move(all), coarser);
    find_places(*made, more);
    if (!made->set->chunks.empty()) made->chunks = made->residents->place(chunks);
    for (Residence::Run& r : made->runs)
      if (r.serial) r.place = made->residents->place(first + r.place);
    now->residence = std::move(made);
  }
  for (auto& r : also) r.loader = nullptr;  // the residents have it
  now->also = std::move(also), now->serials = std::move(serials);
  std::lock_guard l(m_);
  std::erase_if(kept_, [&](const auto& k) { return k == found || k->residence == now->residence; });
  if (kept_.size() == most_) kept_.erase(kept_.begin());
  kept_.push_back(now);
  return now->residence;
}

namespace {
using ImageRead = std::pair<pictures::Kind, std::uint8_t>;  // how an image is read, and of a Cut the least alpha
ImageRead read_as(const scene::Draw3& d, const scene::SurfaceMap& m) {
  using M = schema::SurfaceMapKind;
  if (scene::shows_sky(d)) return {pictures::Kind::Light, 0};
  if (m.kind == M::Cut) return {pictures::Kind::Cut, least_alpha(d.cut)};
  return {m.kind == M::Color || m.kind == M::Emission || m.kind == M::Sheen ? pictures::Kind::Color : m.kind == M::Normal || m.kind == M::CoatNormal ? pictures::Kind::Normals : pictures::Kind::Numbers, std::uint8_t(0)};
}
const ImageRead kColourRead{pictures::Kind::Color, std::uint8_t(0)};  // as what is painted onto a surface has its image
std::vector<pictures::Cap> caps_of(const scene::SkyPicture& p) {
  std::vector<pictures::Cap> out;
  for (const auto& c : p.caps) out.push_back({{c.direction[0], c.direction[1], c.direction[2]}, c.half_angle, c.level});
  return out;
}
// `also`, which has the faces of samples with their own, and after it those of its other meshes whose points are data over time, and what the images on the scene's surfaces are read
// from: by how they are, each once and in order.
std::vector<loop::ResidentRequest> with_content(const scene::Scene3& s, const ResourceFn& resources, std::vector<loop::ResidentRequest> also) {
  if (auto faces = shapes::faces_named(s, shapes::Named::Lasting); !faces.empty()) also.push_back(shapes::faces_request(std::move(faces), resources, nullptr));
  std::map<ImageRead, std::vector<ir::Hash>> shown;
  for (const auto& placed : s.runs)
    for (std::size_t i = 0; placed.run->images && i < placed.run->draws.size(); ++i)
      for (const scene::Draw3& d = placed.run->draws[i]; const scene::SurfaceMap& m : d.maps)
        if (!m.view) shown[read_as(d, m)].push_back(m.image);
  for (const auto& placed : s.runs)
    for (std::size_t i = 0; placed.run->images && i < placed.run->draws.size(); ++i)
      for (const scene::DrawMark& m : placed.run->draws[i].marks)
        if (m.mark->image) shown[kColourRead].push_back(m.mark->image->image);
  for (auto& [read, images] : shown) {
    std::ranges::sort(images);
    images.erase(std::ranges::unique(images).begin(), images.end());
    also.push_back(pictures::request(read.first, std::move(images), resources, read.second));
  }
  if (mirrors_picture(s)) also.push_back(pictures::sky(s.picture->image, caps_of(*s.picture), resources));
  return also;
}
}  // namespace

FrameData::FrameData(std::shared_ptr<const scene::FrameDescription> d, const schema::PresetSettingsT& s, const ResourceFn& resources,
                     loop::ResidentStore& store, std::vector<loop::ResidentRequest> also, CardFrames read, DrawSets* kept)
    : FrameData(d, s, resources, [&](const scene::Scene3& scene, std::uint32_t steps3d) {
        auto all = with_content(scene, resources, std::move(also));
        return kept ? kept->of(scene, steps3d, resources, store, std::move(all), d->picture_height) : residence_of(scene, steps3d, resources, store, std::move(all), d->picture_height);
      }, store, std::move(read)) {}
FrameData::FrameData(std::shared_ptr<const scene::FrameDescription> d, const schema::PresetSettingsT& s, const ResourceFn& resources,
                     const FrameData& of)
    : FrameData(std::move(d), s, resources, [&](const scene::Scene3& scene, std::uint32_t steps3d) { return Residence::in(of.residents(), DrawSet::of(scene, steps3d, of.residents().get())); },
                *of.store_) {}

FrameData::FrameData(std::shared_ptr<const scene::FrameDescription> d, const schema::PresetSettingsT& s, const ResourceFn& resources,
                     const std::function<std::shared_ptr<const Residence>(const scene::Scene3&, std::uint32_t)>& residence_of, const loop::ResidentStore& store,
                     CardFrames read)
    : source(std::move(d)), width(s.output_width), height(s.output_height), steps(s.shutter_steps), pictures(std::move(read)), picture_chunks(pictures.chunks()),
      residence(residence_of(scene_of(source), std::uint32_t(scene::scene3_steps(*source)))), set(residence->set), kept([&] {
        std::vector<std::uint8_t> out;
        for (std::size_t r = 0; r < residence->runs.size(); ++r) {
          const scene::Run3& run = *source->scene3->runs[r].run;
          out.push_back(!still(run) || still(run) != residence->runs[r].serial ? 0 : std::uint8_t(kKeptPlaces | (looks_whole(run) ? kKeptLooks : 0)));
        }
        return out;
      }()),
      view3d([&] {
        // Count CPU record preparation, even on failure. Resident writes
        // have a separate counter, and the clock is opt-in.
        using Clock = std::chrono::steady_clock;
        struct Charge {
          regions::ProducerCounts* counts = regions::CounterScope::current();
          Clock::time_point start = counts ? Clock::now() : Clock::time_point{};
          ~Charge() {
            if (!counts) return;
            ++counts->view_prepares;
            counts->view_prepare_ns += std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now() - start).count();
          }
        } charge;
        regions::WorkerLease lease;
        const Pictured pictured = picture_chunks ? Pictured([&](std::uint32_t card, std::uint32_t step) {
          const auto* p = pictures.at(step);
          return p ? CardRead{p->has(card), p->nearer[card]} : CardRead{};
        }) : Pictured{};
        if (auto* shapes = lease.shapes()) return prepare_view(*source, s, resources, *shapes, set->list, pictured, kept);
        return prepare_view(*source, s, resources, set->list, pictured, kept);
      }()),
      mirrors([&] {
        const auto turns = [](const abi::Place& p) { return (p.word & abi::kMirrors) != 0; };
        if (std::ranges::any_of(view3d.steps, &StepUniforms::mirrored) || std::ranges::any_of(view3d.places, turns)) return true;
        for (std::size_t r = 0; r < view3d.runs.size(); ++r)
          if (view3d.runs[r].places == PreparedView::Run::kKept && residence->runs[r].mirrors) return true;
        return false;
      }()), store_(&store) {
  if (std::uint64_t(chunk_count()) << set->ids.bits > UINT32_MAX) throw std::length_error("view3d: more triangles and cards than numbers");
  const scene::Scene3& scene = *source->scene3;
  if (mirrors_picture(scene)) {
    const auto at = residence->textures.find({pictures::sky_layout(caps_of(*scene.picture)), scene.picture->image});
    if (at == residence->textures.end()) throw std::invalid_argument("view3d: the sky's picture " + scene.picture->image.hex() + " is none of the frame's");
    sky_ = at->second;
  }
  for (const auto& on : view3d.images) {
    const scene::Draw3& draw = scene.draw(on.draw);
    abi::ImageHead head{};
    std::uint32_t skin_at = Residence::kNowhere;
    if (draw.kind == scene::Draw3::Kind::Mesh) {
      const PackedMesh::Skin skin = mesh(on.draw).skin;
      head.uv[0] = skin.uv, head.uv[1] = skin.uv2, head.tangent = skin.tangent, head.color = skin.color;
      skin_at = mesh(on.draw).place;
    } else if (draw.kind == scene::Draw3::Kind::Shape) {
      skin_at = residence->faces.at(draw.shape->mesh);
      const shapes::Faces faces = shapes::faces_of(residents()->layout(skin_at));
      head.uv[0] = faces.uv, head.color = faces.color;
      if (std::ranges::any_of(draw.maps, [&](const scene::SurfaceMap& m) { return !faces.uv || m.uv_set; }))
        throw std::invalid_argument("view3d: an image on a mesh whose points are data over time (entity " + std::to_string(draw.entity) + "), by coordinates that it has not");
    } else {
      head.across = draw.kernel.u_samples, head.down = draw.kernel.v_samples;
      const auto streams = exprnodes::layout_of(draw.kernel);
      head.uv[0] = streams.patches ? streams.shares_words() : streams.side_corners(), head.uv[1] = streams.patches ? abi::kInPatches : streams.folds;
    }
    std::uint32_t stride = 0;
    if (const auto& by = draw.color_by; by && by->value > schema::SurfaceValue::Z) {
      if (by->value == schema::SurfaceValue::Vertex) {
        const auto* s = view3d.list->surface(on.draw);
        head.value = s ? s->posed.values_at() : mesh(on.draw).skin.value, stride = 1;
      } else if (const auto* s = view3d.list->surface(on.draw)) {  // after the surface's own streams, laid out as they are
        head.value = std::uint32_t(s->layout.bytes() / 4), stride = expr::abi::kStreamFloats;
      }
      const auto place = scene::value_place(*by);
      head.place[0] = std::bit_cast<std::uint32_t>(place[0]), head.place[1] = std::bit_cast<std::uint32_t>(place[3]);
    }
    if (on.scale) {
      head.place[0] = on.scale;
      if (!head.value) stride = std::uint32_t(draw.color_by->value);
    }
    head.bits = (draw.lines ? abi::kHeadLines : 0u) | (scene::shows_sky(draw) ? abi::kHeadSky : 0u) | std::uint32_t(draw.cut_by.size()) << abi::kHeadCuts | (on.scale ? abi::kHeadScale : 0u) | stride << abi::kHeadStride;
    for (const scene::SurfaceMap& m : draw.maps)
      if (m.kind > schema::SurfaceMapKind::Cut) head.bits |= 1u << (abi::kHeadLater + std::uint32_t(m.kind) - std::uint32_t(schema::SurfaceMapKind::Cut) - 1);
    if (draw.layers) head.bits |= abi::kHeadLayers;
    if (!draw.marks.empty()) head.bits |= abi::kHeadMarks;
    heads_.push_back({on.first, skin_at, head});
    std::uint32_t entry = on.first;
    const auto shows = [&](std::uint32_t entry, const ImageRead& read, const scene::SurfaceMap& m) {
      std::uint32_t place = 0, across = 0, down = 0;
      if (m.view) {
        if (m.alpha || m.kind == schema::SurfaceMapKind::Cut) throw std::invalid_argument("view3d: a view has no alpha to cut or fade a surface by");
        const scene::ViewMap& map = source->maps[place = scene::map_of(*source, m)];
        across = map.width, down = map.height;
      } else {
        const auto at = residence->textures.find({pictures::layout_name(read.first, read.second), m.image});
        if (at == residence->textures.end()) throw std::invalid_argument("view3d: image " + m.image.hex() + " is none of the frame's");
        const gpu::TextureDesc& t = residents()->layout(place = at->second).texture;
        across = t.width, down = t.height;
      }
      const auto wrap = [](schema::Spread s) {
        return s == schema::Spread::Repeat ? gpu::Wrap::Repeat : s == schema::Spread::Reflect ? gpu::Wrap::Mirror : gpu::Wrap::Clamp;
      };
      images_.push_back({entry, place, (m.uv_set ? 1u : 0u) | (m.alpha ? 2u : 0u) | (across - 1) << 2 | (down - 1) << 16, bool(m.view),
                         store_->sampler({wrap(m.wrap_u), wrap(m.wrap_v), m.pixelated})});
    };
    for (const scene::SurfaceMap& m : draw.maps) shows(++entry, read_as(draw, m), m);
    entry = on.first + before_marks(draw) + 4;  // the first mark's
    for (const scene::DrawMark& m : draw.marks) {
      if (m.mark->image) shows(entry, kColourRead, *m.mark->image);
      entry += 4;
    }
  }
}

void FrameData::put_images(std::span<std::byte> records, std::span<const std::uint64_t> maps) const {
  if (maps.size() < source->maps.size()) throw std::logic_error("view3d: maps that nobody has made");
  for (const Head& h : heads_) {
    abi::ImageHead head = h.head;
    if (h.skin != Residence::kNowhere) head.skin = residents()->address(h.skin);
    std::memcpy(records.data() + std::size_t(h.entry) * sizeof head, &head, sizeof head);
  }
  for (const Image& m : images_) {
    auto* to = records.data() + std::size_t(m.entry) * sizeof(abi::SurfaceImage);
    const std::uint64_t handles[2] = {m.map ? maps[m.place] : residents()->handle(m.place), m.sampler};
    std::memcpy(to + offsetof(abi::SurfaceImage, bits), &m.bits, sizeof m.bits);
    std::memcpy(to + offsetof(abi::SurfaceImage, image), handles, sizeof handles);
  }
}

void FrameData::put_sky(GlintLight::Picture& p) const {
  if (sky_ == Residence::kNowhere) return;
  p.image = residents()->handle(sky_), p.sampler = store_->sampler({gpu::Wrap::Repeat, gpu::Wrap::Clamp, false});
  if (p.color[3] != 0) p.color[3] = float(residents()->layout(sky_).texture.width) / pictures::kSkyWidths;
}

bool reads_view(std::string_view kind) {
  return kind == "engine.view3d" || kind == kShutter || kind == kSurfaces || kind == kDrawnSurfaces || kind == kWideDrawnSurfaces || kind == kLit || kind == kWideSurfaces || kind == kWideLit ||
         kind == kMaterialLit || kind == kWideMaterialLit || kind == kMaterials || kind == kWideMaterials ||
         kind == kLitMaterials || kind == kWideLitMaterials || kind == kThroughMaterials || kind == kWideThroughMaterials ||
         kind == kShutterNeed || kind == kShutterMotion || kind == kShutterLookup || kind == kSolidTiles || kind == kSolids || kind == kShutterGlass || kind == kShutterMaterialGlass ||
         kind == kFrontSurfaces || kind == kBodies || kind == kCloudShapes || kind == kCloudsGrown || kind == kWideFrontSurfaces || kind == kWideUnderSurfaces ||
         kind == kClean || kind == kLitClean || kind == kMaterialLitClean ||
         kind.starts_with(kKeySurfaces);
}

TriangleIds number_triangles(std::span<const std::pair<std::uint32_t, std::uint32_t>> triangles, std::size_t draws,
                             std::span<const std::pair<std::uint32_t, std::uint32_t>> copied) {
  std::uint32_t most = 0;
  for (const auto& [draw, n] : triangles) most = std::max(most, n);
  for (const auto& [n, copies] : copied) most = std::max(most, n);
  TriangleIds ids;
  ids.first.resize(draws);
  if (!most) return ids;
  const auto chunks_of = [](std::uint32_t n, std::uint32_t bits) { return std::uint32_t((std::uint64_t(n) + (std::uint64_t(1) << bits) - 1) >> bits); };
  // What a chunk costs beside its triangles, as so many vertex shaders' runs for one that is none.
  constexpr std::uint64_t kChunk = 8;
  std::uint64_t least = UINT64_MAX;
  for (std::uint32_t bits = 0; bits <= std::uint32_t(std::bit_width(most - 1)); ++bits) {
    std::uint64_t chunks = 0, all = 0;
    for (const auto& [draw, n] : triangles) chunks += chunks_of(n, bits);
    for (const auto& [n, copies] : copied) all += std::uint64_t(copies) * chunks_of(n, bits);
    all += chunks;
    if (const std::uint64_t cost = (all << bits) + kChunk * all; all << bits <= UINT32_MAX && cost < least)
      least = cost, ids.bits = bits, ids.chunks = std::uint32_t(chunks);
  }
  if (least != UINT64_MAX) {
    std::uint64_t chunks = 0;
    for (const auto& [draw, n] : triangles) {
      if (n) ids.first[draw] = std::uint32_t(chunks << ids.bits) + 1;
      chunks += chunks_of(n, ids.bits);
    }
    return ids;
  }
  throw std::invalid_argument("view3d: more triangles than 32 bits number");
}

regions::Footprint footprint(std::shared_ptr<const FrameData> data) {
  if (!data) return {};
  if (data->picture_chunks || asks_air(*data->source)) return [](std::size_t, regions::Region&) { return false; };
  using F = std::numeric_limits<float>;
  const auto& view = data->view3d;
  const auto& scene = *data->source->scene3;
  // Each card's glyph quads as uploaded, margins included, on its plane z = 0. Widened for the
  // vertex shader's float map from path to plane. NaN, which project_spans refuses, where that map
  // could overflow, or lose a term to a device that flushes a subnormal operand.
  std::vector<regions::Box> cards(view.draw_count - view.list->meshes.size(), {{INFINITY, INFINITY, 0}, {-INFINITY, -INFINITY, 0}});
  for (const auto& g : view.glyphs) {
    auto& box = cards.at(g.meta[0] - view.list->meshes.size());
    auto safe = [](float v) { return v == 0 || std::isnormal(v); };
    const bool operands = std::ranges::all_of(g.xf, safe) && std::ranges::all_of(g.box, safe) && safe(g.xfe[0]) && safe(g.xfe[1]);
    for (int axis = 0; axis < 2; ++axis) for (int corner = 0; corner < 4; ++corner) {
      const double a = double(g.xf[axis]) * g.box[corner & 1 ? 2 : 0], b = double(g.xf[2 + axis]) * g.box[corner & 2 ? 3 : 1];
      const double scale = std::abs(a) + std::abs(b) + std::abs(double(g.xfe[axis]));
      if (!operands || !(scale < F::max() / 2)) {
        box.lo.fill(F::quiet_NaN());
        break;
      }
      const double error = 8 * (scale * F::epsilon() + F::min());
      box.lo[axis] = std::min(box.lo[axis], float(a + b + g.xfe[axis] - error));
      box.hi[axis] = std::max(box.hi[axis], float(a + b + g.xfe[axis] + error));
    }
  }
  // Bounds must cost far less than the few milliseconds of GPU folding they save, which scale with
  // the raster: about 3 us a tall draw against 5 ms at 4K. Allow 64 silhouettes, or one per 32768
  // pixels (253 at 4K) if that is more. Past that, moving draws under a fixed
  // camera fall back to rectangles, and a moving camera, where every draw moves, to the whole frame.
  // A count, not a clock: the same frame always folds the same tiles.
  const std::size_t limit = std::max<std::size_t>(64, std::size_t(data->width) * data->height / 32768);
  const bool camera = data->source->view->steps.size() > 1;
  if (camera && view.draw_count > limit) return [](std::size_t, regions::Region&) { return false; };
  const std::size_t tight = [&]() -> std::size_t {  // draws below it follow their silhouettes
    std::size_t moving = 0;
    for (const auto& [run, first] : scene.runs)
      for (std::size_t k = 0; run->steps > 1 && k < run->draws.size(); ++k)
        if ((run->draws[k].model.size() > 1 || scene::paint_changes(run->draws[k])) && ++moving > limit) return first + k;
    for (std::size_t k = 0; k < scene.cards.size(); ++k)
      if (scene.cards[k].plane.size() > 1 && ++moving > limit) return scene.draw_count + k;
    return view.draw_count;
  }();
  auto matrices = std::make_shared<std::vector<ClipOf>>();
  for (std::uint32_t step = 0; step < view.steps3d; ++step) matrices->emplace_back(*data->source, data->width, data->height, step);
  return [data = std::move(data), cards = std::move(cards), matrices = std::shared_ptr<const std::vector<ClipOf>>(std::move(matrices)), tight](std::size_t draw, regions::Region& out) {
    const auto& view = data->view3d;
    const std::size_t meshes = view.list->meshes.size();
    if (draw >= view.draw_count) return false;
    // Where a formula puts its surface is known on the GPU alone.
    if (draw < meshes && data->source->scene3->draw(std::uint32_t(draw)).kind != scene::Draw3::Kind::Mesh) return false;
    if (draw < meshes && data->source->scene3->draw(std::uint32_t(draw)).copied) return false;  // and where a table's rows put a thing
    const regions::Box box = draw < meshes ? data->mesh(draw).bounds : cards[draw - meshes];
    if (draw >= meshes && box.lo[0] > box.hi[0]) return true;  // no glyph is drawn
    std::array<scene::Mat4, 16> clips;
    const auto* models = draw < meshes ? &data->source->scene3->draw(std::uint32_t(draw)).model : nullptr;
    for (std::uint32_t step = 0; step < view.steps3d;) {
      std::size_t n = 0;
      for (; n < clips.size() && step < view.steps3d; ++n, ++step)
        if (models) clips[n] = matrices->at(step)((*models)[models->size() == 1 ? 0 : step]);
        else std::copy_n(view.card(step, std::uint32_t(draw)).mvp, 16, clips[n].begin());
      if (draw < tight) {
        if (!regions::project_spans(box, {clips.data(), n}, data->width, data->height, 8, out)) return false;
        continue;
      }
      for (std::size_t k = 0; k < n; ++k) {
        const auto r = regions::project({&box, 1}, clips[k], data->width, data->height);
        if (!r) return false;
        if (!r->empty()) out.push_back(*r);
      }
    }
    return true;
  };
}

namespace {
using namespace graph;
using U = std::uint32_t;
using Bytes = std::uint64_t;
using enum gpu::Access;
using enum gpu::PassKind;

const FrameData& frame(const void* context) {
  const auto& f = regions::FrameContext::from(context);
  const auto& data = f.producers.view;
  if (!data || data->source != f.description || data->width != f.width() || data->height != f.height() ||
      data->steps != f.steps())
    throw std::invalid_argument("view3d: missing or mismatched prepared data");
  return *data;
}

// A single copy initializes node, sample and ticket counters. All seven
// are judged together, only after the final indirect dispatch.
struct Report {
  gpu::BumpCounterWords nodes, samples;
  U layers, truncated;
  std::array<gpu::BumpCounterWords, 4> queues;
  gpu::BumpCounterWords lists;  // the shaders' fifth queue
};
static_assert(sizeof(Report) == 120 && offsetof(Report, queues) == 40 && offsetof(Report, lists) == 104);
// The prefix starting at Report::samples is the shader's ResolveReport.
struct SampleReport {
  gpu::BumpCounterWords samples;
  U layers, truncated;
};
static_assert(sizeof(SampleReport) == 24);
struct alignas(16) TailArgs {
  Bytes queues, args;
  tail::Counts quantum;
  U first_page, count;
  Bytes nodes;
  U stride, list_quantum, padding[2];
};
static_assert(gpu::kBumpInFlight < UINT32_MAX - 4097u);
using ArgsBlock = shaders::push::tail_args::gArgs;
static_assert(sizeof(TailArgs) == ArgsBlock::size && offsetof(TailArgs, queues) == ArgsBlock::offset::queues);
static_assert(offsetof(TailArgs, stride) == ArgsBlock::offset::stride);
static_assert(offsetof(TailArgs, list_quantum) == ArgsBlock::offset::listQuantum);
static_assert(offsetof(TailArgs, nodes) == ArgsBlock::offset::nodes);
static_assert(offsetof(TailArgs, args) == ArgsBlock::offset::args && offsetof(TailArgs, quantum) == ArgsBlock::offset::quantum);
static_assert(offsetof(TailArgs, first_page) == ArgsBlock::offset::firstPage && offsetof(TailArgs, count) == ArgsBlock::offset::count);
static_assert(offsetof(Report, samples) == 16 && offsetof(Report, layers) == 32 && offsetof(Report, truncated) == 36);

// The shared report and per-dispatch origin must fit alongside all the handles on both targets.
using ResolveBlock = shaders::push::view_shallow::gScene;
using OpaqueBlock = shaders::push::view_opaque_resolve::gScene;
static_assert(sizeof(abi::Resolve) == OpaqueBlock::size && offsetof(abi::Resolve, report) == OpaqueBlock::offset::report);
static_assert(sizeof(abi::Resolve) == ResolveBlock::size && sizeof(abi::Resolve) <= gpu::kPushBytes);
static_assert(offsetof(abi::Resolve, report) == ResolveBlock::offset::report);
static_assert(offsetof(abi::Resolve, store) == ResolveBlock::offset::store);
static_assert(offsetof(abi::Resolve, first_row) == ResolveBlock::offset::firstRow);
static_assert(offsetof(abi::Resolve, width) == ResolveBlock::offset::width && offsetof(abi::Resolve, lines) == ResolveBlock::offset::lines);
static_assert(offsetof(abi::Resolve, opaque_color) == ResolveBlock::offset::opaqueColor);
static_assert(offsetof(abi::Resolve, entity) == ResolveBlock::offset::outEntity);
static_assert(offsetof(abi::Resolve, opaque_depth) == ResolveBlock::offset::opaqueDepth);
// Where a kernel shades, the entity's word comes before the other handles.
using ShadedBlock = shaders::push::view_shade::gScene;
static_assert(sizeof(abi::Resolve) == ShadedBlock::size && offsetof(abi::Resolve, opaque_draw) == ShadedBlock::offset::entity);
static_assert(offsetof(abi::Resolve, ow) == ShadedBlock::offset::opaqueDraw && offsetof(abi::Resolve, opaque_depth) == ShadedBlock::offset::opaqueDepth);
using RasterBlock = shaders::push::view_see::gScene;
static_assert(sizeof(abi::Raster) == RasterBlock::size && sizeof(abi::Raster) == shaders::push::view_ids_under::gScene::size);
static_assert(offsetof(abi::Raster, runs) == RasterBlock::offset::runs && offsetof(abi::Raster, first) == RasterBlock::offset::first && offsetof(abi::Raster, glyphs) == RasterBlock::offset::glyphs);
static_assert(offsetof(abi::Raster, shaded) == RasterBlock::offset::shaded && offsetof(abi::Raster, opaque_draw) == RasterBlock::offset::opaqueDraw);

enum Slot : U {
  Step, Draws, Glyphs, Curves, Words, Entities, Initial, Counters, Readback,
  Meshes,  // the addresses that a pass writes for its own reading (RecordContext::table)
  Color, DrawId, Depth, RasterExtent, Heads, Nodes, Indirect,
  FilmLight,  // where a kernel shades: the films'
  Runs,  // of tiles of cards' pictures: opaque ones from the start, the rest from the end; engine.lit3d's after the next
  LeftOver = Runs, LeftOverOpaque = DrawId,  // engine.lit3d's, last: the pixels that its resolve leaves (left_over.slang)
  // After whichever of these a member has, where a frame may have lines: line_slot's.
  Shaded = Color  // where a kernel shades, in the colour's place: abi::Shaded and the addresses after it
};
enum Pass : U { Opaque, ClearHeads, InitCounters, Build, Resolve, Arguments, Tail, ReportPools, WriteAddresses, Films, ClearBins, SortCards, JoinCards, ClearLeft, ResolveLeft, CardsOver, LightLines, ShownLines };
// Those past the films': the runs of an unlit view that reads cards' pictures; the lines'; the pixels that a lit one leaves, and its runs.
// The pictures of a view's lines (lines.h): of those that are light and of those that are shown as they are, two targets each.
constexpr U line_slot(bool runs, U k) { return FilmLight + 1 + runs + k; }  // `runs`: whether those stand before them
constexpr U kLinePasses = 2;
constexpr Slot left_slot(bool lists, bool lines) { return !lists ? LeftOverOpaque : lines ? Slot(line_slot(false, 4)) : LeftOver; }
constexpr Slot runs_slot(bool lit, bool lines) { return lit ? Slot(left_slot(true, lines) + 1) : Runs; }
constexpr std::array all_passes{Opaque, ClearHeads, InitCounters, Build, Resolve, Arguments, Tail, ReportPools};
constexpr std::array shaded_passes{Opaque, ClearHeads, InitCounters, Build, Films, Resolve, Arguments, Tail, ReportPools};
constexpr std::array opaque_passes{Opaque, InitCounters, Resolve, ReportPools};
using id_step::shades;
// The pass that a member's template records; where kernels shade, their addresses are written before anything else.
constexpr Pass pass_of(U index, bool shaded, bool lists, bool lit, bool pictures, bool lines) {
  if (shaded && index-- == 0) return WriteAddresses;
  if (lit) {  // the first before all others, the second after the resolve, and the cards over what both have made
    if (index-- == 0) return ClearLeft;
    const U left = lists ? (pictures ? 9 : 6) + (lines ? kLinePasses : 0) : 2;
    if (index == left) return ResolveLeft;
    if (pictures && index == left + 1) return CardsOver;
    if (index > left) index -= pictures ? 2 : 1;
  }
  if (pictures && index-- == 0) return ClearBins;
  if (pictures && index-- == 0) return SortCards;
  if (lines && index >= 5 && index < 5 + kLinePasses) return Pass(LightLines + (index - 5));
  if (lines && index >= 5) index -= kLinePasses;
  if (pictures && index == 5) return JoinCards;
  if (pictures && index > 5) --index;
  if (shaded && lists) return shaded_passes.at(index);
  return lists ? all_passes.at(index) : opaque_passes.at(index + lit);  // whose first is the raster
}

// Of a view whose edges are cleaned: the first of edge_step's passes, right after its resolve, of a lit one after the second. The
// cards that lie over a lit one's picture come after them: no light goes from beside a card to what it hides.
constexpr U edges_from(bool lists, bool lit, bool pictures, bool lines) { return lists ? (pictures ? lit ? 12 : 10 : lit ? 9 : 7) + (lines ? kLinePasses : 0) : lit ? 5 : 4; }
// The bytes of a view's report; the counters of the passes that clean its edges begin after it.
constexpr U report_bytes(bool lists) { return lists ? sizeof(Report) : sizeof(SampleReport); }
constexpr U edge_counts(bool lists) { return (report_bytes(lists) + 15) / 16 * 16; }

// Provisional envelopes, not measured kernel rates. W-3d at 4K, eight
// steps (motion findings, full redraw): mini ~152 ms for all Step3D,
// L4 ~34 ms for the resolve alone, i.e. 2.29 / 0.51 ns per step-pixel.
// Round up for the fixed pixel work and charge a list walk separately.
// The mini reference uses tiles, not this compute implementation: check
// both slopes with native timestamps before tuning the dispatch bound.
constexpr U pixel_fs(bool apple) { return apple ? 2'400'000 : 600'000; }
// Raster is reported, never divided. Charge the same pixel envelope
// plus the rounded whole Step3D per triangle (~1M triangles per step).
Cost raster_cost(bool apple, const char* triangles) {
  using Price = Cost::Fs;
  return {Price::fs(1'000 * tail::rates(apple).fixed), {},
          {{"pixels", Price::fs(pixel_fs(apple))}, {triangles, Price::fs(apple ? 20'000'000 : 9'000'000)}}};
}

constexpr U kGroupTickets = 64 * 2;  // the words of one group's tickets for short lists

constexpr U kMostSorts = 4096;  // dispatches of the pass that sorts the tiles of cards: one for each part in view
// The products of the surfaces given as a formula follow a drawing pass's own uses, each product once.
constexpr U kSurfacePort = 0, kPicturePort = 1, kOpaqueUses = 6, kBuildUses = 12, kStepUses = 5;
// Where a fragment stage draws them it reads the corners too, for the images on them.
void use_surfaces(PassTemplate& pass, const NodeShape& view, U stage, U port = kSurfacePort) {
  const auto& surfaces = view.inputs.at(port);
  const U sampled = stage & ~U(gpu::kStageVertex) ? stage & ~U(gpu::kStageVertex) : U(gpu::kStageFragment);
  if (stage & gpu::kStageVertex) stage |= gpu::kStageIndirect;  // how many copies there are (copies.h)
  for (U e = 0; e < surfaces.size(); ++e)
    if (surfaces[e].first_same == e)
      pass.uses.push_back({SlotRef::input(port, std::int32_t(e)), Read, surfaces[e].form == pictures::kMapForm ? sampled : stage});
}
// On a depth tie flatAt follows a copied triangle's number into the last surface product.
void use_copies(PassTemplate& pass, const NodeShape& view) {
  const auto& surfaces = view.inputs.at(kSurfacePort);
  if (!surfaces.empty() && surfaces.back().form == kCopiesForm)
    pass.uses.push_back({SlotRef::input(kSurfacePort, std::int32_t(surfaces.size() - 1)), Read, gpu::kStageCompute});
}
// Which of a pass's uses each element of a list is, the first being use `first`.
std::vector<U> surface_uses(const RecordContext& c, U first, U port = kSurfacePort) {
  const auto& list = c.nodes.front()->inputs.at(port);
  std::vector<U> use(list.size());
  for (U i = 0; i < list.size(); ++i) {
    U same = 0;
    while (list[same].node != list[i].node) ++same;
    use[i] = same == i ? first++ : use[same];
  }
  return use;
}

std::string_view kind_id(const NodeShape& view) { return view.kind; }
std::string_view kind_id(const Node& view) { return view.kind->id; }
// The last two ports of the kinds that have them: the pictures of cards, and then what a kernel has walked through (bodies.h), behind which is the light round
// the lines that glow (lines_halo.h).
// Past every port for the other kinds.
template <typename View>  // a NodeShape or a Node
U picture_port(const View& view) {
  const std::string_view kind = kind_id(view);
  return kind == "engine.view3d" || kind == kClean ? kPicturePort : kind == kLit || kind == kLitClean ? U(lit_step::Materials) : kind == kMaterialLit || kind == kMaterialLitClean ? lit_step::Materials + 2u : ~0u - 1;
}
template <typename View>
bool reads_pictures(const View& view) { return picture_port(view) < view.inputs.size() && !view.inputs[picture_port(view)].empty(); }
template <typename View>
std::optional<U> bodies_port(const View& view) {
  const auto kind = kind_id(view);
  const U port = kind == kShutterGlass || kind == kShutterMaterialGlass ? U(view.inputs.size()) - 1 : picture_port(view) + 1;
  return port >= view.inputs.size() || view.inputs[port].empty() ? std::nullopt : std::optional(port);
}

// Where such a view keeps what they read. Its own slots of theirs follow all others.
edge_step::Own edges_own(bool lists, bool lit, bool pictures, bool lines) {
  edge_step::Own o{.first = lists ? U(Runs) + pictures + lit + (lines ? 4 : 0) : lit ? U(LeftOverOpaque) + 1 : U(RasterExtent), .step = Step, .records = Draws, .shaded = Shaded, .counters = Counters,
                   .counts = edge_counts(lists), .report = lists ? U(offsetof(Report, samples)) : 0};
  o.lit = lit;
  o.ids = lit ? SlotRef::input(lit_step::Seen, 0, DrawnIds) : SlotRef::own(DrawId);
  o.depth = lit ? SlotRef::input(lit_step::Seen, 0, DrawnDepth) : SlotRef::own(Depth);
  return o;
}

// The uses of a pass that asks what of them lies before a thing, or writes down where they are.
void use_bodies(PassTemplate& pass, const NodeShape& view, U stage) {
  if (const auto port = bodies_port(view))
    for (U e = 0; e < view.inputs[*port].size(); ++e)
      for (const U component : view.inputs[*port][e].form == kLineHaloForm ? std::array<U, 2>{HaloLight, HaloWhere} : std::array<U, 2>{BodiesWhole, BodiesPlaces})
        pass.uses.push_back({SlotRef::input(*port, std::int32_t(e), component), Read, stage});
}

Fragment plan(std::span<const NodeShape> nodes, const PlanContext& pc, bool lists, bool shaded, bool lit, bool airy, bool edges) {
  constexpr U color = gpu::kTexColorTarget | gpu::kTexSampled;
  const bool apple = pc.device_class == gpu::DeviceClass::AppleTile;
  const U extent = gpu::kTexDepthTarget | (apple ? U(gpu::kTexTransient) : 0u);
  constexpr U vf = gpu::kStageVertex | gpu::kStageFragment, fr = gpu::kStageFragment;
  constexpr U cs = gpu::kStageCompute, copy = gpu::kStageCopy;
  using enum gpu::SlotKind;
  using enum gpu::Memory;
  using enum gpu::Format;
  auto own = [](Slot s, gpu::Access access, U stage) { return UseTemplate{SlotRef::own(s), access, stage}; };
  Fragment f;
  f.cpu = true;
  f.slots = {{"step", Bytes, Stream}, {"draws", Bytes, Stream}, {"glyphs", Bytes, Stream},
             {"curves", Bytes, Stream}, {"words", Bytes, Stream}, {"entities", Bytes, Stream},
             {"initial", Bytes, Stream}, {"pools"}, {"report", Bytes, Readback}, {"meshes", Bytes, Stream},
             {"color", Texture, Scratch, RGBA16Float, color, 4},
             {"draw", Texture, Scratch, R32Uint, color, 4},
             {"depth", Texture, Scratch, Depth32Float, gpu::kTexDepthTarget | gpu::kTexSampled, 4},
             // Apple's: sets the 4x extent without attaching the sampled opaque depth. Memoryless.
             {"extent", Texture, Scratch, Depth32Float, extent, 4},
             {"heads"}, {"nodes"}, {"tail arguments"}};
  // Fill clears the entire plane, including counts and tickets. Build
  // starts a new list; only links it allocated and wrote can be reached.
  // The guarded allocation headers live in Counters, never in either slot.
  f.slots[Heads].lifetime_local = true;
  f.slots[Nodes].lifetime_local = true;
  f.passes = {
    {"opaque", Render, 0, Axis::None,
      {own(Step, Read, vf), own(Draws, Read, vf), own(Color, Write, gpu::kStageColorTarget),
       own(DrawId, Write, gpu::kStageColorTarget), own(Depth, Write, gpu::kStageDepthTarget), own(Meshes, Read, vf)}, {}, {}, Meshes},
    {"clear heads", Fill, 0, Axis::None, {own(Heads, Write, copy)}, {}, {}},
    {"initialize pools", Copy, 0, Axis::None, {own(Initial, Read, copy), own(Counters, Write, copy)}, {}, {}},
    {"build", Render, 0, Axis::None,
      {own(Step, Read, vf), own(Draws, Read, vf), own(Glyphs, Read, vf), own(Curves, Read, fr),
       own(Words, Read, fr), own(Depth, Read, fr), own(DrawId, Read, fr), own(Heads, ReadWrite, fr),
       own(Counters, ReadWrite, fr), own(Nodes, Write, fr), own(RasterExtent, Write, gpu::kStageDepthTarget),
       own(Meshes, Read, vf)}, {}, {}, Meshes},
    {"resolve", Compute, 0, Axis::None,
      {own(Step, Read, cs), own(Draws, Read, cs), own(Heads, ReadWrite, cs), own(Nodes, Read, cs),
       own(Counters, ReadWrite, cs), own(Color, Read, cs), own(DrawId, Read, cs),
       {SlotRef::output(), Write, cs}}, {}, {}},
    {"tail args", Compute, 0, Axis::None,
      {own(Counters, Read, cs), own(Indirect, Write, cs)}, {}, {}},
    {"tail", Compute, 0, Axis::Band, {}, {}, {}},
    {"report", Copy, 0, Axis::None, {own(Counters, Read, copy), own(Slot::Readback, Write, copy)}, {}, {}}};
  if (shaded) {
    f.slots[Shaded] = {"addresses"};
    auto& draw = f.passes[Opaque].uses;
    draw.erase(draw.begin() + 2);  // its colour
    auto& see = f.passes[Build].uses;
    see.erase(see.begin() + 10), see[raster_step::kOverOpaque.use].stages |= gpu::kStageDepthTarget;
    if (lit) f.passes[Build].uses.push_back(own(Shaded, Read, fr));
  }
  for (const auto pass : {Opaque, Build}) use_surfaces(f.passes[pass], nodes.front(), vf);
  const auto& view = nodes.front();
  if (lit) {  // what is lit from its surfaces reads no triangles' numbers
    auto& uses = f.passes[Resolve].uses;
    uses.erase(uses.begin() + 6);
  }
  if (nodes.front().ids) {
    auto& uses = f.passes[Resolve].uses;
    uses.push_back(own(Entities, Read, cs));
    uses.push_back({SlotRef::output(Port::Ids), Write, cs});
  }
  // Preserve all other pixels. Nodes stay read-only. The largest tail
  // class reuses the dead head and count planes for private depth keys.
  auto& uses = f.passes[Tail].uses;
  uses = f.passes[Resolve].uses;
  const U products = lit ? 6 : 7;
  uses[products].access = ReadWrite;
  if (nodes.front().ids) uses[products + 2].access = ReadWrite;
  uses.push_back(own(Indirect, Read, gpu::kStageIndirect));
  using Price = Cost::Fs;
  const auto fixed = Price::fs(1'000 * tail::rates(apple).fixed);
  const U pixel = pixel_fs(apple);
  auto& resolve = f.passes[Resolve];
  resolve.cut = CutAxis{"rows", 1, std::nullopt};
  resolve.cost = Cost{fixed, {}, {{"pixels", Price::fs(pixel)}}, airy ? 3u : 1u};  // the tiles with bodies in their air, those with something else there, and the others
  f.passes[Arguments].cut = CutAxis{"pages", 1, std::nullopt};
  // Provisional: the M2 Pro 4K × 64 pressure run (984a28be2) took
  // 9.959 us for 22 pages, above the generic dispatch overhead.
  f.passes[Arguments].cost = Cost{apple ? Price::fs(16'000'000'000ull) : fixed, Price::fs(pixel), {}};
  // The reservation already priced a page in ps. Convert only its coefficient.
  f.passes[Tail].cost = Cost{fixed, {}, {{"peak page work ps", Price::fs(1'000)}}};
  f.passes[Opaque].cost = raster_cost(apple, "opaque");
  f.passes[Build].cost = raster_cost(apple, "transparent");
  f.judged = {{lit ? "lit view pools" : "view pools", {Slot::Readback}}};
  if (lists) {
    f.capacities = {"nodes", "edges", "tail32", "tail128", "tail512", "tail4096", "lists"};
  } else {
    f.capacities = {"edges"};
    f.slots.resize(RasterExtent);
    // Remove the two list bindings; every other operand stays in order.
    resolve.uses.erase(resolve.uses.begin() + 2, resolve.uses.begin() + 4);
    if (lit) f.slots.resize(DrawId);  // it draws nothing
    std::vector<PassTemplate> selected;
    for (auto index : opaque_passes)
      if (!lit || index != Opaque) selected.push_back(std::move(f.passes[index]));
    f.passes = std::move(selected);
  }
  if (shaded) {
    if (lists) {  // the films' pass, after the build
      f.slots.push_back({"films", Texture, Scratch, RGBA16Float, color, 4});
      PassTemplate films{"films", Render, 0, Axis::None, f.passes[Build].uses, {}, {}, Meshes};
      films.cost = raster_cost(apple, "transparent");
      films.uses[raster_step::kOverOpaque.use].stages = fr;
      films.uses[9].access = ReadWrite;
      films.uses.push_back(own(FilmLight, Write, gpu::kStageColorTarget));
      f.passes.insert(f.passes.begin() + Resolve, std::move(films));
    }
    auto& shades = f.passes[lists ? Resolve + 1u : lit ? 1u : 2u];
    use_surfaces(shades, nodes.front(), cs);
    if (lists) shades.uses.push_back(own(FilmLight, Read, cs));
    const bool pictures = lists && reads_pictures(nodes.front()), lines = airy && lists;
    const Slot runs = runs_slot(lit, lines);
    if (lines) {  // where a pixel has a list they are among its layers, so whatever folds one has them too
      auto& deep = *std::ranges::find(f.passes, "tail", &PassTemplate::name);
      const auto indirect = std::move(deep.uses.back());
      deep.uses.pop_back();
      for (PassTemplate* p : {&shades, &deep}) {
        for (U k = 0; k < 4; ++k) p->uses.push_back(own(Slot(line_slot(pictures && !lit, k)), Read, cs));
        p->uses.push_back(own(Meshes, Read, cs)), p->table = Meshes;
      }
      deep.uses.push_back(own(Depth, Read, cs)), deep.uses.push_back(indirect);
    }
    if (pictures && !lit) use_surfaces(shades, nodes.front(), cs, kPicturePort), shades.uses.push_back(own(Runs, Read, cs));
    if (lines || (!lit && (pictures || airy))) shades.uses.push_back(own(Depth, Read, cs));
    if (pictures) {
      if (!lit) {
        f.slots.push_back({"runs"});
        auto& draw = f.passes[Opaque].uses;
        draw.push_back(own(Runs, Read, gpu::kStageVertex)), draw.push_back(own(Shaded, Read, gpu::kStageIndirect));
      }
      PassTemplate sort{"sort cards", Compute, 0, Axis::None, {own(runs, ReadWrite, cs), own(Shaded, ReadWrite, cs), own(Draws, Read, cs)}, {}, {}};
      use_surfaces(sort, nodes.front(), cs, picture_port(nodes.front()));
      sort.uses.push_back(own(Step, Read, cs));
      // Provisional: a word read a tile. How many dispatches it makes follows from the frame's cards.
      sort.cost = Cost{Cost::Fs::fs(5'000'000), {}, {{"card tiles", Cost::Fs::fs(400'000)}}, kMostSorts};
      PassTemplate join{"join cards", Compute, 0, Axis::None,
        {own(Step, Read, cs), own(Draws, Read, cs), own(Heads, ReadWrite, cs), own(Nodes, ReadWrite, cs), own(Counters, ReadWrite, cs),
         own(Shaded, Read, cs), own(DrawId, Read, cs), own(Depth, Read, cs), own(runs, Read, cs)}, {}, {}};
      use_surfaces(join, nodes.front(), cs, picture_port(nodes.front()));
      if (lit) lit_step::sheet_uses(join, nodes.front());
      use_copies(join, view);
      join.cost = shades.cost;
      if (apple) join.cut = shades.cut;
      f.passes.insert(f.passes.begin() + Resolve + 1, std::move(join));
      f.passes.insert(f.passes.begin(), std::move(sort));
      f.passes.insert(f.passes.begin(), PassTemplate{"clear bins", Fill, 0, Axis::None, {own(runs, Write, copy)}, {}, {}});
    }
    if (lines) {
      std::vector<PassTemplate> more;
      for (const U shown : {0u, 1u}) {
        for (const char* name : {shown ? "shown lines" : "light lines", shown ? "shown lines' shares" : "light lines' shares"})
          f.slots.push_back({name, Texture, Scratch, RGBA16Float, color});
        PassTemplate p{shown ? "lines.shown" : "lines.light", Render, 0, Axis::None,
                       {own(Step, Read, fr), own(Depth, Read, fr), own(Slot(line_slot(pictures && !lit, 2 * shown)), Write, gpu::kStageColorTarget),
                        own(Slot(line_slot(pictures && !lit, 2 * shown + 1)), Write, gpu::kStageColorTarget)}, {}, {}};
        use_surfaces(p, nodes.front(), vf);
        if (bodies_port(view)) p.uses.push_back(own(Shaded, Read, fr)), use_bodies(p, view, fr);
        p.cost = raster_cost(apple, "line quads");
        more.push_back(std::move(p));
      }
      f.passes.insert(f.passes.begin() + Resolve + 1 + (pictures ? 2 : 0), std::make_move_iterator(more.begin()), std::make_move_iterator(more.end()));
    }
    const auto cards = pictures ? std::optional(picture_port(nodes.front())) : std::nullopt;
    f.passes.insert(f.passes.begin(), id_step::addresses_pass(nodes.front(), {Step, Draws, Shaded, Meshes, cards}));
    const U sorted = pictures ? 2 : 0;  // the cards' passes before the raster
    const U resolves = lists ? Resolve + 2 + sorted + (pictures ? 1 : 0) + (lines ? kLinePasses : 0) : 2;
    if (lit) lit_step::uses(f.passes[0], nodes.front()), lit_step::sheet_uses(f.passes[0], nodes.front()), lit_step::uses(f.passes[resolves], nodes.front());
    if (airy) {
      for (PassTemplate& p : f.passes) {
        const auto has = [&](Slot s) { return std::ranges::any_of(p.uses, [&](const UseTemplate& u) { return u.slot == SlotRef::own(s); }); };
        if (p.kind == Compute && has(Step) && has(Shaded) && !has(Indirect) && p.name != "sort cards") use_bodies(p, view, cs);  // no list asks: what is in it did
        if (p.kind == Render && has(Heads)) use_bodies(p, view, fr);
        if (lines && p.name == "tail") {  // but for a line among its layers
          const auto indirect = std::move(p.uses.back());
          p.uses.pop_back(), use_bodies(p, view, cs), p.uses.push_back(indirect);
        }
      }
    }
    if (lit) {
      auto& whole = f.passes[resolves];
      const U left_over = U(f.slots.size());
      f.slots.push_back({"left"});
      whole.uses.push_back(own(Slot(left_over), ReadWrite, cs));
      PassTemplate left = whole;
      left.name = "resolve left";
      if (!apple) left.cut.reset();  // one indirect dispatch
      left.uses.back() = own(Slot(left_over), Read, apple ? cs : cs | gpu::kStageIndirect);
      for (auto& use : left.uses)
        if (use.access == Write) use.access = ReadWrite;  // the products
      f.passes.insert(f.passes.begin() + resolves + 1, std::move(left));
      if (pictures) {
        f.slots.push_back({"runs"});
        PassTemplate over{"cards over", Compute, 0, Axis::None,
          {own(Step, Read, cs), own(Draws, Read, cs), own(Heads, Read, cs), own(Counters, ReadWrite, cs), own(Shaded, Read, cs), own(DrawId, Read, cs),
           own(Depth, Read, cs), own(runs, Read, cs), {SlotRef::output(), ReadWrite, cs}}, {}, {}};
        use_surfaces(over, nodes.front(), cs, picture_port(nodes.front()));
        lit_step::sheet_uses(over, nodes.front());
        if (airy) use_bodies(over, view, cs);
        if (lines) {  // which lie among the cards (put_lines)
          for (U k = 0; k < 4; ++k) over.uses.push_back(own(Slot(line_slot(false, k)), Read, cs));
          over.uses.push_back(own(Meshes, Read, cs)), over.table = Meshes;
        }
        use_copies(over, view);
        over.cost = f.passes[resolves].cost;
        if (apple) over.cut = f.passes[resolves].cut;
        f.passes.insert(f.passes.begin() + resolves + 2, std::move(over));
      }
    }
    if (lit) lit_step::front_uses(f.passes[0], nodes.front(), cs);
    if (lit && lists)
      for (const U p : {Build + 1u + sorted, Build + 2u + sorted}) lit_step::front_uses(f.passes[p], nodes.front(), fr);  // and the films
    if (lit && lists && nodes.front().inputs[lit_step::Seen][0].form == kDrawnForm)
      for (auto& pass : f.passes)  // the opaque raster, which alone writes them, is then absent with its slots
        for (auto& use : pass.uses)
          if (use.access == Read && (use.slot == SlotRef::own(DrawId) || use.slot == SlotRef::own(Depth)))
            use.slot = SlotRef::input(lit_step::Seen, 0, use.slot.index == DrawId ? U(DrawnIds) : U(DrawnDepth));
    if (lit) f.passes.insert(f.passes.begin() + 1, PassTemplate{"clear left", Fill, 0, Axis::None, {own(left_slot(lists, airy && lists), Write, copy)}, {}, {}});
  }
  if (edges) {
    const bool pictures = lists && reads_pictures(nodes.front()), lines = airy && lists;
    const U at = edges_from(lists, lit, pictures, lines);
    const auto own = edges_own(lists, lit, pictures, lines);
    if (own.first != f.slots.size() || f.passes[at - 1].name != (lit ? "resolve left" : "resolve")) throw std::logic_error("view3d: the passes that clean edges lie elsewhere");
    for (auto& slot : edge_step::slots()) f.slots.push_back(std::move(slot));
    auto passes = edge_step::passes(nodes.front(), own);
    f.passes.insert(f.passes.begin() + at, std::make_move_iterator(passes.begin()), std::make_move_iterator(passes.end()));
    for (auto& name : edge_step::capacities()) f.capacities.push_back(std::move(name));
  }
  std::ranges::find(f.passes, "resolve", &PassTemplate::name)->uses.push_back(light_step::raised(cs));
  f.passes.insert(f.passes.begin(), light_step::clear());
  return f;
}

constexpr U kListRole = 6;  // the short lists' place in Fragment::capacities

// One edge record at most per pixel, after those of the tiles' light. The graph may ask for the layout
// before there is any view work; no CPU preparation or resident read here.
Bytes edge_records(const SizeContext& c, U capacity, bool lit) {
  const Bytes pixels = Bytes(c.width) * c.height, tiles = light_records(c.width, c.height);
  return std::clamp(c.learned[capacity].value_or(tiles + (lit ? first_edges(pixels) : std::max<Bytes>(1, pixels / 16))), tiles + 1, tiles + pixels);
}

const Count& count_of(const Sizes& s, std::string_view name) { return *std::ranges::find(s.counts, name, &Count::name); }

// The first four counts are the queue extents: total tickets, maximum
// tickets in any of that class's bands. They also key the Stream headers.
tail::Tickets pages(const Sizes& s) {
  tail::Tickets r;
  for (U k = 0; k < 4; ++k) {
    r.deep.tickets[k] = U(s.counts.at(k).total);
    r.deep.quantum[k] = U(*s.counts.at(k).worst);
  }
  const auto& lists = count_of(s, "lists");
  r.lists = {U(lists.total), U(*lists.worst)};
  return r;
}

// Store the resolved group bound beside the queue quanta: both CPU
// upload and recording must see the same value on every replay.
// The words of the nodes' pool, which follows the places in its slot.
U pool_words(const Sizes& s, U nodes) { return U((s.slots[nodes] - count_of(s, "place bytes").total) / 4); }
U group_limit(const Sizes& s) { return U(count_of(s, "group limit").total); }

// As the raster is given them: with those that the last chunk of each draw lacks.
Bytes triangles(const FrameData& f, ChunkRange r) { return Bytes(r.count) << f.triangle_ids().bits; }
// What is drawn of the things that are copied (copies.h).
enum class Copied : U { None = 0, Solid = 3, Fading = 4, Glass = 8, SeenThrough = Fading | Glass };  // a bit for each DrawList::Copied::Kind
constexpr Copied operator|(Copied a, Copied b) { return Copied(U(a) | U(b)); }
constexpr bool drawn(Copied which, DrawList::Copied::Kind kind) { return U(which) >> U(kind) & 1; }
bool draws_copies(const FrameData& f, Copied which) {
  return std::ranges::any_of(f.view3d.list->copied, [&](const auto& c) { return drawn(which, c.kind); });
}
// For a price: as many as the picture can well show, since how many it does show is known on the GPU alone.
Bytes copied_triangles(const FrameData& f, Copied which) {
  Bytes all = 0;
  for (const auto& c : f.view3d.list->copied)
    if (drawn(which, c.kind)) all += Bytes(c.rows) * (f.index_count(c.draw) / 3);
  return std::min(all, Bytes(f.width) * f.height);
}

// The tiles that a granted view resolves, ascending; none where it resolves the box. From the frame alone, so that the
// slot's size, its bytes and the dispatch agree.
std::span<const U> listed_tiles(const void* context, TileResolve choice) {
  if (choice == TileResolve::Never) return {};
  const auto& f = regions::FrameContext::from(context);
  if (!f.local()) return {};
  const auto box = f.middle_bounds();
  const Bytes tiles = Bytes((box.x1 + 7) / 8 - box.x0 / 8) * ((box.y1 + 7) / 8 - box.y0 / 8);
  if (choice == TileResolve::PerFrame && 2 * tiles < 3 * Bytes(f.active())) return {};
  return f.tiles().last(f.active());
}
// The list ends in tiles outside every view, to a whole row of csTiles' groups.
constexpr Bytes listed_bytes(std::size_t tiles) { return tiles ? (tiles + abi::kTilesPerRow - 1) * sizeof(U) : 0; }

// Frames whose air holds something have members of their own, the others' with the kernels that ask it beside the plain ones.
bool has_air(const FitContext& c) {
  const auto* f = dynamic_cast<const regions::FrameContext*>(static_cast<const regions::CompositeFrame*>(c.frame));
  const auto* d = f ? f->description.get() : nullptr;  // bad input is diagnosed later
  return d && asks_air(*d);
}
bool with_lines(const FitContext& c) {
  const auto* f = dynamic_cast<const regions::FrameContext*>(static_cast<const regions::CompositeFrame*>(c.frame));
  return f && f->description && has_lines(*f->description);
}
bool opaque_fits(const FitContext& c) {
  if (!raster_step::fits(c)) return false;
  if (reads_pictures(*c.nodes.front())) return c.within("cards read as pictures", 1, 0);
  if (!c.hard_ceiling_ps) return true;
  auto counts = raster_step::counts(c.frame, c.width, c.height);
  counts.push_back({"rows", c.height, 1});
  return c.within(counts);
}

// The step that lights a view: its own, but for lit.h's kWideLit and what lies over that, which say.
U light_of(const Node& view) { return view.params[view.kind && (view.kind->id == kWideLit || view.kind->id == kWideMaterialLit || view.kind->id == kShutterGlass || view.kind->id == kShutterMaterialGlass) ? 3 : 2].u; }

// Why the view's node is not the one that this frame's data was prepared for, or "".
std::string mismatch(const SizeContext& c, const FrameData& f) {
  const auto& p = c.nodes.front()->params;
  const U margin = raster_step::target_of(f, c.width, c.height).margin;
  if (p[0].hash == f.source->view->hash && p[1].hash == f.source->scene3->hash && p[2].u < f.view3d.steps.size() &&
      light_of(*c.nodes.front()) < f.view3d.steps.size() && c.width >= f.width && c.width == f.width + 2 * margin && c.height == f.height + 2 * margin)
    return c.nodes.front()->inputs.at(kSurfacePort).size() == f.view3d.products()
               ? "" : "the view's list of surfaces does not match the prepared description";
  return "view does not match the prepared description, step or preset";
}

// The cards' pictures, after the chunks: a CardPicture each, and the words of their places.
Bytes picture_bytes(const CardPictures* p) {
  return p ? p->cards.size() * sizeof(abi::CardPicture) + p->words.size() * sizeof(U) : 0;
}
// What a step's records hold, one part after another, and where each begins: the DrawRecords and a bit for each draw; the
// places and the looks that are not kept; the triangles' chunks where they are not kept; the cards' chunks; and what is read of
// their pictures.
struct Records {
  Bytes display, places, looks, chunks, more, pictures, end;
  explicit Records(const FrameData& f, U step) {
    const auto& v = f.view3d;
    const auto aligned = [](Bytes b) { return (b + 15) & ~Bytes(15); };  // a Look's
    display = v.record_count * sizeof(DrawRecord);
    places = aligned(display + v.display.size() * sizeof(U));
    looks = places + v.step_places * sizeof(abi::Place);
    chunks = looks + v.looks.size() * sizeof(abi::Look);
    more = chunks + (f.residence->chunks == Residence::kNowhere ? f.set->chunks.size() * sizeof(abi::Chunk) : 0);
    pictures = more + f.picture_chunks * sizeof(abi::Chunk);
    end = pictures + picture_bytes(f.pictures.at(step));
  }
};
Bytes numbered_records(const FrameData& f, U step) { return Records(f, step).end; }
// What engine.view3d has after its records where its shaders draw the lamps' whole light, a Mac's, and where in them; every
// implementation of it, its fused forms too, sizes its records by whole_records and writes them by put_whole.
Bytes whole_from(const FrameData& f, U step) { return (numbered_records(f, step) + 15) & ~Bytes(15); }
Bytes whole_records(const FrameData& f, U step) { return lit_step::whole(f) ? whole_from(f, step) + lit_step::bytes(f) : numbered_records(f, step); }
void put_whole(const FrameData& f, U step, U light, U width, std::span<std::byte> uniforms, std::span<std::byte> records) {
  if (!lit_step::whole(f)) return;
  const Bytes from = whole_from(f, step);
  const auto at = lit_step::whole_at(f, from);
  lit_step::put(f, step, light, width, records.data() + from);
  std::memcpy(uniforms.data() + offsetof(StepUniforms, whole), &at, sizeof at);
}
// The table that leads to them: the meshes, the surfaces given as a formula, the runs, one more of the copies' places, and the
// bodies' products, an address and a handle each, with a record of each light round lines; in words of 8 bytes, before the pictures'.
Bytes body_words(const FrameData& f) { return 2 * Bytes(body_count(*f.source->scene3)) + sizeof(abi::HaloAt) / sizeof(Bytes) * Bytes(std::popcount(halos_of(*f.source))); }
Bytes table_words(const FrameData& f) {
  return body_words(f) + (f.set->meshes.size() + f.view3d.list->surfaces.size()) * (sizeof(abi::Mesh) / sizeof(Bytes)) + (f.view3d.runs.size() + !f.view3d.list->copied.empty()) * (sizeof(abi::Run) / sizeof(Bytes));
}
// Of an 8 x 8's bits, and with the word that goes before more than one.
U bin_words(const CardPictures& p) { return p.tiles ? U(p.cards.size() + 31) / 32 : 0; }
Bytes bin_bytes(const FrameData& f, U step) {
  const U words = bin_words(*f.pictures.at(step));
  return Bytes((f.width + 7) / abi::kBin) * ((f.height + 7) / abi::kBin) * std::max(1u, words + (words > 1)) * sizeof(U);
}
Bytes runs_offset(const FrameData& f, U step) { return (bin_bytes(f, step) + 15) & ~Bytes(15); }
Bytes args_offset(const FrameData& f, U step) { return sizeof(abi::Shaded) + (table_words(f) + f.pictures.at(step)->products()) * sizeof(Bytes); }
Bytes address_bytes(const FrameData& f, U step) {
  return f.pictures.at(step) ? args_offset(f, step) + abi::kCardDraws : sizeof(abi::Shaded) + table_words(f) * sizeof(Bytes);
}
// The cards' chunks, and then what is read of their pictures.
void put_pictures(const FrameData& f, U step, std::byte* to) {
  const auto* pictures = f.pictures.at(step);
  if (!pictures) return;
  const U draws = f.source->scene3->draw_count, cards = U(pictures->cards.size());
  for (U i = 0; i < cards; ++i, to += sizeof(abi::Chunk)) {
    const abi::Chunk chunk{draws + pictures->cards[i].card, 0, 0, 0, abi::kCardChunk, i, 1, 0};
    std::memcpy(to, &chunk, sizeof chunk);
  }
  to += (f.picture_chunks - cards) * sizeof(abi::Chunk);
  for (U i = 0; i < cards; ++i) {
    const auto& c = pictures->cards[i];
    abi::CardPicture p{{c.plane[0], c.plane[1], c.plane[2], c.plane[3]}, draws + c.card, f.card_id(i),
                       cards * U(sizeof p / 4) + c.table, U(table_words(f)), {}, {float(c.pixels[4]), float(c.pixels[5])},
                       U(table_words(f) + pictures->products()), c.leans ? abi::kLeaning : c.depth};
    for (int k = 0; k < 4; ++k) p.across[k] = float(c.pixels[std::size_t(k)]);
    std::memcpy(to, &p, sizeof p), to += sizeof p;
  }
  std::memcpy(to, pictures->words.data(), pictures->words.size() * sizeof(U));
}

// Where a kernel shades (fragments.slang): the pixels in whole blocks, each with a head and a count; and the bytes of the
// places that their first see-through fragments have, in front of the pool for the others.
Bytes list_cells(U width, U height) { return Bytes(32) * ((width + 7) / 8) * ((height + 3) / 4); }
Bytes place_bytes(U width, U height) { return list_cells(width, height) * 4 * abi::kNear * sizeof(U); }

// Whether a guarded pool of `count` records of `words` can be addressed, with the largest request made of it at once.
bool addressable(Bytes count, U words, U request = 0) {
  return count && count <= (UINT32_MAX - Bytes(gpu::kBumpInFlight) * std::max(words, request)) / words;
}

// The pool is shared by the view. A failed allocation does not tell which fragment tipped it over.
std::string transparency_room(const FrameData& f, U width, U height, Bytes nodes) {
  std::string what = "transparency at " + std::to_string(width) + "x" + std::to_string(height) + ": ";
  if (nodes == kUnmeetableDemand)
    what += "could not follow a pixel's list of see-through fragments to its end";
  else
    what += "the frame asks for room for " + std::to_string(nodes) + " see-through fragments; it can address at most " +
            std::to_string(UINT32_MAX / 8 - gpu::kBumpInFlight);
  U count = 0;
  f.source->scene3->each_draw([&](U, const scene::Draw3& d) {
    if (!d.translucent || ++count > 4) return;
    what += count == 1 ? ". See-through surfaces: " : ", ";
    if (d.copied) what += std::to_string(DrawList::rows_of(d)) + " rows of ";
    what += "entity " + std::to_string(d.entity);
  });
  if (count > 4) what += " and " + std::to_string(count - 4) + " more";
  return what + ". Let fewer translucent surfaces overlap" + (nodes == kUnmeetableDemand ? "." : ", or render at a smaller --size.");
}

// The ticket queues of a view's lists, for a frame of c's extent: their counts, first in `s`, their bands, and the words
// of the plane that holds the heads, the lengths and then the tickets. `s.error` where they cannot be addressed.
Bytes queues(const SizeContext& c, bool apple, bool shaded, Sizes& s, Bytes transparent) {
  const Bytes pixels = Bytes(c.width) * c.height;
  const auto cost = tail::rates(apple);
  const auto limits = PoolLimits::for_view(c, apple);
  const U limit = limits.groups();
  // Start with at most one page per class. Learn actual ticket demands,
  // never a multiple of a different frame's node pool high-water mark.
  tail::Counts requested{};
  for (U k = 0; k < 4; ++k) {
    const Bytes demand = c.learned[2 + k].value_or(0);
    const U initial = tail::initial(cost, c.dispatch_bound_ps, limit, pixels, k);
    requested[k] = U(std::min(pixels, demand && demand != kUnmeetableDemand ? demand : initial));
  }
  const Bytes scratch = tail::scratch_words(shaded ? list_cells(c.width, c.height) : pixels);
  const auto q = limits.pages(requested);
  const auto lists_q = tail::list_pages(cost, c.dispatch_bound_ps, limit,
                                        std::min(pixels, c.learned[kListRole].value_or(tail::initial_lists(pixels))));
  if (!addressable(lists_q.tickets, 2, kGroupTickets)) {
    s.error = "list queue exceeds guarded pool addressing";
    return 0;
  }
  Bytes cells = scratch / 2 + lists_q.tickets;
  for (U k = 0; k < 4; ++k) {
    if (q.tickets[k] && !addressable(q.tickets[k], 2)) {
      s.error = "tail queue exceeds guarded pool addressing";
      return 0;
    }
    cells += q.tickets[k];
    s.counts.push_back({c.fragment.capacities[2 + k], q.tickets[k], q.quantum[k]});
  }
  s.bands = tail::Tickets{q, lists_q}.bands();
  if (cells > UINT32_MAX / 2 || s.bands > UINT32_MAX / 3) {
    s.error = "tail queue or argument offset exceeds word addressing";
    return 0;
  }
  s.counts.insert(s.counts.end(), {{"pages", s.bands, 1},
              {"peak page work ps", std::max(q.max_ps - cost.fixed, lists_q.work_ps(cost)), std::nullopt},
              {"transparent", transparent, std::nullopt}});
  s.counts.push_back({"lists", lists_q.tickets, lists_q.quantum});
  return cells * 2;
}

// abi::EdgeFrame's place among a view's records: after all else.
Bytes edges_at(const FrameData& f, bool lit, U step) { return ((lit ? numbered_records(f, step) + lit_step::bytes(f) : whole_records(f, step)) + 15) & ~Bytes(15); }
// The air of a view of one step, behind its uniforms and before the tiles listed there. Of such a view every tile that it
// resolves is listed: first those that have a body in the air and those that have something else there, which alone are worth
// the kernels that ask for it.
AirPicture air_picture(const FrameData& f, U width, U height, bool lines = true) { return {width, height, raster_step::target_of(f, width, height).margin, lines}; }
// Whether a view leaves the air out and keeps how near its things are (air_over.h).
bool keeps_near(const Node& view, const scene::FrameDescription& d) { return (view.kind->id == kWideLit || view.kind->id == kWideMaterialLit) && !d.scene3->densities.empty(); }
// Which of a view's tiles ask the air, and which its bodies too. Where it keeps how near its things are, all of them take the kernel that asks.
AirTiles split_of(const Node& view, const FrameData& f, const AirPicture& picture, U step, std::span<const U> tiles) {
  if (!keeps_near(view, *f.source)) return air_tiles(*f.source, picture, step, tiles);
  AirTiles all;
  if (!tiles.empty()) all.some.assign(tiles.begin(), tiles.end());
  else all.some.resize(std::size_t((picture.width + 7) / 8) * ((picture.height + 7) / 8)), std::iota(all.some.begin(), all.some.end(), 0u);
  return all;
}
// One of a pair's views (shutter.h) has none of the frame's lines: they are laid over what is looked up in it (lines_tiles.h).
bool draws_lines(const Node& view) { return view.kind->id != kWideLit && view.kind->id != kWideMaterialLit; }
Bytes air_of(const FrameData& f, U width, U height) { return air_bytes(*f.source, air_picture(f, width, height)); }
Bytes tile_bytes(const void* context, U width, U height, TileResolve choice) {
  const auto listed = listed_tiles(context, choice).size();
  if (!asks_air(*frame(context).source)) return listed_bytes(listed);
  return listed_bytes(listed ? listed : std::size_t((width + 7) / 8) * ((height + 7) / 8)) + 2 * (abi::kTilesPerRow - 1) * sizeof(U);  // three lists
}

// Films (see_through.slang) are blended where nothing asks which entity a pixel shows.
bool has_films(const Fragment& fragment, const FrameData& f, U step) {
  const auto named = [](const PassTemplate& p) { return std::ranges::any_of(p.uses, [](const UseTemplate& u) { return u.slot == SlotRef::own(Entities); }); };
  // A picture of a card may lie in front of one, and is read after them.
  return !f.pictures.at(step) && std::ranges::any_of(f.films(), [](const ChunkRange& r) { return r.count != 0; }) && std::ranges::none_of(fragment.passes, named);
}

// Whether the form reads the opaque raster of its surfaces' node, and draws none (kDrawnForm).
bool drawn_before(const Fragment& fragment) {
  return std::ranges::any_of(fragment.passes, [](const PassTemplate& p) { return std::ranges::contains(p.uses, SlotRef::input(lit_step::Seen, 0, DrawnDepth), &UseTemplate::slot); });
}

// A card may fit in its picture at some steps alone. Keep one set of paths in the frame and
// upload only those this step draws. The maps and the draws keep their original numbers.
template <class Take>
U each_glyph(const FrameData& f, U step, Take take) {
  const auto& v = f.view3d;
  const auto* pictures = f.pictures.at(step);
  if (!pictures || f.pictures.steps.size() == 1) {
    take(std::span(v.glyphs));
    return U(v.glyphs.size());
  }
  U n = 0;
  for (const auto& c : v.cards)
    if (!pictures->has(c.draw - f.source->scene3->draw_count)) {
      take(std::span(v.glyphs).subspan(c.first_glyph, c.glyphs));
      n += c.glyphs;
    }
  return n;
}

Sizes sizes(const SizeContext& c, bool apple, bool lists, bool shaded, bool lit, TileResolve choice, bool airy, bool edges_clean) {
  Sizes s;
  const FrameData* data;
  try {
    data = &frame(c.frame);
  } catch (const std::invalid_argument& error) {
    s.error = error.what();
    return s;
  }
  const auto& f = *data;
  const auto& v = f.view3d;
  s.error = mismatch(c, f);
  if (s.error.empty()) s.error = lit ? lit_step::refusal(c, f) : apple ? "" : lit_step::needed(f);
  if (!s.error.empty()) return s;
  const U step = c.nodes.front()->params[2].u;
  const auto* cards = f.pictures.at(step);
  if (const U port = picture_port(*c.nodes.front()); port < c.nodes.front()->inputs.size()) {
    const std::size_t expected = cards ? cards->makers() : 0;
    if (c.nodes.front()->inputs[port].size() != expected) {
      s.error = "the view's list of card pictures does not match the prepared step";
      return s;
    }
  }
  const Bytes pixels = Bytes(c.width) * c.height;
  const Bytes edges = edge_records(c, lists ? 1 : 0, lit);
  // Capacities are in records at the graph boundary and words at the GPU boundary.
  const Bytes nodes = lists ? std::max<Bytes>(1, c.learned[0].value_or(shaded ? pixels / 16 : pixels)) : 0;
  if (lists && !addressable(nodes, 8)) {
    s.error = transparency_room(f, c.width, c.height, nodes);
    return s;
  }
  // The resolve packs its dispatch's origin into 16 bits a side.
  if (!pixels || c.width > 65535 || c.height > 65535 || (lists && pixels > UINT32_MAX / 2) ||
      !addressable(edges, 16)) {
    s.error = "view exceeds guarded pool addressing";
    return s;
  }
  const Bytes report = lists ? sizeof(Report) : sizeof(SampleReport);
  const Bytes air = air_of(f, c.width, c.height);
  const auto bodies = bodies_port(*c.nodes.front());
  // A view that holds the light as it leaves things asks nothing of the air, and has no lines.
  if ((bodies ? c.nodes.front()->inputs[*bodies].size() : 0) != (keeps_near(*c.nodes.front(), *f.source) ? 0 : body_count(*f.source->scene3)) + (draws_lines(*c.nodes.front()) ? std::popcount(halos_of(*f.source)) : 0)) {
    s.error = "clouds are not drawn yet by what draws this view";
    return s;
  }
  if (air && !airy) {
    s.error = has_lines(*f.source) ? "lines in space are not drawn by what draws this view" : "light and mist in the air are not drawn yet by what draws this view";
    return s;
  }
  if (!shaded && f.source->scene3 && has_layers(*f.source->scene3)) {
    s.error = "a coat, a sheen and a gloss drawn out one way (anisotropy) are drawn by a Mac that traces rays, and this one doesn't";
    return s;
  }
  const U glyphs = each_glyph(f, step, [](auto) {});
  s.slots = {sizeof(StepUniforms) + air + tile_bytes(c.frame, c.width, c.height, choice), lit ? numbered_records(f, step) : whole_records(f, step), glyphs * sizeof(CardGlyph),
             v.curves.size() * sizeof(float), v.words.size() * sizeof(U), (v.list->entities.size() + v.entities.size()) * sizeof(U),
             report, report, report, address_bytes(f, step), 0, 0, 0};
  if (lit) s.slots[Draws] += lit_step::bytes(f), s.slots[Meshes] += lit_step::head_words(*c.nodes.front()) * sizeof(Bytes);
  if (shaded) s.slots[Shaded] = s.slots[Meshes];
  auto finish = [&](U limit) {
    if (edges_clean) {
      const Bytes counts = edge_counts(lists) + edge_step::kCountsBytes;
      s.slots[Initial] = s.slots[Slot::Readback] = s.slots[Counters] = counts;
      s.slots[Draws] = edges_at(f, lit, step) + edge_step::frame_bytes(f, regions::FrameContext::from(c.frame).view());
      edge_step::sizes(c, lists ? 7 : 1, s);
      if (!s.error.empty()) return;
    }
    s.counts.insert(s.counts.end(), {{"rows", c.height, 1}, {"pixels", pixels, c.width},
        {"opaque", triangles(f, f.opaque()) + copied_triangles(f, Copied::Solid), std::nullopt}, {"group limit", limit, std::nullopt}});
    if (c.slot_bytes_limit && std::max(std::ranges::max(s.slots), edges * 64) > c.slot_bytes_limit)
      s.error = "view requires banding: a slot exceeds the contiguous byte limit";
  };
  if (lit && !lists) s.slots.resize(LeftOverOpaque), s.slots.push_back(left_bytes(c.width, c.height));
  if (!lists) {
    finish(PoolLimits{pixels, c.slot_bytes_limit, c.dispatch_bound_ps, c.dispatch_limit, apple}.groups());
    return s;
  }
  const auto lists_words = queues(c, apple, shaded, s, triangles(f, f.translucent()) + copied_triangles(f, Copied::SeenThrough) + 2 * glyphs);
  if (!s.error.empty()) return s;
  const Bytes places = shaded ? place_bytes(c.width, c.height) : 0;
  s.slots.insert(s.slots.end(), {0, lists_words * 4, places + nodes * 32, Bytes(s.bands) * 12});
  if (shaded) s.slots.push_back(0);
  if (lit && drawn_before(c.fragment)) s.absent = {DrawId, Depth};
  const bool pictures = reads_pictures(*c.nodes.front());  // which numbers the slots after these: a frame's cards may all be out of its sight
  const auto runs = [&] {
    s.slots.push_back(runs_offset(f, step) + std::max<Bytes>(cards->tiles, 1) * abi::kRunBytes);
    s.counts.push_back({"card tiles", cards->tiles, std::nullopt});
  };
  if (pictures && !lit) runs();
  const ViewLines* lines = regions::FrameContext::from(c.frame).producers.lines.get();
  if (airy) s.slots.insert(s.slots.end(), 4, 0);
  if (lit) s.slots.push_back(left_bytes(c.width, c.height));
  if (pictures && lit) runs();
  if (shaded && (airy || !has_films(c.fragment, f, step))) s.extents.resize(s.slots.size());
  if (shaded && !has_films(c.fragment, f, step)) s.extents[FilmLight] = {1, 1};
  for (U k = 0; airy && k < 4; ++k)
    if (!lines || !(k < 2 ? lines->light : lines->shown)) s.extents[line_slot(pictures && !lit, k)] = {1, 1};
  if (airy) s.counts.push_back({"line quads", 2 * Bytes(lines ? lines->head.points : 0), std::nullopt});
  finish(PoolLimits::for_view(c, apple).groups());
  s.counts.push_back({"place bytes", places, std::nullopt});
  return s;
}

void prepare_step(const CpuContext& c, bool lists, bool lit, TileResolve choice, std::optional<float> edges) {
  const auto& f = frame(c.frame);
  const auto& v = f.view3d;
  const U k = c.nodes.front()->params[2].u;
  std::uint64_t written = 0;
  auto put = [&](Slot slot, auto data) {
    if (data.empty() || c.stream[slot].empty()) return;
    std::memcpy(c.stream[slot].data(), data.data(), data.size_bytes());
    written += data.size_bytes();
  };
  SampleReport samples{light_step::pool(c.width, c.height, c.sizes.output_bytes[0][3]), 0, 0};
  if (lists) {
    Report report{{0, pool_words(c.sizes, Nodes)}, samples.samples, 0, 0, {}};
    const auto q = pages(c.sizes);
    for (U i = 0; i < 4; ++i) report.queues[i].capacity = 2 * q.deep.tickets[i];
    report.lists.capacity = 2 * q.lists.tickets;
    put(Initial, std::span(&report, 1));
  } else {
    put(Initial, std::span(&samples, 1));
  }
  raster_step::upload(c.frame, k, raster_step::target_of(f, c.width, c.height), c.stream[Step], c.stream[Draws], c.handles);
  const U light = light_of(*c.nodes.front());
  if (light != k) raster_step::light_at(c.frame, light, c.stream[Step]);
  auto behind = c.stream[Step].subspan(sizeof(StepUniforms));
  const auto list = [&](std::span<const U> tiles) {
    const auto to = behind.first(listed_bytes(tiles.size()));
    std::ranges::copy(std::as_bytes(tiles), to.begin());
    std::ranges::fill(to.subspan(tiles.size_bytes()), std::byte{0xff});
    behind = behind.subspan(to.size()), written += to.size();
  };
  const auto tiles = listed_tiles(c.frame, choice);
  if (const Bytes air = air_of(f, c.width, c.height)) {
    const auto picture = air_picture(f, c.width, c.height, draws_lines(*c.nodes.front()));
    put_air(*f.source, picture, k, v.air_draw, v.air_look, U(table_words(f) - body_words(f)), behind.first(air));
    const bool bare = keeps_near(*c.nodes.front(), *f.source);
    if (bare) std::memcpy(behind.data() + offsetof(abi::AirHead, bare), &abi::kBareView, sizeof abi::kBareView);
    behind = behind.subspan(air), written += air;
    const auto split = split_of(*c.nodes.front(), f, picture, k, tiles);
    list(split.bodies), list(split.some), list(split.none);
  } else {
    list(tiles);
  }
  if (lit) lit_step::put(f, k, light, c.width, c.stream[Draws].data() + numbered_records(f, k)), written += lit_step::bytes(f);
  else put_whole(f, k, light, c.width, c.stream[Step], c.stream[Draws]), written += whole_records(f, k) - numbered_records(f, k);
  if (edges) {
    if (!c.stream[Initial].empty()) edge_step::put_counts(c.sizes, c.stream[Initial].data() + edge_counts(lists));
    edge_step::put_frame(c, f, *edges, !lit && !f.pictures.at(k), c.stream[Draws].data() + edges_at(f, lit, k));
  }
  auto glyphs = c.stream[Glyphs];
  if (!glyphs.empty()) each_glyph(f, k, [&](auto some) {
    const auto bytes = std::as_bytes(some);
    std::ranges::copy(bytes, glyphs.begin());
    glyphs = glyphs.subspan(bytes.size()), written += bytes.size();
  });
  put(Curves, std::span(v.curves));
  put(Words, std::span(v.words));
  if (const auto& own = v.list->entities; !c.stream[Entities].empty()) {
    std::ranges::copy(std::as_bytes(std::span(own)), c.stream[Entities].begin());  // none where only the GPU places objects
    if (!v.entities.empty()) std::memcpy(c.stream[Entities].data() + own.size() * sizeof(U), v.entities.data(), v.entities.size() * sizeof(U));
    written += (own.size() + v.entities.size()) * sizeof(U);
  }
  if (auto* counts = regions::CounterScope::current()) counts->view_stream_bytes += written;
}

Judgement judge_samples(U, std::span<const std::span<const std::byte>> words) {
  Judgement j;
  SampleReport r{};
  if (!words.empty() && words[0].size() >= sizeof r) std::memcpy(&r, words[0].data(), sizeof r);
  if (!r.samples.capacity || r.truncated || r.layers)
    j.exceeded("invalid opaque sample report", 0, 1);
  else if (r.samples.overflowed(gpu::BumpForm::Guarded))
    j.overflowed(0, r.samples.demand(gpu::BumpForm::Guarded) / 16);
  else
    j.needed(0, r.samples.demand(gpu::BumpForm::Guarded) / 16);
  return j;
}

Judgement judge_pools(bool requested, bool apple, std::span<const std::span<const std::byte>> words) {
  Judgement j;
  Report r{};
  if (!words.empty() && words[0].size() >= sizeof r) std::memcpy(&r, words[0].data(), sizeof r);
  if (r.truncated || !r.nodes.capacity || !r.samples.capacity) {
    // Not recoverable by growing a pool. Refuse before any output escapes,
    // and name the terminal failure at the retry's size check.
    j.overflowed(0, kUnmeetableDemand);
    return j;
  }
  constexpr auto form = gpu::BumpForm::Guarded;
  if (r.nodes.overflowed(form)) j.overflowed(0, r.nodes.demand(form) / 8);
  else j.needed(0, r.nodes.demand(form) / 8);
  // A partial list can introduce or remove sample differences in either
  // counting mode. Its edge demand is not a lower bound for a retry.
  if (!r.nodes.overflowed(form) && r.samples.overflowed(form))
    j.overflowed(1, r.samples.demand(form) / 16);
  else if (!r.nodes.overflowed(form)) j.needed(1, r.samples.demand(form) / 16);
  // Only a request-counting raster knows the final classes on an
  // incomplete fill. A granted-only fill can misclassify any pixel.
  if (!requested && r.nodes.overflowed(form)) return j;
  if (r.lists.overflowed(form)) j.overflowed(kListRole, r.lists.demand(form) / 2);
  for (U i = 0; i < 4; ++i) {
    const auto& q = r.queues[i];
    if (!q.overflowed(form)) {
      j.needed(2 + i, q.demand(form) / 2);
      continue;
    }
    // At zero grant the guarded counter still counts every requested
    // word. Only an Apple queue deferred for the target can grow from zero.
    const bool can_grow = q.capacity || (apple && tail::rates(apple).groups_within(PoolLimits::ceiling_ps(apple), i));
    j.overflowed(2 + i, can_grow ? q.demand(form) / 2 : kUnmeetableDemand);
  }
  return j;
}

void count_draw(U vertices) {
  if (auto* counts = regions::CounterScope::current()) {
    ++counts->view_draws;
    counts->view_triangles += vertices / 3;
  }
}
// Where the surfaces' chunks are in this recording, whose step's records are at `records`; 0 where they cannot be pinned.
Bytes chunks_at(const FrameData& f, std::span<const Bytes> kept, Bytes records) {
  return f.residence->chunks == Residence::kNowhere ? records + Records(f, 0).chunks : f.residence->chunks < kept.size() ? kept[f.residence->chunks] : 0;
}
// And the copies', as if its first were the frame's: their numbers follow all others. 0 for none. `product`: engine.copies'.
Bytes copied_chunks_at(const RecordContext& c, const FrameData& f, Bytes product) {
  return f.view3d.list->copied.empty() ? 0 : product + Copies::of_frame(c.frame, f).head.chunks_at * sizeof(U) - Bytes(f.chunk_count()) * sizeof(abi::Chunk);
}
// What the cards' glyphs are drawn with beside what `push` already has: what a card is judged against where something opaque is
// is a number, which leads to its draw through the frame's chunks, or the copies'. The view's list of surfaces is the pass's
// uses from `first` on (use_surfaces). False as put_table says.
bool push_table(RecordContext& c, gpu::PassEncoder& e, abi::Raster& push, const FrameData& f, U first, U step);
bool card_push(RecordContext& c, gpu::PassEncoder& e, const FrameData& f, abi::Raster& push, U first, U step) {
  if (body_words(f) && !push_table(c, e, push, f, first, step)) return false;  // what lies before a card is read by it
  if (!push.meshes) push.meshes = push.draws;  // no bodies, so nothing is read there: but every card's kernel with air names it
  push.first = 0, push.bits = f.triangle_ids().bits;
  push.chunks = chunks_at(f, f.residents() ? f.residents()->pin(c) : std::span<const Bytes>{}, push.draws);
  if (f.chunk_count() && !push.chunks) return false;
  if (f.view3d.list->copied.empty()) return push.chunks != 0;
  push.others = copied_chunks_at(c, f, e.address(c.uses[surface_uses(c, first).back()][0]));
  if (!f.chunk_count()) std::swap(push.chunks, push.others);  // the raster takes a pass whose first chunk is not the frame's own for the copies'
  return true;
}
// Where one of the surfaces that are made for the frame is, whose product is at `product`, as it is at a step.
abi::Mesh made_mesh(const FrameData& f, std::span<const Bytes> kept, const DrawList::Surface& surface, Bytes product, U step) {
  const U own = std::min(step, surface.steps() - 1);
  return {product + surface.vertices(own), surface.is_mesh() ? kept[f.residence->faces.at(surface.faces)] : product + surface.triangles(own)};
}
// Where all that a view's triangles are drawn and shaded from is in this recording: the head, and into `to`, which is read at
// `at`, the meshes, the surfaces given as a formula, whose products are the pass's uses from `first` on (use_surfaces), and the
// runs. Of `step` and of its uniforms and records at these addresses. None where something cannot be pinned: the recording is
// refused.
std::optional<abi::Shaded> put_table(RecordContext& c, const gpu::PassEncoder& e, const FrameData& f, U first, U step, Bytes uniforms, Bytes records,
                                     Bytes at, std::byte* to) {
  std::span<const Bytes> kept;
  if (const auto& all = f.residents(); all && all->size() && (kept = all->pin(c)).size() != all->size()) return {};
  const auto put = [&](const auto& x) { std::memcpy(to, &x, sizeof x), to += sizeof x, at += sizeof x; };
  for (std::size_t i = 0; i < f.set->meshes.size(); ++i) {
    const Bytes mesh = kept[f.residence->meshes[i]];
    put(abi::Mesh{mesh, mesh + f.set->meshes[i].packed.index_offset});
  }
  const auto uses = surface_uses(c, first);
  for (const auto& surface : f.view3d.list->surfaces) put(made_mesh(f, kept, surface, e.address(c.uses[uses[surface.group]][0]), step));
  const Records in(f, step);
  const auto& ids = f.triangle_ids();
  const Copies* copies = f.view3d.list->copied.empty() ? nullptr : &Copies::of_frame(c.frame, f);
  const Bytes copied = copies ? e.address(c.uses[uses.back()][0]) : 0;
  const abi::Shaded view{uniforms, records, at, chunks_at(f, kept, records), records + in.more,
                         copies ? copied + copies->head.chunks_at * sizeof(U) : 0, ids.bits, ids.chunks, f.picture_chunks, 0};
  for (std::size_t r = 0; r < f.view3d.runs.size(); ++r) {
    const PreparedView::Run& run = f.view3d.runs[r];
    const Bytes own = f.residence->runs.empty() || !f.residence->runs[r].serial ? 0 : kept[f.residence->runs[r].place];
    const Bytes looks = f.source->scene3->runs[r].run->draws.size() * sizeof(abi::Look);
    put(abi::Run{run.places == PreparedView::Run::kKept ? own + looks : records + in.places + run.places * sizeof(abi::Place),
                 run.looks == PreparedView::Run::kKept ? own : records + in.looks + run.looks * sizeof(abi::Look), f.source->scene3->runs[r].first, 0});
  }
  if (copies) put(abi::Run{copied + copies->places_of(step), copied + Bytes(copies->head.looks_at) * sizeof(U), 0, 0});
  if (const auto port = bodies_port(*c.nodes.front())) {
    const auto use = [&](U element, U component) { return U(std::ranges::find(c.tmpl.uses, SlotRef::input(*port, std::int32_t(element), component), &UseTemplate::slot) - c.tmpl.uses.begin()); };
    for (U k = 0; k < body_count(*f.source->scene3); ++k)
      if (const U whole = use(k, BodiesWhole); whole < c.uses.size()) put(e.address(c.uses[use(k, BodiesPlaces)][0])), put(e.handle(c.uses[whole][0]));
    U k = body_count(*f.source->scene3);
    for (const bool shown : {false, true}) {
      if (!(halos_of(*f.source) >> U(shown) & 1)) continue;
      if (const U light = use(k, HaloLight); light < c.uses.size()) {
        const auto& lines = regions::FrameContext::from(c.frame).producers.lines->head;
        const U width = U(lines.size[0]), height = U(lines.size[1]);
        const auto shape = halo_shape(*f.source, width, height, shown);
        auto halo = halo_at(shape.value(), (c.width - width) / 2);
        halo.light = e.handle(c.uses[light][0]), halo.where = e.handle(c.uses[use(k, HaloWhere)][0]), halo.between = c.device.samplerHandle({});
        put(halo);
      }
      ++k;
    }
  }
  return view;
}
// What a pass's draws of triangles push, but for which, at a step: its table has room for address_bytes. False as put_table
// says, and the pass is not ended.
bool push_table(RecordContext& c, gpu::PassEncoder& e, abi::Raster& push, const FrameData& f, U first, U step) {
  const TableRow row = c.table(e);
  if (row.bytes.empty()) return false;
  const auto view = put_table(c, e, f, first, step, push.step, push.draws, row.address, row.bytes.data());
  if (!view) return false;
  push.meshes = row.address, push.runs = view->runs, push.chunks = view->chunks, push.bits = view->bits;
  if (view->copies) push.others = view->copies - Bytes(f.chunk_count()) * sizeof(abi::Chunk);
  return true;
}
// The triangles of these chunks, in the order of the chunks.
void draw_ranges(gpu::PassEncoder& e, const raster_step::Pipelines& pipelines, abi::Raster push, const FrameData& f, std::span<const ChunkRange> ranges) {
  constexpr Bytes kMost = UINT32_MAX / 3;  // triangles of one draw
  const auto draw = [&](gpu::Pipeline* with, U from, U to) {
    for (Bytes at = Bytes(from) << push.bits, end = Bytes(to) << push.bits; at < end; at += kMost) {
      push.first = U(at);
      const U vertices = U(3 * std::min(kMost, end - at));
      e.draw(with, &push, sizeof push, vertices);
      count_draw(vertices);
    }
  };
  // Few draws of many triangles: where one-sided things and others take turns this often, the fragments ask.
  constexpr std::size_t kMostTurns = 512;
  const bool culls = pipelines.leaves_out && !f.mirrors && f.set->two_sided.size() <= kMostTurns;
  // Whether chunk `at` is in one of the ranges from `it` on, which follows it, and up to where that holds.
  const auto in = [](auto& it, const auto& all, U at, auto&& chunks) -> std::pair<bool, U> {
    while (it != all.end() && chunks(*it).first + chunks(*it).count <= at) ++it;
    if (it == all.end()) return {false, UINT32_MAX};
    const ChunkRange r = chunks(*it);
    return r.first <= at ? std::pair{true, r.first + r.count} : std::pair{false, r.first};
  };
  const auto after = [](U at, auto&& chunks) { return [at, chunks](const auto& x) { return chunks(x).first + chunks(x).count <= at; }; };
  const auto imaged_chunks = [](const DrawSet::Imaged& x) { return x.chunks; };
  for (const ChunkRange& r : ranges) {
    auto imaged = std::ranges::partition_point(f.set->imaged, after(r.first, imaged_chunks));
    auto two = std::ranges::partition_point(f.set->two_sided, after(r.first, std::identity{}));
    gpu::Pipeline* now = nullptr;
    bool one_sided = false;
    U from = r.first;
    for (U at = r.first, end = r.first + r.count, to; at < end; at = to) {
      const auto [has, images_to] = in(imaged, f.set->imaged, at, imaged_chunks);
      const auto [both, both_to] = culls ? in(two, f.set->two_sided, at, std::identity{}) : std::pair{true, UINT32_MAX};
      to = std::min({end, images_to, both_to});
      const auto how = has ? imaged->images : DrawList::Images::None;
      const bool one = !both;
      gpu::Pipeline* const with = how == DrawList::Images::Holes  ? pipelines.cut
                                  : how == DrawList::Images::Some ? culls ? pipelines.facing_images : pipelines.images
                                  : culls                         ? pipelines.facing
                                                                  : pipelines.whole;
      if (with != now || one != one_sided) {
        if (now) draw(now, from, at);
        if (one != one_sided) e.cull(one ? gpu::CullFaces::Back : gpu::CullFaces::None);
        now = with, one_sided = one, from = at;
      }
    }
    if (now) draw(now, from, r.first + r.count);
    if (one_sided) e.cull(gpu::CullFaces::None);
  }
}
// The triangles of the copies of these kinds, in a pass whose first use of the surfaces is `first`. Their chunks have the
// numbers after all others; of each kind so many are drawn as the product says.
void draw_copies(const RecordContext& c, gpu::PassEncoder& e, const raster_step::Pipelines& pipelines, abi::Raster push, const FrameData& f, Copied which, U first) {
  if (!draws_copies(f, which)) return;
  using Kind = DrawList::Copied::Kind;
  const Copies& all = Copies::of_frame(c.frame, f);
  const U product = c.uses[surface_uses(c, first).back()][0];
  std::swap(push.chunks, push.others);
  const bool turned = std::ranges::any_of(f.view3d.steps, &StepUniforms::mirrored);
  for (const Kind kind : {Kind::Opaque, Kind::Holes, Kind::Fading, Kind::Glass}) {
    if (all.head.first_unit[U(kind)] == all.head.first_unit[U(kind) + 1] || !drawn(which, kind)) continue;
    const auto any = [&](auto&& is) { return std::ranges::any_of(f.view3d.list->copied, [&](const auto& d) { return d.kind == kind && is(d.draw); }); };
    const bool images = any([&](U draw) { return f.view3d.list->images(draw) != DrawList::Images::None; });
    push.first = (f.chunk_count() + all.head.first_chunk[U(kind)]) << push.bits;
    gpu::Pipeline* const asking = kind == Kind::Holes ? pipelines.cut : images ? pipelines.images : pipelines.whole;
    const bool split = pipelines.leaves_out && !turned && !any([&](U draw) { return (f.view3d.list->flags[draw] & kFlagDoubleSided) != 0; });
    if (split) {  // whether a copy mirrors the GPU knows: one of the two draws nothing
      e.cull(gpu::CullFaces::Back);
      e.drawIndirect(kind == Kind::Holes ? pipelines.cut : images ? pipelines.facing_images : pipelines.facing, &push, sizeof push, product, 4 * abi::kCopiesFacing + U(kind) * 16);
      e.cull(gpu::CullFaces::None);
      e.drawIndirect(asking, &push, sizeof push, product, 4 * abi::kCopiesAsking + U(kind) * 16);
    } else {
      e.drawIndirect(asking, &push, sizeof push, product, U(kind) * 16);
    }
    if (auto* counts = regions::CounterScope::current()) counts->view_draws += split ? 2 : 1;
  }
}
// The triangles of these chunks at a step, and of these copies. False as push_table says.
bool draw_chunks(RecordContext& c, gpu::PassEncoder& e, const raster_step::Pipelines& pipelines, abi::Raster push, const FrameData& f,
                 std::span<const ChunkRange> ranges, Copied which, U first, U step) {
  if (!draws_copies(f, which) && std::ranges::all_of(ranges, [](const ChunkRange& r) { return !r.count; })) return true;
  if (!push_table(c, e, push, f, first, step)) return false;
  draw_ranges(e, pipelines, push, f, ranges);
  draw_copies(c, e, pipelines, push, f, which, first);
  return true;
}

enum Pipeline : U { OpaqueMesh, BuildMesh, BuildCards, ResolveLists, MakeArguments, FirstTail, FoldLists = FirstTail + 4, ListedResolve, CutMesh, BlendFilms,
                    SortTiles, CardSurfaces, JoinLists, CardResolve,  // the last with its other, as ResolveLists, ListedResolve; a lit view's the one of CardsOver, and then its two where some cards stand in light
                    JoinSheets, SheetsOver, OpaqueCutMesh = 3 };
// Of a frame whose air holds something, each of its pipelines (images_step::of_frame) is there three times (images_step::with_air):
// `part` of them that don't ask the air, as many that do, and those that find bodies there as well. `all`: where those begin that
// know everything that the frame's air holds. The lines' raster stands after all of them.
constexpr U kLinePipelines = 1;
struct InAir {
  U part, all;
};
InAir in_air(const FrameData& f, std::span<gpu::Pipeline* const> pipelines) {
  if (!asks_air(*f.source)) return {U(pipelines.size()), 0};
  const U part = U((pipelines.size() - kLinePipelines) / 3);
  return {part, body_count(*f.source->scene3) || halos_of(*f.source) ? 2 * part : part};
}
// engine.lit3d's resolves once more, before the last: whole, by tiles, for each of LitFor's frames past the first; and then what
// does the pixels that they leave, for a frame without light from all round and for one with it. With a package's materials suns
// alone save nothing: of those frames there is one, Around.
enum LitFor : U { Suns = 1, Around = 2, kLitFor = 4 };
constexpr U kResolves = 2;
constexpr U lit_resolves(bool materials) { return (materials ? 1 : kLitFor - 1) * kResolves + 2; }

// The threads of a view's resolve: four a pixel, one a sample, for Apple's opaque member alone, where the other has not
// been timed. A lit view shades from triangle numbers there too, which only the other does.
enum class Threads : U { Samples, Pixels };
constexpr Threads threads_of(bool apple, bool lists, bool lit) { return apple && !lists && !lit ? Threads::Samples : Threads::Pixels; }

U distinct_inputs(const RecordContext& c, U port) {
  const auto& list = c.nodes.front()->inputs.at(port);
  U n = 0;
  for (std::size_t i = 0; i < list.size(); ++i) n += std::none_of(list.begin(), list.begin() + std::ptrdiff_t(i), [&](const auto& x) { return x.node == list[i].node; });
  return n;
}

// Where a view's Shaded is among its addresses.
Bytes shaded_at(const RecordContext& c, bool lit) { return lit ? lit_step::head_words(*c.nodes.front()) * sizeof(Bytes) : 0; }

// The runs of tiles that the frame can show: opaque ones for the raster, the others for the lists. Of a lit view, whose
// surfaces were drawn before, all are for its pixels.
void sort_cards(RecordContext& c, bool lit) {
  const auto& f = frame(c.frame);
  const U step = c.nodes.front()->params[2].u;
  const auto& pictures = *f.pictures.at(step);
  auto* e = c.open();
  if (!e) return;
  abi::SortCards push{};
  push.apart = lit, push.shaded = e->address(c.uses[1][0]) + shaded_at(c, lit), push.bins = e->address(c.uses[0][0]), push.runs = push.bins + runs_offset(f, step);
  for (U i = 0; i < pictures.cards.size(); ++i)
    for (const auto& s : pictures.cards[i].shown) {
      push.card = i, push.product = s.product;
      push.x0 = s.x0, push.y0 = s.y0, push.x1 = s.x1, push.y1 = s.y1, push.x = s.x, push.y = s.y, push.across = s.across;
      e->dispatch(c.pipelines[SortTiles], &push, sizeof push, ((s.x1 - s.x0 + abi::kRunTiles - 1) / abi::kRunTiles + 7) / 8, (s.y1 - s.y0 + 7) / 8);
    }
  e->end();
}

// The block as the kernels that shade read it (resolve.slang under VIEW_IDS): `entity` lies before the other textures.
abi::Resolve shaded_order(abi::Resolve p) {
  const auto entity = p.entity;
  p.entity = p.edge, p.edge = p.s, p.s = p.ow, p.ow = p.opaque_draw, p.opaque_draw = entity;
  return p;
}

// On Metal even one card can put a 5K view past the dispatch ceiling. Its two passes take whole rows,
// firstRow to width, with the last group's extra threads turned away (VIEW_CARD_ROWS).
void card_rows(RecordContext& c, gpu::PassEncoder& e, U pipeline, abi::Resolve push) {
  push = shaded_order(push);
  U rows = c.height;
  if (c.tmpl.cut) {
    push.first_row = U(c.chunk.begin), push.width = U(c.chunk.end);
    rows = push.width - push.first_row;
  }
  e.dispatch(c.pipelines[pipeline], &push, sizeof push, (c.width + 7) / 8, (rows + 7) / 8);
}

// The cards of the pixels that have a list join it.
void join_cards(RecordContext& c, bool lit) {
  const auto& f = frame(c.frame);
  auto* e = c.open();
  if (!e) return;
  const auto addr = [&](U i) { return e->address(c.uses[i][0]); };
  e->bump({4, 0, pool_words(c.sizes, Nodes), 8 * abi::kFlatNodes, 0, gpu::BumpForm::Guarded});
  abi::Resolve push{};
  push.step = addr(0), push.draws = addr(1), push.heads = addr(2), push.nodes = addr(3), push.report = addr(4) + offsetof(Report, samples);
  push.opaque_color = addr(5) + shaded_at(c, lit), push.opaque_draw = e->handle(c.uses[6][0]), push.opaque_depth = e->handle(c.uses[7][0]);
  card_rows(c, *e, in_air(f, c.pipelines).all + (f.sheets() ? JoinSheets : JoinLists), push);
  e->end();
}

// Where the kernel that asks for a pixel's lines finds their pictures, whose uses are four from `first` on: in the pass's table.
// `later`: a lit view whose cards lie over what is stored. 0 where the recording is refused.
Bytes put_lines(RecordContext& c, const gpu::PassEncoder& e, bool pictures, bool later) {
  const TableRow row = c.table(e);
  if (row.bytes.empty()) return 0;
  const auto& all = regions::FrameContext::from(c.frame).producers.lines;
  const U first = U(std::ranges::find(c.tmpl.uses, SlotRef::own(line_slot(pictures, 0)), &UseTemplate::slot) - c.tmpl.uses.begin());
  abi::LinesSeen seen{};
  for (U k = 0; k < 2; ++k) seen.light[k] = e.handle(c.uses[first + 2 * k][0]), seen.more[k] = e.handle(c.uses[first + 2 * k + 1][0]);
  seen.pictures = all ? U(all->light) | U(all->shown) << 1 | (later ? abi::kLinesLater : 0) : 0;
  std::memcpy(row.bytes.data(), &seen, sizeof seen);
  return row.address;
}
void draw_lines(RecordContext& c, bool lit, bool shown) {
  const auto& f = frame(c.frame);
  const auto& all = regions::FrameContext::from(c.frame).producers.lines;
  const gpu::Attachment targets[] = {{.use = 2}, {.use = 3}};
  auto* e = c.list.render(c.pass, targets, {});
  if (!e) return;
  if (all && (shown ? all->shown : all->light)) {
    const U product = surface_uses(c, 4)[f.view3d.list->surface_groups];
    const U table = U(std::ranges::find(c.tmpl.uses, SlotRef::own(Shaded), &UseTemplate::slot) - c.tmpl.uses.begin());
    const Bytes bodies = table == c.tmpl.uses.size() ? 0  // resolve_pixel.slang's viewBodies
                                                     : e->address(c.uses[table][0]) + sizeof(abi::Shaded) + ((lit ? lit_step::head_words(*c.nodes.front()) : 0) + table_words(f) - body_words(f)) * sizeof(Bytes);
    const abi::LinesDrawn push{e->address(c.uses[product][0]), f.source->scene3->densities.empty() ? 0 : e->address(c.uses[0][0]) + sizeof(StepUniforms),
                               bodies, std::min(c.nodes.front()->params[2].u, all->head.steps - 1),  // past them: the view whose light is the steps' mean, over which no line changes
                               shown, e->handle(c.uses[1][0])};
    e->draw(c.pipelines.back(), &push, sizeof push, 6 * all->head.points);
    count_draw(6 * all->head.points);
  }
  e->end();
}

// The cards of the others, over what the resolve has stored.
void cards_over(RecordContext& c, bool lines) {
  const auto& f = frame(c.frame);
  auto* e = c.open();
  if (!e) return;
  const auto addr = [&](U i) { return e->address(c.uses[i][0]); };
  const auto tex = [&](U i, U k) { return e->handle(c.uses[i][k]); };
  e->bump({3, offsetof(Report, samples), U(c.sizes.output_bytes[0][3] / 4), 16, 0, gpu::BumpForm::Guarded});
  abi::Resolve push{};
  push.step = addr(0), push.draws = addr(1), push.heads = addr(2), push.report = addr(3) + offsetof(Report, samples);
  push.opaque_color = addr(4) + shaded_at(c, true), push.opaque_draw = tex(5, 0), push.opaque_depth = tex(6, 0);
  push.ow = tex(8, 0), push.s = tex(8, 1), push.edge = tex(8, 2), push.store = e->address(c.uses[8][3]), push.entity = ~Bytes{0};
  if (lines && !(push.lines = put_lines(c, *e, false, true))) return;
  card_rows(c, *e, in_air(f, c.pipelines).all + (f.sheets() ? SheetsOver : CardResolve), push);
  e->end();
}

void record(RecordContext& c, bool requested, bool lists, bool shaded, bool lit, bool materials, bool airy, TileResolve choice, Threads threads, U edges) {
  if (c.template_index-- == 0) return light_step::record_clear(c, c.width, c.height);
  const U step = c.nodes.front()->params[2].u;
  const bool pictures = shaded && lists && reads_pictures(*c.nodes.front()), lines = airy && lists;
  if (const U from = edges_from(lists, lit, pictures, lines); edges && c.template_index >= from) {
    if (c.template_index < from + edge_step::kPasses) {
      const auto& f = frame(c.frame);
      const auto pipelines = images_step::of_frame(c, !f.view3d.images.empty()).subspan(edges, edge_step::kPipelines);
      return edge_step::record(c, c.template_index - from, edges_own(lists, lit, pictures, lines), edges_at(f, lit, step), pipelines);
    }
    c.template_index -= edge_step::kPasses;
  }
  const U pass = pass_of(c.template_index, shaded, lists, lit, pictures, lines);
  const auto pipelines = c.pipelines;
  c.pipelines = images_step::of_frame(c, !frame(c.frame).view3d.images.empty());
  switch (pass) {
    case WriteAddresses: return id_step::record_addresses(c, airy ? c.pipelines[in_air(frame(c.frame), c.pipelines).part - 1] : c.pipelines.back(), lit, pictures);
    case LightLines:
    case ShownLines: return draw_lines(c, lit, pass == ShownLines);
    case ClearBins: c.list.fill(c.pass, 0, bin_bytes(frame(c.frame), step), 0); return;
    case SortCards: return sort_cards(c, lit);
    case JoinCards: return join_cards(c, lit);
    case CardsOver: return cards_over(c, lines);
    case ClearLeft: c.list.fill(c.pass, 0, kLeftHead, 0); return;
    case ClearHeads: c.list.fill(c.pass, 0, c.sizes.slots[Heads], 0); return;
    case InitCounters:
    case ReportPools: c.list.copy(c.pass, 0, 0, c.sizes.slots[Counters]); return;
  }
  const auto& f = frame(c.frame);
  const auto& v = f.view3d;
  const bool films = pass == Films, build = pass == Build || films;  // both draw see-through surfaces
  const bool blended = shaded && lists && (c.sizes.extents.size() <= FilmLight || c.sizes.extents[FilmLight] != std::array<U, 2>{1, 1});
  const U film_use = U(std::ranges::find(c.tmpl.uses, SlotRef::own(FilmLight), &UseTemplate::slot) - c.tmpl.uses.begin());
  const bool opaque = pass == Opaque;
  // Only graph can certify the reader set, including retry carries and
  // publication. The scissor leaves the viewport and clears whole: an
  // exterior pixel has no list, so only the resolve could write it.
  const auto& r = c.needed;
  const bool empty = !r.width || !r.height;
  const bool restricted = r.width != c.width || r.height != c.height;
  const gpu::RenderArea area = restricted && !empty ? gpu::RenderArea{r.x, r.y, r.width, r.height}
                                                   : gpu::RenderArea{};
  const gpu::Attachment extent{.use = 10, .discard = true, .store = false};
  gpu::Attachment targets[] = {{.use = 2}, {.use = 3}, {.use = 4}};  // where a kernel shades, no colour
  const auto [part, air] = in_air(f, c.pipelines);
  targets[shaded ? 1 : 2].store = lists || air;  // the depth, for the build and for the air before it
  const gpu::Attachment film{.use = film_use};
  auto* e = films ? c.list.render(c.pass, {&film, 1}, blended ? area : gpu::RenderArea{})
                  : build ? c.list.render(c.pass, {shaded ? &raster_step::kOverOpaque : &extent, 1}, area)
                  : opaque ? c.list.render(c.pass, std::span(targets).first(shaded ? 2 : 3), area) : c.open();
  if (!e) return;
  auto addr = [&](U i) { return e->address(c.uses[i][0]); };
  auto tex = [&](U i) { return e->handle(c.uses[i][0]); };
  if (pass == Arguments) {
    const U count = U(c.chunk.end - c.chunk.begin);
    const U groups = std::min((count + 31) / 32, group_limit(c.sizes));
    const auto q = pages(c.sizes);
    const TailArgs push{addr(0) + offsetof(Report, queues), addr(1), q.deep.quantum,
                        U(c.chunk.begin), count, requested ? addr(0) : 0, groups * 32, q.lists.quantum, {}};
    e->dispatch(c.pipelines[MakeArguments], &push, sizeof push, groups);
    e->end();
    return;
  }
  auto* counts = regions::CounterScope::current();
  const U lit_for = (v.around.empty() ? 0 : Around) | (lit && !materials && !has_panel(*f.source->scene3) ? Suns : 0);
  const auto lit_pipeline = [&](U from, U which) { return c.pipelines[from + part - 1 - lit_resolves(materials) + which]; };
  // Which of the resolves: whole, by tiles. `from`: where its part begins (InAir).
  const auto resolver = [&](U from, U which) {
    if (pictures && !lit) return c.pipelines[from + CardResolve + which];
    if (lit && lit_for) return lit_pipeline(from, (materials ? 0 : lit_for - 1) * kResolves + which);
    constexpr U with_lists[] = {ResolveLists, ListedResolve};
    return c.pipelines[from + (lists ? with_lists[which] : 1 + which)];
  };
  if (pass == Resolve || pass == Tail || pass == ResolveLeft) {
    const U counter = lists ? 4 : 2;
    const U output = counter + (lit ? 2 : 3);
    const auto& y = c.uses[output];
    const bool deep = pass == Tail, left = pass == ResolveLeft;
    const U left_use = U(std::ranges::find(c.tmpl.uses, SlotRef::own(left_slot(lists, airy && lists)), &UseTemplate::slot) - c.tmpl.uses.begin());
    const bool ids = c.tmpl.uses.size() > output + 1 && c.tmpl.uses[output + 1].slot == SlotRef::own(Entities);
    const auto q = lists ? pages(c.sizes) : tail::Tickets{};
    const auto page = deep ? q.page(c.repetition) : tail::Page{};
    if (lists && pass == Resolve) {
      for (U i = 0; i < 4; ++i)
        e->bump({counter, offsetof(Report, queues) + i * sizeof(gpu::BumpCounterWords), 2 * q.deep.tickets[i], 2, 0,
                 gpu::BumpForm::Guarded});
      e->bump({counter, offsetof(Report, lists), 2 * q.lists.tickets, kGroupTickets, 0, gpu::BumpForm::Guarded});
    }
    const U offset = lists ? offsetof(Report, samples) : 0;
    e->bump({counter, offset, U(c.sizes.output_bytes[0][3] / 4), 16, 0, gpu::BumpForm::Guarded});
    const U ticket = deep && page.count ? U(tail::scratch_words(shaded ? list_cells(c.width, c.height) : Bytes(c.width) * c.height) + 2 * page.first) : 0;
    const auto depth = std::ranges::find_if(c.tmpl.uses, [](const UseTemplate& u) { return u.slot == SlotRef::own(Depth) || u.slot == SlotRef::input(lit_step::Seen, 0, DrawnDepth); });
    abi::Resolve push{addr(0), addr(1), lists ? addr(2) : 0, lists ? addr(3) : 0, ids ? addr(output + 1) : 0,
                            addr(counter) + offset, e->address(y[3]), deep ? page.count : U(c.chunk.begin),
                            deep ? ticket : c.width, 0,
                            shaded ? addr(counter + 1) + (lit ? lit_step::head_words(*c.nodes.front()) * sizeof(Bytes) : 0) : tex(counter + 1),
                            !lit ? tex(counter + 2) : deep ? 0 : addr(left_use), e->handle(y[0]), e->handle(y[1]),
                            e->handle(y[2]), ids ? tex(output + 2) : blended && !deep ? tex(film_use) : ~Bytes{0}, depth != c.tmpl.uses.end() ? tex(U(depth - c.tmpl.uses.begin())) : 0};
    if (airy && lists && !(push.lines = put_lines(c, *e, pictures && !lit, pictures && lit))) return;
    if (shaded) push = shaded_order(push);
    if (left) {
      auto* by = lit_pipeline(0, lit_resolves(materials) - 2 + !v.around.empty());
      if (c.tmpl.cut) e->dispatch(by, &push, sizeof push, (c.width + 63) / 64, U(c.chunk.end - c.chunk.begin));
      else e->dispatchIndirect(by, &push, sizeof push, c.uses[left_use][0], 0);
    } else if (deep) {
      e->dispatchIndirect(c.pipelines[air + FirstTail + page.bucket], &push, sizeof push,
                          c.uses.back().front(), Bytes(c.repetition) * 12);
    } else {
      // Only what is needed of this chunk; what lies outside a grant stays unwritten, and the build
      // left it no list, so no ticket or edge record either. A chunk with nothing needed still
      // dispatches one group: the number of dispatches is part of the pass's cost.
      const auto& need = c.needed;
      U x0 = need.x / 8, x1 = (need.x + need.width + 7) / 8;
      U y0 = std::max(need.y, U(c.chunk.begin)), y1 = std::min(need.y + need.height, U(c.chunk.end));
      const bool none = !need.width || y0 >= y1;
      if (none) x0 = 0, x1 = 1, y0 = U(c.chunk.begin), y1 = y0 + 1;
      const U limit = group_limit(c.sizes);
      const U high = threads == Threads::Pixels ? abi::kPixelsSide : 1;  // a group's rows
      // The grant is the composite's box: any other reader's statement would not be about its tiles.
      const auto tiles = restricted && !none && limit >= 8 * abi::kTilesPerRow ? listed_tiles(c.frame, choice)
                                                                                : std::span<const U>{};
      const auto box = regions::FrameContext::from(c.frame).middle_bounds();
      const bool ours = !tiles.empty() && regions::Rect{need.x, need.y, need.x + need.width, need.y + need.height} == box;
      if (ours || (air && !restricted && limit >= abi::kTilesPerRow)) {
        // Those of the chunk's rows; one that two chunks share is in both, and each resolves its own rows of it.
        const U across = (c.width + 7) / 8;
        push.width = U(c.chunk.begin) | U(c.chunk.end) << 16;
        Bytes place = air_of(f, c.width, c.height);
        const auto draw = [&](std::span<const U> of, U part_at, bool always) {
          const Bytes here = std::exchange(place, place + listed_bytes(of.size()));
          const auto from = std::ranges::lower_bound(of, U(c.chunk.begin) / 8 * across);
          const auto to = std::ranges::lower_bound(of, (U(c.chunk.end) + 7) / 8 * across);
          if (from == to && !always) return;
          const U count = std::max(1u, U(to - from));  // with none, a tile outside the chunk's rows
          push.first_row = U(from - of.begin()) + U(here / sizeof(U));
          if (counts) counts->view_resolve_pixels += Bytes(to - from) * 64;
          e->dispatch(resolver(part_at, 1), &push, sizeof push, (threads == Threads::Pixels ? 1 : 8) * std::min(count, abi::kTilesPerRow),
                      (count + abi::kTilesPerRow - 1) / abi::kTilesPerRow);
        };
        if (air) {
          const U k = c.nodes.front()->params[2].u;
          const auto split = split_of(*c.nodes.front(), f, air_picture(f, c.width, c.height, draws_lines(*c.nodes.front())), k, tiles);
          draw(split.bodies, 2 * part, false), draw(split.some, part, false), draw(split.none, 0, false);
        } else {
          draw(tiles, 0, true);
        }
        e->end();
        return;
      }
      if (counts && !none) counts->view_resolve_pixels += Bytes(x1 - x0) * 8 * (y1 - y0);
      if (threads == Threads::Pixels) push.width = std::min(8 * x1, c.width) | y1 << 16;
      // One dispatch on every device there is. Where fewer groups are allowed, as tests have it, several: a kernel for that
      // alone would be made for every frame, and a pipeline that the device's limits can't reach isn't made.
      for (U y = y0; y < y1; y += high * limit)
        for (U x = x0; x < x1; x += limit) {
          push.first_row = x << 16 | y;
          e->dispatch(resolver(air, 0), &push, sizeof push, std::min(x1 - x, limit), std::min((y1 - y + high - 1) / high, limit));
        }
    }
    e->end();
    return;
  }
  abi::Raster push{};
  push.step = addr(0);
  push.draws = addr(1);
  if (build) {
    push.opaque_depth = tex(5);
    push.opaque_draw = tex(6);
    push.heads = addr(7);
    push.counter = addr(8);
    push.nodes = addr(9);
    if (lit) push.shaded = addr(kBuildUses - shaded) + lit_step::head_words(*c.nodes.front()) * sizeof(Bytes);
    e->bump({8, 0, pool_words(c.sizes, Nodes), 8, 0, gpu::BumpForm::Guarded});
  }
  if (counts && opaque) {
    counts->view_raster_pixels += Bytes(r.width) * r.height;
    counts->restricted_views += restricted;
  }
  // Width zero means *whole* to the GPU layer. Keep the clears and
  // guarded counters above, but submit no geometry for an empty grant.
  if (empty || (films && !blended)) {
    e->end();
    return;
  }
  const ChunkRange all[] = {build ? f.translucent() : f.opaque()};
  const auto some = films ? f.films() : f.listed();
  const U cut = lists ? CutMesh : OpaqueCutMesh;
  if (!draw_chunks(c, *e, build    ? images_step::of_draws(pipelines, air + (films ? BlendFilms : BuildMesh))
                          : shaded ? images_step::of_draws(pipelines, OpaqueMesh, cut)
                                   : images_step::of_draws(pipelines, lit_step::whole(f), OpaqueMesh, cut, pipelines.size() / 4 - 1), push, f,
                   build && blended ? std::span<const ChunkRange>(some) : std::span<const ChunkRange>(all),
                   films ? Copied::None : build ? Copied::SeenThrough : Copied::Solid,
                   build ? kBuildUses - shaded + lit : kOpaqueUses - shaded, c.nodes.front()->params[2].u)) return;
  if (build && !films && c.sizes.slots[Glyphs]) {
    push.glyphs = addr(2);
    push.curves = addr(3);
    push.words = addr(4);
    if (!card_push(c, *e, f, push, kBuildUses - shaded + lit, c.nodes.front()->params[2].u)) return;
    const U vertices = 6 * U(c.sizes.slots[Glyphs] / sizeof(CardGlyph));
    e->draw(c.pipelines[air + BuildCards], &push, sizeof push, vertices);
    count_draw(vertices);
  }
  if (pictures && opaque) {
    const U shaded_use = U(c.uses.size()) - 1;
    push.words = addr(shaded_use - 1) + runs_offset(f, step);
    push.glyphs = addr(1) + Records(f, step).pictures;
    e->drawIndirect(c.pipelines[CardSurfaces], &push, sizeof push, shaded_use, args_offset(f, step));
  }
  e->end();
}

}  // namespace

namespace parts {
const FrameData& frame(const void* context) { return view3d::frame(context); }
std::string mismatch(const SizeContext& c, const FrameData& f) { return view3d::mismatch(c, f); }
Cost raster_cost(bool apple, const char* triangles) { return view3d::raster_cost(apple, triangles); }
Bytes edge_records(const SizeContext& c, U capacity) { return view3d::edge_records(c, capacity, false); }
Bytes triangles(const FrameData& f, ChunkRange r) { return view3d::triangles(f, r); }
Bytes whole_records(const FrameData& f, U step) { return view3d::whole_records(f, step); }
void put_whole(const FrameData& f, U step, U light, U width, std::span<std::byte> uniforms, std::span<std::byte> records) { view3d::put_whole(f, step, light, width, uniforms, records); }
void use_surfaces(PassTemplate& pass, const NodeShape& view, U stage) { view3d::use_surfaces(pass, view, stage); }
bool push_table(RecordContext& c, gpu::PassEncoder& e, abi::Raster& push, const FrameData& f, U first, U step) {
  return view3d::push_table(c, e, push, f, first, step);
}
void draw_ranges(gpu::PassEncoder& e, const raster_step::Pipelines& pipelines, const abi::Raster& push, const FrameData& f, ChunkRange range) {
  view3d::draw_ranges(e, pipelines, push, f, {&range, 1});
}
void draw_copies(const RecordContext& c, gpu::PassEncoder& e, const raster_step::Pipelines& pipelines, const abi::Raster& push, const FrameData& f, bool solid, U first) {
  view3d::draw_copies(c, e, pipelines, push, f, solid ? Copied::Solid : Copied::SeenThrough, first);
}
Bytes most_copied_triangles(const FrameData& f) {
  Bytes all = 0;
  const U bits = f.triangle_ids().bits;
  for (const auto& c : f.view3d.list->copied) all += Bytes(c.rows) * ((f.index_count(c.draw) / 3 + (Bytes(1) << bits) - 1) >> bits);
  return all << bits;
}
void count_draw(U vertices) { view3d::count_draw(vertices); }
bool addressable(Bytes count, U words) { return view3d::addressable(count, words); }
U light_of(const Node& view) { return view3d::light_of(view); }
bool has_air(const FitContext& c) { return view3d::has_air(c); }
}  // namespace parts

namespace raster_step {

std::vector<SlotTemplate> slots() {
  using enum gpu::SlotKind;
  using enum gpu::Memory;
  // Ordinary memory for the depth on Apple too, though nothing stores it: a tile GPU whose geometry outgrows its
  // buffer ends the pass part-way and loads the targets again, which a memoryless one cannot do (the command fails).
  return {{"step", Bytes, Stream}, {"draws", Bytes, Stream},
          {"color", Texture, Scratch, gpu::Format::RGBA16Float, gpu::kTexColorTarget | gpu::kTexSampled, 4},
          {"depth", Texture, Scratch, gpu::Format::Depth32Float, gpu::kTexDepthTarget, 4}, {"meshes", Bytes, Stream}};
}

PassTemplate pass(gpu::DeviceClass c, const NodeShape& view) {
  constexpr U vf = gpu::kStageVertex | gpu::kStageFragment;
  PassTemplate p{"opaque", Render, 0, Axis::None,
                 {{SlotRef::own(0), Read, vf}, {SlotRef::own(1), Read, vf},
                  {SlotRef::own(kColor), Write, gpu::kStageColorTarget}, {SlotRef::own(kDepth), Write, gpu::kStageDepthTarget},
                  {SlotRef::own(kMeshes), Read, vf}}, {}, {}, kMeshes};
  p.cost = raster_cost(c == gpu::DeviceClass::AppleTile, "opaque");
  use_surfaces(p, view, vf);
  return p;
}

gpu::RenderPipelineDesc pipeline(std::string label) {
  gpu::RenderPipelineDesc p;
  p.module = shaders::view_opaque();
  p.vertex = "vsMesh";
  p.fragment = "fsOpaque";
  p.label = std::move(label);
  p.samples = 4;
  p.depth = gpu::Format::Depth32Float;
  p.depthCompare = gpu::CompareOp::GreaterEqual;
  p.depthWrite = true;
  p.colors = {{gpu::Format::RGBA16Float}};
  return p;
}

bool fits(const FitContext& c) {
  const FrameData* data;
  try {
    data = &frame(c.frame);
  } catch (const std::invalid_argument&) {
    // The general member diagnoses bad input if this is not a cache hit.
    return c.within("missing or mismatched view", 1, 0);
  }
  // These are exactly the two draw ranges of Build, common to all steps.
  const auto& v = data->view3d;
  return c.within("translucent draws and card glyphs", v.list->translucent().size() + v.glyphs.size() + draws_copies(*data, Copied::SeenThrough), 0);
}

std::vector<Count> counts(const void* context, U width, U height) {
  const auto& f = frame(context);
  return {{"pixels", Bytes(width) * height, width}, {"opaque", triangles(f, f.opaque()) + copied_triangles(f, Copied::Solid), std::nullopt}};
}

Sizes sizes(const SizeContext& c, bool shades) {
  Sizes s;
  try {
    const auto& f = frame(c.frame);
    s.error = mismatch(c, f);
    if (!s.error.empty()) return s;
    const U step = c.nodes.front()->params[2].u;
    s.slots = {sizeof(StepUniforms), shades ? whole_records(f, step) : numbered_records(f, step), 0, 0, addresses_bytes(f, step)};
  } catch (const std::invalid_argument& error) {
    s.error = error.what();
  }
  return s;
}

void upload(const CpuContext& c, bool shades) {
  const auto& f = frame(c.frame);
  const U k = c.nodes.front()->params[2].u;
  upload(c.frame, k, target_of(f, c.width, c.height), c.stream[0], c.stream[1], c.handles);
  if (shades) put_whole(f, k, light_of(*c.nodes.front()), c.width, c.stream[0], c.stream[1]);
}

Bytes records_bytes(const FrameData& f) { return numbered_records(f, 0); }
Bytes addresses_bytes(const FrameData& f, U step) { return address_bytes(f, step); }

Target target_of(const FrameData& f, U width, U height) { return {width, height, (width - f.width) / 2}; }

void light_at(const void* context, U light, std::span<std::byte> uniforms) {
  const StepUniforms& from = frame(context).view3d.steps[light];
  std::memcpy(uniforms.data() + offsetof(StepUniforms, env), from.env, sizeof from.env);
  std::memcpy(uniforms.data() + offsetof(StepUniforms, lightDir), from.lightDir, sizeof from.lightDir + sizeof from.lightE);
}

void upload(const void* context, U k, const Target& t, std::span<std::byte> uniforms, std::span<std::byte> to, std::span<const std::uint64_t> maps) {
  const auto& f = frame(context);
  const auto& v = f.view3d;
  StepUniforms step = v.steps[k];
  const auto records = std::as_bytes(std::span(v.records).subspan(std::size_t(k) * v.record_count, v.record_count));
  std::memcpy(to.data(), records.data(), records.size()), f.put_images(to, maps);
  if (t.width != f.width || t.height != f.height) {
    // The viewport is the target's: the frame's box in it, `margin` px in from the upper left.
    step.size[0] = t.width, step.size[1] = t.height;
    widen(step.toClip, f.width, f.height, {t.width, t.height}, t.margin);
    const std::size_t cards = f.source->scene3->cards.size();
    // A card's depth plane and its glyphs' maps are of pixels, from an anchor that moves with the frame (card.h).
    for (std::size_t i = v.planes(), end = i + cards + v.glyphs.size(); i < end; ++i) {
      constexpr std::size_t kAnchor = offsetof(DrawRecord, mvp) + 10 * sizeof(float);
      U anchor;
      std::memcpy(&anchor, to.data() + i * sizeof(DrawRecord) + kAnchor, sizeof anchor);
      anchor += t.margin << 16 | t.margin;
      std::memcpy(to.data() + i * sizeof(DrawRecord) + kAnchor, &anchor, sizeof anchor);
    }
    for (std::size_t i = 1; i <= cards; ++i) {
      float mvp[16];
      std::memcpy(mvp, &v.records[std::size_t(k) * v.record_count + i].mvp, sizeof mvp);
      widen(mvp, f.width, f.height, {t.width, t.height}, t.margin);
      std::memcpy(to.data() + i * sizeof(DrawRecord) + offsetof(DrawRecord, mvp), mvp, sizeof mvp);
    }
  }
  const Records in(f, k);
  step.chunks = f.set->ids.chunks, step.more = U(in.more / sizeof(U)), step.copied = f.chunk_count();
  std::memcpy(uniforms.data(), &step, sizeof step);
  const auto put = [&](Bytes at, auto data) {
    if (!data.empty()) std::memcpy(to.data() + at, data.data(), data.size_bytes());
  };
  put(in.display, std::span(v.display));
  put(in.places, v.places_at(k));
  put(in.looks, std::span(v.looks));
  if (in.more != in.chunks) put(in.chunks, std::span(f.set->chunks));
  put_pictures(f, k, to.data() + in.more);
  if (auto* counts = regions::CounterScope::current()) counts->view_stream_bytes += sizeof(StepUniforms) + in.end;
}

gpu::RenderPipelineDesc cut(gpu::RenderPipelineDesc p) {
  p.fragment = p.fragment == "fsId" ? "fsIdCut" : "fsCut";
  p.label += ".cut";
  return p;
}

gpu::RenderPipelineDesc facing(gpu::RenderPipelineDesc p) {
  p.fragment += "Facing";
  p.label += ".facing";
  return p;
}

// see_through.slang keeps a sample that lies before what is opaque, or where that is, by a depth that it works out from the corners;
// the raster's own differs in its last places, and on an edge-on triangle by the part of a pixel that its corners are rounded to. So the
// hardware leaves out only what lies behind by more, and the shader decides the rest.
gpu::RenderPipelineDesc over_opaque(gpu::RenderPipelineDesc p) {
  p.depthCompare = gpu::CompareOp::GreaterEqual, p.depthWrite = false;
  p.depthBias = 256, p.depthSlope = 0.25f;
  return p;
}

gpu::RenderPipelineDesc under_pipeline(std::string label) {
  auto p = pipeline(std::move(label));
  p.module = shaders::view_under();
  return p;
}
gpu::RenderPipelineDesc open_pipeline(std::string label) {
  auto p = pipeline(std::move(label));
  p.module = shaders::view_open();
  p.vertex = "vsOpen";
  p.fragment = "fsOpen";
  p.depthCompare = gpu::CompareOp::Always;
  return p;
}

// open.slang's.
struct OpenPush {
  alignas(16) float background[4];
  U width, height, across, pad;
  std::uint64_t tiles;
};
static void draw(RecordContext& c, const Pipelines& pipelines, U k, bool keep_depth, const gpu::RenderArea& area,
                 const Under* under = nullptr, const Target& target = {}) {
  const auto& f = frame(c.frame);
  gpu::Attachment targets[] = {{.use = 2}, {.use = 3, .store = keep_depth}};
  std::ranges::copy(std::span(f.view3d.steps[k].background).first(3), targets[0].clear);
  if (under) {
    targets[1].clearDepth = 1;
    if (under->nearest != kAll) targets[0].load = true;
    else targets[0].clear[3] = 1;  // some draw's code: over a sample of none everything transparent would be kept
  }
  auto* e = c.list.render(c.pass, targets, area);
  if (!e) return;
  if (under) {
    OpenPush open{{}, target.width, target.height, (c.width + 2 * target.margin + 15) / 16, 0, e->address(under->tiles) + 32};
    std::ranges::copy(std::span(f.view3d.steps[k].background).first(3), open.background);
    e->drawIndirect(under->open, &open, sizeof open, under->tiles, 0);
  }
  if (auto* counts = regions::CounterScope::current())
    counts->view_raster_pixels += area.width ? Bytes(area.width) * area.height : Bytes(c.width) * c.height;
  abi::Raster push{};
  push.step = e->address(c.uses[0][0]);
  push.draws = e->address(c.uses[1][0]);
  if (under && under->nearest != kAll) push.opaque_depth = e->handle(under->nearest);
  const ChunkRange all[] = {f.opaque()};
  if (draw_chunks(c, *e, pipelines, push, f, all, Copied::Solid, kStepUses, k)) e->end();
}

void record(RecordContext& c, const Pipelines& pipelines) { draw(c, pipelines, c.nodes.front()->params[2].u, false, {}); }

void record(RecordContext& c, const Pipelines& pipelines, U step, const Target& t) {
  const U width = c.width + 2 * t.margin, height = c.height + 2 * t.margin;
  draw(c, pipelines, step, true, width == t.width && height == t.height ? gpu::RenderArea{} : gpu::RenderArea{0, 0, width, height});
}

void record_under(RecordContext& c, const Pipelines& pipelines, U step, const Target& t, const Under& under) {
  draw(c, pipelines, step, true, {0, 0, c.width + 2 * t.margin, c.height + 2 * t.margin}, &under, t);
}

}  // namespace raster_step

namespace id_step {

std::vector<SlotTemplate> slots() {
  auto out = raster_step::slots();
  out[kIds] = {"ids", gpu::SlotKind::Texture, gpu::Memory::Scratch, gpu::Format::R32Uint, gpu::kTexColorTarget | gpu::kTexSampled, 4};
  out.push_back({"addresses"});
  return out;
}

U bodies_word(const FrameData& f) { return U(table_words(f) - body_words(f)); }
Bytes bodies_at(const FrameData& f) { return sizeof(abi::Shaded) + bodies_word(f) * sizeof(Bytes); }

PassTemplate addresses_pass(const NodeShape& view, const Own& own) {
  constexpr U cs = gpu::kStageCompute;
  PassTemplate p{"addresses", Compute, 0, Axis::None,
                 {{SlotRef::own(own.addresses), Write, cs}, {SlotRef::own(own.step), Read, cs}, {SlotRef::own(own.records), Read, cs},
                  {SlotRef::own(own.meshes), Read, cs}}, {}, {}, own.meshes};
  use_surfaces(p, view, cs);
  if (own.pictures) use_surfaces(p, view, cs, *own.pictures);
  p.cost = Cost{Cost::Fs::fs(5'000'000'000), {}, {}};  // provisional
  return p;
}

PassTemplate pass(gpu::DeviceClass c, const NodeShape& view) { return raster_step::pass(c, view); }

std::vector<UseTemplate> uses(const NodeShape& view) {
  constexpr U cs = gpu::kStageCompute;
  PassTemplate p;
  p.uses = {{SlotRef::own(kAddresses), Read, cs}, {SlotRef::own(0), Read, cs}, {SlotRef::own(1), Read, cs}};
  use_surfaces(p, view, cs);
  return std::move(p.uses);
}

gpu::RenderPipelineDesc pipeline(std::string label) {
  auto p = raster_step::pipeline(std::move(label));
  p.module = shaders::view_ids(), p.vertex = "vsId", p.fragment = "fsId";
  p.colors = {{gpu::Format::R32Uint}};
  return p;
}
gpu::RenderPipelineDesc under_pipeline(std::string label) {
  auto p = pipeline(std::move(label));
  p.module = shaders::view_ids_under();
  return p;
}
gpu::RenderPipelineDesc over_pipeline(std::string label) {
  auto p = pipeline(std::move(label));
  p.module = shaders::view_ids_over();
  return p;
}
gpu::RenderPipelineDesc open_pipeline(std::string label) {
  auto p = pipeline(std::move(label));
  p.module = shaders::view_open(), p.vertex = "vsOpenPlace", p.fragment = "fsOpenIds";
  p.depthCompare = gpu::CompareOp::Always;
  return p;
}
gpu::ComputePipelineDesc addresses_pipeline() { return {shaders::addresses(), "csAddresses", "view3d.addresses"}; }

Sizes sizes(const SizeContext& c) {
  Sizes s = raster_step::sizes(c, false);
  if (!s.error.empty()) return s;
  const auto& f = frame(c.frame);
  s.slots.push_back(address_bytes(f, c.nodes.front()->params[2].u));
  return s;
}

void upload(const CpuContext& c) { raster_step::upload(c, false); }

Later later(const FrameData& f) {
  return {U(f.set->meshes.size()), U((table_words(f) + 1) / (sizeof(abi::Mesh) / sizeof(Bytes))), U(f.view3d.list->surfaces.size())};
}
std::uint64_t later_bytes(const FrameData& f, std::size_t moments) {
  const Later at = later(f);
  return moments && at.each ? (at.first + moments * at.each) * sizeof(abi::Mesh) - table_words(f) * sizeof(Bytes) : 0;
}

void record_addresses(RecordContext& c, gpu::Pipeline* pipeline, bool lit, bool pictures, std::span<const U> moments) {
  const auto& f = frame(c.frame);
  const U step = c.nodes.front()->params[2].u;
  auto* e = c.open();
  if (!e) return;
  const TableRow row = c.table(*e);
  if (row.bytes.empty()) return;  // the recording has stopped
  std::byte* to = row.bytes.data();
  const auto addr = [&](U i) { return e->address(c.uses[i][0]); };
  if (lit) {
    const auto head = lit_step::head(c, *e, f, addr(2) + numbered_records(f, step));
    std::memcpy(to, head.data(), head.size() * sizeof(Bytes)), to += head.size() * sizeof(Bytes);
  }
  // The copy is what is read.
  const auto view = put_table(c, *e, f, 4, c.nodes.front()->params[2].u, addr(1), addr(2), addr(0) + Bytes(to - row.bytes.data()) + sizeof(abi::Shaded), to + sizeof(abi::Shaded));
  if (!view) return;
  std::memcpy(to, &*view, sizeof *view);
  if (const Later at = later(f); at.each) {
    const auto kept = f.residents() ? f.residents()->pin(c) : std::span<const Bytes>{};
    const auto uses = surface_uses(c, 4);
    std::byte* mesh = to + sizeof *view + at.first * sizeof(abi::Mesh);
    for (const U moment : moments)
      for (const auto& surface : f.view3d.list->surfaces) {
        const abi::Mesh made = made_mesh(f, kept, surface, addr(uses[surface.group]), moment);
        std::memcpy(mesh, &made, sizeof made), mesh += sizeof made;
      }
  }
  if (pictures) {
    const auto& cards = *f.pictures.at(step);
    to += sizeof *view + table_words(f) * sizeof(Bytes);
    const auto put = [&](Bytes word) { std::memcpy(to, &word, sizeof word), to += sizeof word; };
    const auto use = surface_uses(c, 4 + distinct_inputs(c, kSurfacePort), picture_port(*c.nodes.front()));
    const std::size_t kept = cards.layers.names.size();
    for (std::size_t i = 0; i < kept; ++i) put(addr(use[i]));
    if (cards.drawn)
      for (const auto& own : cards.drawn->laid()) put(addr(use[kept + own.maker]) + own.first);
    put(6), put(0), put(0), put(bin_words(cards) | Bytes(cards.ordered ? cards.upright : 0) << 32);  // six vertices, no run yet; the bins' address comes with them
  }
  const abi::Addresses push{row.address, addr(0), U(row.bytes.size() / sizeof(Bytes)), 0};
  e->dispatch(pipeline, &push, sizeof push, (push.words + abi::kAddressWords - 1) / abi::kAddressWords);
  e->end();
}

static void draw(RecordContext& c, const raster_step::Pipelines& pipelines, std::initializer_list<ChunkRange> chunks, Copied which, gpu::Pipeline* open, bool keep_depth, bool reads) {
  const auto& f = frame(c.frame);
  gpu::Attachment targets[] = {{.use = 2}, {.use = 3, .store = keep_depth}};
  if (open) targets[1].clearDepth = 1;  // the nearest there is: nothing is drawn but where a tile is opened
  auto* e = c.list.render(c.pass, targets, {});
  if (!e) return;
  if (open) {
    const U tiles = c.uses[c.uses.size() - (reads ? 2 : 1)][0];
    const raster_step::OpenPush push{{}, c.width, c.height, 0, 0, e->address(tiles) + kOpenWords * sizeof(U)};
    e->drawIndirect(open, &push, sizeof push, tiles, 0);
  }
  if (auto* counts = regions::CounterScope::current()) counts->view_raster_pixels += Bytes(c.width) * c.height;
  abi::Raster push{};
  push.step = e->address(c.uses[0][0]);
  push.draws = e->address(c.uses[1][0]);
  if (reads) push.opaque_depth = e->handle(c.uses.back()[0]);  // or what is nearest: one place
  if (draw_chunks(c, *e, pipelines, push, f, std::span(chunks.begin(), chunks.size()), which, kStepUses, c.nodes.front()->params[2].u)) e->end();
}

void record(RecordContext& c, const raster_step::Pipelines& pipelines, std::optional<U> front, bool keep_depth, gpu::Pipeline* open) {
  const auto& f = frame(c.frame);
  draw(c, pipelines, {f.opaque(), front ? f.front(*front) : ChunkRange{}}, Copied::Solid | (!front || *front == kFrontClear ? Copied::None : *front == kFrontGlass ? Copied::Glass : Copied::Fading), open, keep_depth, false);
}
void record_under(RecordContext& c, const raster_step::Pipelines& pipelines, gpu::Pipeline* open) { draw(c, pipelines, {frame(c.frame).opaque()}, Copied::Solid, open, false, true); }

void record_over(RecordContext& c, const raster_step::Pipelines& pipelines, U front) {
  draw(c, pipelines, {frame(c.frame).front(front)}, front == kFrontClear ? Copied::None : front == kFrontGlass ? Copied::Glass : Copied::Fading, nullptr, false, true);
}

}  // namespace id_step

namespace glass_step {
using gpu::kStageCompute, gpu::kStageCopy;
static_assert(kHeader == sizeof(view3d::Report) && kReport == offsetof(view3d::Report, samples) && kQueues == offsetof(view3d::Report, queues));
using Header = view3d::Report;

std::vector<SlotTemplate> slots() {
  using enum gpu::SlotKind;
  using enum gpu::Memory;
  std::vector<SlotTemplate> out{{"glyphs", Bytes, Stream}, {"curves", Bytes, Stream}, {"words", Bytes, Stream}, {"initial", Bytes, Stream},
                                {"pools"}, {"report", Bytes, Readback},
                                {"heads"}, {"nodes"}, {"tail arguments"}};
  out[Heads].lifetime_local = out[Nodes].lifetime_local = true;
  return out;
}
std::vector<std::string> capacities() { return {"nodes", "edges", "tail32", "tail128", "tail512", "tail4096", "lists"}; }

static UseTemplate use(U slot, gpu::Access access, U stage) { return {SlotRef::own(slot), access, stage}; }
PassTemplate clear(const Own& o) { return {"clear heads", Fill, 0, Axis::None, {use(o(Heads), Write, kStageCopy)}, {}, {}}; }
PassTemplate initialize(const Own& o) {
  return {"initialize pools", Copy, 0, Axis::None, {use(o(Initial), Read, kStageCopy), use(o(Pools), Write, kStageCopy)}, {}, {}};
}
PassTemplate report(const Own& o) {
  return {"report", Copy, 0, Axis::None, {use(o(Pools), Read, kStageCopy), use(o(Report), Write, kStageCopy)}, {}, {}};
}
constexpr U kGlassUses = 11;
PassTemplate build(gpu::DeviceClass c, const NodeShape& view, const Own& o) {
  constexpr U vf = gpu::kStageVertex | gpu::kStageFragment, fr = gpu::kStageFragment;
  PassTemplate p{"build", Render, 0, Axis::None,
                 {use(o.uniforms, Read, vf), use(o.records, Read, vf), use(o(Glyphs), Read, vf), use(o(Curves), Read, fr), use(o(Words), Read, fr),
                  use(o.depth, Read, fr | gpu::kStageDepthTarget), use(o.color, Read, fr), use(o(Heads), ReadWrite, fr), use(o(Pools), ReadWrite, fr),
                  use(o(Nodes), Write, fr), use(o.meshes, Read, vf)}, {}, {}, o.meshes};
  p.cost = raster_cost(c == gpu::DeviceClass::AppleTile, "transparent");
  if (o.lit != Own::kNot) p.uses.push_back(use(o.lit, Read, fr));
  use_surfaces(p, view, vf);
  return p;
}
PassTemplate films(gpu::DeviceClass c, const NodeShape& view, const Own& o) {
  constexpr U vf = gpu::kStageVertex | gpu::kStageFragment, fr = gpu::kStageFragment;
  PassTemplate p{"films", Render, 0, Axis::None,
                 {use(o.color, ReadWrite, gpu::kStageColorTarget), use(o.uniforms, Read, vf), use(o.records, Read, vf), use(o.depth, Read, fr),
                  use(o(Heads), ReadWrite, fr), use(o(Pools), ReadWrite, fr), use(o(Nodes), ReadWrite, fr), use(o.meshes, Read, vf)}, {}, {}, o.meshes};
  p.cost = raster_cost(c == gpu::DeviceClass::AppleTile, "transparent");
  use_surfaces(p, view, vf);
  return p;
}
PassTemplate arguments(const Own& o) {
  PassTemplate p{"tail args", Compute, 0, Axis::None, {use(o(Pools), Read, kStageCompute), use(o(Indirect), Write, kStageCompute)}, {}, {}};
  p.cut = CutAxis{"pages", 1, std::nullopt};
  p.cost = Cost{Cost::Fs::fs(1'000 * tail::rates(o.metal).fixed), Cost::Fs::fs(pixel_fs(o.metal)), {}};
  return p;
}
PassTemplate resolve(const Own& o) {
  PassTemplate p{"tail", Compute, 0, Axis::Band,
                 {use(o(Indirect), Read, gpu::kStageIndirect), use(o.uniforms, Read, kStageCompute), use(o.records, Read, kStageCompute),
                  use(o(Heads), ReadWrite, kStageCompute), use(o(Nodes), Read, kStageCompute), use(o(Pools), ReadWrite, kStageCompute),
                  use(o.lit == Own::kNot ? o.color : o.depth, Read, kStageCompute)}, {}, {}};
  p.cost = Cost{Cost::Fs::fs(1'000 * tail::rates(o.metal).fixed), {}, {{"peak page work ps", Cost::Fs::fs(1'000)}}};
  return p;
}

bool sizes(const SizeContext& c, U width, U height, U views, const Own& o, Sizes& s) {
  SizeContext view = c;
  view.width = width, view.height = height;
  const auto& f = frame(c.frame);
  const auto& v = f.view3d;
  const Bytes pixels = Bytes(width) * height, nodes = pixels == 1 ? 1 : std::max<Bytes>(1, c.learned[0].value_or(pixels / 16));  // of one pixel: the frame has none
  if (!addressable(nodes, 8)) s.error = transparency_room(f, width, height, nodes);
  else if (width > 65535 || height > 65535 || pixels > UINT32_MAX / 2) s.error = "view exceeds guarded pool addressing";
  if (!s.error.empty()) return false;
  const Bytes words = queues(view, o.metal, true, s, triangles(f, f.translucent()) + copied_triangles(f, Copied::SeenThrough) + 2 * v.glyphs.size());
  if (!s.error.empty()) return false;
  s.counts.push_back({"group limit", PoolLimits::for_view(view, o.metal).groups(), std::nullopt});
  s.slots[o(Glyphs)] = v.glyphs.size() * sizeof(CardGlyph);
  s.slots[o(Curves)] = v.curves.size() * sizeof(float);
  s.slots[o(Words)] = v.words.size() * sizeof(U);
  for (Slot t : {Initial, Pools, Report}) s.slots[o(t)] = views * sizeof(Header);
  s.slots[o(Heads)] = words * 4;
  const Bytes places = place_bytes(width, height);
  s.counts.push_back({"place bytes", places, std::nullopt});
  s.slots[o(Nodes)] = places + nodes * 32;
  s.slots[o(Indirect)] = Bytes(s.bands) * 12;
  return true;
}

void upload(const CpuContext& c, U views, const Own& o, gpu::BumpCounterWords samples) {
  const auto& v = frame(c.frame).view3d;
  std::uint64_t written = 0;
  const auto put = [&](Slot s, auto data) {
    const auto to = c.stream[o(s)];
    if (data.empty() || to.empty()) return;
    std::memcpy(to.data(), data.data(), data.size_bytes());
    written += data.size_bytes();
  };
  Header header{{0, pool_words(c.sizes, o(Nodes))}, samples, 0, 0, {}};
  const auto q = pages(c.sizes);
  for (U i = 0; i < 4; ++i) header.queues[i].capacity = 2 * q.deep.tickets[i];
  header.lists.capacity = 2 * q.lists.tickets;
  const std::vector<Header> headers(views, header);
  put(Initial, std::span(headers));
  put(Glyphs, std::span(v.glyphs));
  put(Curves, std::span(v.curves));
  put(Words, std::span(v.words));
  if (auto* counts = regions::CounterScope::current()) counts->view_stream_bytes += written;
}

Judgement judge(U views, std::span<const std::byte> report, bool samples) {
  Judgement all;
  for (U v = 0; v < views; ++v) {
    const auto words = report.size() >= (v + 1) * sizeof(Header) ? report.subspan(v * sizeof(Header), sizeof(Header)) : std::span<const std::byte>{};
    const auto one = judge_pools(false, false, {&words, 1});
    for (U k = 0; k < one.count; ++k) all.overflowed(one.overflows[k].capacity, one.overflows[k].demand);
    for (U k = 0; k < one.needed_count; ++k)
      if (samples || one.needs[k].capacity != 1) all.needed(one.needs[k].capacity, one.needs[k].demand);  // no pixel keeps its samples
  }
  return all;
}

// The arguments for tail_fours.slang's groups in the first two classes, as VulkanCore has them.
std::vector<std::shared_ptr<const gpu::ShaderModule>> modules(bool lit, bool materials, bool metal) {
  if (lit)
    return {metal ? shaders::view_lit_see_metal() : materials ? shaders::view_lit_materials_see() : shaders::view_lit_see(), metal ? shaders::view_lit_cards_metal() : shaders::view_lit_cards(), shaders::tail_args(), shaders::view_given_tail_32(),
            shaders::view_given_tail_128(), shaders::view_given_tail_512(), shaders::view_given_tail_4096(), shaders::view_given_lists()};
  return {shaders::view_glass_see(), shaders::view_glass_cards(), shaders::tail_args(), shaders::view_glass_tail_32(),
          shaders::view_glass_tail_128(), shaders::view_glass_tail_512(), shaders::view_glass_tail_4096(), shaders::view_glass_lists()};
}
std::vector<ExecPipeline> pipelines(bool lit, bool materials, bool metal) {
  const auto m = modules(lit, materials, metal);
  const std::string gated = metal ? "Gated" : "";
  const std::string name = lit ? materials ? "shutter.given.glass.materials" : "shutter.given.glass" : "shutter.glass";
  std::vector<ExecPipeline> out;
  for (bool card : {false, true}) {
    auto p = raster_step::pipeline(card ? name + ".cards" : name);
    p.colors.clear();
    p.module = m[card];
    p.depthCompare = gpu::CompareOp::Always;
    p.depthWrite = false;
    p.vertex = card ? "vsCard" : "vsSee";
    p.fragment = (card ? "fsCardBuild" : "fsSee") + gated;
    out.push_back(card || metal ? p : raster_step::over_opaque(p));
  }
  out.push_back(gpu::ComputePipelineDesc{m[2], "csFoursArgs", name + ".arguments"});
  for (U k = 0; k < 4; ++k) out.push_back(gpu::ComputePipelineDesc{m[3 + k], "csTail", name + ".tail" + std::to_string(k)});
  out.push_back(gpu::ComputePipelineDesc{m[7], "csLists", name + ".lists"});
  auto film = raster_step::pipeline(name + ".films");
  film.module = m[0], film.vertex = "vsSee", film.fragment = "fsFilm" + gated, film.depth = gpu::Format::Undefined;
  film.colors = {{gpu::Format::RGBA16Float, true, gpu::BlendFactor::One, gpu::BlendFactor::OneMinusSrcAlpha, 0x7}};  // the draw's code stays
  out.push_back(film);
  return out;
}

void record_clear(RecordContext& c) { c.list.fill(c.pass, 0, c.sizes.slots[c.tmpl.uses[0].slot.index], 0); }
void record_initialize(RecordContext& c) { c.list.copy(c.pass, 0, 0, c.sizes.slots[c.tmpl.uses[0].slot.index]); }
void record_report(RecordContext& c) { record_initialize(c); }

void record_films(RecordContext& c, const raster_step::Pipelines& pipelines, U view, U step, const raster_step::Target& t, bool blended) {
  const auto& f = frame(c.frame);
  const gpu::Attachment target{.use = 0, .load = true};
  auto* e = c.list.render(c.pass, {&target, 1}, {0, 0, c.width + 2 * t.margin, c.height + 2 * t.margin});
  if (!e) return;
  const auto addr = [&](U i) { return e->address(c.uses[i][0]); };
  abi::Raster push{};
  push.step = addr(1), push.draws = addr(2), push.opaque_depth = e->handle(c.uses[3][0]);
  push.heads = addr(4), push.counter = addr(5) + view * sizeof(Header), push.nodes = addr(6);
  e->bump({5, view * sizeof(Header), pool_words(c.sizes, c.tmpl.uses[6].slot.index), 8, 0, gpu::BumpForm::Guarded});
  if (blended && !draw_chunks(c, *e, pipelines, push, f, f.films(), Copied::None, 8, step)) return;
  e->end();
}

bool draw(RecordContext& c, gpu::PassEncoder& e, const raster_step::Pipelines& pipelines, const abi::Raster& push, U first, U step) {
  const auto& f = frame(c.frame);
  const ChunkRange all[] = {f.translucent()};
  return draw_chunks(c, e, pipelines, push, f, all, Copied::SeenThrough, first, step);
}

void record_build(RecordContext& c, const raster_step::Pipelines& meshes, gpu::Pipeline* cards, U view, U step, const raster_step::Target& t, bool blended, bool lit) {
  const auto& f = frame(c.frame);
  auto* e = c.list.render(c.pass, {&raster_step::kOverOpaque, 1}, {0, 0, c.width + 2 * t.margin, c.height + 2 * t.margin});
  if (!e) return;
  const auto addr = [&](U i) { return e->address(c.uses[i][0]); };
  abi::Raster push{};
  push.step = addr(0), push.draws = addr(1);
  push.opaque_depth = e->handle(c.uses[5][0]), push.opaque_draw = e->handle(c.uses[6][0]);
  push.heads = addr(7), push.counter = addr(8) + view * sizeof(Header), push.nodes = addr(9);
  if (lit) push.shaded = addr(kGlassUses) + lit_step::head_words(*c.nodes.front()) * sizeof(Bytes);
  e->bump({8, view * sizeof(Header), pool_words(c.sizes, c.tmpl.uses[9].slot.index), 8, 0, gpu::BumpForm::Guarded});
  const ChunkRange all[] = {f.translucent()};
  const auto listed = f.listed();
  if (!draw_chunks(c, *e, meshes, push, f, blended ? std::span<const ChunkRange>(listed) : std::span<const ChunkRange>(all), Copied::SeenThrough, kGlassUses + lit, step)) return;
  if (!f.view3d.glyphs.empty()) {
    push.glyphs = addr(2), push.curves = addr(3), push.words = addr(4);
    if (!card_push(c, *e, f, push, kGlassUses + lit, step)) return;
    const U vertices = U(f.view3d.glyphs.size() * 6);
    e->draw(cards, &push, sizeof push, vertices);
    count_draw(vertices);
  }
  e->end();
}

void record_arguments(RecordContext& c, std::span<gpu::Pipeline* const> pipelines, U view) {
  auto* e = c.open();
  if (!e) return;
  const U count = U(c.chunk.end - c.chunk.begin), groups = std::min((count + 31) / 32, group_limit(c.sizes));
  const auto q = pages(c.sizes);
  const TailArgs push{e->address(c.uses[0][0]) + view * sizeof(Header) + kQueues, e->address(c.uses[1][0]), q.deep.quantum,
                      U(c.chunk.begin), count, 0, groups * 32, q.lists.quantum, {}};
  e->dispatch(pipelines[2], &push, sizeof push, groups);
  e->end();
}

void declare_queues(gpu::PassEncoder& e, U use, U view, const Sizes& s) {
  const auto q = pages(s);
  for (U i = 0; i < 4; ++i)
    e.bump({use, view * sizeof(Header) + kQueues + i * sizeof(gpu::BumpCounterWords), 2 * q.deep.tickets[i], 2, 0, gpu::BumpForm::Guarded});
  e.bump({use, view * sizeof(Header) + offsetof(Header, lists), 2 * q.lists.tickets, kGroupTickets, 0, gpu::BumpForm::Guarded});
}

// glass_pixel.slang's Resolve.
struct Resolve {
  Bytes step, draws, heads, nodes, report;
  U first_row, width;
  Bytes layer;
};
static_assert(sizeof(Resolve) == shaders::push::view_glass_lists::gScene::size && sizeof(Resolve) <= gpu::kPushBytes);

void record_resolve(RecordContext& c, gpu::PassEncoder& e, std::span<gpu::Pipeline* const> pipelines, U view, U width, U height, Bytes layer, U sample_words) {
  const auto q = pages(c.sizes);
  const auto page = q.page(c.repetition);
  const auto addr = [&](U i) { return e.address(c.uses[i][0]); };
  const Resolve push{addr(1), addr(2), addr(3), addr(4), addr(5) + view * sizeof(Header) + kReport, page.count,
                     page.count ? U(tail::scratch_words(list_cells(width, height)) + 2 * page.first) : 0, layer};
  if (sample_words) e.bump({5, view * sizeof(Header) + kReport, sample_words, 16, 0, gpu::BumpForm::Guarded});
  e.dispatchIndirect(pipelines[3 + page.bucket], &push, sizeof push, c.uses[0][0], Bytes(c.repetition) * 12);
}

}  // namespace glass_step

// Its groups take four tickets where it sorts in parallel (tail_fours.slang), which the arguments must know.
static gpu::ComputePipelineDesc arguments_pipeline(TailSort sort) {
  return {shaders::tail_args(), sort == TailSort::Parallel ? "csFoursArgs" : "csTailArgs", "view3d.arguments"};
}

static gpu::ComputePipelineDesc tail32_pipeline(TailSort sort, bool shaded) {
  if (sort == TailSort::Parallel)
    return {shaded ? shaders::view_shaded_tail_parallel32() : shaders::view_tail_parallel32(), "csTail", "view3d.tail.parallel32"};
  return {shaded ? shaders::view_shaded_tail_32() : shaders::view_tail_32(), "csTail", "view3d.tail0"};
}
static gpu::ComputePipelineDesc tail128_pipeline(TailSort sort, bool shaded) {
  if (sort == TailSort::Parallel)
    return {shaded ? shaders::view_shaded_tail_parallel128() : shaders::view_tail_parallel128(), "csTail", "view3d.tail.parallel128"};
  return {shaded ? shaders::view_shaded_tail_128() : shaders::view_tail_128(), "csTail", "view3d.tail1"};
}

// Which of the kinds, all with the same passes.
struct Variant {
  bool lit = false, cards = false, materials = false;
  std::optional<float> edges = {};  // the contrast from which on edges are cleaned
};
static const char* kind_of(const Variant& v) {
  if (v.materials) return v.edges ? kMaterialLitClean : kMaterialLit;
  if (v.lit) return v.edges ? kLitClean : kLit;
  return v.edges ? kClean : "engine.view3d";
}

std::string lit_implementation(gpu::DeviceClass cls) { return cls == gpu::DeviceClass::AppleTile ? "lit.surfaces.metal" : "lit.surfaces"; }

static void register_variant(graph::Registry& r, gpu::DeviceClass cls, ViewStorage storage, CountLinks counts,
                             TileResolve tiles, Layers layers, const Variant& of = {}) {
  const auto [lit, cards, materials, edges] = of;
  const bool metal = cls == gpu::DeviceClass::AppleTile, shaded = lit || cards || shades(cls), clean = edges.has_value();
  // The ordinary Metal view stores colours, in tile memory where it can. A view that reads pictures needs triangle
  // numbers instead: its opaque tiles are surfaces whose colour the resolve reads after hiding has been settled.
  const bool pictures_only = metal && cards && !lit;
  // Only a recyclable view is granted less than the whole of itself.
  if (clean || storage != ViewStorage::Recyclable || (metal && tiles == TileResolve::PerFrame)) tiles = TileResolve::Never;
  graph::Implementation i;
  i.kind = kind_of(of);
  i.id = clean ? edge_group(*edges) : lit ? lit_implementation(cls) : view_implementation(cls, counts);
  i.classes = {cls};
  // Opaque writes three targets later read per sample; build uses a
  // separate depth-only extent. sampleDepthAt assumes the standard pattern.
  i.needs = {
      {"4x MSAA", [](const auto& f) { return (f.sampleCounts & 4) != 0; }},
      {"4x depth-only Depth32Float", [](const auto& f) { return (f.msaa.targetDepth32Float & 4) != 0; }},
      {"4x sampled RGBA16Float", [](const auto& f) { return (f.msaa.sampledTargetRGBA16Float & 4) != 0; }},
      {"4x sampled R32Uint", [](const auto& f) { return (f.msaa.sampledTargetR32Uint & 4) != 0; }},
      {"4x sampled Depth32Float", [](const auto& f) { return (f.msaa.sampledTargetDepth32Float & 4) != 0; }},
      {"standard sample locations at 4x", [](const auto& f) { return f.msaa.standardSampleLocations; }},
  };
  ensure_surface_forms(r);
  i.forms = {graph::kStoredView, graph::kIds, {surface_forms()}};
  coverage2d::ensure_layer_form(r), ensure_bodies_form(r), ensure_halo_form(r);
  if (lit)
    i.forms.inputs.insert(i.forms.inputs.end(), {clean ? std::vector<std::string>{kDrawnForm} : std::vector<std::string>{kSurfacesForm, kDrawnForm}, {kLampSharesForm, kManySharesForm}, {kAroundForm, kKnottedForm, kSentGridForm}, {kMirrorForm},
                                                 {kSurfacesForm}, {kLampSharesForm, kManySharesForm}, {kAroundForm, kKnottedForm}, {kMirrorForm}, {kMirrorForm}});
  if (materials) i.forms.inputs.insert(i.forms.inputs.end(), {{kMaterialsForm}, {kThroughForm}});
  i.forms.inputs.push_back({coverage2d::kLayerForm}), i.forms.inputs.push_back({kBodiesForm, kLineHaloForm});
  if (lit) i.forms.inputs.push_back({kLightPlacesForm, kPlacedLightForm});
  const auto tail32 = tail32_pipeline(device_tail_sort(cls), shaded), tail128 = tail128_pipeline(device_tail_sort(cls), shaded);
  auto& x = i.exec;
  x.modules = {shaded ? shaders::view_ids() : shaders::view_opaque(), metal ? shaders::view_count_build_metal() : shaders::view_see(),
               metal ? shaders::view_count_card_build_metal() : shaders::view_cards(), materials ? shaders::view_lit_materials() : lit ? shaders::view_lit() : shaded ? shaders::view_shade() : shaders::view_shallow(),
               shaders::tail_args(), tail32.module, tail128.module,
               shaded ? shaders::view_shaded_tail_512() : shaders::view_tail_512(),
               shaded ? shaders::view_shaded_tail_4096() : shaders::view_tail_4096()};
  const bool requested = counts == CountLinks::Requested;
  // VulkanCore's fragments are counted before any is refused, in either form.
  if (pictures_only) x.modules[1] = shaders::view_see_metal(), x.modules[2] = shaders::view_cards_metal();
  else if (requested && metal) x.modules[1] = shaders::view_requested_build_metal(), x.modules[2] = shaders::view_requested_card_build_metal();
  if (lit) x.modules[1] = metal ? shaders::view_lit_see_metal() : materials ? shaders::view_lit_materials_see() : shaders::view_lit_see(), x.modules[2] = metal ? shaders::view_lit_cards_metal() : shaders::view_lit_cards();
  auto p = shaded ? id_step::pipeline("view3d.opaque") : raster_step::pipeline("view3d.opaque");
  if (!shaded) p.colors.push_back({gpu::Format::R32Uint});
  x.pipelines.push_back(p);
  p.colors.clear();
  p.depthCompare = gpu::CompareOp::Always;
  p.depthWrite = false;
  for (bool card : {false, true}) {
    p.module = x.modules[card ? 2 : 1];
    p.vertex = card ? "vsCard" : shaded ? "vsSee" : "vsMesh";
    p.fragment = std::string(card ? "fsCardBuild" : shaded ? "fsSee" : "fsBuild") + (metal ? "Gated" : "");
    p.label = "view3d." + p.fragment;
    x.pipelines.push_back(shaded && !metal && !card ? raster_step::over_opaque(p) : p);  // see_through.slang says why not on Metal
  }
  x.pipelines.push_back(gpu::ComputePipelineDesc{x.modules[3], "csPixels", "view3d.resolve"});
  x.pipelines.push_back(arguments_pipeline(device_tail_sort(cls)));
  x.pipelines.push_back(tail32);
  x.pipelines.push_back(tail128);
  for (U k = 2; k < 4; ++k)
    x.pipelines.push_back(gpu::ComputePipelineDesc{x.modules[5 + k], "csTail", "view3d.tail" + std::to_string(k)});
  // The folds are contracted as they were; shading is not, for a form that shades by itself (raster_outputs.h).
  if (shaded) x.modules.push_back(shaders::view_shaded_lists());
  x.pipelines.push_back(gpu::ComputePipelineDesc{shaded ? x.modules.back() : x.modules[3], "csLists", "view3d.lists"});
  x.pipelines.push_back(gpu::ComputePipelineDesc{x.modules[3], "csTilePixels", "view3d.resolve.tiles"});
  x.pipelines.push_back(raster_step::cut(std::get<gpu::RenderPipelineDesc>(x.pipelines[OpaqueMesh])));
  if (shaded) {
    auto film = p;
    film.module = x.modules[1], film.vertex = "vsSee", film.fragment = metal ? "fsFilmGated" : "fsFilm", film.label = "view3d.films", film.depth = gpu::Format::Undefined;
    film.colors = {{gpu::Format::RGBA16Float, true, gpu::BlendFactor::One, gpu::BlendFactor::OneMinusSrcAlpha}};
    x.pipelines.push_back(film);
  }
  if (shaded && cards) {
    const std::size_t first = x.modules.size();
    x.modules.insert(x.modules.end(), {shaders::sort_cards(), shaders::view_card_ids(), metal ? shaders::view_shade_cards_metal() : shaders::view_shade_cards()});
    x.pipelines.push_back(gpu::ComputePipelineDesc{x.modules[first], "csSortCards", "view3d.sort_cards"});
    auto q = id_step::pipeline("view3d.card.surfaces");
    q.module = x.modules[first + 1], q.vertex = "vsTiles", q.fragment = "fsTileId";
    x.pipelines.push_back(q);
    x.pipelines.push_back(gpu::ComputePipelineDesc{x.modules[first + 2], "csJoinCards", "view3d.join_cards"});
    if (lit) {
      x.pipelines.push_back(gpu::ComputePipelineDesc{x.modules[first + 2], "csCardsOver", "view3d.cards_over"});
      if (!metal) x.modules.push_back(shaders::view_lit_sheets());  // where shadows::register_sheets has what they ask
      if (!metal)
        for (const char* entry : {"csJoinCards", "csCardsOver"}) x.pipelines.push_back(gpu::ComputePipelineDesc{x.modules.back(), entry, std::string("view3d.sheets.") + entry});
    } else
      for (const char* entry : {"csPixels", "csTilePixels"})
        x.pipelines.push_back(gpu::ComputePipelineDesc{x.modules[first + 2], entry, std::string("view3d.resolve.cards.") + entry});
  }
  // lit_resolves of them, in LitFor's order.
  using LitModules = std::array<std::shared_ptr<const gpu::ShaderModule>, kLitFor - 1>;
  const auto add_lit = [materials](graph::Executable& to, const LitModules& modules, const std::string& name) {
    constexpr const char* kNames[] = {".suns", ".around", ".around.suns"};
    for (std::size_t k = 0; k < modules.size(); ++k) {
      if (!modules[k]) continue;
      to.modules.push_back(modules[k]);
      for (const char* entry : {"csPixels", "csTilePixels"}) to.pipelines.push_back(gpu::ComputePipelineDesc{modules[k], entry, name + kNames[k]});
    }
    for (const auto& module : {materials ? shaders::view_lit_left_materials() : shaders::view_lit_left(), materials ? shaders::view_lit_left_materials_around() : shaders::view_lit_left_around()})
      to.modules.push_back(module), to.pipelines.push_back(gpu::ComputePipelineDesc{module, "csLeftPixels", name + ".left"});
  };
  const U cleaning = clean ? U(x.pipelines.size()) : 0;
  if (clean) edge_step::add_pipelines(x);
  if (lit) add_lit(x, materials ? LitModules{nullptr, shaders::view_lit_materials_around(), nullptr}
                                : LitModules{shaders::view_lit_suns(), shaders::view_lit_around(), shaders::view_lit_around_suns()}, "view3d.resolve");
  if (shaded) {
    x.modules.push_back(shaders::addresses());
    x.pipelines.push_back(id_step::addresses_pipeline());
  }
  std::string error;
  auto add = [&](Implementation member, bool lists, bool airy) {
    auto& exec = member.exec;
    exec.plan = [storage, lists, shaded, lit, airy, clean](std::span<const NodeShape> nodes, const PlanContext& pc) {
      auto f = plan(nodes, pc, lists, shaded, lit, airy, clean);
      // The edge bump header is separate; only this view indexes its records.
      f.recyclable = storage == ViewStorage::Recyclable;
      return f;
    };
    exec.outputs = [lists, lit](const SizeContext& c) {
      return std::vector<std::vector<Bytes>>{{0, 0, 0, edge_records(c, lists ? 1 : 0, lit) * 64}, {0}};
    };
    exec.sizes = [metal, lists, shaded, lit, tiles, airy, clean](const SizeContext& c) { return sizes(c, metal, lists, shaded, lit, tiles, airy, clean); };
    exec.cpu = [lists, lit, tiles, edges](const CpuContext& c) { prepare_step(c, lists, lit, tiles, edges); };
    const auto threads = threads_of(metal, lists, lit);
    const U own = lists ? cleaning : clean ? 4 : 0;  // where the pipelines that clean edges begin
    exec.record = [requested, lists, shaded, lit, materials, airy, tiles, threads, own](RecordContext& c) { record(c, requested, lists, shaded, lit, materials, airy, tiles, threads, own); };
    if (lists) {
      exec.judge = [requested, metal](U, std::span<const std::span<const std::byte>> words) {
        return judge_pools(requested, metal, words);
      };
    } else {
      member.group = member.id;
      member.id += ".opaque";
      exec.fits = [airy](const FitContext& c) {
        return has_air(c) != airy ? c.within("light or mist in the air", 1, 0) : with_lines(c) ? c.within("lines in space", 1, 0) : opaque_fits(c);
      };
      exec.judge = judge_samples;
      const auto resolve = materials ? shaders::view_opaque_lit_materials() : lit ? shaders::view_opaque_lit() : shaded ? shaders::view_opaque_shade() : shaders::view_opaque_resolve();
      exec.modules = {x.modules[0], resolve};  // the raster too where it is not drawn, so that the pipelines keep their places
      exec.pipelines = {x.pipelines[OpaqueMesh],
          gpu::ComputePipelineDesc{resolve, threads == Threads::Pixels ? "csPixels" : "csResolve", "view3d.resolve.opaque"},
          gpu::ComputePipelineDesc{resolve, threads == Threads::Pixels ? "csTilePixels" : "csTiles", "view3d.resolve.opaque.tiles"}, x.pipelines[CutMesh]};
      if (clean) edge_step::add_pipelines(exec);
      if (lit) add_lit(exec, materials ? LitModules{nullptr, shaders::view_opaque_lit_materials_around(), nullptr}
                                       : LitModules{shaders::view_opaque_lit_suns(), shaders::view_opaque_lit_around(), shaders::view_opaque_lit_around_suns()}, "view3d.resolve.opaque");
      if (shaded) exec.modules.push_back(shaders::addresses()), exec.pipelines.push_back(id_step::addresses_pipeline());
    }
    if (clean)
      exec.judge = [pools = std::move(exec.judge), lists](U point, std::span<const std::span<const std::byte>> words) {
        auto j = pools(point, words);
        if (!j.broken && !words.empty() && words[0].size() > edge_counts(lists)) edge_step::judge(j, words[0].subspan(edge_counts(lists)), lists ? 7 : 1);
        return j;
      };
    if (airy) {
      member.group = i.id;
      member.id += ".air";
      if (lists) exec.fits = [](const FitContext& c) { return c.within("a frame with nothing in its air", !has_air(c), 0); };
      images_step::with_air(exec);
      auto line = raster_step::pipeline("view3d.lines");
      line.module = shaders::lines_draw(), line.vertex = "vsLine", line.fragment = "fsLine", line.samples = 1, line.depth = gpu::Format::Undefined;
      line.colors = {2, {gpu::Format::RGBA16Float, true, gpu::BlendFactor::One, gpu::BlendFactor::OneMinusSrcAlpha}};
      exec.modules.push_back(line.module), exec.pipelines.push_back(line);
    }
    if (!shaded) exec.pipelines.push_back(raster_step::facing(std::get<gpu::RenderPipelineDesc>(exec.pipelines[OpaqueMesh]))), images_step::with_lamps(exec);  // draw_chunks' last
    images_step::with_images(exec);
    if (!r.add_implementation(std::move(member), &error)) throw std::logic_error(error);
  };
  if (pictures_only) {
    i.group = i.id;
    i.id += ".pictures";
    i.exec.fits = [](const FitContext& c) { return c.within("a view without card pictures", !reads_pictures(*c.nodes.front()), 0); };
    add(i, true, false);
    return;
  }
  add(i, false, false);
  if (shaded && (lit || !metal)) add(i, false, true), add(i, true, true);  // of a Mac's forms the lit one alone asks the air (air_needs_lit)
  if (metal && layers == Layers::TileMemory && !r.add_implementation(tile_step::member(i, storage), &error)) throw std::logic_error(error);
  add(i, true, false);
  if ((!clean || *edges == kEdgeContrasts[0]) && !r.prefer(i.kind, cls, {i.id}, &error)) throw std::logic_error(error);
}

std::string edge_group(float contrast) { return contrast > 0 ? "areas." + std::to_string(int(contrast)) : "samples"; }
float edge_contrast(const graph::ResolvedPreset& p, bool lit) {
  const auto group = p.group(lit ? kLitClean : kClean);
  const auto it = std::ranges::find(kEdgeContrasts, group, edge_group);
  return it == std::end(kEdgeContrasts) ? 0 : *it;
}

void register_view3d(graph::Registry& r, ViewStorage storage, CountLinks counts, TileResolve tiles, bool cards, Layers layers) {
  register_variant(r, gpu::DeviceClass::VulkanCore, storage, counts, tiles, layers, {.cards = cards});
  if (cards) register_variant(r, gpu::DeviceClass::AppleTile, storage, counts, tiles, layers, {.cards = true});
  register_variant(r, gpu::DeviceClass::AppleTile, storage, counts, tiles, layers);
}

void register_clean(graph::Registry& r, ViewStorage storage, bool cards) {
  register_clean_kind(r);
  for (const float contrast : kEdgeContrasts)
    register_variant(r, gpu::DeviceClass::VulkanCore, storage, CountLinks::Granted, TileResolve::Never, Layers::Lists, {.cards = cards, .edges = contrast});
}

static void register_lit(graph::Registry& r, ViewStorage storage, TileResolve tiles, bool cards, bool materials) {
  register_variant(r, gpu::DeviceClass::VulkanCore, storage, CountLinks::Granted, tiles, Layers::Lists, {.lit = true, .cards = cards, .materials = materials});
  if (r.kind(kLitClean))
    for (const float contrast : kEdgeContrasts)
      register_variant(r, gpu::DeviceClass::VulkanCore, storage, CountLinks::Granted, TileResolve::Never, Layers::Lists, {.lit = true, .cards = cards, .materials = materials, .edges = contrast});
  if (!materials) register_variant(r, gpu::DeviceClass::AppleTile, storage, CountLinks::Granted, tiles, Layers::Lists, {.lit = true, .cards = cards});
  // What draws a picture without transparent things draws the opaque part of any.
  const char* kind = materials ? kWideMaterialLit : kWideLit;
  std::string error;
  bool added = true;
  const auto wide_of = [&](const std::string& opaque, const std::string& id, bool airy) {
    auto wide = *r.implementation(materials ? kMaterialLit : kLit, opaque + (airy ? ".air" : ""));
    wide.kind = kind, wide.id = id + (airy ? ".air" : ""), wide.group = "lit.surfaces.wide";
    wide.forms.ids.clear();
    wide.forms.inputs.resize(materials ? lit_step::Materials + 2u : U(lit_step::Materials));
    wide.exec.fits = nullptr;
    if (airy) wide.exec.fits = [](const FitContext& c) { return c.within("a frame with nothing in its air", !has_air(c), 0); };
    added = added && r.add_implementation(std::move(wide), &error);
  };
  for (const bool airy : {true, false}) wide_of("lit.surfaces.opaque", "lit.surfaces.wide", airy);
  if (!materials) {
    for (const bool airy : {true, false}) wide_of("lit.surfaces.metal.opaque", "lit.surfaces.wide.metal", airy);
    added = added && r.prefer(kind, gpu::DeviceClass::AppleTile, {"lit.surfaces.wide"}, &error);
  }
  if (!added || !r.prefer(kind, gpu::DeviceClass::VulkanCore, {"lit.surfaces.wide"}, &error))
    throw std::logic_error("register_lit: " + error);
}
void register_lit(graph::Registry& r, ViewStorage storage, TileResolve tiles, bool cards) { register_lit(r, storage, tiles, cards, false); }
void register_material_lit(graph::Registry& r, ViewStorage storage, TileResolve tiles, bool cards) {
  register_lit(r, storage, tiles, cards, true);
  if (r.kind(kShutterMaterialGlass)) register_shutter_material_glass(r);
}

void register_other_tail_sort(graph::Registry& r, CountLinks counts) {
  for (auto cls : {gpu::DeviceClass::VulkanCore, gpu::DeviceClass::AppleTile}) {
    const auto* own = r.implementation("engine.view3d", view_implementation(cls, counts));
    if (!own) throw std::logic_error("the other tail sort needs the matching view3d lists");
    auto member = *own;
    const auto sort = device_tail_sort(cls) == TailSort::Parallel ? TailSort::Serial : TailSort::Parallel;
    member.group = own->group_id();
    member.id = tail_implementation(cls, counts, sort);
    images_step::without_images(member.exec);
    auto& modules = member.exec.modules;
    U at = FirstTail;
    for (const auto& other : {tail32_pipeline(sort, shades(cls)), tail128_pipeline(sort, shades(cls))}) {
      const auto own_module = std::get<gpu::ComputePipelineDesc>(member.exec.pipelines.at(at++)).module;
      const auto it = std::ranges::find(modules, own_module);
      if (it == modules.end()) throw std::logic_error("missing view3d tail module");
      *it = other.module;
      for (auto& p : member.exec.pipelines)  // with_lamps' half has it too
        if (auto* c = std::get_if<gpu::ComputePipelineDesc>(&p); c && c->module == own_module) *c = other;
    }
    member.exec.pipelines.at(MakeArguments) = arguments_pipeline(sort);
    images_step::with_images(member.exec);
    std::string error;
    if (!r.add_implementation(std::move(member), &error)) throw std::logic_error(error);
  }
}

}  // namespace palladion::render::view3d
