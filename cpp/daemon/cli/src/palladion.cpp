// palladion: the native command line (C1 FD14; owner K9). A client of palladiond for everything
// that starts from a .pldn, with no Python; it never renders in process (the daemon owns the
// device, the pipelines and the caches, and one rendering executable keeps FD6's build id true).
//
//   palladion render <package> [--preset NAME] [--size WxH] [LOOK] [BLUR] [LIGHT] [--out DIR] [--frames LIST]
//                    [--no-reuse] [--entity] [--no-cache]
//   palladion sheet  <package> [--preset NAME] [--size WxH] [LOOK] [BLUR] [LIGHT] [--out PNG] [--frames LIST] [--cells N]
//                    [--no-cache]
//   palladion master <package> [--preset NAME] [--size WxH] [LOOK] [BLUR] [LIGHT] [--out FILE] [--sink hardware|x264|readback]
//                    [--bits 8|10] [--output-transform NAME] [--loudness LUFS] [--no-cache] [--cache-write] [--json]
//                    [--project DIR] [--package-hash HEX] [--build-id HEX]
//                    [--chunks DIR ...] [--accept-build HEX ...]
//   palladion chunks <package> --out DIR [--frame-range A:B] [--preset NAME] [--size WxH] [LOOK] [BLUR] [LIGHT]
//                    [--sink hardware|x264|readback] [--bits 8|10] [--output-transform NAME] [--no-cache] [--cache-write]
//                    [--package-hash HEX]
//   palladion frame  <package> --preset NAME [--size WxH] [LOOK] [BLUR] [LIGHT] --frame DESCRIPTOR --png PATH [--no-cache]
//   palladion keys   <package> --preset NAME [--size WxH] [LOOK] [BLUR] [LIGHT] --frames FILE
//   palladion lint   <package>
//   palladion storyboard <package> [--every SECONDS] [--preset NAME] [--size WxH] [LOOK] [BLUR] [LIGHT] [--out DIR] [--no-cache]
//   palladion dump   <package> [--out FILE] [--frames LIST]
//   palladion blobs  <package>
//   palladion pick   <package> --frame N --at X,Y [--at X,Y ...] [--preset NAME] [--size WxH] [LOOK] [BLUR] [LIGHT]
//   palladion preview <script> [--at SECONDS] [--no-sheet] [the script's other flags]
//   palladion blob-root
//   palladion daemon start|stop|status [--wait SECONDS]
//
// BLUR is [--shutter-angle DEGREES] [--shutter-steps N] [--moving-places NAME]. --shutter-angle draws motion blur of that shutter length, 1 to
// 360 degrees: 180 is a film camera's, 360 the whole frame. --shutter-steps, 1 to 8, asks for plain steps instead, for
// whoever wants a certain number of them: over the angle, or over 180 degrees with none given. One step is no blur. With
// neither, master and chunks of a finished preset (master-1080p, master-4k) draw the frames that have 3D in them with 180
// degrees, what lies over the 3D included, where the frame loop draws them; on a Mac each is then the mean of eight pictures, and a
// video with a frame that has no room for them is drawn sharp as a whole and says so. All else is sharp. --moving-places says
// where the edges of what moves in 3D are developed place by place (preset.fbs, MovingPlaces).
//
// LIGHT is [--light quick|plain|full] or [--light all [--light-grain CODES] [--light-samples N]]. quick leaves out what polished surfaces
// mirror of the things beside them: metal and gloss then show the sky, the lamps and the light's mean at their place, as on a Mac.
// And it lays planes that go through one another out of focus or in motion by fewer looks a pixel. plain is a Mac's: 3D in one pass
// (cpp/render/view3d/.../plain.h). The two are for looks while working; their frames and chunks are never full's. full is what is drawn where nothing is said.
//
// --light all draws 3D with all of its light: every way that light takes
// from surface to surface is followed to its end, by samples that go where the picture still has grain, until no place of it but one in a
// thousand is off by more than CODES of 255: 2 where nothing is said, which an eye doesn't find in a still. A picture takes seconds to
// minutes; half the grain takes four times as long. With --light-samples it ends after N samples a pixel in the mean, however much
// grain is left, or with both at whichever comes first. Fill lights, which stand for that light, are left out. A frame that
// shows what isn't followed yet is refused by name (ALL_LIGHT_UNSUPPORTED). For render, frame, sheet,
// storyboard, master and chunks, by the frame loop on Linux with a GPU that traces rays; a video takes as long as its pictures.
//
// render writes raw frames to DIR/frames/ and DIR/frames.json (default <package>.render/).
// Each entry of frames.json names its frame, file, frame_key, render_key and BLAKE3 (with "same_as" for a
// frame that is another's file), and, when no frame can come from the cache (--no-cache, or --entity),
// "tier1": whether the frame ran the 3D pass, as in frame's JSON.
// sheet writes a PNG of stills, twelve or --cells, spread evenly over the scene. With --frames, each
// has its number, frame and time under it: a run A-B gives even ones from A to B, all of a run no
// longer than that, and any other list its own frames.
// storyboard (--every: a picture each that many seconds, not the settled ones) writes DIR/<stem>.storyboard.md and, twelve cells a page, <stem>.storyboard.<page>.png
// (default DIR: the package's): every picture the scene settles into, its texts and its actions.
// master writes the finished video (master.h; default scene.mp4 for scene.pldn from the hardware sink, scene.mkv from the
// readback sink, lossless) and FILE.json listing each frame's render key, with the package's narration
// mixed in at -14 LUFS (or --loudness), and its captions beside it when the narration has words
// (scene.vtt for scene.mp4, scene.mkv.vtt for scene.mkv). It needs the package's narration in the blob store. --json prints
// what it did as one JSON object; --project names the project whose cache it uses (default: the
// package's); --package-hash refuses a file that holds another package than the caller built, and
// --build-id a palladiond of another build. --hold makes everything and gives the files their names only at the line
// "publish" on standard input, which stays open; at any other, or at its end before that, the run stops and an earlier
// video stays (master.h). What it says on standard error may wait for its end, but for the lines that begin with "note"
// and a tab: why it takes long.
// Both take a film as well (cpp/daemon/cli/film.h), a list of packages: one video, its frames counted from the first
// shot's first, its sound mixed once.
// --sink x264, on a Mac: a quick preview. H.264 of 8 bits by x264 on the processor, for scenes that are drawn faster than the
// Mac's one hardware encoder codes them, as flat 2D mostly is. The hardware's HEVC looks better for its bytes. The frame
// loop draws it, and what that refuses fails.
// --bits: of the video's samples. 10 (HEVC Main 10) shows slow gradients without bands, on players that know it, and is
// drawn so by the frame loop alone. Without the option a hardware video of preset master-1080p or master-4k has 10, and
// every other one 8. What the loop refuses then has the present renderer's pictures of 8 bits in a stream of 10; on a Mac,
// where that one writes streams of 8 alone, the video has 8. TEN_BITS_REFUSED says why one of 10 became one of 8, and --json's "bits" what it has. Asked for by name, 10 bits
// are the loop's or fail.
// --output-transform: what the video's samples are, and its tags with them: sRGB (the default), Rec.709 (gamma 2.4, for
// whoever is told to deliver that), "Display P3" or PQ (HDR10: graphics white at 203 nits, the peak at 1,000). All but sRGB
// have 10 bits, come from the hardware sink and are the frame loop's or fail. The picture is the same one in each but for
// 3D light on PQ: from a middle grey up its looks open to the display's peak (docs/doperpowers/specs/2026-12-25-c4-film-look.md).
// The frame loop draws master's video, or the present renderer where the loop does not (FRAME_LOOP_REFUSED says why, and
// --json's "renderer" who drew); $PALLADION_FRAME_PATH=loop or =present names one, and chunks goes by the same rule
// (ipc/frame_path.h). --cache-write asks for the present one, whose frame cache it fills.
// frame, sheet, storyboard and pick go by that rule too, and leave the present renderer's keys and cache to render and keys: the
// render_key that frame prints is the loop's, and keys gives the same with PALLADION_FRAME_PATH=loop alone, or for a package
// with something that only the loop draws (a gradient, a group that shows as one, ...), whose render and keys are its too.
// chunks is a worker's half of master: it encodes into DIR the chunks of the video that start in
// frames A to B - 1 (default: all), so ranges that meet cover every chunk once wherever they are
// cut, a film's passage being whole that range's which has its first frame, and prints {"chunks", "made", "frames", "drawn", "seconds", "package_hash", "renderer", "bits"}. It keeps no
// state but DIR: run again, it makes what is missing there. master --chunks DIR joins what workers
// made, given the same package, preset, size, look, shutter, sink, bits and output, and encodes only what no DIR has. A chunk of
// another backend, shader pack or colour configuration is refused, and one of another engine build
// unless --accept-build names it, which says that build's shaders are this one's (nothing else tells).
// frame renders one frame, by its index, to a PNG and prints {"frame", "index", "png",
// "frame_key", "render_key", "render_epoch", "preset_key", "source", "tier1", "renderer"};
// DESCRIPTOR is an index or a descriptor of the index form {"v": 1, "frame": N} (an anchor is resolved by keys,
// whose row gives its index; no command renders by anchor).
// LOOK is [--look NAME] [--edges NAME]. --edges says how the edges of solids are drawn where a frame is sharp (jobs.fbs).
// --look draws 3D light by this look, whatever the package or its film states: film, vivid or soft
// (palladion/ir/look.h). Flat 2D colours are the same bytes in all of them.
// --no-cache: the job neither reads nor writes the frame cache under the cache root (FD14), nor
// master the chunk store beside it, <cache root>/chunks, which holds at most 8 GB
// ($PALLADION_CHUNK_STORE_GB).
// keys prints {"render_epoch", "preset_key", "frames": [{"frame": <descriptor>, "index",
// "within", "frame_key", "render_key"}]} and renders nothing; FILE holds a JSON array of frame
// descriptors, each exactly one of {"v": 1, "frame": <index on the package's frame grid>} and
// {"v": 1, "anchor": "<asset id>", "edge": "start"|"end", "offset": <integer, 0 when absent>}
// (fields are added, never changed). An anchor names a generated clip by its key, and its index
// is the clip's solved start or end plus the offset over the half-open span [start, end): so
// (start, -1) is the frame before the clip, (end, -1) its last frame and (end, 0) the frame
// after it. `index` is the frame the descriptor resolves to, and `within` the keys of the
// generated clips whose span holds it. An unknown anchor or an index off the grid fails the job
// (FRAME_UNRESOLVED); nothing is clamped.
// blobs prints {"store", "blobs": [{"id", "size", "role", "present", "stored"}]}: every blob
// the package names, looked up in the blob store. LIST is frames and ranges: 0,5,10-20.
// Every command takes --blob-root DIR, the blob store (default: C6's, default_blob_root());
// blob-root prints the root a command would send, and starts no daemon.
// pick renders frame N with the entity buffer and prints, per output pixel X,Y (from the
// top-left), what drew it at the frame's opening, whatever BLUR: {"frame", "width", "height", "picked": [{"x", "y", "entity", "node",
// "node_id", "type", "key", "sub_element", "file", "line"}]}; entity 0 (node -1) is background.
//
// Exit status: 0 done; 1 a job reported an error; 2 a usage error; 3 the daemon could not be
// reached or lost the job (the message, the client's own, names the socket, the build id and
// what recovers it).
#include <signal.h>
#include <unistd.h>

