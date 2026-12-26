#include "alone.h"

#include <algorithm>
#include <cstdio>
#include <deque>
#include <filesystem>
#include <map>
#include <optional>

#include "job_io.h"
#include "palladion/daemon/jobs/schema_id.h"
#include "palladion/media/small.h"

namespace palladion::daemon::cli {

using namespace io;

namespace {
constexpr std::size_t kMost = 20;  // of a video: more are one cause's, or a flicker that is meant
}

std::vector<lint::Alone> alone_in(const Film& film, const std::vector<Picture>& pictures) {
  struct Piece {
    std::int64_t first, count;  // the film's frames
    std::filesystem::path file;
  };
  std::vector<Piece> pieces;
  const std::vector<Film::Part> parts = film.parts();
  std::int64_t frames = 0;
  for (std::size_t s = 0; s < pictures.size() && s < parts.size(); ++s)
    for (const Picture::Chunk& c : pictures[s].chunks) {
      pieces.push_back({parts[s].at + c.first, c.count, std::filesystem::path(c.file).parent_path() / media::SmallFrames::kFile});
      frames = std::max(frames, pieces.back().first + c.count);
    }
  // Read as they are asked for. What is asked goes forward but for a few frames, so the pieces before those are let go.
  struct Open {
    std::int64_t first = 0, count = 0;
    std::optional<media::SmallFrames> small;
  };
  std::deque<Open> open;
  std::size_t next = 0;
  lint::SmallFilm small;
  small.frames = frames;
  // The first that is known says how large they all are: a video's pictures have one size.
  for (const Piece& p : pieces)
    if (const auto first = media::SmallFrames::read(p.file)) {
      small.across = first->width(), small.down = first->height();
      small.width = pictures[0].width, small.height = pictures[0].height;
      break;
    }
  small.frame = [&](std::int64_t n) -> std::span<const std::uint8_t> {
    while (next < pieces.size() && pieces[next].first <= n) {
      const Piece& p = pieces[next++];
      open.push_back({p.first, p.count, media::SmallFrames::read(p.file)});
    }
    while (!open.empty() && open.front().first + open.front().count < n - 2) open.pop_front();
    for (const Open& o : open)
      if (n >= o.first && n < o.first + o.count && o.small && o.small->frames() == o.count && o.small->width() == small.across &&
          o.small->height() == small.down)
        return (*o.small)[n - o.first];
    return {};
  };
  return small.across ? lint::frames_alone(small) : std::vector<lint::Alone>();
}

std::vector<std::string> whose_alone(Client& client, const Film& film, bool one, media::Rate rate, const std::vector<lint::Alone>& alone) {
  std::vector<std::string> out;
  const std::vector<Film::Part> parts = film.parts();
  struct Asked {
    std::int64_t frame;
    std::string beside;
    const lint::Alone* a;
  };
  std::map<std::size_t, std::vector<Asked>> by_shot;
  std::size_t told = 0;
  for (const lint::Alone& a : alone) {
    if (++told > kMost) break;
    const auto part = std::ranges::find_if(parts, [&](const Film::Part& p) { return a.frame >= p.at && a.frame < p.at + p.frames; });
    if (part == parts.end()) continue;
    const std::int64_t in = a.frame - part->at;
    if (part->passage) {
      const Film::Mixed m = film.mixed(film.passages[part->index])[std::size_t(in)];
      by_shot[m.shot].push_back({m.frame, film.called(film.passages[part->index]), &a});
    } else {
      const Film::Shot& s = film.shots[part->index];
      const std::int64_t frame = a.frame - s.clock();
      // What stands on the frame's other side, where that is no frame of this shot alone.
      std::string beside;
      for (const bool ahead : {false, true})
        if (in == (ahead ? part->frames - 1 : 0) && part != (ahead ? parts.end() - 1 : parts.begin())) {
          const Film::Part& other = ahead ? part[1] : part[-1];
          beside = other.passage ? film.called(film.passages[other.index]) : "a cut";
        }
      by_shot[part->index].push_back({frame, beside, &a});
    }
  }
  const auto at = [&](std::int64_t frame) {
    char b[64];
    std::snprintf(b, sizeof b, "frame %lld (%.2f s)", static_cast<long long>(frame), double(frame) * rate.den / rate.num);
    return std::string(b);
  };
  for (const auto& [shot, frames] : by_shot) {
    const Film::Shot& s = film.shots[shot];
    flatbuffers::FlatBufferBuilder b;
    std::vector<flatbuffers::Offset<W::AloneFrame>> asked;
    for (const Asked& f : frames) {
      const W::AloneArea area(float(f.a->left), float(f.a->top), float(f.a->right), float(f.a->bottom));
      const std::string called = at(f.a->frame) + (one ? "" : " of the film, " + at(f.frame) + " of \"" + s.name + "\"");
      asked.push_back(W::CreateAloneFrameDirect(b, f.frame, f.beside.c_str(), &area, called.c_str()));
    }
    b.Finish(W::CreateLintRequestDirect(b, jobs::kJobsSchemaId, s.package.c_str(), s.package_hash.c_str(), &asked));
    const Reply reply = client.call("lint", bytes(b));
    const auto* r = reply_as<W::LintReply>(reply);
    if (r->outcome() && r->outcome()->diagnostics())
      for (const auto* d : *r->outcome()->diagnostics()) out.push_back(d->str());
  }
  if (alone.size() > kMost)
    std::fprintf(stderr, "palladion: %zu more frames of the video stand alone\n", alone.size() - kMost);
  return out;
}

}  // namespace palladion::daemon::cli
