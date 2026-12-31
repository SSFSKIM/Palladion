#include "master.h"

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <future>
#include <iterator>
#include <map>
#include <mutex>
#include <optional>
#include <random>
#include <sstream>
#include <utility>
#include <vector>

#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>

#include "alone.h"
#include "chunks.h"
#include "job_io.h"
#include "palladion/curve/shape_key.h"
#include "palladion/ir/container.h"
#include "palladion/ir/keys.h"
#include "palladion/media/assembly.h"
#include "palladion/media/sound_work.h"
#include "palladion/media/store.h"
#include "said.h"

namespace palladion::daemon::cli {

namespace fs = std::filesystem;
namespace S = palladion::schema;
using namespace io;

namespace {

bool say(const std::string& why) {
  std::fprintf(stderr, "palladion: master: %s\n", why.c_str());
  return false;
}

// What assembly needs of the video, in Flicks from its first frame.
struct Plan {
  bool one = true;  // a package, which is a film's one shot here; else a film
  Film film;
  media::Rate rate;
  std::uint64_t frames = 0;
  std::int64_t length = 0;
  std::vector<media::Stem> stems;    // the music's last
  std::size_t music = 0;
  std::vector<std::string> digests;  // of the stems' files, in hex
  std::vector<media::Utterance> utterances;
  std::size_t narrations = 0, sounds = 0;
};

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

std::string hex_of(std::span<const std::uint8_t> bytes) {
  static constexpr char kHex[] = "0123456789abcdef";
  std::string o;
  for (std::uint8_t b : bytes) o += kHex[b >> 4], o += kHex[b & 15];
  return o;
}

// A sound in the blob store. Its bytes are checked where they are decoded.
bool resolve(const fs::path& blobs, const std::string& hex, const std::string& name, std::string* file) {
  const fs::path path = blobs / "sha256" / hex.substr(0, 2) / hex;
  if (::access(path.c_str(), R_OK) != 0)
    return say(name + ": its sound sha256:" + hex + " is not in the blob store " + blobs.string());
  *file = path.string();
  return true;
}

struct Spoken {
  std::int64_t start = 0;
  std::size_t stem = 0, shot = 0;  // their places in the plan
  auto operator<=>(const Spoken&) const = default;
};

// How loud a sound is at each frame that the build baked, `begins` being where its file does, in the scene's flicks. Points on
// a straight stretch are left out.
media::Stem::Levels levels_of(const S::SoundGain& g, std::int64_t frame, std::int64_t begins) {
  media::Stem::Levels out;
  const auto& f = *g.factors();
  for (std::uint32_t k = 0; k < f.size(); ++k)
    if (k == 0 || k + 1 == f.size() || f[k] != f[k - 1] || f[k] != f[k + 1]) out.push_back({(g.first() + k) * frame - begins, f[k]});
  return out;
}

constexpr std::int64_t kNoClick = media::kFlicksPerSecond / 200;  // over which a sound cut short goes

// The ends of a sound that is heard with its picture, `s` being in the shot already.
void with_the_picture(media::Stem& s, const Film::Shot& shot, std::int64_t clock, std::int64_t frame) {
  s.fadeOut = kNoClick;
  s.fadeIn = s.from ? kNoClick : 0;
  // In a passage it rises or falls with its picture, wherever in it the sound begins or ends.
  const auto at = [&](std::int64_t f) { return clock + f * frame - s.start; };
  if (shot.in) s.passage = {{at(shot.first), 0}, {at(shot.first + shot.in), 1}};
  if (shot.out) s.passage.insert(s.passage.end(), {{at(shot.end - shot.out), 1}, {at(shot.end), 0}});
}

// One package's part of the plan: a shot's sound, words and clips, placed by the shot's clock. A cut cuts the picture
// alone, so what the shot says is all there; what its videos sound like goes with their picture. A
// passage fades that with the picture, and nothing else. For a package that is the whole video, the shot is filled from it.
bool add_shot(const MasterOptions& o, std::size_t index, Plan& p, std::vector<Spoken>& spoken) {
  Film::Shot& shot = p.film.shots[index];
  const std::string which = !p.one ? "shot \"" + shot.name + "\": " : "";
  std::string error;
  const std::optional<std::vector<std::uint8_t>> file = ir::read_file(shot.package, error);
  if (!file) return say(which + "cannot read the package: " + error);
  ir::Diagnostics d;
  const std::optional<ir::Container> c = ir::parse_container(*file, ir::Verify::Full, d);
  if (!c || !c->built()) {
    for (const ir::Diagnostic& x : d.items()) std::fprintf(stderr, "%s\n", x.to_json().c_str());
    return say(which + shot.package.string() + " is not a built package");
  }
  const std::string hash = c->package_hash.hex();
  if (!shot.package_hash.empty() && shot.package_hash != hash)
    return say(which + "PACKAGE_CHANGED: " + shot.package.string() + " holds package " + hash + ", not " + shot.package_hash);
  shot.package_hash = hash;
  const S::ScenePackage& pkg = *c->package();
  const S::Composition* comp = pkg.composition();
  const auto* solved = pkg.baked() ? pkg.baked()->solved() : nullptr;
  const S::Rational* r = pkg.frame_rate();
  if (!comp || !comp->timing() || !solved || comp->timing()->root() >= solved->size() || !r || r->num() <= 0 ||
      r->den() <= 0 || r->num() > 0xFFFFFFFFll || r->den() > 0xFFFFFFFFll)
    return say(which + shot.package.string() + " has no solved timeline at a rate a video can carry");
  const std::int64_t frames = solved->Get(comp->timing()->root())->end();
  if (p.one) {
    p.rate = {std::uint32_t(r->num()), std::uint32_t(r->den())};
    shot.end = frames;
  } else if (std::uint64_t(r->num()) * p.rate.den != std::uint64_t(p.rate.num) * std::uint64_t(r->den())) {
    return say(which + "its scene is at " + std::to_string(r->num()) + "/" + std::to_string(r->den()) +
               " frames a second, and the film at " + p.rate.str());
  } else if (shot.end > frames) {
    return say(which + "it shows its scene up to frame " + std::to_string(shot.end) + ", and the scene has " + std::to_string(frames));
  }
  const std::int64_t frame = media::kFlicksPerSecond * r->den() / r->num();  // whole: the build's check
  const std::int64_t clock = shot.clock() * frame;
  if (const auto* clips = comp->narrations())
    for (std::uint32_t k = 0; k < clips->size(); ++k) {
      const S::NarrationClip& n = *clips->Get(k);
      media::Stem s;
      s.name = which + "narration " + (n.key() ? "\"" + n.key()->str() + "\"" : std::to_string(k));
      s.start = clock + solved->Get(n.interval())->start() * frame;
      s.duration = n.duration();
      s.leads = true;
      if (s.start < 0)
        return say(s.name + " starts " + number(-double(s.start) / media::kFlicksPerSecond) +
                   " s before the film does: its picture enters after its sound, and nothing is before the first shot");
      const std::string hex = hex_of(std::span(pkg.blobs()->Get(n.blob())->digest()->bytes()->Data(), 32));
      if (!resolve(o.blobs, hex, s.name, &s.file)) return false;
      if (n.words() && n.words()->size()) {
        media::Utterance u{n.text() ? n.text()->str() : "", {}, s.start};
        for (const S::SpokenWord* w : *n.words()) u.words.push_back({w->c0(), w->c1(), w->t0(), w->t1()});
        p.utterances.push_back(std::move(u));
      }
      spoken.push_back({s.start, p.stems.size(), index});
      p.digests.push_back(hex);
      p.stems.push_back(std::move(s));
      ++p.narrations;
    }
  if (const auto* clips = comp->generated())
    for (const S::GeneratedClip* c : *clips) {
      const std::string name = which + "generated clip \"" + (c->key() ? c->key()->str() : std::string()) + "\"";
      const auto* at = solved->Get(c->interval());
      const std::int64_t from = std::max(std::int64_t(at->start()), shot.first), to = std::min(std::int64_t(at->end()), shot.end);
      if (from >= to) continue;  // cut away
      if (!c->file() || !c->file()->sound()) continue;
      media::Stem s;
      s.name = name;
      s.start = clock + from * frame;
      s.from = (from - at->start()) * frame;
      // The track may run past the picture by an AAC packet or two: cut with it, over 5 ms so that it does not click.
      s.duration = std::min(std::int64_t(c->duration()) - s.from, (to - from) * frame);
      if (s.duration <= 0) continue;
      with_the_picture(s, shot, clock, frame);
      const std::string hex = hex_of(std::span(pkg.blobs()->Get(c->file()->blob())->digest()->bytes()->Data(), 32));
      if (!resolve(o.blobs, hex, s.name, &s.file)) return false;
      p.digests.push_back(hex);
      p.stems.push_back(std::move(s));
    }
  if (const auto* sounds = comp->sounds())
    for (std::uint32_t k = 0; k < sounds->size(); ++k) {
      const S::SoundClip& c = *sounds->Get(k);
      const auto* at = solved->Get(c.interval());
      const std::int64_t event = (c.at_end() ? at->end() : at->start()) * frame + c.offset(), start = event + c.delay();
      const std::int64_t end = frames * frame;
      std::optional<std::int64_t> until;
      if (const S::SoundEnd* u = c.until()) {
        const auto* there = solved->Get(u->interval());
        until = (u->at_end() ? there->end() : there->start()) * frame + u->offset();
      } else if (c.loops()) {
        until = shot.end * frame;
      }
      media::Stem s;
      s.name = which + "sound " + (c.name() ? "\"" + c.name()->str() + "\"" : std::to_string(k));
      s.gainDb = c.gain_db();
      s.leads = c.speech(), s.under = c.under_speech();
      s.from = c.from(), s.duration = c.duration();
      if (c.levels())
        for (const S::SoundLevel* l : *c.levels()) s.levels.push_back({l->at(), l->level()});
      const std::string hex = hex_of(std::span(pkg.blobs()->Get(c.blob())->digest()->bytes()->Data(), 32));
      if (c.with_picture()) {
        // A video's own: heard while its picture is in the film.
        const std::int64_t first = std::max(start, shot.first * frame), last = std::min(shot.end * frame, end);
        const std::int64_t over = c.duration() ? std::min(last, start + c.duration()) : last;
        if (first >= over) continue;
        s.start = clock + first, s.from += first - start, s.duration = over - first;
        for (media::Stem::Level& l : s.levels) l.at -= first - start;
        with_the_picture(s, shot, clock, frame);
        if (!resolve(o.blobs, hex, s.name, &s.file)) return false;
        p.digests.push_back(hex);
        p.stems.push_back(std::move(s));
        continue;
      }
      if (start >= end)
        std::fprintf(stderr, "palladion: warning: %s starts at %s s of its scene, which ends at %s s: it is not heard\n",
                     s.name.c_str(), number(double(start) / media::kFlicksPerSecond).c_str(),
                     number(double(end) / media::kFlicksPerSecond).c_str());
      // It goes with the picture at its event, or where it starts when that is later: cut away, it takes the sound along;
      // shown, the sound is heard over the shot before for what it begins ahead, and over the shot after as long as it
      // rings. An event at the scene's end is the last picture's, for a sound that leads up to it.
      const std::int64_t of = start >= end ? start : std::min(std::max(event, start), end - 1);
      if (of < shot.first * frame || of >= shot.end * frame) continue;
      if (until && *until <= start) {
        std::fprintf(stderr, "palladion: warning: %s starts at %s s of its scene and goes on until %s s: it is not heard\n", s.name.c_str(),
                     number(double(start) / media::kFlicksPerSecond).c_str(), number(double(*until) / media::kFlicksPerSecond).c_str());
        continue;
      }
      s.effect = !c.speech();
      if (until) s.duration = s.duration ? std::min(s.duration, *until - start) : *until - start;
      s.loops = c.loops(), s.overlap = c.overlap();
      if (c.gain_of() != 0xFFFFFFFFu)
        for (const S::SoundGain* g : *pkg.baked()->sound_gains())
          if (g->sound() == k) s.levels = levels_of(*g, frame, start);
      s.start = std::max<std::int64_t>(0, clock + start);
      const std::int64_t before = s.start - (clock + start);
      if (s.duration && s.duration <= before) continue;
      if (s.duration) s.duration -= before;
      s.from += before;
      for (media::Stem::Level& l : s.levels) l.at -= before;
      s.fadeIn = c.fade_in();
      if (before && before < c.fade_in()) s.risen = before, s.passage = {{0, 0}, {kNoClick, 1}};  // cut in its rise, which goes on
      else if (s.from) s.fadeIn = before ? kNoClick : std::max(s.fadeIn, kNoClick);  // no click where it is cut
      s.fadeOut = s.duration ? std::max<std::int64_t>(c.fade_out(), kNoClick) : c.fade_out();
      if (!resolve(o.blobs, hex, s.name, &s.file)) return false;
      p.digests.push_back(hex);
      p.stems.push_back(std::move(s));
      ++p.sounds;
    }
  return true;
}

// What only the whole film shows of its speech: two shots' lines over each other, and one the film ends in.
bool speech_fits(const Plan& p, std::vector<Spoken> spoken) {
  std::ranges::sort(spoken);
  const auto seconds = [](std::int64_t flicks) { return number(double(flicks) / media::kFlicksPerSecond); };
  const media::Stem* last = nullptr;  // that ends last of those before
  std::size_t its = 0;                // shot
  for (const Spoken& x : spoken) {
    const media::Stem& s = p.stems[x.stem];
    if (last && last->start + last->duration > x.start) {
      const bool dissolve = std::ranges::any_of(p.film.passages, [&](const Film::Passage& a) {
        return a.dissolve && std::size_t(a.after) >= std::min(its, x.shot) && std::size_t(a.after) < std::max(its, x.shot);
      });
      return say(s.name + " starts at " + seconds(x.start) + " s of the film, and " + last->name + " is spoken until " +
                 seconds(last->start + last->duration) + " s" +
                 (its == x.shot ? "" : std::string("; what moves them is the shots' until= and picture_from=") +
                                           (dissolve ? ", and a shorter dissolve between them" : "")));
    }
    if (!last || s.start + s.duration > last->start + last->duration) last = &s, its = x.shot;
  }
  // A line's last frame is a whole one, so its sound may end up to a frame after the scene.
  if (last && last->start + last->duration > p.length + p.length / std::int64_t(p.frames))
    return say(last->name + " is spoken until " + seconds(last->start + last->duration) + " s, and the film ends at " +
               seconds(p.length) + " s");
  return true;
}

std::optional<Plan> plan_of(const MasterOptions& o) {
  std::ifstream in(o.package, std::ios::binary);
  if (!in) return say("cannot read " + o.package.string()), std::nullopt;
  Plan p;
  char open[64];
  in.read(open, sizeof open);
  if (looks_like_film({open, std::size_t(in.gcount())})) {
    in.clear(), in.seekg(0);
    std::string error;
    std::optional<Film> film = parse_film(std::string(std::istreambuf_iterator<char>(in), {}), o.package.parent_path(), error);
    if (!film) return say(o.package.string() + ": " + error), std::nullopt;
    if (!o.package_hash.empty())
      return say("--package-hash is a package's, and " + o.package.string() + " is a film, which names those of its shots"), std::nullopt;
    p.one = false;
    p.rate = {film->rate_num, film->rate_den};
    p.film = *std::move(film);
  } else {
    p.film.shots.push_back({.name = "", .package = o.package, .package_hash = o.package_hash});
  }
  std::vector<Spoken> spoken;
  for (std::size_t i = 0; i < p.film.shots.size(); ++i)
    if (!add_shot(o, i, p, spoken)) return std::nullopt;
  const std::int64_t frame = media::kFlicksPerSecond * p.rate.den / p.rate.num;
  p.frames = std::uint64_t(p.film.frames());
  p.length = std::int64_t(p.frames) * frame;
  if (!p.one && !speech_fits(p, std::move(spoken))) return std::nullopt;
  for (const Film::Music& m : p.film.music) {
    media::Stem s;
    s.name = "music \"" + m.name + "\"";
    s.start = m.start * frame, s.duration = (m.end - m.start) * frame;
    s.from = std::int64_t(std::llround(double(m.offset_num) / double(m.offset_den) * double(media::kFlicksPerSecond)));
    s.gainDb = m.gain_db, s.fadeIn = m.fade_in * frame, s.fadeOut = m.fade_out * frame;
    s.under = m.under_speech;
    if (m.loops) s.loops = true, s.overlap = m.overlap;
    for (const auto& [at, db] : m.gain) s.decibels.push_back({(at - m.start) * frame, db});
    if (!resolve(o.blobs, m.blob, s.name, &s.file)) return std::nullopt;
    p.digests.push_back(m.blob);
    p.stems.push_back(std::move(s));
    ++p.music;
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

double seconds_since(std::chrono::steady_clock::time_point t0) {
  return std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
}

// The word this run's files wait for (MasterOptions::hold). Its input is read from the start and until they get their
// names: a refusal, before the word or after it, ends the process at once, but not while it writes the finished files,
// which it takes away itself.
class Word {
 public:
  explicit Word(bool wanted) : said_(wanted ? std::nullopt : std::optional(true)) {
    if (!wanted) return;
    std::thread([this] {
      for (;;) {
        std::string line;
        char c = 0;
        while (::read(0, &c, 1) == 1 && c != '\n') line += c;
        if (line != "publish" || c != '\n') break;
        std::lock_guard lock(m_);
        said_ = true;
        cv_.notify_all();
      }
      std::lock_guard lock(m_);
      if (naming_) return;
      said_ = false;
      if (!writing_) {
        if (!mine_.empty()) {
          // Under another name first: the sound's thread and the daemon's job go on, and would put new files in it
          // while it is emptied. Neither makes the directory itself.
          std::error_code e;
          const fs::path going = mine_.parent_path() / ("." + mine_.filename().string() + ".tmp");
          fs::rename(mine_, going, e);
          fs::remove_all(e ? mine_ : going, e);
          if (!in_.empty()) fs::remove(in_, e);
        }
        ::raise(SIGTERM);
      }
      cv_.notify_all();
    }).detach();
  }
  // Makes the directory that goes with this run, with no refusal meanwhile; `in`, which it is in, goes too once it is
  // empty, if it is given.
  std::unique_ptr<media::WorkDir> make(const fs::path& all, const fs::path& in, std::string* error) {
    std::lock_guard lock(m_);
    std::unique_ptr<media::WorkDir> work = media::WorkDir::make(all, error);
    if (work) mine_ = work->path(), in_ = in;
    return work;
  }
  void writing() {
    std::lock_guard lock(m_);
    writing_ = true;
  }
  // Waits for the word. When it is true the files get their names, whatever is said from then on.
  bool publish() {
    const auto t0 = std::chrono::steady_clock::now();
    std::unique_lock lock(m_);
    cv_.wait(lock, [&] { return said_.has_value(); });
    waited = seconds_since(t0);
    naming_ = *said_;
    return naming_;
  }
  // This run ends by itself: not before a refusal in hand has taken everything away, and ended it.
  void over() { std::lock_guard lock(m_); }
  double waited = 0;  // seconds, for the word, with everything made

 private:
  std::mutex m_;
  std::condition_variable cv_;
  std::optional<bool> said_;
  bool writing_ = false, naming_ = false;
  fs::path mine_, in_;
};

// The captions of the video `out`: scene.vtt for scene.mp4, the name players look for, and scene.mkv.vtt for the lossless
// scene.mkv, so that each of the two keeps the captions of its own version.
fs::path captions_of(const fs::path& out) {
  return out.extension() == ".mp4" ? fs::path(out).replace_extension(".vtt") : fs::path(out.string() + ".vtt");
}

// The finished sound track: its file among the run's own entries, and what the mix measured.
struct Sound {
  std::string file;
  std::uint64_t samples = 0;
  double loudness = -1e9, loudness_in = -1e9, gain_db = 0, limited_db = 0;
  bool kept = false;  // an earlier run's
  std::vector<double> music;  // seconds each piece of music plays
  std::vector<media::Mix::Lowered> lowered;
  double seconds = 0;
};

// What the track is made of, and nothing of where it is used: an edit that moves no narration finds it again.
std::string sound_key(const Plan& plan, const std::string& file, double loudness) {
  std::string s = "palladion.sound.v6 " + file + " " + number17(loudness) + " " + std::to_string(plan.length);
  for (std::size_t i = 0; i < plan.stems.size(); ++i) {
    s += "\n" + plan.digests[i] + " " + std::to_string(plan.stems[i].start) + " " + std::to_string(plan.stems[i].duration) + " " +
         std::to_string(plan.stems[i].fadeOut) + " " + std::to_string(plan.stems[i].from) + " " +
         std::to_string(plan.stems[i].fadeIn) + " " + number17(plan.stems[i].gainDb) + (plan.stems[i].effect ? " effect" : "") +
         (plan.stems[i].loops ? " round " + std::to_string(plan.stems[i].overlap) : "") +
         (plan.stems[i].risen ? " risen " + std::to_string(plan.stems[i].risen) : "") + (plan.stems[i].leads ? " leads" : "") +
         (plan.stems[i].under >= 0 ? " under " + number17(plan.stems[i].under) : "");
    for (const auto& [what, of] : {std::pair(" levels", &plan.stems[i].levels), std::pair(" passage", &plan.stems[i].passage),
                                   std::pair(" decibels", &plan.stems[i].decibels)}) {
      if (!of->empty()) s += what;
      for (const media::Stem::Level& l : *of) s += " " + std::to_string(l.at) + ":" + number17(l.level);
    }
  }
  return hex_of(ir::blake3({reinterpret_cast<const std::uint8_t*>(s.data()), s.size()}).bytes);
}

// The stems with each file decoded once, and kept with a store: what an edit leaves as it was is only read again. Nothing,
// with the reason, when a file does not hold the bytes its name says.
std::optional<std::vector<media::Stem>> decoded(const Plan& plan, const media::EntryDir& mine, const media::EntryDir* store,
                                                std::string* error) {
  std::vector<media::Stem> stems = plan.stems;
  std::map<std::string, std::vector<std::size_t>> users;  // by file
  for (std::size_t i = 0; i < stems.size(); ++i) users[plan.digests[i]].push_back(i);
  const std::vector<std::pair<std::string, std::vector<std::size_t>>> files(users.begin(), users.end());
  std::vector<std::string> wrong(files.size());
  media::soundWork(files.size(), 8, [&](std::size_t i) {
    const auto& [digest, of] = files[i];
    const std::string key = "decoded1-" + digest;
    std::optional<media::Entry> e = store ? mine.link(*store, key, nullptr) : std::nullopt;
    if (e && !media::EntryDir::intact(*e)) {
      mine.remove(key);
      store->remove(key);
      e.reset();
    }
    if (!e) {
      const media::Stem& s = stems[of[0]];
      std::string why;
      const auto bytes = ir::read_file(s.file, why);
      if (!bytes || hex_of(curve::sha256(*bytes)) != digest) {
        wrong[i] = s.name + ": " + s.file + " does not hold the sound it is named for";
        return;
      }
      // One that cannot be decoded is the mix's to refuse, by its name.
      std::optional<media::EntryDir::Staged> staged = mine.stage(nullptr);
      if (!staged || !media::decodeSound(s.file, (staged->path() / "sound.wav").string(), nullptr)) return;
      if (!(e = mine.publish(std::move(*staged), key, "sound.wav", {}, nullptr))) return;
      if (store) store->link(mine, key, nullptr);
    }
    for (const std::size_t k : of) stems[k].file = e->file.string();
  });
  for (std::string& w : wrong)
    if (!w.empty()) return *error = std::move(w), std::nullopt;
  return stems;
}

bool make_sound(const Plan& plan, const MasterOptions& o, const media::EntryDir& mine, const media::EntryDir* store,
                Sound* out, std::string* error) {
  const auto t0 = std::chrono::steady_clock::now();
  const std::string file = o.sink == "readback" ? "track.mka" : "track.aac";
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
    const std::optional<std::vector<media::Stem>> stems = decoded(plan, mine, store, error);
    if (!stems || !media::mix(*stems, plan.length, m, &mix, error)) return false;
    std::string music;
    for (std::size_t i = plan.stems.size() - plan.music; i < plan.stems.size(); ++i) {
      const media::Stem& s = plan.stems[i];
      if (mix.played[i] == 0) {
        *error = s.name + ": its offset, " + number(double(s.from) / media::kFlicksPerSecond) + " s, is at or past the end of its file";
        return false;
      }
      music += (music.empty() ? "" : " ") + number17(mix.played[i]);
    }
    std::string lowered;
    for (const media::Mix::Lowered& l : mix.lowered) {
      lowered += (lowered.empty() ? "" : " ") + std::to_string(l.stem);
      for (const double v : {l.from, l.to, l.front, l.behind, l.by}) lowered += " " + number17(v);
    }
    std::optional<media::EntryDir::Staged> staged = mine.stage(error);
    if (!staged || !media::encodeSound(mix, (staged->path() / file).string(), error)) return false;
    e = mine.publish(std::move(*staged), key, file,
                     {{"samples", std::to_string(mix.frames())},
                      {"loudness", number17(mix.loudness)},
                      {"loudness_in", number17(mix.loudnessIn)},
                      {"gain_db", number17(mix.gainDb)},
                      {"limited_db", number17(mix.limitedDb)},
                      {"music", music},
                      {"lowered", lowered}},
                     error);
    if (!e) return false;
    if (store) store->link(mine, key, nullptr);  // one not kept is only mixed again
  }
  const auto fact = [&](const char* name) { return std::strtod(e->fact(name).c_str(), nullptr); };
  out->file = e->file.string();
  out->samples = std::strtoull(e->fact("samples").c_str(), nullptr, 10);
  out->loudness = fact("loudness"), out->loudness_in = fact("loudness_in");
  out->gain_db = fact("gain_db"), out->limited_db = fact("limited_db");
  std::istringstream music(e->fact("music"));
  for (double s; music >> s;) out->music.push_back(s);
  std::istringstream lowered(e->fact("lowered"));
  for (media::Mix::Lowered l; lowered >> l.stem >> l.from >> l.to >> l.front >> l.behind >> l.by;)
    if (l.stem < plan.stems.size()) out->lowered.push_back(l);
  out->seconds = seconds_since(t0);
  return true;
}

// The list of the video's frames, with where each came from: "chunk" for one of a chunk made before.
// Frames count from the video's first; a film's list says which frames are whose, and which a passage's, by the names of
// both its shots.
std::string listing_of(const Plan& plan, const std::vector<Picture>& pictures, const std::string& sink) {
  static constexpr const char* kSource[] = {"rendered", "reused", "cached"};
  std::string frames, chunks, shots, passages;
  const std::vector<Film::Part> parts = plan.film.parts();
  const auto drawn_by = [](const Picture& p) {
    return "\"renderer\": " + escape(p.renderer) + ", \"loop_refused\": " + (p.loop_refused.empty() ? "null" : escape(p.loop_refused)) + "}";
  };
  const auto n = [](auto v) { return std::to_string(v); };
  for (std::size_t s = 0; s < pictures.size(); ++s) {
    const Picture& p = pictures[s];
    const Film::Part& part = parts[s];
    const auto hash_at = [&](std::int64_t f) {
      ir::Hash h;
      std::copy_n(p.frame_keys.begin() + f * 32, 32, h.bytes.begin());
      return h;
    };
    const ir::Hash preset = ir::Hash::from_hex(p.preset_key).value_or(ir::Hash{});
    for (const Picture::Chunk& c : p.chunks) {
      // A chunk another machine made has frames of that machine's epoch.
      const ir::Hash epoch = ir::Hash::from_hex(c.render_epoch).value_or(ir::Hash{});
      for (std::int64_t i = 0; i < c.count; ++i)
        frames += std::string(frames.empty() ? "" : ",\n") + "    {\"frame\": " + n(part.at + c.first + i) +
                  ", \"render_key\": \"" + ir::render_key(hash_at(c.first + i), preset, epoch).hex() + "\", \"source\": \"" +
                  (c.made && std::size_t(i) < c.sources.size() && c.sources[std::size_t(i)] < 3 ? kSource[c.sources[std::size_t(i)]]
                                                                                               : "chunk") +
                  "\"}";
      chunks += std::string(chunks.empty() ? "" : ",\n") + "    {\"first\": " + n(part.at + c.first) + ", \"count\": " +
                n(c.count) + ", \"key\": \"" + c.key + "\", \"render_epoch\": \"" + c.render_epoch + "\", \"made\": " +
                (c.made ? "true" : "false") + "}";
    }
    if (part.passage) {
      const Film::Passage& passage = plan.film.passages[part.index];
      std::string names;
      if (passage.before) names = escape(plan.film.shots[std::size_t(passage.after)].name);
      if (passage.behind) names += (names.empty() ? "" : ", ") + escape(plan.film.shots[std::size_t(passage.after + 1)].name);
      passages += std::string(passages.empty() ? "" : ",\n") + "    {\"shots\": [" + names + "], \"kind\": \"" +
                  (passage.dissolve ? "dissolve" : "through") + "\", \"at\": " + n(part.at) + ", \"frames\": " + n(part.frames) + ", " +
                  drawn_by(p);
      continue;
    }
    const Film::Shot& shot = plan.film.shots[part.index];
    shots += std::string(shots.empty() ? "" : ",\n") + "    {\"name\": " + escape(shot.name) + ", \"at\": " + n(shot.at) +
             ", \"first\": " + n(shot.first) + ", \"end\": " + n(shot.end) + ", \"package_hash\": \"" + shot.package_hash + "\", " +
             drawn_by(p);
  }
  const Picture& p = pictures[0];
  return "{\n  \"format\": \"palladion.encode/0\",\n  \"sink\": \"" + sink + "\",\n  \"width\": " + n(p.width) +
         ",\n  \"height\": " + n(p.height) + ",\n  \"rate\": \"" + p.rate.str() + "\",\n  \"preset_key\": \"" +
         p.preset_key + "\",\n  \"render_epoch\": \"" + p.render_epoch + "\",\n" +
         (plan.one ? "" : "  \"shots\": [\n" + shots + "\n  ],\n") +
         (passages.empty() ? "" : "  \"passages\": [\n" + passages + "\n  ],\n") + "  \"chunks\": [\n" + chunks +
         "\n  ],\n  \"frames\": [\n" + frames + "\n  ]\n}\n";
}

}  // namespace

bool master(Client& client, const MasterOptions& o) {
  if (o.out.extension() != (o.sink == "readback" ? ".mkv" : ".mp4"))
    return say(o.out.string() + ": the " + (o.sink == "readback" ? "lossless video's name ends in .mkv" : "video's name ends in .mp4"));
  // What the package can be refused for comes before the render, but for a sound that is not what its name says, which is
  // read where it is mixed.
  const std::optional<Plan> plan = plan_of(o);
  if (!plan) return false;
  if (!o.build_id.empty() && client.build_id() != o.build_id)
    throw DaemonError(DaemonError::Kind::BuildMismatch,
                      "this palladiond is build " + client.build_id() + ", and the caller built the package with " +
                      o.build_id + ": the binary was replaced meanwhile, so run again");
  const bool sound = !plan->stems.empty();
  Word& word = *new Word(o.hold);  // its thread may outlive all that this process does
  struct Over {  // whatever way this function ends
    Word& word;
    ~Over() { word.over(); }
  } const over{word};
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
  const std::unique_ptr<media::WorkDir> work = word.make(works, o.cache ? fs::path() : works, &error);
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

  // While half the film or more is drawn, the picture is what is waited for, and the sound keeps out of its way. After an
  // edit to a shot it is the sound.
  struct Wide {
    ~Wide() { media::soundThreads(0); }
  } const wide;
  PictureOptions po;
  po.drawing = [&](std::int64_t frames) {
    media::soundThreads(std::uint64_t(frames) * 2 >= plan->frames && frames ? media::soundThreadsBesideAPicture() : 0);
  };
  po.preset = o.preset, po.look = o.look, po.sink = o.sink, po.width = o.width, po.height = o.height;
  po.shutter_angle = o.shutter_angle, po.shutter_steps = o.shutter_steps, po.bits = o.bits;
  po.output_transform = o.output_transform, po.moving_places = o.moving_places, po.edges = o.edges, po.light = o.light;
  po.cache = o.cache, po.cache_write = o.cache_write;
  po.out = work->path(), po.by_epoch = true;
  if (o.cache) po.store = chunks;
  po.from = o.chunk_dirs, po.builds = o.accepted_builds;
  const auto picture_start = std::chrono::steady_clock::now();
  std::optional<std::vector<Picture>> pictures = make_pictures(client, po, plan->film);
  const double encode_seconds = seconds_since(picture_start);
  bool ok = pictures.has_value();
  if (sound && !mixed.get()) ok = say(sound_error);
  if (!pictures) return false;
  std::uint64_t planned = 0;
  for (const Picture& p : *pictures) planned += p.frames();
  if (planned != plan->frames) return say("the daemon planned another number of frames than the package has");
  Picture p = together(*pictures);
  // Looked at while the video is joined and the sound finished, from what is kept beside its chunks.
  std::future<std::vector<lint::Alone>> alone = std::async(std::launch::async, [&] { return alone_in(plan->film, *pictures); });

  word.writing();
  const Beside beside(o.out);
  std::string captions;
  double join_seconds = 0;
  if (ok) {
    const auto t0 = std::chrono::steady_clock::now();
    media::AssemblyRequest q;
    for (const Picture::Chunk& c : p.chunks) q.chunks.push_back(c.file);
    q.frames = plan->frames;
    q.rate = plan->rate;
    q.sound = track.file, q.soundSamples = track.samples;
    q.output = beside.finished.string();
    q.output_transform = ir::output_transform_of(o.output_transform).value_or(ir::OutputTransform::Srgb), q.bits = p.bits;
    q.codec = o.sink == "x264" ? media::Codec::H264 : media::Codec::Hevc;
    if (!media::assemble(q, &error)) ok = say(error);
    const auto write = [&](const fs::path& file, const std::string& text) {
      return ir::write_file_atomic(file, std::span(reinterpret_cast<const std::uint8_t*>(text.data()), text.size()), error) ||
             say("writing " + file.string() + ": " + error);
    };
    const bool words = !plan->utterances.empty();
    if (ok) ok = write(beside.list, listing_of(*plan, *pictures, o.sink));
    if (ok && words) ok = write(beside.captions, media::webVtt(media::captionsOf(plan->utterances, plan->length)));
    if (ok) {
      std::vector<std::string> said;
      try {
        said = whose_alone(client, plan->film, plan->one, plan->rate, alone.get());
      } catch (const std::exception& e) {  // the video is made, and is what it is
        std::fprintf(stderr, "palladion: whether a frame of the video stands alone was not found out: %s\n", e.what());
      }
      if (!o.json)
        for (const std::string& line : lines_of(said)) std::fprintf(stderr, "%s\n", line.c_str());
      p.diagnostics.insert(p.diagnostics.end(), said.begin(), said.end());
    }
    if (ok && !word.publish()) return false;
    if (ok) {
      const fs::path captions_path = captions_of(o.out);
      ok = publish(o.out, beside.finished, beside.list, words ? &beside.captions : nullptr, captions_path);
      if (ok && words) captions = captions_path.string();
    }
    join_seconds = seconds_since(t0) - word.waited;
    if (plan->narrations && track.loudness_in < -1e8)
      std::fprintf(stderr, "palladion: master: the narration is silent: is this a rehearsal's package?\n");
    // Nothing in a picture shows it.
    for (std::size_t i = 0; i < track.music.size(); ++i) {
      const media::Stem& s = plan->stems[plan->stems.size() - plan->music + i];
      const double start = double(s.start) / media::kFlicksPerSecond, length = double(s.duration) / media::kFlicksPerSecond;
      if (length - track.music[i] > 0.1)
        std::fprintf(stderr, "palladion: warning: %s is over at %s s of the film, and its place in it ends at %s s: its file is no longer\n",
                     s.name.c_str(), number(start + track.music[i]).c_str(), number(start + length).c_str());
    }
    for (std::size_t i = 0; i < track.lowered.size();) {
      const std::size_t stem = track.lowered[i].stem;
      double least = 1e9, most = 0;
      for (; i < track.lowered.size() && track.lowered[i].stem == stem; ++i)
        least = std::min(least, track.lowered[i].by), most = std::max(most, track.lowered[i].by);
      const std::string a = number(std::round(least)), b = number(std::round(most));
      std::fprintf(stderr, "palladion: %s goes %s dB down while someone speaks, to stay %s LU under it\n", plan->stems[stem].name.c_str(),
                   (a == b ? a : a + " to " + b).c_str(), number(plan->stems[stem].under).c_str());
    }
  }
  if (o.json) {
    std::string diagnostics;
    for (const std::string& d : p.diagnostics) diagnostics += (diagnostics.empty() ? "" : ", ") + d;
    std::size_t made = 0;
    for (const Picture::Chunk& c : p.chunks) made += c.made;
    const auto n = [](auto v) { return std::to_string(v); };
    std::string lowered;
    for (const media::Mix::Lowered& l : track.lowered)
      lowered += (lowered.empty() ? "" : ", ") + std::string("{\"name\": ") + escape(plan->stems[l.stem].name) + ", \"from\": " + number(l.from) +
                 ", \"to\": " + number(l.to) + ", \"speech\": " + number(l.front) + ", \"was\": " + number(l.behind) + ", \"under\": " +
                 number(plan->stems[l.stem].under) + ", \"lowered_db\": " + number(l.by) + "}";
    std::printf(
        "%s\n",
        ("{\"ok\": " + std::string(ok ? "true" : "false") + ", \"encode\": {\"ok\": true, \"seconds\": " +
         number(encode_seconds) + ", \"diagnostics\": [" + diagnostics + "], \"out\": " + escape(o.out.string()) +
         ", \"sink\": " + escape(o.sink) + ", \"frames\": " + n(plan->frames) + ", \"rendered\": " + n(p.rendered) +
         ", \"reused\": " + n(p.reused) + ", \"cached\": " + n(p.cached) + ", \"kept\": " + n(p.kept) +
         ", \"chunks\": " + n(p.chunks.size()) + ", \"chunks_made\": " + n(made) + ", \"chunks_taken\": " + n(p.taken) + ", \"jobs\": " + n(p.jobs) +
         ", \"size\": [" + n(p.width) + ", " + n(p.height) + "], \"rate\": [" + n(p.rate.num) + ", " + n(p.rate.den) +
         "], \"bits\": " + n(p.bits) + ", \"bits_refused\": " + (p.bits_refused.empty() ? "null" : escape(p.bits_refused)) +
         ", \"blur_steps\": " + n(p.blur_steps) + ", \"blur_refused\": " + (p.blur_refused.empty() ? "null" : escape(p.blur_refused)) +
         ", \"bitstream_bytes\": " + n(p.bitstream_bytes) + ", \"frame_bytes_read_on_cpu\": " +
         n(p.frame_bytes_read_on_cpu) + ", \"host_barriers\": " + n(p.host_barriers) + ", \"readbacks\": " +
         n(p.readbacks) + ", \"cache_readback_bytes\": " + n(p.cache_readback_bytes) + ", \"processor_frames\": " + n(p.processor_frames) +
         ", \"processor_draws\": " + n(p.processor_draws) + ", \"processor_why\": " + (p.processor_why.empty() ? "null" : escape(p.processor_why)) + ", \"device\": " +
         escape(p.device) + ", \"renderer\": " + escape(p.renderer) + ", \"loop_refused\": " +
         (p.loop_refused.empty() ? "null" : escape(p.loop_refused)) + ", \"typeset_calls\": " + n(p.typeset_calls) + ", \"backend_errors\": " +
         n(p.backend_errors) + ", \"plan_seconds\": " + number(p.plan_seconds) + ", \"job_seconds\": " +
         number(p.job_seconds) + "}, \"master\": {\"out\": " + escape(o.out.string()) + ", \"captions\": " +
         (captions.empty() ? "null" : escape(captions)) + ", \"shots\": " + n(plan->film.shots.size()) + ", \"narrations\": " + n(plan->narrations) + ", \"sounds\": " + n(plan->sounds) +
         ", \"loudness\": " + (track.loudness < -1e8 ? "null" : number(track.loudness)) + ", \"loudness_in\": " +
         (track.loudness_in < -1e8 ? "null" : number(track.loudness_in)) + ", \"gain_db\": " + number(track.gain_db) +
         ", \"limited_db\": " + number(track.limited_db) + ", \"lowered\": [" + lowered + "]" + ", \"sound_kept\": " + (track.kept ? "true" : "false") +
         ", \"mix_seconds\": " + number(track.seconds) + ", \"join_seconds\": " + number(join_seconds) + (o.hold ? ", \"held_seconds\": " + number(word.waited) : "") + "}}")
            .c_str());
  } else if (ok) {
    std::printf("%s: %llu frames at %ux%u, %u/%u fps on %s by the %s", o.out.c_str(), (unsigned long long)plan->frames, p.width,
                p.height, p.rate.num, p.rate.den, p.device.c_str(), p.renderer == "loop" ? "frame loop" : p.renderer == "both" ? "frame loop and the present renderer" : "present renderer");
    if (p.kept) std::printf(" (%llu from chunks encoded before)", (unsigned long long)p.kept);
    if (sound)
      std::printf("; %zu narration(s) at %s LUFS", plan->narrations,
                  track.loudness < -1e8 ? "no" : number(std::round(track.loudness * 10) / 10).c_str());
    if (!captions.empty()) std::printf("; captions in %s", captions.c_str());
    std::printf("\n");
  }
  std::fflush(stdout);
  return ok;
}

}  // namespace palladion::daemon::cli