#include <chrono>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

#include <flatbuffers/flatbuffers.h>

#include "args.h"
#include "chunks.h"
#include "job_io.h"
#include "json.h"
#include "master.h"
#include "preview.h"
#include "palladion/daemon/cli/client.h"
#include "palladion/daemon/ipc/frame_path.h"
#include "palladion/ir/look.h"
#include "palladion/ir/output_transform.h"
#include "palladion/daemon/jobs/schema_id.h"
#include "palladion/daemon/jobs/wire/jobs_generated.h"
#include "palladion/media/store.h"

namespace cli = palladion::daemon::cli;
namespace W = palladion::daemon::jobs::wire;
namespace fs = std::filesystem;

namespace {

using namespace cli::io;

constexpr int kOk = 0, kError = 1, kUsage = 2, kDaemon = 3;

const char* kUsageText =
    "usage: palladion render <package> [--preset NAME] [--size WxH] [LOOK] [BLUR] [LIGHT] [--out DIR] [--frames LIST] [--no-reuse] "
    "[--entity] [--no-cache]\n"
    "       palladion sheet  <package> [--preset NAME] [--size WxH] [LOOK] [BLUR] [LIGHT] [--out PNG] [--frames LIST] [--cells N] [--no-cache]\n"
    "       palladion master <package|film> [--preset NAME] [--size WxH] [LOOK] [BLUR] [LIGHT] [--out FILE] [--sink hardware|x264|readback] "
    "[--bits 8|10] [--output-transform NAME] [--loudness LUFS] [--no-cache] [--cache-write] [--json] [--hold] [--project DIR] [--package-hash HEX] [--build-id HEX] "
    "[--chunks DIR ...] [--accept-build HEX ...]\n"
    "       palladion chunks <package|film> --out DIR [--frame-range A:B] [--preset NAME] [--size WxH] [LOOK] [BLUR] [LIGHT] "
    "[--sink hardware|x264|readback] [--bits 8|10] [--output-transform NAME] [--no-cache] [--cache-write] [--package-hash HEX]\n"
    "       palladion frame  <package> --preset NAME [--size WxH] [LOOK] [BLUR] [LIGHT] --frame DESCRIPTOR --png PATH [--no-cache]\n"
    "       palladion keys   <package> --preset NAME [--size WxH] [LOOK] [BLUR] [LIGHT] --frames FILE\n"
    "       palladion lint   <package>\n"
    "       palladion storyboard <package> [--every SECONDS] [--preset NAME] [--size WxH] [LOOK] [BLUR] [LIGHT] [--out DIR] [--no-cache]\n"
    "       palladion dump   <package> [--out FILE] [--frames LIST]\n"
    "       palladion blobs  <package>\n"
    "       palladion pick   <package> --frame N --at X,Y [--at X,Y ...] [--preset NAME] [--size WxH] [LOOK] [BLUR] [LIGHT]\n"
    "       palladion preview <script> [--at SECONDS] [--no-sheet] [the script's other flags]\n"
    "       palladion blob-root\n"
    "       palladion daemon start|stop|status [--wait SECONDS]\n"
    "LOOK:  [--look film|vivid|soft] how 3D light becomes colour (default: each scene's own); flat 2D colours are the same in all\n"
    "       [--edges samples|areas|every] the edges of solids where a frame is sharp: by four samples a pixel (the default), by how\n"
    "       much of the pixel each surface has where the edge can be seen, or so at every edge (slower); on Linux\n"
    "BLUR:  [--shutter-angle DEGREES] motion blur of that shutter length, 1 to 360 (360: the whole frame)\n"
    "       [--shutter-steps N] plain steps, 1 to 8, for a certain number of them (over 180 degrees without an angle);\n"
    "       1: no blur. With neither, frames with 3D or a layer in the world have 180 degrees in a video of a master preset, no others\n"
    "       (on a Mac each as the mean of 8 pictures, about nine times a sharp one's time)\n"
    "       [--moving-places resting|full|none] whether the pixel at a bright edge in 3D is developed place by place: only where it\n"
    "       moves by little (the default), everywhere (smoother streaks for finals, slower), or not at all\n"
    "LIGHT: [--light quick|plain|full] quick: metal and gloss mirror none of the things beside them, and planes that meet out of focus do so less finely, for looks while working (default: full)\n"
    "  plain, on a Mac: 3D in one pass, several times as fast, for previews of simple 3D: one sun casts a shadow, of one softness, and nothing else does;\n"
    "  nothing is darker where things stand close, metal mirrors the sky and the lamps alone, no motion blur, and no glow or grain\n"
    "       [--light all [--light-grain CODES] [--light-samples N]] 3D with every way of its light followed to its end, until no\n"
    "       place is off by more than CODES of 255 (2) or a pixel has N samples: seconds to minutes a picture, on Linux with a GPU that\n"
    "       traces rays; not for encode, lint and pick\n";

struct Usage : std::runtime_error {
  using std::runtime_error::runtime_error;
};

struct Args {
  std::string command, sub;
  fs::path package, out, frames_file, blob_root, png;
  std::string preset = "preview", look, frames, sink = "hardware", descriptor;
  bool cache = true;
  bool cache_write = false;  // master, chunks: also write the frame cache (they read it whenever on)
  std::uint32_t width = 0, height = 0, cells = 12;
  std::uint32_t bits = 0;  // master, chunks; 0: the preset's
  std::string output_transform;  // master, chunks; empty: sRGB
  std::uint32_t shutter_angle = 0, shutter_steps = 0;  // 0: not given
  std::string moving_places;  // empty: the preset's
  std::string edges;          // empty: by samples (jobs.fbs)
  cli::args::Light light;
  bool all_light = false;
  bool reuse = true, entity = false, preset_given = false;
  double wait = 10;
  double every = 0;  // storyboard; 0: the frames the scene settles into
  std::int64_t frame = -1;
  std::vector<std::uint32_t> at;  // x, y pairs
  fs::path project;               // master
  std::string expected_hash;      // master
  std::string expected_build;     // master
  double loudness = -14;          // master
  bool json = false;              // master
  bool hold = false;              // master
  std::vector<fs::path> chunk_dirs;          // master
  std::vector<std::string> accepted_builds;  // master
  std::optional<std::pair<std::int64_t, std::int64_t>> range;  // chunks
};

std::uint32_t positive(const std::string& s, const std::string& what) {
  const std::optional<std::int64_t> v = cli::args::whole(s);
  if (v && *v > 0 && *v < (1L << 20)) return std::uint32_t(*v);
  throw Usage(what + " takes a positive number, got " + s);
}

std::uint32_t up_to(std::int64_t most, const std::string& s, const std::string& what) {
  const std::optional<std::int64_t> v = cli::args::whole(s);
  if (v && *v > 0 && *v <= most) return std::uint32_t(*v);
  throw Usage(what + " takes a whole number from 1 to " + std::to_string(most) + ", got " + s);
}

Args parse(int argc, char** argv) {
  Args a;
  std::vector<std::string> pos;
  for (int i = 1; i < argc; ++i) {
    const std::string s = argv[i];
    auto value = [&]() -> std::string {
      if (i + 1 >= argc) throw Usage(s + " needs a value");
      return argv[++i];
    };
    if (s == "--preset") a.preset = value(), a.preset_given = true;
    else if (s == "--look") {
      a.look = value();
      if (palladion::ir::look_view_transform(a.look).empty())
        throw Usage("--look takes one of " + std::string(palladion::ir::kLookNames) + ", got " + a.look);
    }
    else if (s == "--no-cache") a.cache = false;
    else if (s == "--cache-write") a.cache_write = true;
    else if (s == "--png") a.png = value();
    else if (s == "--project") a.project = fs::absolute(value()).lexically_normal();
    else if (s == "--package-hash") a.expected_hash = value();
    else if (s == "--build-id") a.expected_build = value();
    else if (s == "--json") a.json = true;
    else if (s == "--hold") a.hold = true;
    else if (s == "--chunks") a.chunk_dirs.push_back(fs::absolute(value()).lexically_normal());
    else if (s == "--accept-build") a.accepted_builds.push_back(value());
    else if (s == "--frame-range") {
      const std::string v = value();
      const auto colon = v.find(':');
      const auto from = cli::args::whole(v.substr(0, colon)),
                 to = colon == std::string::npos ? std::nullopt : cli::args::whole(v.substr(colon + 1));
      if (!from || !to || *from >= *to) throw Usage("--frame-range takes A:B, the frames from A to B - 1, got " + v);
      a.range = {*from, *to};
    }
    else if (s == "--loudness") {
      const std::string v = value();
      char* end = nullptr;
      a.loudness = std::strtod(v.c_str(), &end);
      if (v.empty() || *end || !(a.loudness >= -40 && a.loudness <= -5))
        throw Usage("--loudness takes LUFS from -40 to -5, got " + v);
    }
    else if (s == "--sink") {
      a.sink = value();
      if (a.sink != "hardware" && a.sink != "x264" && a.sink != "readback") throw Usage("--sink takes hardware, x264 or readback, got " + a.sink);
    }
    else if (s == "--bits") {
      const std::string v = value();
      if (v != "8" && v != "10") throw Usage("--bits takes 8 or 10, got " + v);
      a.bits = v == "10" ? 10 : 8;
    }
    else if (s == "--output-transform") {
      a.output_transform = value();
      if (!palladion::ir::output_transform_of(a.output_transform))
        throw Usage("--output-transform takes one of " + std::string(palladion::ir::kOutputTransformNames) + ", got " + a.output_transform);
    }
    else if (s == "--size") {
      const std::string v = value();
      const auto x = v.find('x');
      if (x == std::string::npos) throw Usage("--size takes WxH, got " + v);
      a.width = positive(v.substr(0, x), "--size");
      a.height = positive(v.substr(x + 1), "--size");
    } else if (s == "--shutter-angle") a.shutter_angle = up_to(360, value(), s);
    else if (s == "--shutter-steps") a.shutter_steps = up_to(8, value(), s);
    else if (s == "--moving-places") {
      a.moving_places = value();
      if (!palladion::ir::moving_places_of(a.moving_places))
        throw Usage("--moving-places takes one of " + std::string(palladion::ir::kMovingPlacesNames) + ", got " + a.moving_places);
    } else if (s == "--edges") {
      a.edges = value();
      if (!palladion::ir::edges_of(a.edges)) throw Usage("--edges takes one of " + std::string(palladion::ir::kEdgesNames) + ", got " + a.edges);
    } else if (s == "--light") {
      const std::string v = value();
      if (v != "all" && v != "quick" && v != "plain" && v != "full") throw Usage("--light takes all, quick, plain or full, got " + v);
      a.all_light = v == "all", a.light.name = a.all_light ? "" : v;
    } else if (s == "--light-samples") a.light.samples = up_to(1 << 16, value(), s);
    else if (s == "--light-grain") {
      const std::string v = value();
      char* end = nullptr;
      a.light.grain = std::strtof(v.c_str(), &end);
      if (*end || !(a.light.grain >= .1f && a.light.grain <= 255)) throw Usage("--light-grain takes .1 to 255 codes, got " + v);
    }
    else if (s == "--out") a.out = value();
    else if (s == "--blob-root") a.blob_root = value();
    else if (s == "--frame") {
      a.descriptor = value();
    } else if (s == "--at") {
      const std::string v = value();
      const auto p = cli::args::point(v);
      if (!p) throw Usage("--at takes a pixel X,Y (whole numbers), got " + v);
      a.at.push_back(p->first);
      a.at.push_back(p->second);
    }
    else if (s == "--frames") a.frames = value();
    else if (s == "--cells") a.cells = positive(value(), "--cells");
    else if (s == "--no-reuse") a.reuse = false;
    else if (s == "--entity") a.entity = true;
    else if (s == "--wait") {
      const std::string v = value();
      const std::optional<double> w = cli::args::seconds(v);
      if (!w) throw Usage("--wait takes a non-negative number of seconds, got " + v);
      a.wait = *w;
    } else if (s == "--every") {
      const std::string v = value();
      const std::optional<double> w = cli::args::seconds(v);
      if (!w || !(*w >= 0.1)) throw Usage("--every takes a number of seconds, 0.1 or more, got " + v);
      a.every = *w;
    } else if (s == "-h" || s == "--help") throw Usage("");
    else if (s.rfind("--", 0) == 0) throw Usage("unknown option " + s);
    else pos.push_back(s);
  }
  if (pos.empty()) throw Usage("");
  a.command = pos[0];
  if (!a.descriptor.empty()) {
    // pick takes a frame number; frame takes an index (a negative one too: the daemon refuses it
    // as off the grid, as keys does) or a descriptor of the index form.
    std::optional<std::int64_t> f =
        a.command == "frame" ? cli::args::integer(a.descriptor) : cli::args::whole(a.descriptor);
    if (!f && a.command == "frame") {
      std::string error;
      const std::optional<cli::json::Value> v = cli::json::parse(a.descriptor, error);
      const std::optional<cli::args::FrameDescriptor> d = v ? cli::args::descriptor(*v) : std::nullopt;
      if (d && !d->frame)
        throw Usage("palladion frame renders by index, and " + a.descriptor +
                    " is an anchor: palladion keys resolves it, and its row's \"index\" is the frame to render");
      if (d) f = d->frame;
      if (!f) throw Usage("--frame takes a frame index or a descriptor {\"v\": 1, \"frame\": <index>}, got " + a.descriptor);
    }
    if (!f) throw Usage("--frame takes a frame number, got " + a.descriptor);
    a.frame = *f;
  }
  if (a.command == "blob-root") {
    if (pos.size() != 1) throw Usage("palladion blob-root takes no argument");
  } else if (a.command == "daemon") {
    if (pos.size() != 2) throw Usage("palladion daemon takes start, stop or status");
    a.sub = pos[1];
  } else if (a.command == "render" || a.command == "sheet" || a.command == "keys" || a.command == "lint" ||
             a.command == "dump" || a.command == "storyboard" || a.command == "blobs" || a.command == "pick" ||
             a.command == "frame" || a.command == "master" || a.command == "chunks") {
    if (pos.size() != 2) throw Usage("palladion " + a.command + " takes one package");
    a.package = fs::absolute(pos[1]).lexically_normal();
  } else {
    throw Usage("unknown command " + a.command);
  }
  if (a.every > 0 && a.command != "storyboard") throw Usage("--every is for palladion storyboard");
  if (a.light.all() && !a.all_light) throw Usage("--light-grain and --light-samples are for --light all");
  if (a.all_light && !a.light.all()) a.light.grain = 2;
  if (const std::string& c = a.command; a.all_light && c != "render" && c != "sheet" && c != "frame" && c != "keys" && c != "storyboard" && c != "master" && c != "chunks")
    throw Usage("--light all is for pictures and videos: palladion render, sheet, frame, keys, storyboard, master and chunks");
  if (a.bits && a.command != "master" && a.command != "chunks") throw Usage("--bits is for palladion master and chunks");
  if (!a.output_transform.empty() && a.command != "master" && a.command != "chunks")
    throw Usage("--output-transform is for palladion master and chunks: every other picture is sRGB");
  if (a.bits == 10 && a.sink != "hardware") throw Usage("--bits 10 is for the hardware sink");
  return a;
}

std::vector<std::int64_t> frame_list(const std::string& text) {
  std::string error;
  std::optional<std::vector<std::int64_t>> out = cli::args::frame_list(text, error);
  if (!out) throw Usage(error);
  return std::move(*out);
}

// The hash of the package a request means (Y8: fixed by the request, not by the file later).
// Empty for a file that is not a built package: the daemon then says what is wrong with it.
std::string package_hash(const Args& a) {
  std::string error;
  return cli::args::package_hash(a.package, error).value_or("");
}

std::string write_json(const cli::json::Value& v);

// The descriptors of a keys request's frames file, in order, each as written and as parsed.
std::vector<std::pair<cli::json::Value, cli::args::FrameDescriptor>> descriptors(const fs::path& file) {
  std::ifstream f(file);
  if (!f) throw Usage("cannot read the frames file " + file.string());
  std::stringstream ss;
  ss << f.rdbuf();
  std::string error;
  std::optional<cli::json::Value> v = cli::json::parse(ss.str(), error);
  if (!v) throw Usage(file.string() + ": " + error);
  if (v->type != cli::json::Value::Type::Array) throw Usage(file.string() + ": a JSON array of frame descriptors");
  std::vector<std::pair<cli::json::Value, cli::args::FrameDescriptor>> out;
  for (std::size_t i = 0; i < v->items.size(); ++i) {
    const std::optional<cli::args::FrameDescriptor> d = cli::args::descriptor(v->items[i]);
    if (!d)
      throw Usage(file.string() + ": descriptor " + std::to_string(i) + ", " + write_json(v->items[i]) +
                  ", is not one of " + cli::args::kDescriptorForms);
    out.emplace_back(v->items[i], *d);
  }
  return out;
}

// A descriptor written back as it was given, with its fields in the order of the file's keys.
std::string write_json(const cli::json::Value& v) {
  using T = cli::json::Value::Type;
  switch (v.type) {
    case T::Null: return "null";
    case T::Bool: return v.boolean ? "true" : "false";
    case T::Number: return v.text;
    case T::String: return escape(v.text);
    case T::Array: {
      std::string o = "[";
      for (std::size_t i = 0; i < v.items.size(); ++i) o += (i ? ", " : "") + write_json(v.items[i]);
      return o + "]";
    }
    case T::Object: {
      std::string o = "{";
      bool first = true;
      for (const auto& [k, x] : v.fields) o += (first ? "" : ", ") + escape(k) + ": " + write_json(x), first = false;
      return o + "}";
    }
  }
  return "null";
}

flatbuffers::Offset<W::RenderSettings> settings(flatbuffers::FlatBufferBuilder& b, const Args& a) {
  return W::CreateRenderSettingsDirect(b, a.preset.c_str(), a.width, a.height, palladion::daemon::ipc::overlay_from_env().c_str(),
                                       a.shutter_angle, a.shutter_steps, a.look.c_str(), nullptr, a.moving_places.c_str(), a.edges.c_str(), a.light.samples, a.light.name.c_str(),
                                       a.light.grain);
}

fs::path project_of(const fs::path& p) {
  for (fs::path d = p.parent_path(); !d.empty(); d = d.parent_path()) {
    if (fs::exists(d / ".git")) return d;
    if (d == d.parent_path()) break;
  }
  return p.parent_path();
}

int render(cli::Client& c, const Args& a) {
  const fs::path out = a.out.empty() ? fs::path(a.package.string() + ".render") : fs::absolute(a.out);
  const std::vector<std::int64_t> frames = a.frames.empty() ? std::vector<std::int64_t>{} : frame_list(a.frames);
  flatbuffers::FlatBufferBuilder b;
  b.Finish(W::CreateRenderRequestDirect(b, palladion::daemon::jobs::kJobsSchemaId, a.package.c_str(), settings(b, a),
                                        out.c_str(), &frames, a.reuse, a.entity, package_hash(a).c_str(), a.cache,
                                        palladion::daemon::ipc::renderer_from_env().c_str()));
  const cli::Reply reply = c.call("render", bytes(b));
  const auto* r = reply_as<W::RenderReply>(reply);
  const bool ok = print_outcome(r->outcome());
  if (ok && r->light_samples() > 0) std::printf("all the light: off by at most %.2f of 255 codes, with up to %.0f samples a pixel\n", r->light_grain(), r->light_samples());
  if (ok)
    std::printf("rendered %llu of %llu frames (%llu reused, %llu cached) at %ux%u on %s into %s; typeset calls %llu, "
                "backend errors %u\n",
                (unsigned long long)r->rendered(), (unsigned long long)r->frames(), (unsigned long long)r->reused(),
                (unsigned long long)r->cached(),
                r->width(), r->height(), r->device() ? r->device()->c_str() : "", out.c_str(),
                (unsigned long long)r->typeset_calls(), r->backend_errors());
  return ok && r->backend_errors() == 0 ? kOk : kError;
}

int sheet(cli::Client& c, const Args& a) {
  const fs::path out = a.out.empty() ? fs::path(a.package.string() + ".sheet.png") : fs::absolute(a.out);
  const std::vector<std::int64_t> frames = a.frames.empty() ? std::vector<std::int64_t>{} : frame_list(a.frames);
  const bool run = !frames.empty() && a.frames.find(',') == std::string::npos;  // A-B, or one frame
  flatbuffers::FlatBufferBuilder b;
  b.Finish(W::CreateSheetRequestDirect(b, palladion::daemon::jobs::kJobsSchemaId, a.package.c_str(), settings(b, a),
                                       out.c_str(), a.cells, 4, 480, package_hash(a).c_str(), a.cache,
                                       run || frames.empty() ? nullptr : &frames, !frames.empty(), 1,
                                       run ? frames.front() : 0, run ? frames.back() : -1, nullptr,
                                       palladion::daemon::ipc::renderer_from_env().c_str()));
  const cli::Reply reply = c.call("sheet", bytes(b));
  const auto* r = reply_as<W::SheetReply>(reply);
  const bool ok = print_outcome(r->outcome());
  if (ok) std::printf("%s\n", out.c_str());
  return ok && r->backend_errors() == 0 ? kOk : kError;
}

int keys(cli::Client& c, const Args& a) {
  if (!a.preset_given) throw Usage("palladion keys needs --preset");
  if (a.frames.empty()) throw Usage("palladion keys needs --frames FILE");
  const auto ds = descriptors(a.frames);
  if (ds.empty()) {
    std::printf("{\"render_epoch\": null, \"preset_key\": null, \"frames\": []}\n");
    return kOk;
  }
  // Passed through as given: the daemon resolves both forms (eval::frame_of).
  flatbuffers::FlatBufferBuilder b;
  std::vector<flatbuffers::Offset<W::FrameDescriptor>> frames;
  for (const auto& [_, d] : ds)
    frames.push_back(d.frame ? W::CreateFrameDescriptor(b, *d.frame)
                             : W::CreateFrameDescriptor(b, 0, b.CreateString(d.anchor),  // its length: a NUL is kept
                                                        d.end ? W::FrameEdge::End : W::FrameEdge::Start, d.offset));
  b.Finish(W::CreateKeysRequestDirect(b, palladion::daemon::jobs::kJobsSchemaId, a.package.c_str(), settings(b, a),
                                      &frames, package_hash(a).c_str(), palladion::daemon::ipc::renderer_from_env().c_str()));
  const cli::Reply reply = c.call("keys", bytes(b));
  const auto* r = reply_as<W::KeysReply>(reply);
  if (!print_outcome(r->outcome())) return kError;
  if (!r->frames() || !r->frame_keys() || !r->render_keys() || !r->within() || r->frames()->size() != ds.size() ||
      r->frame_keys()->size() != ds.size() || r->render_keys()->size() != ds.size() || r->within()->size() != ds.size())
    throw cli::DaemonError("the keys reply does not hold one key per frame");
  std::string o = "{\"render_epoch\": " + escape(r->render_epoch()->str()) + ", \"preset_key\": " +
                  escape(r->preset_key()->str()) + ", \"frames\": [";
  for (std::size_t i = 0; i < ds.size(); ++i) {
    std::string within = "[";
    if (const auto* keys = r->within()->Get(std::uint32_t(i))->keys())
      for (std::uint32_t k = 0; k < keys->size(); ++k) within += (k ? ", " : "") + escape(keys->Get(k)->str());
    o += std::string(i ? ", " : "") + "{\"frame\": " + write_json(ds[i].first) + ", \"index\": " +
         std::to_string(r->frames()->Get(std::uint32_t(i))) + ", \"within\": " + within + "], \"frame_key\": " +
         escape(r->frame_keys()->Get(std::uint32_t(i))->str()) + ", \"render_key\": " +
         escape(r->render_keys()->Get(std::uint32_t(i))->str()) + "}";
  }
  std::printf("%s]}\n", o.c_str());
  return kOk;
}

// scene.pldn's and scene.film.json's video is scene.mp4.
fs::path video_name(const fs::path& package) {
  const fs::path stem = package.stem();
  return stem.extension() == ".film" ? stem.stem() : stem;
}

int chunks(cli::Client& c, const Args& a, const fs::path& cache_root) {
  if (a.out.empty()) throw Usage("palladion chunks needs --out DIR");
  const auto start = std::chrono::steady_clock::now();
  cli::PictureOptions o;
  cli::Film shown;  // or a package, as its one shot
  std::string what;  // the JSON's word for what was encoded
  {
    std::ifstream in(a.package, std::ios::binary);
    char open[64];
    in.read(open, sizeof open);
    if (cli::looks_like_film({open, std::size_t(in.gcount())})) {
      in.clear(), in.seekg(0);
      std::string error;
      std::optional<cli::Film> film =
          cli::parse_film(std::string(std::istreambuf_iterator<char>(in), {}), a.package.parent_path(), error);
      if (!film || !a.expected_hash.empty()) {
        std::fprintf(stderr, "palladion: %s: %s\n", a.package.c_str(),
                     film ? "--package-hash is a package's, and this is a film" : error.c_str());
        return kError;
      }
      shown = *std::move(film);
      what = "\"shots\": " + std::to_string(shown.shots.size());
    } else {
      shown.shots.push_back({.name = "", .package = a.package, .package_hash = a.expected_hash.empty() ? package_hash(a) : a.expected_hash});
      what = "\"package_hash\": " + escape(shown.shots[0].package_hash);
    }
  }
  o.preset = a.preset, o.look = a.look, o.sink = a.sink, o.width = a.width, o.height = a.height;
  o.shutter_angle = a.shutter_angle, o.shutter_steps = a.shutter_steps, o.bits = a.bits;
  o.output_transform = a.output_transform, o.moving_places = a.moving_places, o.edges = a.edges, o.light = a.light;
  o.cache = a.cache, o.cache_write = a.cache_write;
  if (a.cache) o.store = cache_root / "chunks";
  o.out = fs::absolute(a.out).lexically_normal();
  o.range = a.range;
  std::error_code ec;
  fs::create_directories(o.out, ec);
  if (ec) {
    std::fprintf(stderr, "palladion: cannot create %s: %s\n", o.out.c_str(), ec.message().c_str());
    return kError;
  }
  std::optional<std::vector<cli::Picture>> pictures;
  try {
    pictures = cli::make_pictures(c, o, shown);
  } catch (...) {
    if (a.cache) palladion::media::boundStore(o.store, palladion::media::storeBound());
    throw;
  }
  if (a.cache) palladion::media::boundStore(o.store, palladion::media::storeBound());
  if (!pictures) return kError;
  const cli::Picture p = cli::together(*pictures);
  std::uint64_t made = 0, frames = 0;
  for (const cli::Picture::Chunk& k : p.chunks) made += k.made, frames += std::uint64_t(k.count);
  std::printf("{\"chunks\": %zu, \"made\": %llu, \"frames\": %llu, \"drawn\": %llu, \"seconds\": %.3f, %s, \"renderer\": %s, \"bits\": %u, \"blur_steps\": %u, \"blur_refused\": %s}\n",
              p.chunks.size(), (unsigned long long)made, (unsigned long long)frames, (unsigned long long)p.rendered,
              std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count(), what.c_str(),
              escape(p.renderer).c_str(), p.bits, p.blur_steps, p.blur_refused.empty() ? "null" : escape(p.blur_refused).c_str());
  return kOk;
}

int frame(cli::Client& c, const Args& a) {
  if (!a.preset_given) throw Usage("palladion frame needs --preset");
  if (a.descriptor.empty()) throw Usage("palladion frame needs --frame DESCRIPTOR");
  if (a.png.empty()) throw Usage("palladion frame needs --png PATH");
  const fs::path out = fs::absolute(a.png);
  flatbuffers::FlatBufferBuilder b;
  b.Finish(W::CreateFrameRequestDirect(b, palladion::daemon::jobs::kJobsSchemaId, a.package.c_str(),
                                       package_hash(a).c_str(), settings(b, a), a.frame, out.c_str(), a.cache,
                                       palladion::daemon::ipc::renderer_from_env().c_str()));
  const cli::Reply reply = c.call("frame", bytes(b));
  const auto* r = reply_as<W::FrameReply>(reply);
  if (!print_outcome(r->outcome())) return kError;
  auto str = [](const flatbuffers::String* s) { return escape(s ? s->str() : std::string()); };
  // The frame as asked, written as JSON: the index parsed (000007 is 7), or the descriptor as
  // the parser validated it.
  std::string asked;
  if (const std::optional<std::int64_t> n = cli::args::integer(a.descriptor)) {
    asked = std::to_string(*n);
  } else {
    std::string error;
    const std::optional<cli::json::Value> v = cli::json::parse(a.descriptor, error);
    asked = v ? write_json(*v) : "null";
  }
  char light[96] = "";
  if (r->light_samples() > 0) std::snprintf(light, sizeof light, ", \"light_grain\": %.3f, \"light_samples\": %.0f", r->light_grain(), r->light_samples());
  std::printf("{\"frame\": %s, \"index\": %lld, \"png\": %s, \"frame_key\": %s, \"render_key\": %s, "
              "\"render_epoch\": %s, \"preset_key\": %s, \"source\": %s, \"tier1\": %s, \"renderer\": %s%s}\n",
              asked.c_str(), (long long)r->frame(), str(r->out()).c_str(), str(r->frame_key()).c_str(),
              str(r->render_key()).c_str(), str(r->render_epoch()).c_str(), str(r->preset_key()).c_str(),
              str(r->source()).c_str(), r->tier1() ? "true" : "false", str(r->renderer()).c_str(), light);
  return r->backend_errors() == 0 ? kOk : kError;
}

int lint(cli::Client& c, const Args& a) {
  flatbuffers::FlatBufferBuilder b;
  b.Finish(W::CreateLintRequestDirect(b, palladion::daemon::jobs::kJobsSchemaId, a.package.c_str(),
                                      package_hash(a).c_str()));
  const cli::Reply reply = c.call("lint", bytes(b));
  const auto* r = reply_as<W::LintReply>(reply);
  const bool ok = print_outcome(r->outcome());
  std::printf("lint: %u error(s), %u warning(s)\n", r->errors(), r->warnings());
  return ok ? kOk : kError;
}

int storyboard(cli::Client& c, const Args& a) {
  const fs::path dir = a.out.empty() ? a.package.parent_path() : fs::absolute(a.out);
  const std::string stem = a.package.stem().string() + ".storyboard.";
  const std::string hash = package_hash(a);  // of the text and every page: a rebuild in between fails the next job
  // An earlier run's pages, `<page>.png` and its `.png.json`: a shorter scene would leave its last ones behind.
  std::error_code ec;
  std::vector<fs::path> old;
  for (const auto& f : fs::directory_iterator(dir, ec)) {
    const std::string n = f.path().filename().string();
    if (!n.starts_with(stem) || !fs::is_regular_file(f.symlink_status(ec))) continue;
    const std::size_t digits = n.find_first_not_of("0123456789", stem.size());
    if (digits == stem.size() || digits == std::string::npos) continue;
    if (const std::string_view rest = std::string_view(n).substr(digits); rest == ".png" || rest == ".png.json") old.push_back(f.path());
  }
  for (const fs::path& f : old) fs::remove(f, ec);
  const fs::path text = dir / (stem + "md");
  flatbuffers::FlatBufferBuilder b;
  b.Finish(W::CreateStoryboardRequestDirect(b, palladion::daemon::jobs::kJobsSchemaId, a.package.c_str(), text.c_str(),
                                            hash.c_str(), a.every));
  const cli::Reply reply = c.call("storyboard", bytes(b));
  const auto* r = reply_as<W::StoryboardReply>(reply);
  if (!print_outcome(r->outcome())) return kError;
  std::printf("%s\n", text.c_str());
  const std::uint32_t page_cells = std::max(1u, r->page());
  for (std::uint32_t at = 0; r->frames() && at < r->frames()->size(); at += page_cells) {
    std::vector<std::int64_t> frames(r->frames()->begin() + at,
                                     r->frames()->begin() + std::min(at + page_cells, r->frames()->size()));
    const fs::path page = dir / (stem + std::to_string(at / page_cells + 1) + ".png");
    flatbuffers::FlatBufferBuilder p;
    p.Finish(W::CreateSheetRequestDirect(p, palladion::daemon::jobs::kJobsSchemaId, a.package.c_str(), settings(p, a),
                                         page.c_str(), page_cells, 4, 480, hash.c_str(), a.cache, &frames, true, at + 1, 0, -1,
                                         nullptr, palladion::daemon::ipc::renderer_from_env().c_str()));
    const cli::Reply sheet = c.call("sheet", bytes(p));
    const auto* s = reply_as<W::SheetReply>(sheet);
    if (!print_outcome(s->outcome()) || s->backend_errors()) return kError;
    std::printf("%s\n", page.c_str());
  }
  return kOk;
}

int dump(cli::Client& c, const Args& a) {
  const fs::path out = a.out.empty() ? fs::path(a.package.string() + ".layout.json") : fs::absolute(a.out);
  const std::vector<std::int64_t> frames = a.frames.empty() ? std::vector<std::int64_t>{} : frame_list(a.frames);
  flatbuffers::FlatBufferBuilder b;
  b.Finish(W::CreateDumpRequestDirect(b, palladion::daemon::jobs::kJobsSchemaId, a.package.c_str(), out.c_str(),
                                      &frames, package_hash(a).c_str()));
  const cli::Reply reply = c.call("dump", bytes(b));
  const auto* r = reply_as<W::DumpReply>(reply);
  const bool ok = print_outcome(r->outcome());
  if (ok) std::printf("%s\n", out.c_str());
  return ok ? kOk : kError;
}

int blobs(cli::Client& c, const Args& a) {
  flatbuffers::FlatBufferBuilder b;
  b.Finish(W::CreateBlobsRequestDirect(b, palladion::daemon::jobs::kJobsSchemaId, a.package.c_str(),
                                       package_hash(a).c_str()));
  const cli::Reply reply = c.call("blobs", bytes(b));
  const auto* r = reply_as<W::BlobsReply>(reply);
  if (!print_outcome(r->outcome())) return kError;
  std::string o = "{\"store\": " + escape(r->store()->str()) + ", \"blobs\": [";
  for (std::uint32_t i = 0; r->blobs() && i < r->blobs()->size(); ++i) {
    const W::BlobInfo* x = r->blobs()->Get(i);
    o += std::string(i ? ", " : "") + "{\"id\": " + escape(x->id()->str()) + ", \"size\": " +
         std::to_string(x->size()) + ", \"role\": " + escape(x->role() ? x->role()->str() : "") +
         ", \"present\": " + (x->present() ? "true" : "false") + ", \"stored\": " + std::to_string(x->stored()) +
         "}";
  }
  std::printf("%s]}\n", o.c_str());
  return kOk;
}

int pick(cli::Client& c, const Args& a) {
  if (a.frame < 0 || a.at.empty()) throw Usage("palladion pick takes --frame N and at least one --at X,Y");
  flatbuffers::FlatBufferBuilder b;
  b.Finish(W::CreatePickRequestDirect(b, palladion::daemon::jobs::kJobsSchemaId, a.package.c_str(), settings(b, a),
                                      a.frame, &a.at, package_hash(a).c_str(),
                                      palladion::daemon::ipc::renderer_from_env().c_str()));
  const cli::Reply reply = c.call("pick", bytes(b));
  const auto* r = reply_as<W::PickReply>(reply);
  if (!print_outcome(r->outcome())) return kError;
  auto str = [](const flatbuffers::String* s) { return escape(s ? s->str() : std::string()); };
  std::string o = "{\"frame\": " + std::to_string(a.frame) + ", \"width\": " + std::to_string(r->width()) +
                  ", \"height\": " + std::to_string(r->height()) + ", \"picked\": [";
  for (std::uint32_t i = 0; r->picked() && i < r->picked()->size(); ++i) {
    const W::Picked* p = r->picked()->Get(i);
    o += std::string(i ? ", " : "") + "{\"x\": " + std::to_string(p->x()) + ", \"y\": " + std::to_string(p->y()) +
         ", \"entity\": " + std::to_string(p->entity()) + ", \"node\": " + std::to_string(p->node()) +
         ", \"node_id\": " + str(p->node_id()) + ", \"type\": " + str(p->type()) + ", \"key\": " +
         (p->key() ? str(p->key()) : "null") + ", \"sub_element\": " + std::to_string(p->sub_element()) +
         ", \"file\": " + str(p->file()) + ", \"line\": " + std::to_string(p->line()) + "}";
  }
  std::printf("%s]}\n", o.c_str());
  return kOk;
}

int daemon(cli::Client& c, const Args& a) {
  if (a.sub == "start") {
    c.connect();
    std::printf("palladiond pid %d (build %s) at %s\n", c.pid(), c.build_id().c_str(), c.socket().c_str());
    return kOk;
  }
  if (a.sub == "stop") {
    c.stop(a.wait);
    return kOk;
  }
  if (a.sub == "status") {
    if (c.running()) {
      std::printf("running: palladiond pid %d (build %s) at %s; jobs:", c.pid(), c.build_id().c_str(),
                  c.socket().c_str());
      for (const std::string& j : c.jobs()) std::printf(" %s", j.c_str());
      std::printf("\n");
    } else {
      std::printf("not running: no palladiond of build %s at %s\n", c.build_id().c_str(), c.socket().c_str());
    }
    return kOk;
  }
  throw Usage("palladion daemon takes start, stop or status");
}

}  // namespace

