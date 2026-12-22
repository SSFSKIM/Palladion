#include "chunks.h"

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <map>
#include <thread>

#include "job_io.h"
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

// Takes `keys` from the store into `mine` where it has them whole; a damaged one is removed from both.
void take_kept(const media::EntryDir& kept, const media::EntryDir& mine, const std::vector<std::string>& keys) {
  std::atomic<std::size_t> next{0};
  std::vector<std::thread> threads;
  for (std::size_t t = std::min<std::size_t>({8, keys.size(), std::max(1u, std::thread::hardware_concurrency())}); t-- > 0;)
    threads.emplace_back([&] {
      for (std::size_t i; (i = next++) < keys.size();) {
        const std::optional<media::Entry> e = mine.link(kept, keys[i], nullptr);
        if (!e || media::EntryDir::intact(*e)) continue;
        std::fprintf(stderr, "palladion: chunk %s is damaged in the store and is encoded again\n", keys[i].c_str());
        mine.remove(keys[i]);
        kept.remove(keys[i]);
      }
    });
  for (std::thread& t : threads) t.join();
}

}  // namespace

std::optional<Picture> make_picture(Client& client, const PictureOptions& o) {
  Picture p;
  {
    flatbuffers::FlatBufferBuilder b;
    b.Finish(W::CreateChunkPlanRequestDirect(b, jobs::kJobsSchemaId, o.package.c_str(), o.package_hash.c_str(),
                                             W::CreateRenderSettingsDirect(b, o.preset.c_str(), o.width, o.height),
                                             o.sink.c_str()));
    const Reply reply = client.call("chunk_plan", bytes(b));
    const auto* r = reply_as<W::ChunkPlanReply>(reply);
    collect(r->outcome(), p.diagnostics);
    if (!print_outcome(r->outcome())) return std::nullopt;
    if (!r->frame_keys() || !r->chunks()) throw DaemonError("the daemon's chunk plan is empty");
    p.render_epoch = text(r->render_epoch()), p.preset_key = text(r->preset_key()), p.device = text(r->device());
    p.width = r->width(), p.height = r->height(), p.rate = {r->rate_num(), r->rate_den()};
    p.frame_keys.assign(r->frame_keys()->begin(), r->frame_keys()->end());
    p.plan_seconds = p.job_seconds = r->job_seconds();
    std::int64_t at = 0;
    for (const W::ChunkSpec* c : *r->chunks()) {
      if (c->first() != at || c->count() <= 0) throw DaemonError("the daemon's chunk plan leaves frames out");
      p.chunks.push_back({c->first(), c->count(), text(c->key()), "", false, {}});
      at += c->count();
    }
    if (std::uint64_t(at) != p.frames()) throw DaemonError("the daemon's chunk plan leaves frames out");
  }

  const media::EntryDir mine(o.out);
  std::optional<media::EntryDir> kept;
  if (!o.store.empty()) kept = media::chunkStore(o.store, p.render_epoch);
  // One of each key: a sequence of frames that comes twice is encoded once.
  std::map<std::string, Picture::Chunk*> wanted;
  std::vector<std::string> keys;
  for (Picture::Chunk& c : p.chunks)
    if (wanted.emplace(c.key, &c).second) keys.push_back(c.key);
  if (kept) take_kept(*kept, mine, keys);

  const auto missing = [&] {
    std::vector<std::string> out;
    for (const std::string& k : keys)
      if (!mine.find(k)) out.push_back(k);
    return out;
  };
  bool told = false;
  int damaged = 0;
  for (std::vector<std::string> todo = missing(); !todo.empty(); todo = missing()) {
    flatbuffers::FlatBufferBuilder b;
    std::vector<flatbuffers::Offset<W::ChunkSpec>> specs;
    for (const std::string& k : todo)
      specs.push_back(W::CreateChunkSpecDirect(b, wanted[k]->first, wanted[k]->count, k.c_str()));
    b.Finish(W::CreateChunkEncodeRequestDirect(
        b, jobs::kJobsSchemaId, o.package.c_str(), o.package_hash.c_str(),
        W::CreateRenderSettingsDirect(b, o.preset.c_str(), o.width, o.height), o.sink.c_str(), p.render_epoch.c_str(),
        &specs, o.out.c_str(), o.store.c_str(), o.cache, o.cache_write));
    const Reply reply = client.call("chunk_encode", bytes(b));
    const auto* r = reply_as<W::ChunkEncodeReply>(reply);
    collect(r->outcome(), p.diagnostics);
    if (!print_outcome(r->outcome()) || r->backend_errors()) return std::nullopt;
    if (!r->done() || r->done()->size() == 0) throw DaemonError("the daemon encoded none of the chunks it was asked for");
    ++p.jobs;
    for (const W::ChunkDone* c : *r->done()) {
      const std::string key = text(c->key());
      const auto w = wanted.find(key);
      if (w == wanted.end()) throw DaemonError("the daemon encoded a chunk it was not asked for");
      if (c->found()) {
        // Another run's, or this one's before its daemon went: read before it is joined.
        const std::optional<media::Entry> e = mine.find(key);
        if (e && media::EntryDir::intact(*e)) continue;
        if (++damaged > 8) throw DaemonError("the chunks in " + o.store.string() + " are damaged as fast as they are made");
        mine.remove(key);
        if (kept) kept->remove(key);
      } else {
        w->second->made = true;
        for (std::uint32_t i = 0; c->sources() && i < c->sources()->size(); ++i)
          w->second->sources.push_back(std::uint8_t(c->sources()->Get(i)));
      }
    }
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
    if (!e) throw DaemonError("chunk " + c.key + " went missing from " + o.out.string());
    c.file = e->file.string();
    if (!c.made) p.kept += std::uint64_t(c.count);
  }
  return p;
}

}  // namespace palladion::daemon::cli
