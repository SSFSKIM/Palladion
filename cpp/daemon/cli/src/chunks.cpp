#include "chunks.h"

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <map>
#include <string_view>
#include <memory>
#include <set>
#include <thread>
#include <utility>

#include "job_io.h"
#include "palladion/daemon/ipc/frame_path.h"
#include "palladion/daemon/jobs/schema_id.h"
#include "palladion/media/store.h"

namespace palladion::daemon::cli {

namespace fs = std::filesystem;
using namespace io;

namespace {

std::string text(const flatbuffers::String* s) { return s ? s->str() : std::string(); }

void collect(const W::Outcome* o, std::vector<std::string>& into) {
  if (o && o->diagnostics())
    for (const auto* d : *o->diagnostics()) into.push_back(d->str());
}

// Which of `keys` are whole in `mine`, their bytes read; those not there come from `kept`, when given. A damaged one is
// removed from both, and one another render epoch left in `mine` (a worker's directory outlives an engine) from there.
std::vector<char> whole(const media::EntryDir& mine, const media::EntryDir* kept, const std::string& epoch,
                        const std::vector<std::string>& keys) {
  std::vector<char> ok(keys.size());
  std::atomic<std::size_t> next{0};
  std::vector<std::thread> threads;
  for (std::size_t t = std::min<std::size_t>({8, keys.size(), std::max(1u, std::thread::hardware_concurrency())}); t-- > 0;)
    threads.emplace_back([&] {
      for (std::size_t i; (i = next++) < keys.size();) {
        std::optional<media::Entry> e = mine.find(keys[i]);
        if (e && e->fact("render_epoch") != epoch) {
          mine.remove(keys[i]);
          e.reset();
        }
        if (!e && kept) e = mine.link(*kept, keys[i], nullptr);
        ok[i] = e && media::EntryDir::intact(*e);
        if (!e || ok[i]) continue;
        std::fprintf(stderr, "palladion: chunk %s is damaged in the store and is encoded again\n", keys[i].c_str());
        mine.remove(keys[i]);
        if (kept) kept->remove(keys[i]);
      }
    });
  for (std::thread& t : threads) t.join();
  return ok;
}

flatbuffers::Offset<W::RenderSettings> settings(flatbuffers::FlatBufferBuilder& b, const PictureOptions& o) {
  return W::CreateRenderSettingsDirect(b, o.preset.c_str(), o.width, o.height, ipc::overlay_from_env().c_str(),
                                       o.shutter_angle, o.shutter_steps, o.look.c_str(), o.output_transform.c_str());
}

// One shot's picture on its way: its plan, and the chunks that are still to be made. It stays where it is: `wanted` has
// places in it.
struct Shoot {
  PictureOptions o;
  std::string renderer;  // asked for; empty: the daemon's choice
  Picture p;
  fs::path out;          // its render epoch's
  std::optional<media::EntryDir> kept;
  // One of each key: a sequence of frames that comes twice is encoded once.
  std::map<std::string, Picture::Chunk*> wanted;
  // What is joined: the chunks a job of this call made, and those found whose bytes were read here. The daemon finds
  // chunks too (another run's, or this one's before its daemon went), and does not read them.
  std::vector<std::string> todo;

