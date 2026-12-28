#include "chunks.h"

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <map>
#include <string_view>
#include <memory>
#include <set>
#include <span>
#include <thread>
#include <utility>

#include "job_io.h"
#include "on_processor.h"
#include "palladion/daemon/ipc/frame_path.h"
#include "palladion/daemon/jobs/schema_id.h"
#include "palladion/ir/container.h"
#include "palladion/ir/diagnostics.h"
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

void tell_damaged(const std::string& key) {
  std::fprintf(stderr, "palladion: chunk %s is damaged in the store and is encoded again\n", key.c_str());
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
        tell_damaged(keys[i]);
        mine.remove(keys[i]);
        if (kept) kept->remove(keys[i]);
      }
    });
  for (std::thread& t : threads) t.join();
  return ok;
}

flatbuffers::Offset<W::RenderSettings> settings(flatbuffers::FlatBufferBuilder& b, const PictureOptions& o) {
  return W::CreateRenderSettingsDirect(b, o.preset.c_str(), o.width, o.height, ipc::overlay_from_env().c_str(),
                                       o.shutter_angle, o.shutter_steps, o.look.c_str(), o.output_transform.c_str(), o.moving_places.c_str(), o.edges.c_str(), o.light.samples, o.light.name.c_str(), o.light.grain);
}

std::vector<flatbuffers::Offset<W::PackageRef>> refs_of(flatbuffers::FlatBufferBuilder& b,
                                                        const std::vector<PictureOptions::Package>& packages) {
  std::vector<flatbuffers::Offset<W::PackageRef>> out;
  for (const PictureOptions::Package& p : packages) out.push_back(W::CreatePackageRefDirect(b, p.path.c_str(), p.hash.c_str()));
  return out;
}

// Where `packages`, which has each once, has these; those it has not are added.
std::vector<std::uint32_t> places_in(std::vector<PictureOptions::Package>& packages, const std::vector<PictureOptions::Package>& these) {
  std::vector<std::uint32_t> at;
  for (const PictureOptions::Package& p : these) {
    const auto same = std::ranges::find(packages, p.hash, &PictureOptions::Package::hash);
    at.push_back(std::uint32_t(same - packages.begin()));
    if (same == packages.end()) packages.push_back(p);
  }
  return at;
}

// A passage's frames with their packages by those places.
std::vector<W::MixedFrame> mixed_at(std::span<const W::MixedFrame> frames, const std::vector<std::uint32_t>& at) {
  std::vector<W::MixedFrame> out;
  for (const W::MixedFrame& m : frames)
    out.emplace_back(m.frame(), m.over_frame(), m.weight_num(), m.weight_den(), at[m.package()],
                     m.over() == W::Over::Picture ? at[m.over_package()] : 0, m.color(), m.over());
  return out;
}

void tell_store_error(const flatbuffers::String* error) {
  static bool told = false;  // once a run
  if (error && error->size() && !std::exchange(told, true))
    std::fprintf(stderr, "palladion: a chunk was not kept for the next run: %s\n", error->c_str());
}

// The one of most shapes says why.
void add_on_processor(Picture& to, std::uint64_t frames, std::uint32_t draws, const std::string& why) {
  to.processor_frames += frames;
  if (!to.processor_why.empty() && draws <= to.processor_draws) return;
  to.processor_draws = draws, to.processor_why = why;
}

// Once a render, whatever command it is of.
void tell_processor(const std::optional<std::vector<Picture>>& pictures) {
  if (!pictures) return;
  const Picture p = together(*pictures);
  if (const std::string line = processor_line(p.processor_frames, p.rendered, p.processor_draws, p.processor_why); !line.empty()) std::fprintf(stderr, "palladion: %s\n", line.c_str());
}

