#include "master.h"

#include <cerrno>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <future>
#include <iterator>
#include <optional>
#include <random>
#include <vector>

#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>

#include "chunks.h"
#include "job_io.h"
#include "palladion/curve/shape_key.h"
#include "palladion/ir/container.h"
#include "palladion/ir/keys.h"
#include "palladion/media/assembly.h"
#include "palladion/media/store.h"

namespace palladion::daemon::cli {

namespace fs = std::filesystem;
namespace S = palladion::schema;
using namespace io;

namespace {

bool say(const std::string& why) {
  std::fprintf(stderr, "palladion: master: %s\n", why.c_str());
  return false;
}

// What assembly needs of the package, in Flicks on the timeline.
struct Plan {
  std::string package_hash;
  media::Rate rate;
  std::uint64_t frames = 0;
  std::int64_t length = 0;
  std::vector<media::Stem> stems;
  std::vector<std::string> digests;  // of the stems' files, in hex
  std::vector<media::Utterance> utterances;
};

std::string hex_of(std::span<const std::uint8_t> bytes) {
  static constexpr char kHex[] = "0123456789abcdef";
  std::string o;
  for (std::uint8_t b : bytes) o += kHex[b >> 4], o += kHex[b & 15];
  return o;
}

// A narration's audio in the blob store, its bytes those the package names.
bool resolve(const fs::path& blobs, const S::Blob& blob, const std::string& name, std::string* file, std::string* digest) {
  const std::string hex = *digest = hex_of(std::span(blob.digest()->bytes()->Data(), 32));
  const fs::path path = blobs / "sha256" / hex.substr(0, 2) / hex;
  std::ifstream in(path, std::ios::binary);
  if (!in) return say(name + ": its sound sha256:" + hex + " is not in the blob store " + blobs.string());
  const std::vector<std::uint8_t> bytes(std::istreambuf_iterator<char>(in), {});
  if (hex_of(curve::sha256(bytes)) != hex)
    return say(name + ": " + path.string() + " does not hold the sound it is named for");
  *file = path.string();
  return true;
}

std::optional<Plan> plan_of(const MasterOptions& o) {
  std::ifstream in(o.package, std::ios::binary);
  if (!in) return say("cannot read the package " + o.package.string()), std::nullopt;
  const std::vector<std::uint8_t> file(std::istreambuf_iterator<char>(in), {});
  ir::Diagnostics d;
  const std::optional<ir::Container> c = ir::parse_container(file, ir::Verify::Full, d);
  if (!c || !c->built()) {
    for (const ir::Diagnostic& x : d.items()) std::fprintf(stderr, "%s\n", x.to_json().c_str());
    return say(o.package.string() + " is not a built package"), std::nullopt;
  }
  Plan p;
  p.package_hash = c->package_hash.hex();
  if (!o.package_hash.empty() && o.package_hash != p.package_hash)
    return say("PACKAGE_CHANGED: " + o.package.string() + " holds package " + p.package_hash + ", not " + o.package_hash),
           std::nullopt;
  const S::ScenePackage& pkg = *c->package();
  const S::Composition* comp = pkg.composition();
  const auto* solved = pkg.baked() ? pkg.baked()->solved() : nullptr;
  const S::Rational* rate = pkg.frame_rate();
  if (!comp || !comp->timing() || !solved || comp->timing()->root() >= solved->size() || !rate || rate->num() <= 0 ||
      rate->den() <= 0 || rate->num() > 0xFFFFFFFFll || rate->den() > 0xFFFFFFFFll)
    return say(o.package.string() + " has no solved timeline at a rate a video can carry"), std::nullopt;
  p.rate = {std::uint32_t(rate->num()), std::uint32_t(rate->den())};
  const std::int64_t frame = media::kFlicksPerSecond * rate->den() / rate->num();  // whole: the build's check
  p.frames = std::uint64_t(solved->Get(comp->timing()->root())->end());
  p.length = std::int64_t(p.frames) * frame;
  if (const auto* clips = comp->narrations())
    for (std::uint32_t k = 0; k < clips->size(); ++k) {
      const S::NarrationClip& n = *clips->Get(k);
      const std::string name = "narration " + (n.key() ? "\"" + n.key()->str() + "\"" : std::to_string(k));
      media::Stem s;
      s.name = name;
      s.start = solved->Get(n.interval())->start() * frame;
      s.duration = n.duration();
      if (!resolve(o.blobs, *pkg.blobs()->Get(n.blob()), name, &s.file, &p.digests.emplace_back())) return std::nullopt;
      if (n.words() && n.words()->size()) {
        media::Utterance u{n.text() ? n.text()->str() : "", {}, s.start};
        for (const S::SpokenWord* w : *n.words()) u.words.push_back({w->c0(), w->c1(), w->t0(), w->t1()});
        p.utterances.push_back(std::move(u));
      }
      p.stems.push_back(std::move(s));
    }
  if (const auto* clips = comp->generated())
    for (const S::GeneratedClip* c : *clips) {
      const std::string name = "generated clip \"" + (c->key() ? c->key()->str() : std::string()) + "\"";
      // No renderer draws a clip yet (C7 M4): said, since the video is whole without it.
      std::fprintf(stderr, "palladion: warning: the picture of %s is not in the video: the engine does not draw generated clips yet%s\n",
                   name.c_str(), c->file() && c->file()->sound() ? "; its sound is" : "");
      if (!c->file() || !c->file()->sound()) continue;
      media::Stem s;
      s.name = name;
      s.start = solved->Get(c->interval())->start() * frame;
      // The track may run past the picture by an AAC packet or two: cut with it, over 5 ms so that it does not click.
      s.duration = c->duration();
      s.fadeOut = media::kFlicksPerSecond / 200;
      if (!resolve(o.blobs, *pkg.blobs()->Get(c->file()->blob()), s.name, &s.file, &p.digests.emplace_back())) return std::nullopt;
      p.stems.push_back(std::move(s));
    }
  return p;
}

// What is written beside `out` before anything is published; whatever is left goes at the end, and what a killed run
// left there a day ago goes at the start.
struct Beside {
  fs::path finished, list, captions;
  explicit Beside(const fs::path& out) {
    const std::string prefix = "." + out.stem().string() + ".";
    std::error_code ec;
    std::vector<fs::path> old;
    for (fs::directory_iterator it(out.parent_path(), ec), end; !ec && it != end; it.increment(ec)) {
      const std::string name = it->path().filename().string();
      std::error_code e;
      if (name.starts_with(prefix) && name.size() > prefix.size() + 16 && name[prefix.size() + 16] == '.' &&
          name.find_first_not_of("0123456789abcdef", prefix.size()) == prefix.size() + 16 &&
          fs::last_write_time(it->path(), e) < fs::file_time_type::clock::now() - std::chrono::hours(24) && !e)
        old.push_back(it->path());
    }
    for (const fs::path& p : old) fs::remove(p, ec);
    std::random_device rd;
    char b[20];
    std::snprintf(b, sizeof b, "%08x%08x", rd(), rd());
    const std::string base = (out.parent_path() / (prefix + b)).string();
    finished = base + ".finished" + out.extension().string();
    list = base + ".json";
    captions = base + ".vtt";
  }
  ~Beside() {
    std::error_code e;
    for (const fs::path& p : {finished, list, captions}) fs::remove(p, e);
  }
};

// Gives the finished files their names, as one step to every other master writing in this directory (a lock on the
// directory itself, which goes with the process). The old captions and frame list go first and the new ones come last, so
// that a kill between two steps leaves a video without them and never one beside another's.
bool publish(const fs::path& out, const fs::path& video, const fs::path& list, const fs::path* captions,
             const fs::path& captions_path) {
  const fs::path dir = out.parent_path(), list_path(out.string() + ".json");
  struct Lock {
    int fd;
    ~Lock() {
      if (fd >= 0) ::close(fd);
    }
  } lock{::open(dir.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC)};
  int locked = -1;
  do locked = lock.fd < 0 ? -1 : ::flock(lock.fd, LOCK_EX);
  while (locked != 0 && lock.fd >= 0 && errno == EINTR);
  if (locked != 0) return say("locking " + dir.string() + ": " + std::strerror(errno));
  std::error_code ec;
  for (const fs::path& old : {captions_path, list_path})
    if (fs::remove(old, ec); ec) return say("removing the old " + old.string() + ": " + ec.message());
  const auto rename = [&](const fs::path& from, const fs::path& to) {
    fs::rename(from, to, ec);
    return !ec || say("renaming a finished file to " + to.string() + ": " + ec.message());
  };
  return rename(video, out) && rename(list, list_path) && (!captions || rename(*captions, captions_path));
}

// The captions of the video `out`: scene.vtt for scene.mp4, the name players look for, and scene.mkv.vtt for the lossless
// scene.mkv, so that each of the two keeps the captions of its own version.
fs::path captions_of(const fs::path& out) {
  return out.extension() == ".mp4" ? fs::path(out).replace_extension(".vtt") : fs::path(out.string() + ".vtt");
}

double seconds_since(std::chrono::steady_clock::time_point t0) {
  return std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
}

std::string number17(double v) {
  char b[40];
  std::snprintf(b, sizeof b, "%.17g", v);
  return b;
}

std::string number(double v) {
  char b[40];
  std::snprintf(b, sizeof b, "%.6g", v);
  return b;
}

// The finished sound track: its file among the run's own entries, and what the mix measured.
struct Sound {
  std::string file;
  std::uint64_t samples = 0;
  double loudness = -1e9, loudness_in = -1e9, gain_db = 0, limited_db = 0;
  bool kept = false;  // an earlier run's
  double seconds = 0;
};

// What the track is made of, and nothing of where it is used: an edit that moves no narration finds it again.
std::string sound_key(const Plan& plan, const std::string& file, double loudness) {
  std::string s = "palladion.sound.v3 " + file + " " + number17(loudness) + " " + std::to_string(plan.length);
  for (std::size_t i = 0; i < plan.stems.size(); ++i)
    s += "\n" + plan.digests[i] + " " + std::to_string(plan.stems[i].start) + " " + std::to_string(plan.stems[i].duration) + " " +
         std::to_string(plan.stems[i].fadeOut);
  return hex_of(ir::blake3({reinterpret_cast<const std::uint8_t*>(s.data()), s.size()}).bytes);
}

bool make_sound(const Plan& plan, const MasterOptions& o, const media::EntryDir& mine, const media::EntryDir* store,
                Sound* out, std::string* error) {
  const auto t0 = std::chrono::steady_clock::now();
  const std::string file = o.sink == "readback" ? "track.mka" : "track.m4a";
  const std::string key = sound_key(plan, file, o.loudness);
  std::optional<media::Entry> e = store ? mine.link(*store, key, nullptr) : std::nullopt;
  if (e && !media::EntryDir::intact(*e)) {
    mine.remove(key);
    store->remove(key);
    e.reset();
  }
  out->kept = e.has_value();
  if (!e) {
    media::MixOptions m;
    m.loudness = o.loudness;
    media::Mix mix;
    if (!media::mix(plan.stems, plan.length, m, &mix, error)) return false;
    std::optional<media::EntryDir::Staged> staged = mine.stage(error);
    if (!staged || !media::encodeSound(mix, (staged->path() / file).string(), error)) return false;
    e = mine.publish(std::move(*staged), key, file,
                     {{"samples", std::to_string(mix.frames())},
                      {"loudness", number17(mix.loudness)},
                      {"loudness_in", number17(mix.loudnessIn)},
                      {"gain_db", number17(mix.gainDb)},
                      {"limited_db", number17(mix.limitedDb)}},
                     error);
    if (!e) return false;
    if (store) store->link(mine, key, nullptr);  // one not kept is only mixed again
  }
  const auto fact = [&](const char* name) { return std::strtod(e->fact(name).c_str(), nullptr); };
  out->file = e->file.string();
  out->samples = std::strtoull(e->fact("samples").c_str(), nullptr, 10);
  out->loudness = fact("loudness"), out->loudness_in = fact("loudness_in");
  out->gain_db = fact("gain_db"), out->limited_db = fact("limited_db");
  out->seconds = seconds_since(t0);
  return true;
}

// The list of the video's frames, as the encode job writes one; a frame of a chunk made before has the source "chunk".
std::string listing_of(const Picture& p, const std::string& sink) {
  static constexpr const char* kSource[] = {"rendered", "reused", "cached"};
  const auto hash_at = [&](std::int64_t f) {
    ir::Hash h;
    std::copy_n(p.frame_keys.begin() + f * 32, 32, h.bytes.begin());
    return h;
  };
  const ir::Hash preset = ir::Hash::from_hex(p.preset_key).value_or(ir::Hash{});
  std::string frames, chunks;
  for (const Picture::Chunk& c : p.chunks) {
    // A chunk another machine made has frames of that machine's epoch.
    const ir::Hash epoch = ir::Hash::from_hex(c.render_epoch).value_or(ir::Hash{});
    for (std::int64_t i = 0; i < c.count; ++i)
      frames += std::string(frames.empty() ? "" : ",\n") + "    {\"frame\": " + std::to_string(c.first + i) +
                ", \"render_key\": \"" + ir::render_key(hash_at(c.first + i), preset, epoch).hex() + "\", \"source\": \"" +
                (c.made && std::size_t(i) < c.sources.size() && c.sources[std::size_t(i)] < 3 ? kSource[c.sources[std::size_t(i)]]
                                                                                             : "chunk") +
                "\"}";
    chunks += std::string(chunks.empty() ? "" : ",\n") + "    {\"first\": " + std::to_string(c.first) + ", \"count\": " +
              std::to_string(c.count) + ", \"key\": \"" + c.key + "\", \"render_epoch\": \"" + c.render_epoch + "\", \"made\": " +
              (c.made ? "true" : "false") + "}";
  }
  return "{\n  \"format\": \"palladion.encode/0\",\n  \"sink\": \"" + sink + "\",\n  \"width\": " + std::to_string(p.width) +
         ",\n  \"height\": " + std::to_string(p.height) + ",\n  \"rate\": \"" + p.rate.str() + "\",\n  \"preset_key\": \"" +
         p.preset_key + "\",\n  \"render_epoch\": \"" + p.render_epoch + "\",\n  \"chunks\": [\n" + chunks +
         "\n  ],\n  \"frames\": [\n" + frames + "\n  ]\n}\n";
}

}  // namespace

bool master(Client& client, const MasterOptions& o) {
  if (o.out.extension() != (o.sink == "readback" ? ".mkv" : ".mp4"))
    return say(o.out.string() + ": the " + (o.sink == "readback" ? "lossless video's name ends in .mkv" : "video's name ends in .mp4"));
  // Everything the package can be refused for comes before the render.
  const std::optional<Plan> plan = plan_of(o);
  if (!plan) return false;
  if (!o.build_id.empty() && client.build_id() != o.build_id)
    throw DaemonError(DaemonError::Kind::BuildMismatch,
                      "this palladiond is build " + client.build_id() + ", and the caller built the package with " +
                      o.build_id + ": the binary was replaced meanwhile, so run again");
  const bool sound = !plan->stems.empty();
  std::error_code ec;
  fs::create_directories(o.out.parent_path(), ec);

  // Everything this run joins is in a directory of its own, linked there from the store: what evicts or replaces the
  // store's entries meanwhile takes nothing from it. Without the store it is beside the output.
  const fs::path chunks = o.cache_root / "chunks";
  const fs::path works = o.cache ? media::workDirs(chunks) : o.out.parent_path() / ".palladion-work";
  struct Leave {  // last of all, however this ends: a run that fails has kept chunks too
    const MasterOptions& o;
    const fs::path &chunks, &works;
    ~Leave() {
      std::error_code e;
      if (o.cache) media::boundStore(chunks, media::storeBound());
      else fs::remove(works, e);  // unless another run is in it
    }
  } const leave{o, chunks, works};
  std::string error;
  const std::unique_ptr<media::WorkDir> work = media::WorkDir::make(works, &error);
  if (!work) return say(error);
  const media::EntryDir mine(work->path(), false);
  const media::EntryDir sounds = media::soundStore(chunks);

  // The sound is mixed while the picture is encoded.
  Sound track;
  std::string sound_error;
  std::future<bool> mixed;
  if (sound)
    mixed = std::async(std::launch::async,
                       [&] { return make_sound(*plan, o, mine, o.cache ? &sounds : nullptr, &track, &sound_error); });

  PictureOptions po;
  po.package = o.package, po.package_hash = plan->package_hash;
  po.preset = o.preset, po.sink = o.sink, po.width = o.width, po.height = o.height;
  po.shutter_angle = o.shutter_angle, po.shutter_steps = o.shutter_steps, po.bits = o.bits;
  po.cache = o.cache, po.cache_write = o.cache_write;
  po.out = work->path();
  if (o.cache) po.store = chunks;
  po.from = o.chunk_dirs, po.builds = o.accepted_builds;
  const auto picture_start = std::chrono::steady_clock::now();
  const std::optional<Picture> picture = make_picture(client, po);
  const double encode_seconds = seconds_since(picture_start);
  bool ok = picture.has_value();
  if (sound && !mixed.get()) ok = say(sound_error);
  if (!picture) return false;
  if (picture->frames() != plan->frames) return say("the daemon planned another number of frames than the package has");

  const Beside beside(o.out);
  std::string captions;
  double join_seconds = 0;
  if (ok) {
    const auto t0 = std::chrono::steady_clock::now();
    media::AssemblyRequest q;
    for (const Picture::Chunk& c : picture->chunks) q.chunks.push_back(c.file);
    q.frames = plan->frames;
    q.rate = plan->rate;
    q.sound = track.file, q.soundSamples = track.samples;
    q.output = beside.finished.string();
    if (!media::assemble(q, &error)) ok = say(error);
    const auto write = [&](const fs::path& file, const std::string& text) {
      return ir::write_file_atomic(file, std::span(reinterpret_cast<const std::uint8_t*>(text.data()), text.size()), error) ||
             say("writing " + file.string() + ": " + error);
    };
    const bool words = !plan->utterances.empty();
    if (ok) ok = write(beside.list, listing_of(*picture, o.sink));
    if (ok && words) ok = write(beside.captions, media::webVtt(media::captionsOf(plan->utterances, plan->length)));
    if (ok) {
      const fs::path captions_path = captions_of(o.out);
      ok = publish(o.out, beside.finished, beside.list, words ? &beside.captions : nullptr, captions_path);
      if (ok && words) captions = captions_path.string();
    }
    join_seconds = seconds_since(t0);
    if (sound && track.loudness < -1e8)
      std::fprintf(stderr, "palladion: master: the narration is silent: is this a rehearsal's package?\n");
  }
  const Picture& p = *picture;
  if (o.json) {
    std::string diagnostics;
    for (const std::string& d : p.diagnostics) diagnostics += (diagnostics.empty() ? "" : ", ") + d;
    std::size_t made = 0;
    for (const Picture::Chunk& c : p.chunks) made += c.made;
    const auto n = [](auto v) { return std::to_string(v); };
    std::printf(
        "%s\n",
        ("{\"ok\": " + std::string(ok ? "true" : "false") + ", \"encode\": {\"ok\": true, \"seconds\": " +
         number(encode_seconds) + ", \"diagnostics\": [" + diagnostics + "], \"out\": " + escape(o.out.string()) +
         ", \"sink\": " + escape(o.sink) + ", \"frames\": " + n(p.frames()) + ", \"rendered\": " + n(p.rendered) +
         ", \"reused\": " + n(p.reused) + ", \"cached\": " + n(p.cached) + ", \"kept\": " + n(p.kept) +
         ", \"chunks\": " + n(p.chunks.size()) + ", \"chunks_made\": " + n(made) + ", \"chunks_taken\": " + n(p.taken) + ", \"jobs\": " + n(p.jobs) +
         ", \"size\": [" + n(p.width) + ", " + n(p.height) + "], \"rate\": [" + n(p.rate.num) + ", " + n(p.rate.den) +
         "], \"bits\": " + n(p.bits) + ", \"bits_refused\": " + (p.bits_refused.empty() ? "null" : escape(p.bits_refused)) +
         ", \"bitstream_bytes\": " + n(p.bitstream_bytes) + ", \"frame_bytes_read_on_cpu\": " +
         n(p.frame_bytes_read_on_cpu) + ", \"host_barriers\": " + n(p.host_barriers) + ", \"readbacks\": " +
         n(p.readbacks) + ", \"cache_readback_bytes\": " + n(p.cache_readback_bytes) + ", \"device\": " +
         escape(p.device) + ", \"renderer\": " + escape(p.renderer) + ", \"loop_refused\": " +
         (p.loop_refused.empty() ? "null" : escape(p.loop_refused)) + ", \"typeset_calls\": " + n(p.typeset_calls) + ", \"backend_errors\": " +
         n(p.backend_errors) + ", \"plan_seconds\": " + number(p.plan_seconds) + ", \"job_seconds\": " +
         number(p.job_seconds) + "}, \"master\": {\"out\": " + escape(o.out.string()) + ", \"captions\": " +
         (captions.empty() ? "null" : escape(captions)) + ", \"narrations\": " + n(plan->stems.size()) +
         ", \"loudness\": " + (track.loudness < -1e8 ? "null" : number(track.loudness)) + ", \"loudness_in\": " +
         (track.loudness_in < -1e8 ? "null" : number(track.loudness_in)) + ", \"gain_db\": " + number(track.gain_db) +
         ", \"limited_db\": " + number(track.limited_db) + ", \"sound_kept\": " + (track.kept ? "true" : "false") +
         ", \"mix_seconds\": " + number(track.seconds) + ", \"join_seconds\": " + number(join_seconds) + "}}")
            .c_str());
  } else if (ok) {
    std::printf("%s: %llu frames at %ux%u, %u/%u fps on %s by the %s", o.out.c_str(), (unsigned long long)plan->frames, p.width,
                p.height, p.rate.num, p.rate.den, p.device.c_str(), p.renderer == "loop" ? "frame loop" : "present renderer");
    if (p.kept) std::printf(" (%llu from chunks encoded before)", (unsigned long long)p.kept);
    if (sound)
      std::printf("; %zu narration(s) at %s LUFS", plan->stems.size(),
                  track.loudness < -1e8 ? "no" : number(std::round(track.loudness * 10) / 10).c_str());
    if (!captions.empty()) std::printf("; captions in %s", captions.c_str());
    std::printf("\n");
  }
  std::fflush(stdout);
  return ok;
}

}  // namespace palladion::daemon::cli
