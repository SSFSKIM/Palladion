// pld-lit-count: what a package's frames build for their light, counted from their descriptions alone, without a device.
//
//   pld-lit-count PACKAGE [STEPS [FIRST-LAST [each]]]
//       STEPS: past 1, as a film's frames are blurred. A line of JSON on standard output: how many different key views, scenes
//       and meshes' structures the frames ask for, whole and in a frame, in how many frames one of them is new, and how
//       many triangles the new structures hold, taking all of them to be kept. `each`: a line for each frame in which
//       something but a scene is new. And of the scenes, which are built anew wherever anything in one goes: how many a frame has that the
//       one before it had not ("built"), how many instances those hold, how many of these the frame before had at the same place, and
//       how many frames built so many.
#include <cstdio>
#include <iostream>
#include <map>
#include <set>
#include <string>

#include "palladion/ir/container.h"
#include "palladion/render/exprnodes/groups.h"
#include "palladion/render/rays/rays.h"
#include "palladion/render/shadows/shadows.h"
#include "palladion/render/shapes/groups.h"
#include "palladion/render/sky/sky.h"
#include "palladion/render/source/package.h"

using namespace palladion;
using namespace palladion::render;
using U = std::uint32_t;

int main(int argc, char** argv) try {
  if (argc < 2) throw std::runtime_error("usage: pld-lit-count PACKAGE [STEPS [FIRST-LAST [each]]]");
  ir::Diagnostics said;
  const auto scene = scene::OpenedScene::open_file(argv[1], said);
  for (const auto& item : said.items()) std::cerr << item.to_json() << '\n';
  if (!scene) throw std::runtime_error("the package does not open");
  const U steps = argc > 2 ? U(std::stoul(argv[2])) : 1;
  std::int64_t first = 0, last = scene->duration() - 1;
  if (argc > 3) {
    const std::string range = argv[3];
    first = std::stoll(range), last = std::stoll(range.substr(range.find('-') + 1));
  }
  const bool each = argc > 4;
  const auto bytes = [&](const ir::Hash& mesh) { return scene->evaluator().resource(mesh).value_or(std::span<const std::uint8_t>{}).size(); };
  source::Describer worker(scene);
  const eval::Shutter shutter{steps, steps > 1 ? 180u : 360u};
  // What each kind has shown so far, and in how many frames it showed another.
  struct Kind {
    std::set<std::string> seen;
    std::uint64_t asked = 0, frames = 0, bytes = 0;
    std::int64_t at = -1;
    bool ask(const std::string& what, std::int64_t frame, std::uint64_t size) {
      ++asked;
      if (!seen.insert(what).second) return false;
      bytes += size, frames += at != frame, at = frame;
      return true;
    }
  } keys, lamp_scenes, sky_scenes, key_scenes, singles, groups, surfaces;
  struct Lists {
    std::uint64_t built = 0, instances = 0, rest = 0, copies = 0;
  };
  std::map<std::string, Lists> lists;
  std::map<std::string, std::uint64_t> last_keys, now_keys;  // of a frame's scenes
  std::map<std::string, std::set<std::string>> last_places, now_places;
  std::map<std::size_t, std::uint64_t> frames_that_built;
  std::uint64_t lit = 0, drawn = 0;
  std::size_t draws = 0;
  for (std::int64_t f = first; f <= last; ++f) {
    ir::Diagnostics why;
    const auto d = worker.describe(f, {shutter, true}, why);
    if (!d) throw std::runtime_error("frame " + std::to_string(f) + " has no description");
    if (d->scene3->runs.empty()) continue;
    now_keys.clear(), now_places.clear();
    std::set<std::string> fresh;
    ++drawn, draws = std::max<std::size_t>(draws, d->scene3->draw_count);
    std::string news;
    const auto take = [&](const std::shared_ptr<const rays::Casters>& c, Kind& scenes, const char* name) {
      if (!c) return;
      std::uint64_t of_scene = 0;
      std::string parts;
      const scene::Scene3& s3 = *c->description->scene3;
      std::vector<ir::Hash> evaluated;  // what each of graph::formula_surfaces is made of, in its order
      for (const exprnodes::Group& g : exprnodes::groups_of(s3)) evaluated.push_back(exprnodes::group_hash(s3, g));
      for (const shapes::Group& g : shapes::groups_of(s3)) evaluated.push_back(shapes::group_hash(s3, g));
      for (const rays::Casters::Part& p : c->parts) {
        const std::string what = (p.mesh ? p.meshes : evaluated.at(p.evaluated)).hex() + (p.opaque ? "o" : "t") + (p.mesh ? std::to_string(p.more.size()) : "s" + std::to_string(p.draw));
        parts += what;
        std::uint64_t size = 0;
        if (p.mesh) for (U k = 0; k <= p.more.size(); ++k) size += bytes(c->description->scene3->draw(p.draw_of(k)).mesh);
        of_scene += size;
        Kind& kind = !p.mesh ? surfaces : p.more.empty() ? singles : groups;
        if (kind.ask(what, f, size)) news += std::string(" ") + name + (p.mesh ? p.more.empty() ? ".single" : ".group" + std::to_string(p.more.size() + 1) : ".surface") + ":" + std::to_string(size >> 10) + "k";
      }
      const std::string scene_key = c->key.hex() + ir::blake3({reinterpret_cast<const std::uint8_t*>(parts.data()), parts.size()}).hex();
      std::set<std::string> places;  // of this list alone: a frame may have several of a name
      for (const rays::Placed& at : c->placed) {
        const rays::Casters::Structure& of = c->structures[at.what & 0xffffff];
        const rays::Casters::Part& p = c->parts[of.part];
        places.insert(std::string(reinterpret_cast<const char*>(at.transform), sizeof at.transform) + std::to_string(at.index) + (p.mesh ? p.meshes.hex() : "changes" + std::to_string(f)));
      }
      now_keys.emplace(scene_key, 0);
      if (!last_keys.contains(scene_key) && fresh.insert(scene_key).second) {
        Lists& l = lists[name];
        ++l.built, l.instances += c->instances, l.copies += c->instances - c->placed.size();
        for (const std::string& at : places) l.rest += last_places[name].contains(at);
      }
      now_places[name].merge(places);
      scenes.ask(c->key.hex() + ir::blake3({reinterpret_cast<const std::uint8_t*>(parts.data()), parts.size()}).hex(), f, 0);
    };
    if (shadows::casts(*d)) {
      for (const rays::Scenes& s : shadows::scenes_of(d, U(scene::scene3_steps(*d)), {.between = steps > 1, .bytes = bytes}))
        take(s.opaque, lamp_scenes, "lamps"), take(s.translucent, lamp_scenes, "lamps, through");
    }
    if (d->around) {
      ++lit;
      const sky::Casting s = sky::Casting::of(d, U(scene::scene3_steps(*d)), bytes);
      take(s.all, sky_scenes, "sky"), take(s.moving, sky_scenes, "moving"), take(s.still, sky_scenes, "still");
      for (std::size_t k = 0; k < s.keys.size(); ++k) {
        if (keys.ask(d->around->keys[k].seen->digest.hex(), f, 0)) news += " KEY";
        take(s.keys[k], key_scenes, "key");
      }
    }
    ++frames_that_built[fresh.size()], last_keys = now_keys, last_places = now_places;
    if (each && !news.empty()) std::printf("%lld%s\n", static_cast<long long>(f), news.c_str());
  }
  std::printf("{\"frames\":%llu,\"in_3d\":%llu,\"with_a_sky\":%llu,\"draws\":%zu", static_cast<unsigned long long>(last - first + 1), static_cast<unsigned long long>(drawn),
              static_cast<unsigned long long>(lit), draws);
  for (const auto& [name, k] : {std::pair<const char*, const Kind&>{"key_views", keys}, {"lamp_scenes", lamp_scenes}, {"sky_scenes", sky_scenes}, {"key_scenes", key_scenes},
                                {"single_meshes", singles}, {"groups", groups}, {"surfaces", surfaces}})
    std::printf(",\"%s\":{\"asked\":%llu,\"different\":%zu,\"new_in_frames\":%llu,\"mb\":%.1f}", name, static_cast<unsigned long long>(k.asked), k.seen.size(),
                static_cast<unsigned long long>(k.frames), double(k.bytes) / 1048576);
  std::printf(",\"scenes\":{");
  const char* with = "";
  for (const auto& [name, l] : lists) {
    std::printf("%s\"%s\":{\"built\":%.3f,\"instances\":%.1f,\"of_copies\":%.1f,\"at_rest\":%.1f}", with, name.c_str(), double(l.built) / double(drawn), double(l.instances) / double(l.built),
                double(l.copies) / double(l.built), double(l.rest) / double(l.built));
    with = ",";
  }
  std::printf("},\"frames_that_built\":{");
  with = "";
  for (const auto& [n, k] : frames_that_built) std::printf("%s\"%zu\":%llu", with, n, static_cast<unsigned long long>(k)), with = ",";
  std::printf("}}\n");
  return 0;
} catch (const std::exception& e) {
  std::cerr << e.what() << '\n';
  return 1;
}