// Which of the video's frames took a picture for each step of the shutter, a line for each reason: of those kept from an earlier run too.
void tell_steps(std::optional<std::vector<Picture>>& pictures, const Film& film) {
  if (!pictures) return;
  std::vector<media::BlurSteps> all, made;
  const std::vector<Film::Part> parts = film.parts();
  const Picture* first = nullptr;  // that the video has
  struct Read {
    std::optional<std::vector<std::uint8_t>> file;
    std::optional<ir::Container> package;
  };
  std::map<std::string, Read> packages;  // by hash, read where something in them is named
  const auto package = [&](std::size_t shot) -> const schema::ScenePackage* {
    const Film::Shot& s = film.shots[shot];
    const auto [at, fresh] = packages.try_emplace(s.package_hash.empty() ? s.package.string() : s.package_hash);
    if (fresh) {
      std::string error;
      ir::Diagnostics d;
      Read& r = at->second;
      if ((r.file = ir::read_file(s.package, error))) r.package = ir::parse_container(*r.file, ir::Verify::Structure, d);
      if (r.package && !s.package_hash.empty() && r.package->package_hash.hex() != s.package_hash) r.package.reset();  // another by now
    }
    return at->second.package ? at->second.package->package() : nullptr;
  };
  for (std::size_t i = 0; i < pictures->size(); ++i)
    for (const Picture::Chunk& c : (*pictures)[i].chunks) {
      if (!first) first = &(*pictures)[i];
      for (media::BlurSteps s : c.in_steps) {
        // As its scene has them now: a chunk is kept while its script is edited, and another script may show the same.
        const Film::Part& part = parts[i];
        std::vector<const schema::ScenePackage*> shows;
        if (!part.passage) shows.push_back(package(part.index));
        else for (const std::int64_t shot : {film.passages[part.index].after, film.passages[part.index].after + 1})
          if (shot >= 0 && std::size_t(shot) < film.shots.size()) shows.push_back(package(std::size_t(shot)));
        media::nameThings(s, shows);
        media::addSteps(all, s, parts[i].at + c.first);
        if (c.made) media::addSteps(made, s, parts[i].at + c.first);
      }
    }
  std::vector<std::string> said;
  for (const media::BlurSteps& s : all) {
    const ir::DiagnosticCode& code = ir::code("BLUR_IN_STEPS");
    const bool kept = std::ranges::none_of(made, [&](const media::BlurSteps& m) { return m.why == s.why && m.pictures == s.pictures; });
    said.push_back("{\"code\": " + escape(std::string(code.code)) + ", \"severity\": \"warning\", \"message\": " +
                   escape(media::stepsTold(s, media::framesTold(s, first->rate), s.count() > 1) + (kept ? " An earlier run drew them, and they are kept." : "")) +
                   ", \"fix\": " + escape(s.cure.empty() ? std::string(code.fix) : s.cure) + ", \"node_id\": \"0000000000000000\"}");
  }
  for (const std::string& line : lines_of(said)) std::fprintf(stderr, "%s\n", line.c_str());
  for (Picture& p : *pictures)
    if (p.width) {
      p.diagnostics.insert(p.diagnostics.end(), said.begin(), said.end());
      break;
    }
}

// Once a render, as soon as it is known and there is something to draw: why it will take so long.
void tell_blur(std::uint32_t steps) {
  static bool told = false;
  if (steps && !std::exchange(told, true))
    std::fprintf(stderr, "palladion: frames with 3D in them have motion blur, a film camera's 180 degrees: here each is the mean of %u pictures and takes about %u "
                         "times as long as a sharp one; --shutter-steps 1 draws them sharp\n", steps, steps + 1);
}

// Where the chunks are, and how many were there before this run.
void find_files(Picture& p, const media::EntryDir& mine) {
  for (Picture::Chunk& c : p.chunks) {
    const std::optional<media::Entry> e = mine.find(c.key);
    if (!e) throw DaemonError("chunk " + c.key + " went missing from " + mine.dir().string());
    c.file = e->file.string(), c.render_epoch = e->fact("render_epoch"), c.in_steps = media::stepsOf(e->facts);
    if (!c.made) p.kept += std::uint64_t(c.count);
  }
}

