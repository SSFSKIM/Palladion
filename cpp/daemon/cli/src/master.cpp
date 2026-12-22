#include "master.h"

#include <cerrno>
#include <chrono>
#include <cmath>
#include <cstdio>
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

#include "job_io.h"
#include "palladion/curve/shape_key.h"
#include "palladion/daemon/jobs/schema_id.h"
#include "palladion/ir/container.h"
#include "palladion/media/assembly.h"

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
  std::vector<media::Utterance> utterances;
};

std::string hex_of(std::span<const std::uint8_t> bytes) {
  static constexpr char kHex[] = "0123456789abcdef";
  std::string o;
  for (std::uint8_t b : bytes) o += kHex[b >> 4], o += kHex[b & 15];
  return o;
}

// A narration's audio in the blob store, its bytes those the package names.
bool resolve(const fs::path& blobs, const S::Blob& blob, const std::string& name, std::string* file) {
  const std::string hex = hex_of(std::span(blob.digest()->bytes()->Data(), 32));
  const fs::path path = blobs / "sha256" / hex.substr(0, 2) / hex;
  std::ifstream in(path, std::ios::binary);
  if (!in) return say(name + ": its audio sha256:" + hex + " is not in the blob store " + blobs.string());
  const std::vector<std::uint8_t> bytes(std::istreambuf_iterator<char>(in), {});
  if (hex_of(curve::sha256(bytes)) != hex)
    return say(name + ": " + path.string() + " does not hold the audio it is named for");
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
      if (!resolve(o.blobs, *pkg.blobs()->Get(n.blob()), name, &s.file)) return std::nullopt;
      if (n.words() && n.words()->size()) {
        media::Utterance u{n.text() ? n.text()->str() : "", {}, s.start};
        for (const S::SpokenWord* w : *n.words()) u.words.push_back({w->c0(), w->c1(), w->t0(), w->t1()});
        p.utterances.push_back(std::move(u));
      }
      p.stems.push_back(std::move(s));
    }
  return p;
}

