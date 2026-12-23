#include "chunks.h"

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <map>
#include <set>
#include <thread>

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
                                       o.shutter_angle, o.shutter_steps);
}

// Why the daemon's choice does not make a video after all: the frame loop, or with `bits` the 10 bits by either renderer.
struct Refused {
  std::string why;
  bool bits = false;
};

// make_picture by one renderer, or by the daemon's choice for an empty `renderer`, with `bits` a sample. Where there is a
// refusal there is no picture, and nothing is wrong.
std::optional<Picture> picture_by(Client& client, const PictureOptions& o, std::string renderer, std::uint32_t bits,
                                  Refused& refused) {
  Picture p;
  media::Facts maker;  // what a chunk made here says of its maker, the build left out
  {
    flatbuffers::FlatBufferBuilder b;
    b.Finish(W::CreateChunkPlanRequestDirect(b, jobs::kJobsSchemaId, o.package.c_str(), o.package_hash.c_str(),
                                             settings(b, o), o.sink.c_str(), renderer.c_str(), o.cache_write, o.first, o.end,
                                             std::uint8_t(bits)));
    const Reply reply = client.call("chunk_plan", bytes(b));
    const auto* r = reply_as<W::ChunkPlanReply>(reply);
    collect(r->outcome(), p.diagnostics);
    if (!print_outcome(r->outcome())) return std::nullopt;
    if (!r->frame_keys() || !r->chunks()) throw DaemonError("the daemon's chunk plan is empty");
    p.render_epoch = text(r->render_epoch()), p.preset_key = text(r->preset_key()), p.device = text(r->device());
    p.renderer = text(r->renderer()), p.loop_refused = text(r->refused());
    if (p.renderer == "present") renderer = p.renderer;
    p.bits = r->bits();
    if (p.bits == 8) bits = 8;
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

  const fs::path out = o.by_epoch ? o.out / p.render_epoch.substr(0, 16) : o.out;
  if (std::error_code ec; o.by_epoch && (fs::create_directory(out, ec), ec))
    throw DaemonError("cannot create " + out.string() + ": " + ec.message());
  const media::EntryDir mine(out, false);
  std::optional<media::EntryDir> kept;
  if (!o.store.empty()) kept = media::chunkStore(o.store, p.render_epoch);
  // One of each key: a sequence of frames that comes twice is encoded once.
  std::map<std::string, Picture::Chunk*> wanted;
  std::vector<std::string> keys;
  for (Picture::Chunk& c : p.chunks)
    if (wanted.emplace(c.key, &c).second) keys.push_back(c.key);
  // What is joined: the chunks a job of this call made, and those found whose bytes were read here. The daemon finds
  // chunks too (another run's, or this one's before its daemon went), and does not read them.
  std::vector<std::string> todo = keys;
  const auto settle = [&] {
    const std::vector<char> ok = whole(mine, kept ? &*kept : nullptr, p.render_epoch, todo);
    std::vector<std::string> left;
    for (std::size_t i = 0; i < todo.size(); ++i)
      if (!ok[i]) left.push_back(todo[i]);
    todo = std::move(left);
  };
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
          return std::nullopt;
        }
      const std::string build = e->fact("engine_build");
      if (build != client.build_id() && std::find(o.builds.begin(), o.builds.end(), build) == o.builds.end()) {
        std::fprintf(stderr, "palladion: %s was made by engine build %s, and this one is %s; --accept-build %s joins it\n",
                     from().c_str(), build.c_str(), client.build_id().c_str(), build.c_str());
        return std::nullopt;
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
                   "--size, --shutter-angle, --shutter-steps, --sink and --bits\n", dir.c_str());
  }
  settle();
  bool told = false;
  for (int idle = 0; !todo.empty();) {
    flatbuffers::FlatBufferBuilder b;
    std::vector<flatbuffers::Offset<W::ChunkSpec>> specs;
    for (const std::string& k : todo)
      specs.push_back(W::CreateChunkSpecDirect(b, o.first + wanted[k]->first, wanted[k]->count, k.c_str()));
    b.Finish(W::CreateChunkEncodeRequestDirect(
        b, jobs::kJobsSchemaId, o.package.c_str(), o.package_hash.c_str(),
        settings(b, o), o.sink.c_str(), p.render_epoch.c_str(), &specs, out.c_str(), o.store.c_str(), o.cache, o.cache_write,
        renderer.c_str(), std::uint8_t(bits)));
    const Reply reply = client.call("chunk_encode", bytes(b));
    const auto* r = reply_as<W::ChunkEncodeReply>(reply);
    collect(r->outcome(), p.diagnostics);
    refused = {text(r->refused()), r->refused_bits()};
    if (!print_outcome(r->outcome()) || r->backend_errors()) return std::nullopt;
    if (!r->done() || r->done()->size() == 0) throw DaemonError("the daemon encoded none of the chunks it was asked for");
    ++p.jobs;
    std::set<std::string> made;
    for (const W::ChunkDone* c : *r->done()) {
      const std::string key = text(c->key());
      const auto w = wanted.find(key);
      if (w == wanted.end()) throw DaemonError("the daemon encoded a chunk it was not asked for");
      if (c->found()) continue;
      made.insert(key);
      w->second->made = true;
      w->second->sources.clear();
      for (std::uint32_t i = 0; c->sources() && i < c->sources()->size(); ++i)
        w->second->sources.push_back(std::uint8_t(c->sources()->Get(i)));
    }
    const std::size_t before = todo.size();
    std::erase_if(todo, [&](const std::string& k) { return made.count(k) != 0; });
    settle();
    idle = todo.size() < before ? 0 : idle + 1;
    if (idle == 3) throw DaemonError("the chunks in " + o.store.string() + " are damaged as fast as they are made");
    p.rendered += r->rendered(), p.reused += r->reused(), p.cached += r->cached();
    p.bitstream_bytes += r->bitstream_bytes(), p.frame_bytes_read_on_cpu += r->frame_bytes_read_on_cpu();
    p.host_barriers += r->host_barriers(), p.readbacks += r->readbacks();
    p.cache_readback_bytes += r->cache_readback_bytes(), p.typeset_calls += r->typeset_calls();
    p.job_seconds += r->job_seconds();
    if (r->store_error() && r->store_error()->size() && !told) {
      told = true;
      std::fprintf(stderr, "palladion: a chunk was not kept for the next run: %s\n", r->store_error()->c_str());
    }
  }
  for (Picture::Chunk& c : p.chunks) {
    const std::optional<media::Entry> e = mine.find(c.key);
    if (!e) throw DaemonError("chunk " + c.key + " went missing from " + out.string());
    c.file = e->file.string(), c.render_epoch = e->fact("render_epoch");
    if (!c.made) p.kept += std::uint64_t(c.count);
  }
  return p;
}

}  // namespace