// One part's picture on its way: its plan, and the chunks that are still to be made. It stays where it is: `wanted` has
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
// already. Nothing when it is refused, the reason printed, or in `blur` where it is to be had without its blur.
std::unique_ptr<Shoot> planned(Client& client, const PictureOptions& options, const std::string& renderer, std::string& blur) {
  auto made = std::make_unique<Shoot>();
  Shoot& shoot = *made;
  shoot.o = options, shoot.renderer = renderer;
  const PictureOptions& o = shoot.o;
  Picture& p = shoot.p;
  media::Facts maker;  // what a chunk made here says of its maker, the build left out
  {
    flatbuffers::FlatBufferBuilder b;
    const bool mixed = !o.mixed.empty();
    const auto refs = refs_of(b, mixed ? o.packages : std::vector<PictureOptions::Package>());
    const char *const package = mixed ? nullptr : o.packages[0].path.c_str(), *const hash = mixed ? nullptr : o.packages[0].hash.c_str();
    b.Finish(W::CreateChunkPlanRequestDirect(b, jobs::kJobsSchemaId, package, hash, settings(b, o), o.sink.c_str(), renderer.c_str(),
                                             o.cache_write, o.first, o.end, std::uint8_t(o.bits), mixed ? &refs : nullptr,
                                             mixed ? &o.mixed : nullptr, o.passages));
    const Reply reply = client.call("chunk_plan", bytes(b));
    const auto* r = reply_as<W::ChunkPlanReply>(reply);
    collect(r->outcome(), p.diagnostics);
    if (!print_outcome(r->outcome())) return nullptr;
    if (r->refused_blur()) return blur = text(r->refused()), nullptr;
    if (!r->frame_keys() || !r->chunks()) throw DaemonError("the daemon's chunk plan is empty");
    p.render_epoch = text(r->render_epoch()), p.preset_key = text(r->preset_key()), p.device = text(r->device());
    p.renderer = text(r->renderer()), p.loop_refused = text(r->refused());
    if (p.renderer == "present") shoot.renderer = p.renderer;
    p.bits = r->bits(), p.blur_steps = r->blur_steps();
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
                   "--size, --look, --shutter-angle, --shutter-steps, --moving-places, --edges, --light, --sink, --bits and --output-transform\n", dir.c_str());
  }
  shoot.settle();
  return made;
}

// What came of asking for chunks. A refusal is the frame loop's, where it is the daemon's choice: nothing is wrong, and
// `who` is then the present renderer's. With `bits` it is an encoder's, of 10 bits that were the daemon's choice, and with
// `blur` the blur's, which was that too.
struct Asked {
  bool ok = false, bits = false, blur = false;
  std::string refused;
  std::vector<Shoot*> who;
};

// One job over every chunk that these shots still miss, all planned by one renderer: a film's neither stops the GPU nor
// ends a stream at a cut. It may leave some, where the daemon had to make room for another job.
Asked encode(Client& client, const std::vector<Shoot*>& shoots) {
  const Shoot& first = *shoots.front();
  for (const Shoot* s : shoots) tell_blur(s->p.blur_steps);
  flatbuffers::FlatBufferBuilder b;
  std::vector<PictureOptions::Package> packages;  // each once
  std::vector<flatbuffers::Offset<W::ChunkSpec>> specs;
  std::map<std::string, Shoot*> asked;  // for each chunk: another shot that shows the same finds it afterwards
  for (Shoot* s : shoots) {
    const std::vector<std::uint32_t> at = places_in(packages, s->o.packages);
    for (const std::string& k : s->todo) {
      if (!asked.emplace(k, s).second) continue;
      const Picture::Chunk& c = *s->wanted[k];
      const std::vector<W::MixedFrame> mixed =
          s->o.mixed.empty() ? std::vector<W::MixedFrame>() : mixed_at(std::span(s->o.mixed).subspan(std::size_t(c.first), std::size_t(c.count)), at);
      specs.push_back(W::CreateChunkSpecDirect(b, s->o.first + c.first, c.count, k.c_str(), mixed.empty() ? at[0] : 0,
                                               mixed.empty() ? nullptr : &mixed));
    }
  }
  const auto refs = refs_of(b, packages);
  b.Finish(W::CreateChunkEncodeRequestDirect(b, jobs::kJobsSchemaId, nullptr, nullptr, settings(b, first.o), first.o.sink.c_str(),
                                             first.p.render_epoch.c_str(), &specs, first.out.c_str(), first.o.store.c_str(),
                                             first.o.cache, first.o.cache_write, first.renderer.c_str(), &refs,
                                             std::uint8_t(first.o.bits), first.o.passages));
  const Reply reply = client.call("chunk_encode", bytes(b));
  const auto* r = reply_as<W::ChunkEncodeReply>(reply);
  Asked out;
  out.refused = text(r->refused()), out.bits = r->refused_bits(), out.blur = r->refused_blur();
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
  add_on_processor(all, r->processor_frames(), r->processor_draws(), text(r->processor_why()));
  tell_store_error(r->store_error());
  if (out.refused.empty()) return out;
  // The passages that show the refused chunk; of a shot's frame, every shot of its package that still misses a chunk. Else
  // the first part that does.
  const std::string package = r->refused_package() < packages.size() ? packages[r->refused_package()].hash : "", chunk = text(r->refused_chunk());
  const auto about = asked.find(chunk);
  const bool mixed = about != asked.end() && !about->second->o.mixed.empty();
  for (Shoot* s : shoots)
    if (!s->todo.empty() && (mixed ? s->wanted.contains(chunk) : s->o.mixed.empty() && s->o.packages[0].hash == package)) out.who.push_back(s);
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
  add_on_processor(to, of.processor_frames, of.processor_draws, of.processor_why);
  to.plan_seconds += of.plan_seconds, to.job_seconds += of.job_seconds, to.jobs += of.jobs;
}