// What is made before anything is published, beside `out`; whatever is left goes at the end.
struct Work {
  fs::path picture, list, finished, captions;
  explicit Work(const fs::path& out) {
    std::random_device rd;
    char b[20];
    std::snprintf(b, sizeof b, "%08x%08x", rd(), rd());
    const std::string base = (out.parent_path() / ("." + out.stem().string() + "." + b)).string();
    picture = base + ".picture" + out.extension().string();
    list = picture.string() + ".json";  // the encode job's
    finished = base + ".finished" + out.extension().string();
    captions = base + ".vtt";
  }
  ~Work() {
    std::error_code e;
    for (const fs::path& p : {picture, list, finished, captions}) fs::remove(p, e);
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

std::string number(double v) {
  char b[40];
  std::snprintf(b, sizeof b, "%.6g", v);
  return b;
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

  // The sound is mixed while the picture is encoded.
  media::Mix mix;
  std::string mix_error;
  double mix_seconds = 0;
  std::future<bool> mixed;
  if (sound)
    mixed = std::async(std::launch::async, [&] {
      const auto t0 = std::chrono::steady_clock::now();
      media::MixOptions m;
      m.loudness = o.loudness;
      const bool ok = media::mix(plan->stems, plan->length, m, &mix, &mix_error);
      mix_seconds = seconds_since(t0);
      return ok;
    });

  const Work work(o.out);
  flatbuffers::FlatBufferBuilder b;
  const std::vector<std::int64_t> every;
  b.Finish(W::CreateEncodeRequestDirect(b, jobs::kJobsSchemaId, o.package.c_str(), plan->package_hash.c_str(),
                                        W::CreateRenderSettingsDirect(b, o.preset.c_str(), o.width, o.height),
                                        work.picture.c_str(), o.sink.c_str(), &every, o.cache, o.cache_write));
  const auto call_start = std::chrono::steady_clock::now();
  const Reply reply = client.call("encode", bytes(b));
  const double encode_seconds = seconds_since(call_start);
  const auto* r = reply_as<W::EncodeReply>(reply);
  bool ok = print_outcome(r->outcome()) && r->backend_errors() == 0;
  if (sound && !mixed.get()) ok = say(mix_error);

  std::string captions;
  double join_seconds = 0;
  if (ok) {
    const auto t0 = std::chrono::steady_clock::now();
    std::string error;
    if (sound) {
      media::AssemblyRequest q;
      q.chunks = {work.picture.string()};
      q.frames = plan->frames;
      q.rate = plan->rate;
      q.audio = &mix;
      q.output = work.finished.string();
      if (!media::assemble(q, &error)) ok = say(error);
    }
    const bool words = !plan->utterances.empty();
    if (ok && words) {
      const std::string vtt = media::webVtt(media::captionsOf(plan->utterances, plan->length));
      if (!ir::write_file_atomic(work.captions,
                                 std::span(reinterpret_cast<const std::uint8_t*>(vtt.data()), vtt.size()), error))
        ok = say("writing the captions: " + error);
    }
    if (ok) {
      const fs::path captions_path = captions_of(o.out);
      ok = publish(o.out, sound ? work.finished : work.picture, work.list, words ? &work.captions : nullptr, captions_path);
      if (ok && words) captions = captions_path.string();
    }
    join_seconds = seconds_since(t0);
    if (sound && mix.loudness < -1e8)
      std::fprintf(stderr, "palladion: master: the narration is silent: is this a rehearsal's package?\n");
  }

  const auto str = [](const flatbuffers::String* s) { return s ? s->str() : std::string(); };
  if (o.json) {
    std::string diagnostics;
    if (r->outcome() && r->outcome()->diagnostics())
      for (const auto* d : *r->outcome()->diagnostics()) diagnostics += (diagnostics.empty() ? "" : ", ") + d->str();
    const auto n = [](auto v) { return std::to_string(v); };
    std::printf(
        "%s\n",
        ("{\"ok\": " + std::string(ok ? "true" : "false") + ", \"encode\": {\"ok\": " +
         (r->outcome() && r->outcome()->ok() ? "true" : "false") + ", \"seconds\": " + number(encode_seconds) +
         ", \"diagnostics\": [" + diagnostics + "], \"out\": " + escape(o.out.string()) + ", \"sink\": " +
         escape(str(r->sink())) + ", \"frames\": " + n(r->frames()) + ", \"rendered\": " + n(r->rendered()) +
         ", \"reused\": " + n(r->reused()) + ", \"cached\": " + n(r->cached()) + ", \"size\": [" + n(r->width()) + ", " +
         n(r->height()) + "], \"rate\": [" + n(r->rate_num()) + ", " + n(r->rate_den()) + "], \"bitstream_bytes\": " +
         n(r->bitstream_bytes()) + ", \"frame_bytes_read_on_cpu\": " + n(r->frame_bytes_read_on_cpu()) +
         ", \"host_barriers\": " + n(r->host_barriers()) + ", \"readbacks\": " + n(r->readbacks()) +
         ", \"cache_readback_bytes\": " + n(r->cache_readback_bytes()) + ", \"device\": " + escape(str(r->device())) +
         ", \"typeset_calls\": " + n(r->typeset_calls()) + ", \"backend_errors\": " + n(r->backend_errors()) +
         ", \"job_seconds\": " + number(r->job_seconds()) + "}, \"master\": {\"out\": " + escape(o.out.string()) +
         ", \"captions\": " + (captions.empty() ? "null" : escape(captions)) + ", \"narrations\": " +
         n(plan->stems.size()) + ", \"loudness\": " + (mix.loudness < -1e8 ? "null" : number(mix.loudness)) +
         ", \"loudness_in\": " + (mix.loudnessIn < -1e8 ? "null" : number(mix.loudnessIn)) + ", \"gain_db\": " +
         number(mix.gainDb) + ", \"limited_db\": " + number(mix.limitedDb) + ", \"mix_seconds\": " +
         number(mix_seconds) + ", \"join_seconds\": " + number(join_seconds) + "}}")
            .c_str());
  } else if (ok) {
    std::printf("%s: %llu frames at %ux%u, %u/%u fps on %s", o.out.c_str(), (unsigned long long)plan->frames, r->width(),
                r->height(), r->rate_num(), r->rate_den(), str(r->device()).c_str());
    if (sound)
      std::printf("; %zu narration(s) at %s LUFS", plan->stems.size(),
                  mix.loudness < -1e8 ? "no" : number(std::round(mix.loudness * 10) / 10).c_str());
    if (!captions.empty()) std::printf("; captions in %s", captions.c_str());
    std::printf("\n");
  }
  std::fflush(stdout);
  return ok;
}

}  // namespace palladion::daemon::cli