int main(int argc, char** argv) {
  ::signal(SIGPIPE, SIG_IGN);
  // Not this parser's: the flags are the script's, and the second is preview's own.
  if (argc > 1 && std::strcmp(argv[1], "preview") == 0) return cli::preview(argc - 2, argv + 2);
  if (argc > 1 && std::strcmp(argv[1], "spare-keeper") == 0) return cli::keep_spare(argc - 2, argv + 2);
  Args a;
  try {
    a = parse(argc, argv);
  } catch (const Usage& u) {
    if (*u.what()) std::fprintf(stderr, "palladion: %s\n", u.what());
    std::fputs(kUsageText, stderr);
    return kUsage;
  }
  if (a.command == "blob-root") {
    std::printf("%s\n", cli::Roots::for_project(".", {}, a.blob_root).blobs.c_str());
    return kOk;
  }
  try {
    cli::ClientOptions o;
    o.note = [&](const std::string& what) {
      std::fprintf(stderr, "%spalladion: %s: %s\n", a.hold ? "note\t" : "", a.command.c_str(), what.c_str());
    };
    if (!a.package.empty())
      o.roots = cli::Roots::for_project(a.project.empty() ? project_of(a.package) : a.project,
                                        a.package.parent_path(), a.blob_root);
    cli::Client c(o);
    if (a.command == "render") return render(c, a);
    if (a.command == "sheet") return sheet(c, a);
    if (a.command == "keys") return keys(c, a);
    if (a.command == "lint") return lint(c, a);
    if (a.command == "storyboard") return storyboard(c, a);
    if (a.command == "dump") return dump(c, a);
    if (a.command == "blobs") return blobs(c, a);
    if (a.command == "pick") return pick(c, a);
    if (a.command == "frame") return frame(c, a);
    if (a.command == "chunks") return chunks(c, a, o.roots.cache);
    if (a.command == "master") {
      cli::MasterOptions m;
      m.package = a.package;
      m.out = a.out.empty() ? a.package.parent_path() / video_name(a.package).concat(a.sink == "readback" ? ".mkv" : ".mp4")
                            : fs::absolute(a.out).lexically_normal();
      m.blobs = o.roots.blobs;
      m.cache_root = o.roots.cache;
      m.package_hash = a.expected_hash;
      m.build_id = a.expected_build;
      m.preset = a.preset, m.look = a.look, m.width = a.width, m.height = a.height;
      m.shutter_angle = a.shutter_angle, m.shutter_steps = a.shutter_steps, m.bits = a.bits;
      m.output_transform = a.output_transform, m.moving_places = a.moving_places, m.edges = a.edges, m.light = a.light;
      m.sink = a.sink, m.cache = a.cache, m.cache_write = a.cache_write;
      m.loudness = a.loudness, m.json = a.json, m.hold = a.hold;
      m.chunk_dirs = a.chunk_dirs, m.accepted_builds = a.accepted_builds;
      return cli::master(c, m) ? kOk : kError;
    }
    return daemon(c, a);
  } catch (const Usage& u) {
    std::fprintf(stderr, "palladion: %s\n%s", u.what(), kUsageText);
    return kUsage;
  } catch (const cli::DaemonError& e) {
    std::fprintf(stderr, "palladion: %s\n", e.what());
    return e.kind == cli::DaemonError::Kind::JobFailed ? kError : kDaemon;
  }
}