Picture finished(Shoot& s) {
  find_files(s.p, media::EntryDir(s.out, false));
  return std::move(s.p);
}

// Of what the daemon chose, what a film is not to be had with, and why; and what the jobs cost until then. Nothing is wrong: every
// shot is asked for again without it.
struct Without {
  std::string ten_bits, blur;
  Picture spent;
};

// The parts of a film in one request, which the daemon plans while it draws (chunk_encode's `parts`). `by_plans`: nothing
// was wrong, and it is to be asked for by each part's plan. Else nothing where it is refused, the reason printed, or is to be had without
// its blur.
std::optional<std::vector<Picture>> at_once(Client& client, const std::vector<PictureOptions>& parts,
                                            const std::function<std::string(std::size_t)>& called, const std::string& renderer, bool& by_plans, Without& without) {
  const PictureOptions& o = parts.front();  // what they share
  const auto ask = [&](bool look) {
    flatbuffers::FlatBufferBuilder b;
    std::vector<PictureOptions::Package> packages;  // each once
    std::vector<flatbuffers::Offset<W::ChunkPart>> asked;
    for (const PictureOptions& p : parts) {
      const std::vector<std::uint32_t> at = places_in(packages, p.packages);
      const std::vector<W::MixedFrame> mixed = mixed_at(std::span(p.mixed), at);
      asked.push_back(W::CreateChunkPartDirect(b, at[0], p.first, p.end, mixed.empty() ? nullptr : &mixed));
    }
    const auto refs = refs_of(b, packages);
    const auto id = b.CreateString(jobs::kJobsSchemaId);
    const auto set = settings(b, o);
    const auto sink = b.CreateString(o.sink), out = b.CreateString(o.out.string()), store = b.CreateString(o.store.string()), by = b.CreateString(renderer);
    const auto pv = b.CreateVector(asked);
    const auto rv = b.CreateVector(refs);
    W::ChunkEncodeRequestBuilder q(b);
    q.add_jobs_schema(id), q.add_settings(set), q.add_sink(sink), q.add_out(out), q.add_store(store), q.add_renderer(by);
    q.add_packages(rv), q.add_parts(pv), q.add_bits(std::uint8_t(o.bits)), q.add_look(look);
    b.Finish(q.Finish());
    return client.call("chunk_encode", bytes(b));
  };
  by_plans = false;
  if (o.drawing) {
    const Reply reply = ask(true);
    const auto* r = reply_as<W::ChunkEncodeReply>(reply);
    if ((by_plans = r->by_plans())) return std::nullopt;
    if (!print_outcome(r->outcome())) return std::nullopt;
    if (r->frames_left()) tell_blur(r->blur_steps());
    o.drawing(std::int64_t(r->frames_left()));
  }
  const std::shared_ptr<void> over(nullptr, [&](void*) {
    if (o.drawing) o.drawing(0);
  });
  std::map<std::string, std::vector<std::uint8_t>> made;  // by key, where each of its frames came from
  Picture costs;
  for (;;) {
    const Reply reply = ask(false);
    const auto* r = reply_as<W::ChunkEncodeReply>(reply);
    if ((by_plans = r->by_plans())) return std::nullopt;
    collect(r->outcome(), costs.diagnostics);
    if (!print_outcome(r->outcome()) || r->backend_errors()) {
      const std::string which = r->failed_part() >= 0 && std::size_t(r->failed_part()) < parts.size() ? called(std::size_t(r->failed_part())) : "";
      if (!which.empty()) std::fprintf(stderr, "palladion: that was %s\n", which.c_str());
      return std::nullopt;
    }
    tell_store_error(r->store_error());
    for (std::uint32_t i = 0; r->damaged() && i < r->damaged()->size(); ++i) tell_damaged(r->damaged()->Get(i)->str());
    for (std::uint32_t i = 0; r->done() && i < r->done()->size(); ++i) {
      const W::ChunkDone& c = *r->done()->Get(i);
      std::vector<std::uint8_t>& sources = made[text(c.key())];
      for (std::uint32_t k = 0; c.sources() && k < c.sources()->size(); ++k) sources.push_back(std::uint8_t(c.sources()->Get(k)));
    }
    ++costs.jobs, costs.blur_steps = r->blur_steps();
    costs.bitstream_bytes += r->bitstream_bytes(), costs.frame_bytes_read_on_cpu += r->frame_bytes_read_on_cpu();
    costs.typeset_calls += r->typeset_calls(), costs.job_seconds += r->job_seconds();
    add_on_processor(costs, r->processor_frames(), r->processor_draws(), text(r->processor_why()));
    if (r->refused_blur()) return without.blur = text(r->refused()), without.spent = std::move(costs), std::nullopt;
    if (r->unfinished()) continue;  // it made room for another job

    const W::ChunkMaker* maker = r->maker();
    if (!maker || !r->parts() || r->parts()->size() != parts.size()) throw DaemonError("the daemon's reply has not the film's parts");
    std::vector<Picture> out;
    for (std::size_t i = 0; i < parts.size(); ++i) {
      const W::PlannedPart& part = *r->parts()->Get(std::uint32_t(i));
      Picture p = i ? Picture{} : std::move(costs);
      p.render_epoch = text(maker->render_epoch()), p.preset_key = text(maker->preset_key()), p.device = text(maker->device());
      p.renderer = "loop", p.bits = maker->bits();
      p.width = maker->width(), p.height = maker->height(), p.rate = {maker->rate_num(), maker->rate_den()};
      if (part.frame_keys()) p.frame_keys.assign(part.frame_keys()->begin(), part.frame_keys()->end());
      std::int64_t at = 0;
      for (std::uint32_t k = 0; part.chunks() && k < part.chunks()->size(); ++k) {
        const W::ChunkSpec& c = *part.chunks()->Get(k);
        Picture::Chunk& chunk = p.chunks.emplace_back(Picture::Chunk{at, c.count(), text(c.key()), "", "", false, {}});
        if (c.first() != parts[i].first + at || c.count() <= 0) throw DaemonError("the daemon's chunks leave frames out");
        at += c.count();
        const auto its = made.find(chunk.key);
        if (its == made.end()) continue;
        chunk.made = true, chunk.sources = std::move(its->second);
        made.erase(its);  // another place that shows the same finds it
        for (const std::uint8_t s : chunk.sources) ++(W::ChunkFrameSource(s) == W::ChunkFrameSource::Rendered ? p.rendered : p.reused);
      }
      if (std::uint64_t(at) != p.frames()) throw DaemonError("the daemon's chunks leave frames out");
      find_files(p, media::EntryDir(o.out / p.render_epoch.substr(0, 16), false));
      out.push_back(std::move(p));
    }
    return out;
  }
}