std::optional<Picture> make_picture(Client& client, const PictureOptions& o) {
  std::string renderer;
  try {
    renderer = ipc::renderer_from_env();
  } catch (const std::invalid_argument& e) {
    throw DaemonError(e.what());
  }
  // A video is of one renderer and one depth from the first frame to the last: what was made until a refusal has other
  // keys, and stays in the store.
  std::uint32_t bits = o.bits;
  Refused loop, ten;
  for (;;) {
    Refused refused;
    std::optional<Picture> p;
    try {
      p = picture_by(client, o, renderer, bits, refused);
    } catch (const DaemonError& e) {
      if (loop.why.empty()) throw;
      throw DaemonError(e.kind, std::string(e.what()) + "; and the frame loop: " + loop.why);
    }
    if (refused.why.empty()) {
      if (p && !loop.why.empty()) p->loop_refused = loop.why;
      if (p) p->bits_refused = ten.why;
      return p;
    }
    if (refused.bits && bits != 8) ten = refused, bits = 8;
    else if (renderer != "present") loop = refused, renderer = "present", bits = o.bits, ten = {};  // whose encoder is asked anew
    else throw DaemonError("the daemon refuses the renderer that it chose: " + refused.why);
  }
}

std::optional<std::vector<Picture>> make_pictures(Client& client, const PictureOptions& options,
                                                  const std::vector<Film::Shot>& shots) {
  std::vector<Picture> out;
  std::string bits_refused;
  for (std::size_t i = 0; i < shots.size(); ++i) {
    const Film::Shot& s = shots[i];
    PictureOptions o = options;
    if (!bits_refused.empty()) o.bits = 8;
    o.package = s.package, o.package_hash = s.package_hash;
    o.first = s.first, o.end = s.end;
    if (options.range) {
      o.range = {options.range->first - s.at, options.range->second - s.at};
      if (o.range->second <= 0 || (s.end && o.range->first >= s.frames())) {
        out.emplace_back();
        continue;
      }
    }
    std::optional<Picture> p;
    try {
      p = make_picture(client, o);
    } catch (const DaemonError& e) {
      if (s.name.empty()) throw;  // a package that is the whole video
      throw DaemonError(e.kind, "shot \"" + s.name + "\": " + e.what());
    }
    if (!p) {
      if (!s.name.empty()) std::fprintf(stderr, "palladion: that was shot \"%s\"\n", s.name.c_str());
      return std::nullopt;
    }
    const auto drawn = std::ranges::find_if(out, [](const Picture& x) { return x.width != 0; });
    // One film has one depth: where one shot does not get the default 10 bits, every shot is made with 8. The encoder is
    // asked by the first shot that is encoded, so as a rule nothing is made twice.
    const bool differs = drawn != out.end() && p->bits != drawn->bits;
    if (!p->bits_refused.empty() || differs) {
      bits_refused = !p->bits_refused.empty() ? p->bits_refused : "shot \"" + (p->bits == 8 ? s.name : shots[0].name) + "\" has 8";
      if (differs) {
        out.clear(), i = std::size_t(-1);
        continue;
      }
    }
    if (drawn != out.end() && (p->width != drawn->width || p->height != drawn->height || p->rate.str() != drawn->rate.str())) {
      std::fprintf(stderr, "palladion: shot \"%s\" is %ux%u at %s, and the shots before it are %ux%u at %s\n", s.name.c_str(),
                   p->width, p->height, p->rate.str().c_str(), drawn->width, drawn->height, drawn->rate.str().c_str());
      return std::nullopt;
    }
    out.push_back(std::move(*p));
  }
  for (Picture& p : out)
    if (p.width) p.bits_refused = bits_refused;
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
    t.bitstream_bytes += p.bitstream_bytes, t.frame_bytes_read_on_cpu += p.frame_bytes_read_on_cpu;
    t.host_barriers += p.host_barriers, t.readbacks += p.readbacks, t.cache_readback_bytes += p.cache_readback_bytes;
    t.typeset_calls += p.typeset_calls, t.backend_errors += p.backend_errors;
    t.plan_seconds += p.plan_seconds, t.job_seconds += p.job_seconds, t.jobs += p.jobs;
    t.diagnostics.insert(t.diagnostics.end(), p.diagnostics.begin(), p.diagnostics.end());
    t.chunks.insert(t.chunks.end(), p.chunks.begin(), p.chunks.end());
  }
  return t;
}

}  // namespace palladion::daemon::cli