  // Leaves in `todo` what is not whole in `out` by now.
  void settle() {
    if (todo.empty()) return;
    const std::vector<char> ok = whole(media::EntryDir(out, false), kept ? &*kept : nullptr, p.render_epoch, todo);
    std::vector<std::string> left;
    for (std::size_t i = 0; i < todo.size(); ++i)
      if (!ok[i]) left.push_back(todo[i]);
    todo = std::move(left);
  }
};

// The shot as one renderer draws it, or the daemon's choice for an empty `renderer`, with every chunk that is there
// already. Nothing, the reason printed, when it is refused.
std::unique_ptr<Shoot> planned(Client& client, const PictureOptions& options, const std::string& renderer) {
  auto made = std::make_unique<Shoot>();
  Shoot& shoot = *made;
  shoot.o = options, shoot.renderer = renderer;
  const PictureOptions& o = shoot.o;
  Picture& p = shoot.p;
  media::Facts maker;  // what a chunk made here says of its maker, the build left out
  {
    flatbuffers::FlatBufferBuilder b;
    b.Finish(W::CreateChunkPlanRequestDirect(b, jobs::kJobsSchemaId, o.package.c_str(), o.package_hash.c_str(),
                                             settings(b, o), o.sink.c_str(), renderer.c_str(), o.cache_write, o.first, o.end,
                                             std::uint8_t(o.bits)));
    const Reply reply = client.call("chunk_plan", bytes(b));
    const auto* r = reply_as<W::ChunkPlanReply>(reply);
    collect(r->outcome(), p.diagnostics);
    if (!print_outcome(r->outcome())) return nullptr;
    if (!r->frame_keys() || !r->chunks()) throw DaemonError("the daemon's chunk plan is empty");
    p.render_epoch = text(r->render_epoch()), p.preset_key = text(r->preset_key()), p.device = text(r->device());
    p.renderer = text(r->renderer()), p.loop_refused = text(r->refused());
    if (p.renderer == "present") shoot.renderer = p.renderer;
    p.bits = r->bits();
    if (p.bits == 8) shoot.o.bits = 8;
    p.width = r->width(), p.height = r->height(), p.rate = {r->rate_num(), r->rate_den()};
    p.frame_keys.assign(r->frame_keys()->begin(), r->frame_keys()->end());
    p.plan_seconds = p.job_seconds = r->job_seconds();
    maker = {{"backend", text(r->backend())}, {"shader_pack", text(r->shader_pack())}, {"colour_config", text(r->colour_config())}};
    std::int64_t at = 0;
    for (const W::ChunkSpec* c : *r->chunks()) {
      if (c->first() != o.first + at || c->count() <= 0) throw DaemonError("the daemon's chunk plan leaves frames out");
      p.chunks.push_back({at, c->count(), text(c->key()), "", "", false, {}});
      at += c->count();
    }
    if (std::uint64_t(at) != p.frames()) throw DaemonError("the daemon's chunk plan leaves frames out");
  }

  if (o.range) std::erase_if(p.chunks, [&](const Picture::Chunk& c) { return c.first < o.range->first || c.first >= o.range->second; });

  const fs::path& out = shoot.out = o.by_epoch ? o.out / p.render_epoch.substr(0, 16) : o.out;
  if (std::error_code ec; o.by_epoch && (fs::create_directory(out, ec), ec))
    throw DaemonError("cannot create " + out.string() + ": " + ec.message());
  const media::EntryDir mine(out, false);
  if (!o.store.empty()) shoot.kept = media::chunkStore(o.store, p.render_epoch);
  std::vector<std::string> keys;
  for (Picture::Chunk& c : p.chunks)
    if (shoot.wanted.emplace(c.key, &c).second) keys.push_back(c.key);
  std::vector<std::string>& todo = shoot.todo = keys;
  for (const fs::path& dir : o.from) {
    const media::EntryDir theirs(dir, false);
    std::vector<std::string> left;
    bool any = false;
    for (const std::string& key : todo) {
      // Taken first and judged after: a worker may be replacing its entry meanwhile.
      std::string error;
      const std::optional<media::Entry> e = mine.link(theirs, key, &error);
      if (!e) {
        if (!error.empty()) throw DaemonError("chunk " + key + " in " + dir.string() + " cannot be taken: " + error);
        left.push_back(key);
        continue;
      }
      any = true;
      const auto from = [&] { return "chunk " + key + " in " + dir.string(); };
      for (const auto& [name, value] : maker)
        if (e->fact(name) != value) {
          std::fprintf(stderr, "palladion: %s was made with %s %s, and this engine has %s: its frames are another renderer's (PALLADION_FRAME_PATH=loop or =present names one for `chunks` and `master` alike)\n",
                       from().c_str(), name.c_str(), e->fact(name).c_str(), value.c_str());
          return nullptr;
        }
      const std::string build = e->fact("engine_build");
      if (build != client.build_id() && std::find(o.builds.begin(), o.builds.end(), build) == o.builds.end()) {
        std::fprintf(stderr, "palladion: %s was made by engine build %s, and this one is %s; --accept-build %s joins it\n",
                     from().c_str(), build.c_str(), client.build_id().c_str(), build.c_str());
        return nullptr;
      }
      if (media::EntryDir::intact(*e)) {
        ++p.taken;
      } else {
        std::fprintf(stderr, "palladion: %s is damaged and is encoded again\n", from().c_str());
        mine.remove(key);
        left.push_back(key);
      }
    }
    todo = std::move(left);
    // One whose chunks an earlier directory had is as good. A worker's other package or settings show only so: its
    // chunks have other keys.
    if (!any && std::ranges::none_of(keys, [&](const std::string& k) { return theirs.find(k).has_value(); }))
      std::fprintf(stderr, "palladion: %s holds none of this video's chunks: a worker needs the same package, --preset, "
                   "--size, --look, --shutter-angle, --shutter-steps, --sink, --bits and --output-transform\n", dir.c_str());
  }
  shoot.settle();
  return made;
}

// What came of asking for chunks. A refusal is the frame loop's, where it is the daemon's choice: nothing is wrong, and
// `who` is then the present renderer's. With `bits` it is an encoder's, of 10 bits that were the daemon's choice.
struct Asked {
  bool ok = false, bits = false;
  std::string refused;
  std::vector<Shoot*> who;
};

// One job over every chunk that these shots still miss, all planned by one renderer: a film's neither stops the GPU nor
// ends a stream at a cut. It may leave some, where the daemon had to make room for another job.
Asked encode(Client& client, const std::vector<Shoot*>& shoots) {
  const Shoot& first = *shoots.front();
  flatbuffers::FlatBufferBuilder b;
  std::vector<const Shoot*> packages;  // one for each
  std::vector<flatbuffers::Offset<W::PackageRef>> refs;
  std::vector<flatbuffers::Offset<W::ChunkSpec>> specs;
  std::map<std::string, Shoot*> asked;  // for each chunk: another shot that shows the same finds it afterwards
  for (Shoot* s : shoots) {
    const auto same = std::ranges::find(packages, s->o.package_hash, [](const Shoot* x) { return x->o.package_hash; });
    const std::uint32_t package = std::uint32_t(same - packages.begin());
    if (same == packages.end()) {
      packages.push_back(s);
      refs.push_back(W::CreatePackageRefDirect(b, s->o.package.c_str(), s->o.package_hash.c_str()));
    }
    for (const std::string& k : s->todo)
      if (asked.emplace(k, s).second)
        specs.push_back(W::CreateChunkSpecDirect(b, s->o.first + s->wanted[k]->first, s->wanted[k]->count, k.c_str(), package));
  }
  b.Finish(W::CreateChunkEncodeRequestDirect(b, jobs::kJobsSchemaId, nullptr, nullptr, settings(b, first.o), first.o.sink.c_str(),
                                             first.p.render_epoch.c_str(), &specs, first.out.c_str(), first.o.store.c_str(),
                                             first.o.cache, first.o.cache_write, first.renderer.c_str(), &refs,
                                             std::uint8_t(first.o.bits)));
  const Reply reply = client.call("chunk_encode", bytes(b));
  const auto* r = reply_as<W::ChunkEncodeReply>(reply);
  Asked out;
  out.refused = text(r->refused()), out.bits = r->refused_bits();
  out.ok = print_outcome(r->outcome()) && !r->backend_errors();
  Picture& all = shoots.front()->p;  // what is the job's and no chunk's is told of the first
  collect(r->outcome(), all.diagnostics);
  if (!out.ok && out.refused.empty()) return out;
  if (out.ok && (!r->done() || r->done()->size() == 0)) throw DaemonError("the daemon encoded none of the chunks it was asked for");
  std::set<std::string> made;
  for (std::uint32_t i = 0; r->done() && i < r->done()->size(); ++i) {
    const W::ChunkDone* c = r->done()->Get(i);
    const std::string key = text(c->key());
    const auto of = asked.find(key);
    if (of == asked.end()) throw DaemonError("the daemon encoded a chunk it was not asked for");
    if (c->found()) continue;
    made.insert(key);
    Picture& p = of->second->p;
    Picture::Chunk& chunk = *of->second->wanted[key];
    chunk.made = true;
    chunk.sources.clear();
    for (std::uint32_t k = 0; c->sources() && k < c->sources()->size(); ++k) {
      const W::ChunkFrameSource source = c->sources()->Get(k);
      chunk.sources.push_back(std::uint8_t(source));
      ++(source == W::ChunkFrameSource::Rendered ? p.rendered : source == W::ChunkFrameSource::Reused ? p.reused : p.cached);
    }
    std::erase(of->second->todo, key);
  }
  for (Shoot* s : shoots) s->settle();
  ++all.jobs;
  all.bitstream_bytes += r->bitstream_bytes(), all.frame_bytes_read_on_cpu += r->frame_bytes_read_on_cpu();
  all.host_barriers += r->host_barriers(), all.readbacks += r->readbacks();
  all.cache_readback_bytes += r->cache_readback_bytes(), all.typeset_calls += r->typeset_calls();
  all.job_seconds += r->job_seconds();
  static bool told = false;  // once a run
  if (r->store_error() && r->store_error()->size() && !std::exchange(told, true))
    std::fprintf(stderr, "palladion: a chunk was not kept for the next run: %s\n", r->store_error()->c_str());
  if (out.refused.empty()) return out;
  // Every shot of the refused package that still misses a chunk, or the first that does.
  const std::string package = r->refused_package() < packages.size() ? packages[r->refused_package()]->o.package_hash : "";
  for (Shoot* s : shoots)
    if (!s->todo.empty() && s->o.package_hash == package) out.who.push_back(s);
  for (Shoot* s : shoots)
    if (out.who.empty() && !s->todo.empty()) out.who.push_back(s);
  return out;
}

// Every chunk of these shots, all planned by one renderer.
Asked encode_all(Client& client, std::vector<Shoot*> shoots) {
  Asked out;
  out.ok = true;
  const auto missing = [&] {
    std::erase_if(shoots, [](const Shoot* s) { return s->todo.empty(); });
    std::size_t n = 0;
    for (const Shoot* s : shoots) n += s->todo.size();
    return n;
  };
  std::size_t before = missing();
  const std::function<void(std::int64_t)> tell = before ? shoots[0]->o.drawing : nullptr;
  for (int idle = 0; before;) {
    if (tell) {
      std::map<std::string_view, std::int64_t> frames;  // one to a chunk, whichever shots show it
      for (const Shoot* s : shoots)
        for (const std::string& k : s->todo) frames.emplace(k, s->wanted.at(k)->count);
      std::int64_t all = 0;
      for (const auto& [k, n] : frames) all += n;
      tell(all);
    }
    out = encode(client, shoots);
    if (tell) tell(0);
    if (!out.ok) return out;
    const std::size_t left = missing();
    idle = left < before ? 0 : idle + 1;
    if (idle == 3) throw DaemonError("the chunks in " + shoots[0]->o.store.string() + " are damaged as fast as they are made");
    before = left;
  }
  return out;
}

// What jobs cost beside the frames they drew.
void add_costs(Picture& to, const Picture& of) {
  to.bitstream_bytes += of.bitstream_bytes, to.frame_bytes_read_on_cpu += of.frame_bytes_read_on_cpu;
  to.host_barriers += of.host_barriers, to.readbacks += of.readbacks, to.cache_readback_bytes += of.cache_readback_bytes;
  to.typeset_calls += of.typeset_calls, to.backend_errors += of.backend_errors;
  to.plan_seconds += of.plan_seconds, to.job_seconds += of.job_seconds, to.jobs += of.jobs;
}

Picture finished(Shoot& s) {
  const media::EntryDir mine(s.out, false);
  for (Picture::Chunk& c : s.p.chunks) {
    const std::optional<media::Entry> e = mine.find(c.key);
    if (!e) throw DaemonError("chunk " + c.key + " went missing from " + s.out.string());
    c.file = e->file.string(), c.render_epoch = e->fact("render_epoch");
    if (!c.made) s.p.kept += std::uint64_t(c.count);
  }
  return std::move(s.p);
}

// make_pictures with one choice of bits. Where a shot does not get the 10 that are the daemon's choice, `eight` says why
// and `spent` has what the jobs cost until then: nothing is wrong, and every shot is asked for again with 8.
std::optional<std::vector<Picture>> pictures_of(Client& client, const PictureOptions& options, const std::vector<Film::Shot>& shots,
                                                const std::string& renderer, std::string& eight, Picture& spent) {
  std::vector<std::unique_ptr<Shoot>> shoots(shots.size());  // none for a shot outside the range
  // What it throws is said to be this shot's, in a film.
  const auto of_shot = [&](std::size_t i, const auto& make) {
    try {
      return make();
    } catch (const DaemonError& e) {
      if (shots[i].name.empty()) throw;
      throw DaemonError(e.kind, "shot \"" + shots[i].name + "\": " + e.what());
    }
  };
  const auto plan = [&](std::size_t i, const std::string& by) {
    const Film::Shot& s = shots[i];
    PictureOptions o = options;
    o.package = s.package, o.package_hash = s.package_hash;
    o.first = s.first, o.end = s.end;
    if (options.range) o.range = {options.range->first - s.at, options.range->second - s.at};
    if (o.range && (o.range->second <= 0 || (s.end && o.range->first >= s.frames()))) return true;
    shoots[i] = planned(client, o, by);
    if (!shoots[i] && !s.name.empty()) std::fprintf(stderr, "palladion: that was shot \"%s\"\n", s.name.c_str());
    return shoots[i] != nullptr;
  };
  const auto give_up = [&](const std::string& why) {
    eight = why;
    for (const auto& s : shoots) {
      if (!s) continue;
      add_costs(spent, s->p);
      spent.diagnostics.insert(spent.diagnostics.end(), s->p.diagnostics.begin(), s->p.diagnostics.end());
    }
    return std::nullopt;
  };
  // The same where no job was refused its bits, so that no daemon has said it.
  const auto too_few = [&](const std::string& why) {
    std::fprintf(stderr, "palladion: TEN_BITS_REFUSED: this video's samples have 8 bits: %s\n", why.c_str());
    return give_up(why);
  };
  for (std::size_t i = 0; i < shots.size(); ++i) {
    if (!of_shot(i, [&] { return plan(i, renderer); })) return std::nullopt;
    if (!shoots[i]) continue;
    const Picture& p = shoots[i]->p;
    const Picture& first = (*std::ranges::find_if(shoots, [](const auto& s) { return s != nullptr; }))->p;
    if (p.bits != first.bits) return too_few("shot \"" + shots[i].name + "\" and those before it do not get the same bits");
    if (p.width == first.width && p.height == first.height && p.rate.str() == first.rate.str()) continue;
    std::fprintf(stderr, "palladion: shot \"%s\" is %ux%u at %s, and the shots before it are %ux%u at %s\n", shots[i].name.c_str(),
                 p.width, p.height, p.rate.str().c_str(), first.width, first.height, first.rate.str().c_str());
    return std::nullopt;
  }

  // The frame loop's shots together, those of one render epoch at a time (a daemon that was replaced meanwhile has another).
  // A shot that it refuses after all is the present renderer's from its first frame to its last: the loop's chunks have
  // another epoch, and stay in the store.
  for (;;) {
    std::vector<Shoot*> together;
    for (const auto& s : shoots)
      if (s && s->p.renderer == "loop" && !s->todo.empty() &&
          (together.empty() || s->p.render_epoch == together[0]->p.render_epoch))
        together.push_back(s.get());
    if (together.empty()) break;
    const Asked asked = encode_all(client, together);
    if (asked.ok) continue;
    if (asked.bits) return give_up(asked.refused);
    if (asked.who.empty()) return std::nullopt;
    for (std::size_t i = 0; i < shots.size(); ++i) {
      if (std::ranges::find(asked.who, shoots[i].get()) == asked.who.end()) continue;
      const Picture had = std::move(shoots[i]->p);  // what the loop did for it is this run's work too
      try {
        if (!of_shot(i, [&] { return plan(i, "present"); })) return std::nullopt;
      } catch (const DaemonError& e) {
        throw DaemonError(e.kind, std::string(e.what()) + "; and the frame loop: " + asked.refused);
      }
      Picture& p = shoots[i]->p;
      const bool shallower = p.bits != had.bits;
      p.loop_refused = asked.refused;
      add_costs(p, had);
      p.diagnostics.insert(p.diagnostics.begin(), had.diagnostics.begin(), had.diagnostics.end());
      if (shallower) return too_few("the present renderer's stream has 8 bits here, and the frame loop refuses: " + asked.refused);
    }
  }
  // It takes one package a job.
  for (std::size_t i = 0; i < shots.size(); ++i) {
    if (!shoots[i]) continue;
    shoots[i]->settle();  // another shot may have made them
    if (shoots[i]->todo.empty()) continue;
    try {
      const Asked asked = of_shot(i, [&] { return encode_all(client, {shoots[i].get()}); });
      if (asked.bits) return give_up(asked.refused);
      if (!asked.ok) {
        if (!shots[i].name.empty()) std::fprintf(stderr, "palladion: that was shot \"%s\"\n", shots[i].name.c_str());
        return std::nullopt;
      }
    } catch (const DaemonError& e) {
      if (shoots[i]->p.loop_refused.empty()) throw;
      throw DaemonError(e.kind, std::string(e.what()) + "; and the frame loop: " + shoots[i]->p.loop_refused);
    }
  }
  std::vector<Picture> out;
  for (const auto& s : shoots) out.push_back(s ? finished(*s) : Picture{});
  return out;
}

}  // namespace

std::optional<std::vector<Picture>> make_pictures(Client& client, const PictureOptions& options,
                                                  const std::vector<Film::Shot>& shots) {
  std::string renderer;
  try {
    renderer = ipc::renderer_from_env();
  } catch (const std::invalid_argument& e) {
    throw DaemonError(e.what());
  }
  std::string eight, again;
  Picture spent;
  std::optional<std::vector<Picture>> out = pictures_of(client, options, shots, renderer, eight, spent);
  if (eight.empty()) return out;
  // One video has one depth. The loop's job is the first, so as a rule no frame was made with 10 bits by then.
  PictureOptions o = options;
  o.bits = 8;
  Picture none;
  out = pictures_of(client, o, shots, renderer, again, none);
  if (!again.empty()) throw DaemonError("the daemon refuses 8 bits a sample: " + again);
  if (!out) return out;
  bool first = true;
  for (Picture& p : *out) {
    if (!p.width) continue;
    p.bits_refused = eight;
    if (!std::exchange(first, false)) continue;
    add_costs(p, spent);
    p.diagnostics.insert(p.diagnostics.begin(), spent.diagnostics.begin(), spent.diagnostics.end());
  }
  return out;
}

Picture together(const std::vector<Picture>& pictures) {
  Picture t;
  for (const Picture& p : pictures) {
    if (!p.width) continue;  // outside the range
    if (!t.width) t.device = p.device, t.renderer = p.renderer, t.width = p.width, t.height = p.height, t.rate = p.rate, t.bits = p.bits;
    if (p.renderer != t.renderer) t.renderer = "both";
    if (t.loop_refused.empty()) t.loop_refused = p.loop_refused;
    if (t.bits_refused.empty()) t.bits_refused = p.bits_refused;
    t.rendered += p.rendered, t.reused += p.reused, t.cached += p.cached, t.kept += p.kept, t.taken += p.taken;
    add_costs(t, p);
    t.diagnostics.insert(t.diagnostics.end(), p.diagnostics.begin(), p.diagnostics.end());
    t.chunks.insert(t.chunks.end(), p.chunks.begin(), p.chunks.end());
  }
  return t;
}

}  // namespace palladion::daemon::cli