// Why a passage beside this shot, which the present renderer is to draw, cannot be made. `refused`: by the loop; else that
// renderer was asked for, by name or for its frame cache.
std::string not_the_loops(const Film::Shot& shot, const std::string& refused, const std::string& renderer) {
  return "only the frame loop mixes two pictures, and the present renderer draws shot \"" + shot.name + "\": " +
         (!refused.empty() ? "the frame loop refuses it: " + refused
                           : std::string(renderer == "present" ? "PALLADION_FRAME_PATH=present" : "--cache-write") + " asks for it");
}

// make_pictures with one choice of bits and of blur. Where a shot does not get the 10 or the blur that are the daemon's choice,
// `without` says so.
std::optional<std::vector<Picture>> pictures_of(Client& client, const PictureOptions& options, const Film& film,
                                                const std::string& renderer, Without& without) {
  const std::vector<Film::Part> parts = film.parts();
  std::vector<std::unique_ptr<Shoot>> shoots(parts.size());  // none for a part outside the range
  const auto shot_of = [&](std::size_t i) -> const Film::Shot& { return film.shots[parts[i].index]; };
  // How messages name it; empty for a package that is the whole video.
  const auto called = [&](std::size_t i) {
    if (parts[i].passage) return film.called(film.passages[parts[i].index]);
    return shot_of(i).name.empty() ? std::string() : "shot \"" + shot_of(i).name + "\"";
  };
  // What it throws is said to be this part's, in a film.
  const auto of_part = [&](std::size_t i, const auto& make) {
    try {
      return make();
    } catch (const DaemonError& e) {
      if (called(i).empty()) throw;
      throw DaemonError(e.kind, called(i) + ": " + e.what());
    }
  };
  const auto package = [](const Film::Shot& s) { return PictureOptions::Package{s.package, s.package_hash}; };
  const auto options_of = [&](std::size_t i) {
    const Film::Part& part = parts[i];
    PictureOptions o = options;
    o.passages = !film.passages.empty();
    if (part.passage) {
      const Film::Passage& p = film.passages[part.index];
      const std::size_t one = p.before ? std::size_t(p.after) : 0;  // the first shot it shows
      o.packages = {package(film.shots[one])};
      if (p.before && p.behind) o.packages.push_back(package(film.shots[one + 1]));
      for (const Film::Mixed& m : film.mixed(p))
        o.mixed.emplace_back(m.frame, m.over_frame, m.weight, m.of, std::uint32_t(m.shot - one), m.over ? std::uint32_t(*m.over - one) : 0,
                             m.over ? 0 : p.color, m.over ? W::Over::Picture : W::Over::Color);
    } else {
      const Film::Shot& s = shot_of(i);
      o.packages = {package(s)};
      o.first = s.first + s.in, o.end = s.end - s.out;  // the passages are parts of their own
    }
    return o;
  };
  const auto plan = [&](std::size_t i, const std::string& by) {
    const Film::Part& part = parts[i];
    PictureOptions o = options_of(i);
    if (part.passage) {
      o.range.reset();  // whole, or not at all
      if (options.range && (part.at < options.range->first || part.at >= options.range->second)) return true;
    } else if (options.range) {
      o.range = {options.range->first - part.at, options.range->second - part.at};
      if (o.range->second <= 0 || (shot_of(i).end && o.range->first >= part.frames)) return true;
    }
    shoots[i] = planned(client, o, by, without.blur);
    if (!shoots[i] && without.blur.empty() && !called(i).empty()) std::fprintf(stderr, "palladion: that was %s\n", called(i).c_str());
    return shoots[i] != nullptr;
  };
  // The film in one request, where the loop makes all of it and into this run's own directory.
  if (options.sink != "readback" && options.by_epoch && !options.range && options.from.empty() && !options.cache_write && renderer != "present") {
    std::vector<PictureOptions> all;
    for (std::size_t i = 0; i < parts.size(); ++i) all.push_back(options_of(i));
    bool by_plans = false;
    auto out = at_once(client, all, called, renderer, by_plans, without);
    if (!by_plans) return out;
  }
  const auto give_up = [&](std::string& what, const std::string& why) {
    what = why;
    Picture& spent = without.spent;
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
    return give_up(without.ten_bits, why);
  };
  // Whether the loop draws what a passage in part `i` stands between; the reason is printed. Before anything of the film is
  // encoded, where the shots' plans say it.
  const auto stands = [&](std::size_t i) {
    for (const std::size_t k : {i - 1, i + 1})  // none is beside another
      if (k < parts.size() && shoots[k] && shoots[k]->p.renderer != "loop") {
        std::fprintf(stderr, "palladion: %s cannot be made: %s\n", called(i).c_str(),
                     not_the_loops(shot_of(k), shoots[k]->p.loop_refused, renderer).c_str());
        return false;
      }
    return true;
  };
  // The shots first: what refuses a shot is the reason to give, before what refuses the passage beside it.
  const Shoot* before = nullptr;  // the first one planned
  for (const bool passages : {false, true})
    for (std::size_t i = 0; i < parts.size(); ++i) {
      if (parts[i].passage != passages) continue;
      if (passages && !stands(i)) return std::nullopt;
      if (!of_part(i, [&] { return plan(i, renderer); })) return without.blur.empty() ? std::nullopt : give_up(without.blur, std::string(without.blur));
      if (!shoots[i]) continue;
      const Picture& p = shoots[i]->p;
      const Picture& first = (before = before ? before : shoots[i].get())->p;
      if (p.bits != first.bits) return too_few(called(i) + " and those before it do not get the same bits");
      if (p.width == first.width && p.height == first.height && p.rate.str() == first.rate.str()) continue;
      std::fprintf(stderr, "palladion: %s is %ux%u at %s, and the shots before it are %ux%u at %s\n", called(i).c_str(),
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
    if (asked.blur) return give_up(without.blur, asked.refused);
    if (asked.bits) return give_up(without.ten_bits, asked.refused);
    if (asked.who.empty()) return std::nullopt;
    const auto refused = [&](std::size_t i) { return std::ranges::find(asked.who, shoots[i].get()) != asked.who.end(); };
    // A passage goes to nobody else, nor may a shot beside it.
    for (std::size_t i = 0; i < parts.size(); ++i) {
      if (!parts[i].passage) continue;
      std::string why;
      for (const std::size_t k : {i - 1, i + 1})
        if (why.empty() && k < parts.size() && refused(k)) why = not_the_loops(shot_of(k), asked.refused, renderer);
      if (why.empty() && refused(i)) why = "the frame loop refuses it: " + asked.refused;
      if (why.empty()) continue;
      std::fprintf(stderr, "palladion: %s cannot be made: %s\n", called(i).c_str(), why.c_str());
      return std::nullopt;
    }
    for (std::size_t i = 0; i < parts.size(); ++i) {
      if (!refused(i)) continue;
      const Picture had = std::move(shoots[i]->p);  // what the loop did for it is this run's work too
      try {
        if (!of_part(i, [&] { return plan(i, "present"); })) return std::nullopt;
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
  for (std::size_t i = 0; i < parts.size(); ++i) {
    if (!shoots[i]) continue;
    shoots[i]->settle();  // another shot may have made them
    if (shoots[i]->todo.empty()) continue;
    try {
      const Asked asked = of_part(i, [&] { return encode_all(client, {shoots[i].get()}); });
      if (asked.bits) return give_up(without.ten_bits, asked.refused);
      if (!asked.ok) {
        if (!called(i).empty()) std::fprintf(stderr, "palladion: that was %s\n", called(i).c_str());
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

std::optional<std::vector<Picture>> make_pictures(Client& client, const PictureOptions& options, const Film& film) {
  std::string renderer;
  try {
    renderer = ipc::renderer_from_env();
  } catch (const std::invalid_argument& e) {
    throw DaemonError(e.what());
  }
  // One video has one depth, and is all blurred or all sharp. The loop's job is the first, so as a rule no frame was made with 10 bits
  // by then. A blurred one may have been: the frame that has no room may come late.
  PictureOptions o = options;
  std::string eight, sharp;
  Picture spent;
  std::optional<std::vector<Picture>> out;
  for (;;) {
    Without without;
    out = pictures_of(client, o, film, renderer, without);
    const bool again = !without.ten_bits.empty() || !without.blur.empty();
    if (!again) break;
    if (!without.blur.empty()) {
      if (!sharp.empty()) throw DaemonError("the daemon refuses a sharp video for its blur: " + without.blur);
      sharp = without.blur, o.shutter_steps = 1;
    } else {
      if (!eight.empty()) throw DaemonError("the daemon refuses 8 bits a sample: " + without.ten_bits);
      eight = without.ten_bits, o.bits = 8;
    }
    add_costs(spent, without.spent);
    spent.diagnostics.insert(spent.diagnostics.end(), without.spent.diagnostics.begin(), without.spent.diagnostics.end());
  }
  if (!out) return out;
  if (eight.empty() && sharp.empty()) return tell_processor(out), tell_steps(out, film), out;
  bool first = true;
  for (Picture& p : *out) {
    if (!p.width) continue;
    p.bits_refused = eight, p.blur_refused = sharp;
    if (!std::exchange(first, false)) continue;
    add_costs(p, spent);
    p.diagnostics.insert(p.diagnostics.begin(), spent.diagnostics.begin(), spent.diagnostics.end());
  }
  tell_processor(out), tell_steps(out, film);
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
    if (t.blur_refused.empty()) t.blur_refused = p.blur_refused;
    t.blur_steps = std::max(t.blur_steps, p.blur_steps);
    t.rendered += p.rendered, t.reused += p.reused, t.cached += p.cached, t.kept += p.kept, t.taken += p.taken;
    add_costs(t, p);
    t.diagnostics.insert(t.diagnostics.end(), p.diagnostics.begin(), p.diagnostics.end());
    t.chunks.insert(t.chunks.end(), p.chunks.begin(), p.chunks.end());
  }
  return t;
}

}  // namespace palladion::daemon::cli
