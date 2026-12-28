// pld-exact-frame: the defined picture of a package's frame, drawn slowly, with its error stated.
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>

#include <atomic>
#include <bit>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <numeric>
#include <optional>
#include <set>
#include <sstream>
#include <thread>

#include "../tools/cli.h"
#include "clips.h"
#include "effects.h"
#include "frame.h"
#include "package.h"
#include "paints.h"
#include "palladion/eval/opened_package.h"
#include "palladion/reference/flat_frame.h"
#include "palladion/reference/image.h"
#include "palladion/reference/picture.h"
#include "palladion/reference/scene_picture.h"

extern char** environ;

using namespace palladion;
using namespace palladion::reference;

namespace {

using reference::Refused;

/// Rises with every change of a definition or of what is drawn.
constexpr const char* kRenderer = "exact-3d 47";

const char* kUsage =
    "usage: pld-exact-frame PACKAGE --frame N --size WxH --out DIR [options]\n"
    "\n"
    "Writes DIR/picture.f32 (RGB float32, row-major from the top left, sRGB-encoded, not rounded; 0 to 1, but the light of\n"
    "layers in the world above it where it is above white, which bent.f32 and the PNG show as a screen does),\n"
    "DIR/error.f32 (the standard error of each value, in codes), DIR/points.u32, DIR/picture.png and\n"
    "DIR/record.json. Of a frame with 3D also picture_pixel.f32 and error_pixel.f32: --look-at pixel, of the same points.\n"
    "In the record: look_bias, in codes, how much of the errors stated is what the look may do to means over few points (a part\n"
    "of it is taken off the picture and stated as well, the rest only stated); least_share, the smallest share of a pixel's\n"
    "lens, shutter, area and directions by which a light is sure to be met: what comes by less may be missing from both.\n"
    "What it does not draw it refuses by name (exit status 3).\n"
    "A frame is drawn with its finish (`finish-2`, without grain and dither). Its light before that lies in DIR/unfinished; a part\n"
    "of a frame (--crop) has that alone finished with the others. For PQ (--output pq) picture.f32 is over Rec. 2020's primaries, by\n"
    "sRGB's curve, which goes on above white as the codes of error.f32 do; pq.f32 is its signal, and picture.png ends at white. A part\n"
    "of a frame is finished so:\n"
    "       pld-exact-frame [PACKAGE] --finish-of DIR --out DIR2, where DIR/unfinished is the whole frame's, its parts' files one after another\n"
    "\n"
    "  --finish WORD=N[,...] a finish in place of the scene's, in the package's own numbers, and what isn't named at rest: exposure\n"
    "                        (a factor), bloom, bloom_from, halation, glare, corners, contrast, contrast_around, saturation, grain\n"
    "  --look NAME[,NAME...] film, film-2, vivid or soft, in place of the scene's; none: light as it is. The same points are seen through\n"
    "                        each, and go on until every one is within the tolerance: the first's files are in DIR, each other's\n"
    "                        in DIR/NAME\n"
    "  --primaries NAME      light is worked out in srgb's or in rec2020's: a colour is made whole in sRGB and goes over where it\n"
    "                        meets light, and light goes into the look from there (rec2020)\n"
    "  --look-at PLACE       place: the look is of the mean light at each place in the pixel, over the shutter and the lens, and\n"
    "                        the pixel is the mean of these (root I4 since 2026-12-25); pixel: of the pixel's mean light, as\n"
    "                        engines had it up to the 50th\n"
    "  --tolerance CODES     the standard error sought (0.25)\n"
    "  --seed N              another seed gives an independent picture (1)\n"
    "  --samples-times N     N times the points a pixel was found to need (1; a power of two)\n"
    "  --most N              the most points of a pixel (1048576)\n"
    "  --least N             the fewest points of a pixel in a round (1024; 8192 through an open lens)\n"
    "  --only FILE           one byte a pixel, non-zero: draw it; the others are written as NaN\n"
    "  --crop X,Y,WxH        only these pixels of the picture, from its top left corner, and the files are of that size\n"
    "  --shutter N|exact     the engine's N steps, or every instant (none: the opening alone)\n"
    "  --angle DEGREES       how much of the frame the shutter is open (360)\n"
    "  --instants N          so many stand for every instant (64)\n"
    "  --unheld              background, exposure, materials, opacities and cards' drawings move within the shutter too, where the light page\n"
    "                        holds them as they are at the opening (--held, the default); a shader's numbers move either way\n"
    "  --grid                a formula surface as the package's u_samples by v_samples, not as itself\n"
    "  --finer N             a formula surface's triangles N times closer than 0.01 pixel asks (1)\n"
    "  --surface KIND        matte: every surface is base / pi alone; mirror: D V alone, F = 1\n"
    "  --linear              also radiance.f32 and radiance_error.f32 (absolute): light before exposure and look, in its primaries\n"
    "  --fronts              also fronts.f32: how deep the first opaque thing in each pixel's middle lies, or 0, and its normal\n"
    "  --terms               also terms.f32: what the measured light is worked out from at each pixel's middle, 22 numbers of 32 bits (world.h Stage::terms)\n"
    "  --look-of FILE        draws no scene: what --look shows of the light in FILE, in the camera's exposure, three numbers of 32 bits a place, as\n"
    "                        light of the screen in the file --out\n"
    "  --fill-reach METRES   how far off a thing darkens the fill (the package's, or 1.2)\n"
    "  --fill-rule N         the fill and the light that is sent on by the page as it is since the 54th (3), as it was for the 53rd (2: what a\n"
    "                        near thing leaves of the fill steps to all of it at the reach), or before 27 December 2026 (1)\n"
    "  --fill-whole          see-through layers take their whole opacity of the fill, as engines did until 2026-12-24\n"
    "  --fill-light K        with all the light: so many times as much of what surfaces send on, in place of what the package says\n"
    "                        (its automatic fill's strength). One that says nothing is refused without this, since a scene that wants\n"
    "                        none (fill_light=0) and one that doesn't speak of it are written alike: 0 for the first, 1 for the second\n"
    "  --without LIGHTS      as if these gave no light: sent (the light that surfaces send on, by the page or all of it), fill, sky, lamps, glow,\n"
    "                        lamp:NAME; what the picture then lacks is theirs. The daylight of an automatic fill is in sent where\n"
    "                        something is measured, else in fill, and with all the light in the sky\n"
    "  --hide A,B            as if the surfaces of these names weren't there, for the eye, in mirrors and in light's way; shader:TYPE: all that wear\n"
    "                        that shader. What the page's rules measure beforehand of what is sent on still counts them\n"
    "  --mirror neighbours   a mirrored direction brings the light of what stands there (sky: the sky's alone, and what\n"
    "                        stands there is black)\n"
    "  --mirror-steps N      so many times over: what stands in a mirror shows its own neighbours with one step less (1)\n"
    "  --light KIND          page: by the light definition's rules; all: all the light that the scene's surfaces throw on one\n"
    "                        another, matte or mirrored, however often, and in place of that no fill and nothing sent on\n"
    "                        by a sky (page)\n"
    "  --thrown N            the light that lamps send through clear things is followed by so many ways from them (16777216), and\n"
    "  --thrown-over PIXELS  found where it lands over what lies so near, a radius (0.35)\n"
    "  --places N            a pixel is the mean of 4 (a rotated grid), 8, 16 or 64 places in it, the light at each exact,\n"
    "                        in place of its whole square: what a renderer with so many samples draws at best at edges\n"
    "  --motion N            draws nothing: how far the corners of what is in the picture move over each of N frames,\n"
    "                        in pixels, whether or not something hides them (solids alone; what else moves is named)\n"
    "  --view NODE           the scene that this Footage's view sees, in place of the package's own (again: a view in that one's), and\n"
    "  --laid A,B,C,D,E,F    where it lies: what takes its frame's units, y up from its middle, to pixels of a picture of --size\n"
    "  --unchecked           does not draw again with twice the instants, finer formulas or more mirrored steps: step_change stays empty\n"
    "  --card-paths          each drawing of a card lit by itself, as engines did until c12/card-pictures\n"
    "  --cards-mirror        every 2D thing in the world is a drawing, which surfaces mirror, and none an annotation, which\n"
    "                        they do not: the package does not tell them apart, so without this both are refused where\n"
    "                        surfaces mirror what stands about them\n"
    "  --blobs DIR           the blob store with the points of meshes that change over time (PALLADION_BLOB_ROOT, or where the SDK has it)\n"
    "  --threads N           (half of the processors)\n"
    "  --leave-out A,B       kinds of content to draw the frame without, named in the record:\n";

std::string joined(const std::vector<std::string>& v) {
  std::string s;
  for (std::size_t i = 0; i < v.size() && i < 8; ++i) s += (i ? ", " : "") + v[i];
  return v.size() > 8 ? s + " and " + std::to_string(v.size() - 8) + " more" : s;
}

/// Of the files of a frame before its finish: another one whenever a number in them comes to mean something else. 2: the last of
/// a place's numbers (`Places`) is the part of it that is shown without a look. Before that no number was written. 3: how many effects of the package's own shaders the frame has, and its instant. 4: the
/// package.
constexpr int kParts = 4;
/// A frame before its finish, as files: what the numbers are of in `about.txt`.
void write_unfinished(const std::string& dir, const std::array<int, 2>& whole, const scene::Unfinished& u, const scene::Finish& finish, const scene::Output& output, const std::string& look, scene::Primaries primaries, const std::vector<float>& fixed, std::size_t effects, std::int64_t opens, const std::string& package) {
  std::filesystem::create_directories(dir);
  const auto put = [&](const char* name, const std::vector<float>& v) {
    const std::string path = dir + "/" + name + ".f32";
    if (v.empty()) std::filesystem::remove(path);  // of an earlier frame
    else write_raw(path, v.data(), v.size() * sizeof(float));
  };
  put("seen_count", u.seen_count), put("seen", u.seen), put("seen_from", u.seen_from);
  put("bloom_off", u.bloom_off), put("halation_off", u.halation_off), put("glare_off", u.glare_off);
  put("value", u.value), put("value_error", u.value_error), put("taken", u.taken), put("taken_error", u.taken_error), put("bloom", u.bloom), put("bloom_error", u.bloom_error);
  put("halation", u.halation), put("halation_error", u.halation_error), put("glare", u.glare), put("glare_error", u.glare_error), put("fixed", fixed);
  char about[512];
  std::snprintf(about, sizeof about, "parts %d\nwidth %d\nof_height %d\ncells %d\nhalf_tan %.17g\noutput %s\nbends %d\nlook %s\nprimaries %s\neffects %zu\nopens %lld\npackage %s\n", kParts, whole[0], whole[1], u.cells, u.half_tan, output.rec2020 ? "pq" : "srgb", int(output.bends), look.c_str(), primaries == scene::Primaries::Srgb ? "srgb" : "rec2020", effects, (long long)opens, package.c_str());
  const std::string text = about + scene::written_out(finish);
  write_raw(dir + "/about.txt", text.data(), text.size());
}
scene::Finished finish_with(const scene::Unfinished& u, const scene::Finish& finish, const scene::Output& output, const std::string& look, int threads, const scene::Effects& effects) {
  if (!finish.spreads() || look == "none") return scene::finished(u, finish, threads, nullptr, output, effects);  // without 3D nothing goes by a look
  const scene::Look of(look, PALLADION_AGX_OCIO, scene::Primaries::Rec2020), own = of.with(output.peak, 1, output.rec2020), bright = of.with(100, 1);
  const auto grey = [](const scene::Look& look) { return [&look](double l) { return std::max(0.0, scene::largest(look({l, l, l}))); }; };
  const scene::Screens screens{scene::Shoulder(grey(own), grey(bright), output.peak), [&](const scene::Vec& light) { return bright(scene::to_rec2020(light)); }};
  return scene::finished(u, finish, threads, &screens, output, effects);
}
/// SMPTE ST 2084's signal of each channel of a finished picture for PQ, white at 203 of its 10,000 nits.
void write_pq(const std::string& path, std::vector<float> v) {
  for (float& x : v) {
    const double l = std::pow(scene::decode(double(x)) * 203 / 10000, 2610.0 / 16384);
    x = float(std::pow((3424.0 / 4096 + 2413.0 / 128 * l) / (1 + 2392.0 / 128 * l), 2523.0 / 32));
  }
  write_raw(path, v.data(), v.size() * sizeof(float));
}
/// The whole frame from its parts' files.
int finish_of_parts(const std::string& from, const std::string& out, int threads, const std::string& package) {
  const auto text = reference::read_file(from + "/unfinished/about.txt");
  const std::string about(text.begin(), text.end());
  std::istringstream in(about);
  std::string word, look, primaries, screen, drawn_from;
  bool bends = true;
  scene::Unfinished u;
  int height = 0, parts = 0;
  std::size_t effects = 0;
  std::int64_t opens = 0;
  if (!(in >> word >> parts) || word != "parts" || parts < 2 || parts > kParts)
    throw std::runtime_error("the parts in " + from + "/unfinished are written " + (in && word == "parts" ? "in form " + std::to_string(parts) : "without a form's number") + " and this finishes form " + std::to_string(kParts) + ": draw them again");
  if (!(in >> word >> u.width >> word >> height >> word >> u.cells >> word >> u.half_tan >> word >> screen >> word >> bends >> word >> look >> word >> primaries) || (parts > 2 && !(in >> word >> effects >> word >> opens)) || (parts > 3 && !(in >> word >> drawn_from))) throw std::runtime_error("no about.txt of a frame before its finish");
  const scene::Finish finish = scene::read_finish(about.substr(std::size_t(in.tellg())));
  const auto get = [&](const char* name) {
    const std::string path = from + "/unfinished/" + name + ".f32";
    std::vector<float> v;
    if (!std::filesystem::exists(path)) return v;
    v.resize(std::filesystem::file_size(path) / sizeof(float));  // of a large frame gigabytes
    std::ifstream file(path, std::ios::binary);
    if (!v.empty() && !file.read(reinterpret_cast<char*>(v.data()), std::streamsize(v.size() * sizeof(float)))) throw std::runtime_error("cannot read " + path);
    return v;
  };
  u.value = get("value"), u.value_error = get("value_error"), u.taken = get("taken"), u.taken_error = get("taken_error"), u.bloom = get("bloom"), u.bloom_error = get("bloom_error");
  u.halation = get("halation"), u.halation_error = get("halation_error"), u.glare = get("glare"), u.glare_error = get("glare_error");
  u.seen_count = get("seen_count"), u.seen = get("seen"), u.seen_from = get("seen_from");
  u.bloom_off = get("bloom_off"), u.halation_off = get("halation_off"), u.glare_off = get("glare_off");
  const std::size_t pixels = u.value.size() / 3;
  u.height = height;
  if (u.width <= 0 || height <= 0 || std::size_t(height) * std::size_t(u.width) != pixels || u.cells != scene::cells_for(height)) throw std::runtime_error("these are not the parts of one whole frame");
  const scene::Output output = screen == "pq" ? scene::Output::pq(bends) : scene::Output{.bends = bends};
  std::shared_ptr<const eval::OpenedPackage> opened;  // what its effects read lies in it
  scene::EffectsAt by;
  if (effects) {
    if (parts < 4) throw std::runtime_error("parts that do not say which package's effects they are to have: draw them again");
    if (package.empty()) throw Refused("the parts of a frame that the package's own shaders change: name the package beside --finish-of");
    ir::Diagnostics said;
    opened = eval::OpenedPackage::open(reference::read_file(package), said);
    const eval::SceneEvaluator* evaluator = opened ? opened->evaluator(said) : nullptr;
    if (!evaluator) throw std::runtime_error(package + " is no package that opens");
    if (opened->container().package_hash.hex() != drawn_from) throw std::runtime_error(package + " is another package than the parts were drawn from");
    by = scene::effects_of(opened->container(), *evaluator, opens, u.width, height, threads);
    if (by.names.size() != effects) throw std::runtime_error("another package than the parts were drawn from");
  }
  scene::Finished f = finish_with(u, finish, output, look, threads, by.made);
  const std::vector<float> fixed = get("fixed");
  if (!fixed.empty() && fixed.size() != pixels * 5) throw std::runtime_error("what is fixed to the frame is not told for all of it");
  if (!fixed.empty())
    for (std::size_t i = 0; i < pixels; ++i) {
      const scene::Fixed p{{fixed[i * 5], fixed[i * 5 + 1], fixed[i * 5 + 2]}, fixed[i * 5 + 3]};
      scene::lay_fixed(f, i, std::span(&p, 1), fixed[i * 5 + 4], output);
    }
  std::filesystem::create_directories(out);
  write_raw(out + "/picture.f32", f.value.data(), f.value.size() * sizeof(float)), write_raw(out + "/error.f32", f.error.data(), f.error.size() * sizeof(float));
  if (output.rec2020) write_pq(out + "/pq.f32", f.value);
  ImageU8 png{u.width, u.height, 3, std::vector<std::uint8_t>(pixels * 3)};
  std::size_t broken = 0;
  for (std::size_t i = 0; i < pixels * 3; ++i) png.v[i] = std::isfinite(f.value[i]) ? to_code(f.value[i]) : 255, broken += !std::isfinite(f.value[i]) || !std::isfinite(f.error[i]);
  write_png(out + "/picture.png", png);
  if (broken) throw std::runtime_error(std::to_string(broken) + " values are no numbers");
  return 0;
}

/// Takes lights out of a scene, to see what each of them brings.
void put_out(scene::World& w, const std::set<std::string>& lights) {
  if (lights.contains("sent")) w.fill.places.clear(), w.surfaces_send = 0;
  if (lights.contains("fill")) {
    w.fill.radiance = {};
    if (w.fill_mirrored) w.fill_mirrored = scene::Vec{};
  }
  if (lights.contains("glow"))
    for (scene::Body& b : w.bodies) {
      if (b.written) throw std::invalid_argument("--without glow: " + b.name + " may glow as its shader says, which isn't put out");
      b.emission = b.cut_emission = {};
    }
  if (lights.contains("sky")) {
    w.sky = {};
    if (w.sky_mirrored) w.sky_mirrored = scene::Sky{};
  }
  for (const std::string& one : lights) {
    if (!one.starts_with("lamp")) continue;
    std::string all;
    std::size_t out = 0;
    for (scene::Lamp& lamp : w.lamps) {
      if (one == "lamps" || lamp.name == one.substr(5)) lamp.color = {}, ++out;
      all += (all.empty() ? "" : ", ") + lamp.name;
    }
    if (!out && one != "lamps") throw std::invalid_argument("--without " + one + ": the scene's lamps are " + all);
  }
}

int run(int argc, char** argv) {
  std::string file, out, look, only, parts;
  std::set<std::string> unlit;  // of --without
  std::optional<scene::Finish> finish_given;
  bool pq = false;
  std::int64_t frame = -1;
  std::array<int, 4> crop{};  // x, y, width, height; none without a width
  std::string light;
  bool unchecked = false, fronts = false, terms = false, linear = false, exact = false, held = true;
  int steps = 0, angle = 360, instants = 64, motion = 0;
  std::string surface;
  std::vector<std::uint32_t> of_view;
  scene::Ask ask{.threads = int(std::max(1u, std::thread::hardware_concurrency() / 2))};
  scene::Choices choices;
  scene::World::Thrown thrown{.many = 1u << 24};
  std::uint32_t most = 1048576;
  bool neighbours = false;
  std::optional<int> mirror_steps;
  bool least_stated = false;
  for (int i = 1; i < argc; ++i) {
    const std::string a = argv[i];
    const auto next = [&]() -> std::string {
      if (++i >= argc) throw std::invalid_argument(a + " takes a value");
      return argv[i];
    };
    if (a == "--frame") frame = std::stoll(next());
    else if (a == "--size") {
      if (std::sscanf(next().c_str(), "%dx%d", &ask.width, &ask.height) != 2) throw std::invalid_argument("--size takes WxH");
    } else if (a == "--out") out = next();
    else if (a == "--finish-of") parts = next();
    else if (a == "--finish") {
      using scene::Finish;
      static const std::map<std::string, double Finish::*> words{{"exposure", &Finish::exposure}, {"bloom", &Finish::bloom}, {"bloom_from", &Finish::bloom_from}, {"halation", &Finish::halation}, {"glare", &Finish::glare},
                                                                 {"corners", &Finish::corners}, {"contrast", &Finish::contrast}, {"contrast_around", &Finish::contrast_around}, {"saturation", &Finish::saturation}, {"grain", &Finish::grain}};
      finish_given.emplace();
      std::stringstream all(next());
      for (std::string word; std::getline(all, word, ',');) {
        const std::size_t is = word.find('=');
        const auto of = words.find(word.substr(0, is));
        std::size_t read = 0;
        const double value = is == std::string::npos || of == words.end() ? -1 : std::stod(word.substr(is + 1), &read);
        const bool lacks = of != words.end() && ((of->first == "contrast_around" && value < 1e-3) || (of->first == "bloom" && value > 1));
        if (!(value >= 0) || !std::isfinite(value) || lacks || is + 1 + read != word.size()) throw std::invalid_argument("--finish does not take " + word);
        (*finish_given).*of->second = double(float(value));  // as a frame holds it
      }
    }
    else if (a == "--output") {
      const std::string of = next();
      if (of != "srgb" && of != "pq") throw std::invalid_argument("--output takes srgb or pq");
      pq = of == "pq";
    }
    else if (a == "--look") look = next();
    else if (a == "--primaries") {
      const std::string of = next();
      if (of != "srgb" && of != "rec2020") throw std::invalid_argument("--primaries takes srgb or rec2020");
      choices.primaries = of == "srgb" ? scene::Primaries::Srgb : scene::Primaries::Rec2020;
    }
    else if (a == "--look-at") {
      const std::string at = next();
      if (at != "place" && at != "pixel") throw std::invalid_argument("--look-at takes place or pixel");
      ask.look_at = at == "place" ? scene::LookAt::Place : scene::LookAt::Pixel;
    } else if (a == "--tolerance") ask.tolerance = std::stod(next());
    else if (a == "--seed") ask.seed = std::stoull(next());
    else if (a == "--thrown") {
      thrown.many = std::stoull(next());
      if (thrown.many < 1 || thrown.many > 1ull << 32) throw std::invalid_argument("--thrown takes 1 to 4294967296");
    } else if (a == "--thrown-over") {
      thrown.radius = std::stod(next());
      if (!(thrown.radius > 0) || !std::isfinite(thrown.radius)) throw std::invalid_argument("--thrown-over takes a radius over 0");
    }
    else if (a == "--samples-times") ask.times = std::uint32_t(std::stoul(next()));
    else if (a == "--most") most = std::uint32_t(std::stoul(next()));
    else if (a == "--crop") {
      if (std::sscanf(next().c_str(), "%d,%d,%dx%d", &crop[0], &crop[1], &crop[2], &crop[3]) != 4 || crop[2] < 1 || crop[3] < 1) throw std::invalid_argument("--crop takes X,Y,WxH");
    } else if (a == "--least") ask.least = std::max(16u, std::uint32_t(std::stoul(next())) / scene::kBatches), least_stated = true;
    else if (a == "--unchecked") unchecked = true;
    else if (a == "--only") only = next();
    else if (a == "--blobs") choices.blobs = next();
    else if (a == "--view") of_view.push_back(std::uint32_t(std::stoul(next())));
    else if (a == "--laid") {
      std::array<double, 6> m{};
      if (std::sscanf(next().c_str(), "%lf,%lf,%lf,%lf,%lf,%lf", &m[0], &m[1], &m[2], &m[3], &m[4], &m[5]) != 6) throw std::invalid_argument("--laid takes six numbers");
      choices.laid = m;
    }
    else if (a == "--threads") ask.threads = std::stoi(next());
    else if (a == "--fill-reach") choices.fill_reach = std::stod(next());
    else if (a == "--shutter") {
      const std::string s = next();
      exact = s == "exact", steps = exact ? 0 : std::stoi(s);
      if (!exact && steps < 1) throw std::invalid_argument("--shutter takes a number of steps, or exact");
    } else if (a == "--angle") angle = std::stoi(next());
    else if (a == "--instants") instants = std::stoi(next());
    else if (a == "--held") held = true;
    else if (a == "--unheld") held = false;
    else if (a == "--grid") choices.grid = true;
    else if (a == "--finer") choices.finer = std::stoi(next());
    else if (a == "--linear") linear = true;
    else if (a == "--fronts") fronts = true;
    else if (a == "--terms") terms = true;
    else if (a == "--look-of") light = next();
    else if (a == "--surface") {
      surface = next();
      if (surface != "matte" && surface != "mirror" && surface != "defined") throw std::invalid_argument("--surface takes defined, matte or mirror");
      if (surface == "defined") surface.clear();
    } else if (a == "--without") {
      std::istringstream all(next());
      for (std::string w; std::getline(all, w, ',');) {
        if (w != "sent" && w != "fill" && w != "glow" && w != "sky" && w != "lamps" && !(w.starts_with("lamp:") && w.size() > 5)) throw std::invalid_argument("--without takes sent, fill, glow, sky, lamps and lamp:NAME");
        unlit.insert(w);
      }
    } else if (a == "--hide") {
      std::istringstream all(next());
      for (std::string w; std::getline(all, w, ',');) choices.hidden.insert(w);
    } else if (a == "--mirror") {
      const std::string m = next();
      if (m != "neighbours" && m != "sky") throw std::invalid_argument("--mirror takes neighbours or sky");
      neighbours = m == "neighbours";
    } else if (a == "--mirror-steps") mirror_steps = std::stoi(next());
    else if (a == "--light") {
      const std::string of = next();
      if (of != "page" && of != "all") throw std::invalid_argument("--light takes page or all");
      choices.all_light = of == "all";
    } else if (a == "--fill-light") {
      choices.surfaces_send = std::stod(next());
      if (!(*choices.surfaces_send >= 0 && std::isfinite(*choices.surfaces_send))) throw std::invalid_argument("--fill-light takes 0 and up");
    } else if (a == "--fill-whole") choices.fill_whole = true;
    else if (a == "--fill-rule") {
      const std::string of = next();
      if (of != "1" && of != "2" && of != "3") throw std::invalid_argument("--fill-rule takes 1, 2 or 3");
      choices.fill_rule = scene::Fill::Rule(of[0] - '1');
    }
    else if (a == "--places") ask.places = scene::sample_places(std::stoi(next()));
    else if (a == "--motion") motion = std::stoi(next());
    else if (a == "--card-paths") choices.card_paths = true;
    else if (a == "--cards-mirror") choices.cards_mirror = true;
    else if (a == "--leave-out") {
      std::stringstream s(next());
      for (std::string k; std::getline(s, k, ',');) {
        if (!scene::may_leave_out().contains(k)) throw std::invalid_argument("--leave-out does not know '" + k + "'");
        choices.leave_out.insert(k);
      }
    } else if (a.starts_with("--") || !file.empty()) throw std::invalid_argument("does not take " + a);
    else file = a;
  }
  if (!light.empty()) {
    if (out.empty() || look.empty()) throw std::invalid_argument("--look-of takes a file of light, --look one look and --out a file");
    std::ifstream in(light, std::ios::binary);
    std::vector<float> v(std::filesystem::file_size(light) / sizeof(float));
    in.read(reinterpret_cast<char*>(v.data()), std::streamsize(v.size() * sizeof(float)));
    if (!in || v.size() % 3) throw std::invalid_argument("--look-of: " + light + " is no file of three numbers a place");
    const scene::Look by(look, PALLADION_AGX_OCIO, choices.primaries);
    for (std::size_t i = 0; i < v.size(); i += 3) {
      const scene::Vec shows = by({v[i], v[i + 1], v[i + 2]});
      for (int k = 0; k < 3; ++k) v[i + std::size_t(k)] = float(shows[k]);
    }
    write_raw(out, v.data(), v.size() * sizeof(float));
    return 0;
  }
  if (!parts.empty()) {
    if (out.empty()) throw std::invalid_argument("--finish-of takes a directory, and --out another");
    return finish_of_parts(parts, out, ask.threads, file);
  }
  if (choices.blobs.empty()) {  // as palladion_materializer.blobstore finds it
    const auto said = [](const char* name) { const char* v = std::getenv(name); return std::string(v ? v : ""); };
    choices.blobs = said("PALLADION_BLOB_ROOT");
    if (choices.blobs.empty()) {
      const std::string home = said("PALLADION_HOME"), data = said("XDG_DATA_HOME");
      choices.blobs = (!home.empty() ? home : (!data.empty() ? data : said("HOME") + "/.local/share") + "/palladion") + "/blobs";
    }
  }
  if (file.empty() || (out.empty() && !motion) || frame < 0 || ask.width < 1 || ask.height < 1 || angle < 1 || angle > 360 || instants < 1)
    throw std::invalid_argument("needs a package, --frame, --size and --out");
  if (mirror_steps && !neighbours) throw std::invalid_argument("--mirror-steps goes with --mirror neighbours");
  if (mirror_steps && (*mirror_steps < 1 || *mirror_steps > 64)) throw std::invalid_argument("--mirror-steps takes 1 to 64");
  if (neighbours) choices.mirror_steps = mirror_steps.value_or(1);
  if (choices.all_light && neighbours) throw std::invalid_argument("--light all is more than --mirror neighbours: takes one of them");
  if (choices.surfaces_send && !choices.all_light) throw std::invalid_argument("--fill-light goes with --light all");
  // Powers of two, and all of a pixel's places in each batch.
  ask.least = std::bit_ceil(std::max(ask.least, std::uint32_t(ask.places.size())));
  ask.most = std::max(ask.least, std::bit_floor(std::max(1u, most / scene::kBatches)));
  if (least_stated) ask.least_open = ask.least;

  const auto refuse_with = [&](const ir::Diagnostics& d) {
    std::string s = "the package was refused";
    for (const auto& i : d.items()) s += "\n  " + i.message;
    throw std::runtime_error(s);
  };
  ir::Diagnostics said;
  std::shared_ptr<const eval::OpenedPackage> package = eval::OpenedPackage::open(reference::read_file(file), said);
  for (std::size_t k = 0; package && k < of_view.size(); ++k) package = eval::OpenedPackage::view(package, of_view[k], said);
  if (!package) refuse_with(said);
  const eval::SceneEvaluator* evaluator = package->evaluator(said);
  if (!evaluator) refuse_with(said);
  scene::refuse_read_otherwise(package->container());
  const scene::ShaderPaints paints(ask.threads);
  const reference::Views views(package);
  const scene::Clips clips(choices.blobs);
  choices.clips = &clips;
  // A view with 3D in it is drawn by this program itself, called for it alone, in the pixels in which it shows.
  std::vector<std::string> as_asked;
  for (int i = 0; i < argc; ++i) {
    const std::string a = argv[i];
    static const std::set<std::string> with_value{"--frame", "--size", "--out", "--finish", "--output", "--tolerance", "--crop", "--only", "--view", "--laid", "--threads", "--leave-out", "--hide"};
    if (with_value.contains(a)) ++i;
    else if (a != "--linear" && a != "--fronts") as_asked.push_back(a);
  }
  reference::views_drawn_by([&, as_asked](const reference::View& v, const reference::Open& open, int width, int height, double tolerance, const std::uint8_t* wanted, int threads, reference::FlatFrame& to) {
    ir::Diagnostics why;
    const eval::SceneEvaluator* of = v.scene->evaluator(why);
    if (!of) refuse_with(why);
    std::vector<std::int64_t> times{of->grid().frame_start(v.frame)};
    for (const std::int64_t t : open.since) times.push_back(times.front() + t);
    if (scene::is_flat(v.scene->container(), *of, times)) return false;
    if (look.find(',') != std::string::npos) throw Refused("node " + std::to_string(v.node) + ": a view with 3D, seen through several looks at once");
    char name[] = "/tmp/pld-exact-view.XXXXXX";
    if (!mkdtemp(name)) throw std::runtime_error("no directory to draw a view in");
    const std::string dir = name;
    struct Gone {
      const std::string& dir;
      ~Gone() { std::filesystem::remove_all(dir); }
    } gone{dir};
    const std::size_t count = std::size_t(width) * std::size_t(height);
    write_raw(dir + "/only", wanted, count);
    std::string laid;
    for (const double m : v.laid) {
      char n[40];
      std::snprintf(n, sizeof n, "%s%.17g", laid.empty() ? "" : ",", m), laid += n;
    }
    std::vector<std::string> words = as_asked;
    for (const std::string& w : {std::string("--frame"), std::to_string(v.frame), std::string("--size"), std::to_string(width) + "x" + std::to_string(height), std::string("--out"), dir, std::string("--only"), dir + "/only",
                                 std::string("--laid"), laid, std::string("--tolerance"), std::to_string(tolerance), std::string("--threads"), std::to_string(threads)}) words.push_back(w);
    std::vector<std::uint32_t> leads = of_view;
    leads.insert(leads.end(), v.through.begin(), v.through.end()), leads.push_back(v.node);
    for (const std::uint32_t n : leads) words.push_back("--view"), words.push_back(std::to_string(n));
    if (!open.since.empty()) words.push_back("--instants"), words.push_back(std::to_string(open.since.size()));
    std::vector<char*> args;
    for (std::string& w : words) args.push_back(w.data());
    args.push_back(nullptr);
    pid_t child = 0;
    int status = 0;
    const std::string self = std::filesystem::exists("/proc/self/exe") ? std::filesystem::read_symlink("/proc/self/exe").string() : words[0];
    if (posix_spawnp(&child, self.c_str(), nullptr, nullptr, args.data(), environ) != 0 || waitpid(child, &status, 0) != child) throw std::runtime_error("a view with 3D could not be drawn");
    if (WIFEXITED(status) && WEXITSTATUS(status) == 3) throw Refused("node " + std::to_string(v.node) + ": a view that holds what is said above");
    if (!WIFEXITED(status) || WEXITSTATUS(status) != 0) throw std::runtime_error("a view with 3D was not drawn");
    const auto get = [&](const std::string& file) {
      const auto bytes = reference::read_file(dir + "/" + file);
      if (bytes.size() != count * 3 * sizeof(float)) throw std::runtime_error("a view's " + file + " is of another size");
      std::vector<float> all(count * 3);
      std::memcpy(all.data(), bytes.data(), bytes.size());
      return all;
    };
    to = {.width = width, .height = height, .rgb = get("picture.f32"), .bent = {}, .error = get("error.f32")};
    return true;
  });
  if (frame >= evaluator->duration()) throw std::invalid_argument("the scene has " + std::to_string(evaluator->duration()) + " frames");

  if (crop[2] && (crop[0] < 0 || crop[1] < 0 || crop[0] + crop[2] > ask.width || crop[1] + crop[3] > ask.height))
    throw std::invalid_argument("--crop reaches out of the picture");
  if (crop[2] && !only.empty()) throw std::invalid_argument("takes --crop or --only");
  choices.width = ask.width, choices.height = ask.height, choices.threads = ask.threads;
  if (motion) {
    scene::Reader reader(package->container(), *evaluator, choices);
    std::set<std::string> beside;  // what shows and is not measured
    const auto read = [&](std::int64_t f) {
      scene::Reading r = reader.at(evaluator->grid().frame_start(f));
      for (const auto& [kind, nodes] : r.undrawn) beside.insert(kind + ": " + joined(nodes));
      if (r.overlay) beside.insert("overlay");
      for (const scene::Card& c : r.world.cards) beside.insert("card: " + c.name);
      return std::move(r.world);
    };
    scene::World before = read(frame);
    for (std::int64_t f = frame; f < frame + motion && f + 1 < evaluator->duration(); ++f) {
      scene::World after = read(f + 1);
      const auto seen = [&](const scene::Camera& c, const scene::Vec& p) -> std::optional<std::array<double, 2>> {
        const scene::Vec to = p - c.place.at;
        const double depth = -dot(to, c.place.z), size = c.height * (c.perspective ? depth : 1);
        if (!(depth > c.near)) return {};
        return std::array{(dot(to, c.place.x) / size + c.shift[0] + 0.5 * ask.width / ask.height) * ask.height, (0.5 - dot(to, c.place.y) / size - c.shift[1]) * ask.height};
      };
      std::vector<double> all;
      std::map<std::string, double> by;
      for (const scene::Body& a : before.bodies) {
        const auto same = std::find_if(after.bodies.begin(), after.bodies.end(), [&](const scene::Body& b) { return b.node == a.node; });
        // A formula may be cut elsewhere in the next frame: the same parameters are the same corner.
        const bool formula = a.shape->formula != nullptr;
        if (same == after.bodies.end() || formula != (same->shape->formula != nullptr) || (!formula && a.shape->points.size() != same->shape->points.size())) {
          beside.insert("comes, goes or has other corners: " + a.name);
          continue;
        }
        const scene::Body& b = *same;
        for (std::size_t k = 0; k < a.shape->points.size(); k += 1 + a.shape->points.size() / 2000) {
          const auto of = [&](const scene::Body& c) { return c.place.point(formula ? c.shape->formula->moves(a.shape->places[k][0], a.shape->places[k][1])[0] : c.shape->points[k]); };
          const scene::Vec from = of(a), to = of(b);
          if (!finite(from) || !finite(to)) continue;
          const auto p = seen(before.camera, from), q = seen(after.camera, to);
          if (!p || !q || (*p)[0] < 0 || (*p)[1] < 0 || (*p)[0] > ask.width || (*p)[1] > ask.height) continue;
          all.push_back(std::hypot((*p)[0] - (*q)[0], (*p)[1] - (*q)[1])), by[a.name] = std::max(by[a.name], all.back());
        }
      }
      for (const scene::Body& b : after.bodies)
        if (std::none_of(before.bodies.begin(), before.bodies.end(), [&](const scene::Body& a) { return a.node == b.node; }))
          beside.insert("comes, goes or has other corners: " + b.name);
      std::sort(all.begin(), all.end());
      const auto share = [&](double s) { return all.empty() ? 0 : all[std::size_t(s * double(all.size() - 1))]; };
      std::printf("frame %lld: half of them over %.2f, a tenth over %.2f, most %.2f; %zu of %zu bodies over 0.1\n", (long long)f, share(0.5), share(0.9), share(1),
                  std::size_t(std::count_if(by.begin(), by.end(), [](const auto& m) { return m.second > 0.1; })), by.size());
      before = std::move(after);
    }
    for (const std::string& s : beside) std::printf("not measured: %s\n", s.c_str());
    return 0;
  }
  held = held && (exact || steps > 1);  // without a shutter there is no other instant
  // The instants: the engine's steps, or for the exact shutter the middles of so many equal parts of it.
  const std::int64_t opens = evaluator->grid().frame_start(frame);
  const auto times_of = [&](int many) -> std::vector<std::int64_t> {
    if (steps && !exact) return evaluator->step_times(frame, {.steps = std::uint32_t(steps), .angle = std::uint32_t(angle)});
    if (!exact) return {opens};
    const std::int64_t length = (evaluator->grid().frame_start(frame + 1) - opens) * angle / 360;
    std::vector<std::int64_t> times;
    for (int k = 0; k < many; ++k) times.push_back(opens + length * (2 * k + 1) / (2 * many));
    return times;
  };
  if (!exact) choices.open.shutter = {.steps = std::uint32_t(std::max(steps, 1)), .angle = std::uint32_t(angle)};
  choices.view_tolerance = 0.4 * ask.tolerance;
  if (steps > 1 || exact) choices.shutter = {opens, opens + (evaluator->grid().frame_start(frame + 1) - opens) * angle / 360};
  // Every instant read and made ready; what of it all is told in `told`.
  struct Instants {
    std::vector<std::unique_ptr<const scene::Stage>> stages;
    std::vector<std::shared_ptr<const scene::Over>> overlays;  // one for each, or none, or null where nothing shows
    std::vector<std::shared_ptr<const scene::Over>> fixed;     // and of what lies over the finish
  };
  scene::Reading told;
  std::set<double> sends;  // World::surfaces_send at its instants
  const auto stages_of = [&](int many, scene::Choices with) {
    if (exact) {  // the views that lie on it have its instants
      with.open.since.clear();
      for (const std::int64_t t : times_of(many)) with.open.since.push_back(t - opens);
    }
    scene::Reader reader(package->container(), *evaluator, with);
    told = {}, sends.clear();
    std::vector<scene::World> worlds;
    std::set<std::uint32_t> around;
    Instants all;
    for (const std::int64_t t : times_of(many)) {
      scene::Reading one = reader.at(t, held ? std::optional(opens) : std::nullopt);
      if (!surface.empty()) one.world.surfaces = surface == "matte" ? scene::Surfaces::Matte : scene::Surfaces::Mirror;
      put_out(one.world, unlit);
      worlds.push_back(std::move(one.world)), around.merge(one.around_the_eye);
      all.overlays.push_back(one.overlay), all.fixed.push_back(one.fixed);
      told.departure = std::max(told.departure, one.departure), told.chords = std::max(told.chords, one.chords);
      told.stated_fills = one.stated_fills, told.says_what_surfaces_send = one.says_what_surfaces_send, sends.insert(one.world.surfaces_send);
      if (!one.shaders.types.empty()) told.shaders = one.shaders;
      told.traced = std::max(told.traced, one.traced), told.traced_departure = std::max(told.traced_departure, one.traced_departure), told.hidden = one.hidden, told.formulas = one.formulas, told.curves = one.curves, told.steps = one.steps, told.compared = one.compared;
      for (auto& [kind, nodes] : one.undrawn) told.undrawn[kind] = nodes;
    }
    std::string refused;
    for (const auto& [kind, nodes] : told.undrawn)
      if (!choices.leave_out.contains(kind)) refused += "\n  " + kind + ": " + joined(nodes);
    if (!refused.empty()) throw Refused("this frame holds what is not drawn yet:" + refused);
    for (const std::string& one : choices.hidden)
      if (!told.hidden.contains(one)) throw std::invalid_argument("--hide " + one + ": no surface that shows is called so or wears such a shader");
    if (choices.all_light && !choices.surfaces_send && !told.says_what_surfaces_send && !unlit.contains("sent"))
      throw Refused("the package doesn't say how much of what surfaces send on it wants (no automatic fill): --fill-light 1 where its script says nothing of fill_light, else that number");
    if (look.empty()) look = worlds[0].look;
    for (scene::World& w : worlds) scene::seen_within(w, around), scene::stand_apart(w);
    const scene::Trees trees(worlds);
    for (scene::World& w : worlds) w.thrown = {(thrown.many + worlds.size() - 1) / worlds.size(), thrown.radius, ask.seed};
    for (scene::World& w : worlds) all.stages.push_back(std::make_unique<const scene::Stage>(std::move(w), trees, ask.threads));
    return all;
  };
  static const struct : scene::Over {
    scene::Paint mean(int, int) const override { return {}; }
    double error(int, int) const override { return 0; }
    double alpha(double, double) const override { return 0; }
  } nothing;
  const auto drawn_of = [&](const Instants& all, const scene::Look& view, scene::Ask with) {
    const auto& o = all.overlays;
    if (std::any_of(o.begin(), o.end(), [](const auto& p) { return p != nullptr; }))
      for (std::size_t k = 0; k < (std::equal(o.begin() + 1, o.end(), o.begin()) ? 1 : o.size()); ++k) with.over.push_back(o[k] ? o[k].get() : &nothing);
    return scene::draw(all.stages, view, with);
  };
  std::size_t pixels = std::size_t(ask.width) * std::size_t(ask.height);
  if (!only.empty()) ask.only = read_raw_u8(only, ask.width, ask.height, 1).v;
  if (crop[2]) {
    ask.only.assign(pixels, 0);
    for (int y = 0; y < crop[3]; ++y) std::fill_n(ask.only.begin() + (std::ptrdiff_t(crop[1] + y) * ask.width + crop[0]), crop[2], std::uint8_t(1));
  }
  // A frame without 3D has no points: it is drawn by exact area, all of it (its background is what the 3D leaves of it).
  std::vector<std::int64_t> asked = times_of(instants);
  if (held) asked.push_back(opens);  // which may show what none of them does
  const bool flat = scene::is_flat(package->container(), *evaluator, asked);
  reference::FlatFrame drawing;
  std::optional<scene::Finish> finish;
  std::vector<std::shared_ptr<const scene::Over>> flat_fixed;
  const auto& of_scene = *package->container().package()->composition()->nodes();
  const bool has_world_layers = std::any_of(of_scene.begin(), of_scene.end(), [](const auto* n) { return n->world() && n->world()->size(); });
  // A flat pixel's channels are off together, and the way to other primaries takes them as what is another in each: where all three are off alike
  // by so much less at most (Rec. 2020's red, 0.63 0.33 0.04 of them).
  constexpr double kAlike = 1.42;
  bool has_finish = false;  // of its own, and not one that changes nothing, by which it comes to PQ
  // `itself`: the frame, with what its finish spreads; else another look at some of it.
  const auto flat_of = [&](int many, const std::vector<std::uint8_t>& some, bool itself) {
    const auto start = std::chrono::steady_clock::now();
    // Layers in the world move within the shutter as it says, whatever its steps; without them each instant is a picture.
    const bool layers = has_world_layers;
    const std::uint8_t* wanted = some.empty() ? nullptr : some.data();
    const eval::Shutter shutter{.steps = std::uint32_t(exact ? std::max(2, many) : std::max(1, steps)), .angle = std::uint32_t(exact || steps > 1 ? angle : 360)};
    if (has_finish) {
      const scene::Finish& f = *finish;
      const auto lit = [](const std::array<double, 3>& h) { return scene::Vec{h[0], h[1], h[2]}; };
      reference::UnderFinish under{.exposure = f.exposure, .gives = {}, .from = {}, .cells = scene::cells_for(ask.height)};
      if (itself && (f.bloom > 0 || f.halation > 0)) under.gives.push_back([&](const std::array<double, 3>& h) {
        const scene::Vec g = scene::gives_bloom(lit(h), f.bloom_from);
        return std::array{g.x, g.y, g.z, scene::gives_halation(lit(h), f.bloom_from)};
      }), under.from.push_back(f.bloom_from);
      if (itself && f.glare > 0) under.gives.push_back([&](const std::array<double, 3>& h) {
        const scene::Vec e = scene::gives_glare(lit(h), lit(h));
        return std::array{e.x, e.y, e.z, 0.0};
      }), under.from.push_back(1);
      const reference::BeforeFinish b = layers || !exact ? reference::draw_before_finish(package->container(), *evaluator, frame, shutter, ask.width, ask.height, under, ask.tolerance, wanted, ask.threads)
                                                         : reference::draw_before_finish(package->container(), *evaluator, times_of(many), ask.width, ask.height, under, ask.tolerance, wanted, ask.threads);
      if (itself) drawing = {.width = ask.width, .height = ask.height, .rgb = {}, .bent = {}, .error = {}, .instants = b.instants, .layers = b.layers, .traced = b.traced, .traced_departure = b.traced_departure};
      scene::Picture p{.width = ask.width, .height = ask.height};
      const auto u = std::make_shared<scene::Unfinished>();
      u->width = ask.width, u->height = ask.height, u->cells = under.cells, u->half_tan = b.half_tan;
      for (std::size_t i = 0; i < pixels * 3; ++i) {
        const double light = b.light[i], off = b.error[i], code = scene::encode(light);
        u->value.push_back(float(light)), u->value_error.push_back(float(pq ? kAlike * off : off));
        p.value.push_back(float(code)), p.error.push_back(float(255 * std::max(scene::encode(light + off) - code, 0.0)));
      }
      for (std::size_t i = 0; i < pixels; ++i) p.samples.push_back(some.empty() || some[i]);
      // Of the last changes their sizes are taken as what is another at each pixel, and their sum as what is off alike.
      const auto told = [&](const reference::BeforeFinish::Means& of, std::size_t first, std::size_t n, std::vector<float>& parts, std::vector<float>& error, std::vector<float>& off) {
        for (std::size_t i = 0; i < of.parts.size(); i += 4) parts.insert(parts.end(), of.parts.begin() + std::ptrdiff_t(i + first), of.parts.begin() + std::ptrdiff_t(i + first + n));
        for (std::size_t i = 0; i < of.change.size(); i += 4)
          for (std::size_t k = first; k < first + n; ++k) error.push_back(float(of.off[i + k])), off.push_back(float(of.change[i + k]));
      };
      std::size_t next = 0;
      if (itself && (f.bloom > 0 || f.halation > 0)) {
        const auto& of = b.given[next++];
        if (f.bloom > 0) {
          told(of, 0, 3, u->bloom, u->bloom_error, u->bloom_off);
          for (std::size_t i = 0; i < pixels * 4; ++i)
            if (i % 4 < 3) u->taken.push_back(float(of.mean[i])), u->taken_error.push_back(float(of.off[i]));
        }
        if (f.halation > 0) told(of, 3, 1, u->halation, u->halation_error, u->halation_off);
      }
      if (itself && f.glare > 0) told(b.given[next++], 0, 3, u->glare, u->glare_error, u->glare_off);
      struct Lies : scene::Over {
        Lies(reference::BeforeFinish::Fixed of, int width) : of_(std::move(of)), width_(width) {}
        std::size_t at(int x, int y) const { return (std::size_t(y) * std::size_t(width_) + std::size_t(x)) * 4; }
        scene::Paint mean(int x, int y) const override {
          const double* v = &of_.rgba[at(x, y)];
          return {{v[0], v[1], v[2]}, v[3]};
        }
        double error(int x, int y) const override { return double(*std::max_element(of_.error.begin() + std::ptrdiff_t(at(x, y)), of_.error.begin() + std::ptrdiff_t(at(x, y) + 4))); }
        double alpha(double x, double y) const override { return mean(int(x), int(y)).alpha; }
        reference::BeforeFinish::Fixed of_;
        int width_;
      };
      if (itself) {
        flat_fixed.clear();
        for (const auto& of : b.fixed) flat_fixed.push_back(std::make_shared<const Lies>(of, ask.width));
      }
      p.unfinished = u;
      p.seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
      return p;
    }
    reference::FlatFrame drawn;
    if (layers || !exact)
      drawn = reference::draw_flat(package->container(), *evaluator, frame, shutter, ask.width, ask.height, ask.tolerance, wanted, ask.threads, choices.laid ? &*choices.laid : nullptr);
    else drawn = reference::draw_flat(package->container(), *evaluator, times_of(many), ask.width, ask.height, ask.tolerance, wanted, ask.threads, choices.laid ? &*choices.laid : nullptr);
    scene::Picture p{.width = ask.width, .height = ask.height, .value = drawn.rgb, .error = drawn.error};
    if (finish) {
      const auto u = std::make_shared<scene::Unfinished>();
      u->width = ask.width, u->height = ask.height, u->cells = scene::cells_for(ask.height);
      for (std::size_t i = 0; i < pixels * 3; ++i) {
        const double code = double(p.value[i]), light = scene::decode(code);
        u->value.push_back(float(light)), u->value_error.push_back(float((pq ? kAlike : 1) * (scene::decode(code + double(p.error[i]) / 255) - light)));
      }
      p.unfinished = u, drawn.bent.clear();  // that is an ordinary screen's
    }
    if (itself) drawing = std::move(drawn);
    for (std::size_t i = 0; i < pixels; ++i) p.samples.push_back(some.empty() || some[i]);
    p.seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    return p;
  };
  if (flat && !choices.leave_out.empty()) throw Refused("--leave-out, of a frame without 3D");
  if (flat && !ask.places.empty()) throw Refused("--places, of a frame without 3D");
  if (flat && linear) throw Refused("--linear, of a frame without 3D");
  if (flat) {
    const std::int64_t at = reference::finish_time(package->container(), *evaluator, frame, {.steps = std::uint32_t(exact || steps > 1 ? 2 : 1), .angle = std::uint32_t(exact || steps > 1 ? angle : 360)});
    finish = finish_given ? finish_given : scene::finish_of(package->container(), *evaluator, at, false, true), has_finish = finish.has_value();
  } else if (!choices.leave_out.contains("finish")) finish = finish_given ? finish_given : scene::finish_of(package->container(), *evaluator, opens, pq), choices.finished = true, choices.under_finish = finish.has_value();
  const bool says_finish = finish.has_value();
  const scene::EffectsAt effects = choices.leave_out.contains("frame-effect") ? scene::EffectsAt{} : scene::effects_of(package->container(), *evaluator, opens, ask.width, ask.height, ask.threads);
  const bool bends = says_finish || (flat && has_world_layers);
  const scene::Output output = pq ? scene::Output::pq(bends) : scene::Output{.bends = bends};
  if ((pq || effects.made) && !finish) finish = scene::Finish{};  // that changes nothing: what comes after the look
  const Instants all = flat ? Instants{} : stages_of(instants, choices);
  scene::Reading reading = std::move(told);
  if (choices.grid && reading.formulas) reading.undrawn["formula-between-samples"];
  if (surface == "matte") reading.undrawn["gloss"];
  if (surface == "mirror") reading.undrawn["matte"];
  std::vector<scene::Look> looks;
  std::vector<std::string> of_looks;
  for (std::size_t from = 0, to; from <= look.size(); from = to + 1) {
    to = std::min(look.find(',', from), look.size());
    of_looks.push_back(look.substr(from, to - from));
    if (std::count(of_looks.begin(), of_looks.end(), of_looks.back()) > 1) throw std::invalid_argument("--look names a look twice");
  }
  if (flat && of_looks.size() > 1) throw Refused("--look with several, of a frame without 3D");
  for (const std::string& name : of_looks) looks.emplace_back(flat ? "none" : name, PALLADION_AGX_OCIO, choices.primaries);
  if (finish && !flat) {
    if (looks.size() > 1) throw Refused("--look with several, of a frame with a finish: --leave-out finish draws it without");
    if (ask.look_at != scene::LookAt::Place || !ask.places.empty()) throw Refused("--look-at pixel or --places, of a frame with a finish");
    if (finish->spreads() && !looks[0].has_peaks()) throw Refused("a finish that spreads light, by the look '" + looks[0].name() + "': no page says what that is for a brighter screen");
    if (pq && !looks[0].has_peaks()) throw Refused("--output pq, by the look '" + looks[0].name() + "'");
    const double e = finish->exposure;
    ask.glows = std::make_shared<const scene::Glows>(scene::Glows{*finish, looks[0].with(output.peak, e, pq), looks[0].has_peaks() ? looks[0].with(100, e) : looks[0].with(1, e), scene::Look("none", "", choices.primaries), output.peak, choices.primaries});
  }
  const scene::Look& view = ask.glows ? ask.glows->own : looks[0];
  for (std::size_t l = 1; l < looks.size(); ++l) ask.also.push_back(&looks[l]);
  ask.covered = linear;
  scene::Picture picture = flat ? flat_of(instants, ask.only, true) : drawn_of(all, view, ask);
  scene::Picture before_finish = picture;
  std::shared_ptr<scene::Unfinished> unfinished = picture.unfinished;
  std::vector<float> fixed;  // the mean composite of what lies over the finish, and its error
  const auto finish_it = [&] {
    if (!finish) return;
    fixed.clear();
    if (!flat) {
      const scene::Camera& c = all.stages[all.stages.size() / 2]->world().camera;
      unfinished->half_tan = c.perspective ? c.height / 2 : 0.2;
    }
    const auto& over = flat ? flat_fixed : all.fixed;
    picture.by_pixel.clear(), picture.by_pixel_error.clear();
    const bool lies_over = std::any_of(over.begin(), over.end(), [](const auto& p) { return p != nullptr; }), still = over.empty() || std::equal(over.begin() + 1, over.end(), over.begin());
    if (lies_over && still)
      for (int y = 0; y < ask.height; ++y)
        for (int x = 0; x < ask.width; ++x) {
          const scene::Paint p = over[0]->mean(x, y);
          for (const double v : {p.color.x, p.color.y, p.color.z, p.alpha, over[0]->error(x, y)}) fixed.push_back(float(v));
        }
    if (ask.only.empty()) {
      scene::Finished f = finish_with(*unfinished, *finish, output, looks[0].name(), ask.threads, effects.made);
      if (lies_over)
        for (std::size_t i = 0; i < pixels; ++i) {
          std::vector<scene::Fixed> paints;
          double error = 0;
          for (const auto& o : over) {
            const int x = int(i % std::size_t(ask.width)), y = int(i / std::size_t(ask.width));
            const scene::Paint p = o ? o->mean(x, y) : scene::Paint{};
            paints.push_back({p.color, p.alpha}), error = std::max(error, o ? o->error(x, y) : 0);
            if (still) break;
          }
          scene::lay_fixed(f, i, paints, error, output);
        }
      picture.value = std::move(f.value), picture.error = std::move(f.error);
    } else if (lies_over && !still) throw Refused("a part of a frame with a finish, over which something changes while the shutter is open");
  };
  finish_it();
  // A finish or an effect may make more of an error than it was: then the frame without 3D is drawn again, closer.
  const double tolerance = ask.tolerance;
  for (int round = 0; round < 3 && flat && finish && ask.only.empty(); ++round) {
    double worst = 0;
    for (const float e : picture.error) worst = std::max(worst, double(e));  // of one that is none, nothing
    if (!(worst > tolerance)) break;
    ask.tolerance *= std::clamp(0.7 * tolerance / worst, 1.0 / 16, 0.5);
    picture = flat_of(instants, ask.only, true), before_finish = picture, unfinished = picture.unfinished;
    finish_it();
  }
  ask.tolerance = tolerance;
  if (flat) reading.traced = std::size_t(drawing.traced), reading.traced_departure = drawing.traced_departure;

  // What more points do not better: every sixteenth pixel again with twice the instants, a formula's triangles twice as
  // close, or up to twice the mirrored steps. The two pictures' own errors are in the change too, so what they alone would make
  // is stated beside it.
  struct Change {
    std::string name;
    double rms = 0, largest = 0, noise = 0;
  };
  std::vector<std::vector<Change>> changes(looks.size());
  const auto again = [&](const std::string& name, int many, const scene::Choices& with) {
    scene::Ask some = ask;
    some.glows = nullptr;  // before the finish
    some.only.assign(pixels, 0);
    std::size_t n = 0;
    for (std::size_t i = 0; i < pixels; ++i) some.only[i] = scene::mix(i ^ 0x51) % 16 == 0 && (ask.only.empty() || ask.only[i]);
    const scene::Picture p = flat ? flat_of(many, some.only, false) : drawn_of(stages_of(many, with), view, some);
    const scene::Picture& picture = before_finish;
    for (std::size_t l = 0; l < looks.size(); ++l) {
      const scene::Picture &q = l ? p.others[l - 1] : p, &own = l ? picture.others[l - 1] : picture;
      Change c{name};
      n = 0;
      for (std::size_t i = 0; i < pixels * 3; ++i) {
        const double off = (double(q.value[i]) - own.value[i]) * 255;
        if (!std::isfinite(off)) continue;
        ++n, c.rms += off * off, c.largest = std::max(c.largest, std::fabs(off));
        c.noise += double(q.error[i]) * q.error[i] + double(own.error[i]) * own.error[i];
      }
      if (n) c.rms = std::sqrt(c.rms / double(n)), c.noise = std::sqrt(c.noise / double(n));
      changes[l].push_back(c);
    }
  };
  if (exact && !unchecked) again("instants", instants * 2, choices);
  if (reading.formulas && !choices.grid && !unchecked) {
    scene::Choices finer = choices;
    finer.finer *= 2;
    again("formula", instants, finer);
  }

  if (choices.mirror_steps && !unchecked) {  // what more steps would change: three at least, since light between two mirrors may come only at every second
    scene::Choices further = choices;
    further.mirror_steps = std::max(2 * choices.mirror_steps, choices.mirror_steps + 3);
    again("mirror_steps", instants, further);
  }

  const auto has_clear = [&] {  // at any instant
    return std::ranges::any_of(all.stages, [](const auto& stage) { return std::ranges::any_of(stage->world().bodies, [](const scene::Body& b) { return b.clear.has_value(); }); });
  };
  if (!flat && !unchecked && has_clear()) {
    // Light that is thrown is told by its mean about a place: over half as far, by as many ways for each.
    const scene::World::Thrown was = thrown;
    thrown.radius /= 2, thrown.many *= 4;
    again("thrown_over", instants, choices);
    thrown = was;
  }

  const std::array<int, 2> whole{ask.width, ask.height};
  if (crop[2]) {
    const auto cut = [&](auto& of, std::size_t each) {
      if (of.empty()) return;
      std::remove_reference_t<decltype(of)> some;
      for (int y = 0; y < crop[3]; ++y) {
        const auto row = of.begin() + std::ptrdiff_t((std::size_t(crop[1] + y) * std::size_t(whole[0]) + std::size_t(crop[0])) * each);
        some.insert(some.end(), row, row + std::ptrdiff_t(std::size_t(crop[2]) * each));
      }
      of = std::move(some);
    };
    const auto cut_shown = [&](scene::Picture& p) { cut(p.value, 3), cut(p.error, 3), cut(p.by_pixel, 3), cut(p.by_pixel_error, 3); };
    cut_shown(picture), cut(drawing.bent, 3), cut(picture.samples, 1), cut(picture.radiance, 3), cut(picture.radiance_error, 3);
    for (scene::Picture& p : picture.others) cut_shown(p);
    if (unfinished) {
      scene::Unfinished& u = *unfinished;
      const std::size_t parts = std::size_t(u.cells) * std::size_t(u.cells);
      if (!u.seen_count.empty()) {  // so many numbers for each pixel
        std::vector<float> some;
        std::size_t from = 0;
        for (std::size_t p = 0; p < u.seen_count.size(); ++p) {
          const std::size_t n = std::size_t(u.seen_count[p]) * scene::Places::kNumbers, x = p % std::size_t(whole[0]), y = p / std::size_t(whole[0]);
          if (x >= std::size_t(crop[0]) && x < std::size_t(crop[0] + crop[2]) && y >= std::size_t(crop[1]) && y < std::size_t(crop[1] + crop[3])) some.insert(some.end(), u.seen.begin() + std::ptrdiff_t(from), u.seen.begin() + std::ptrdiff_t(from + n));
          from += n;
        }
        u.seen = std::move(some), cut(u.seen_count, 1), cut(u.seen_from, 1);
      }
      cut(u.value, 3), cut(u.value_error, 3), cut(u.taken, 3), cut(u.taken_error, 3), cut(u.bloom, 3 * parts), cut(u.bloom_error, 3), cut(u.halation, parts), cut(u.halation_error, 1);
      cut(u.glare, 3 * parts), cut(u.glare_error, 3), cut(u.bloom_off, 3), cut(u.halation_off, 1), cut(u.glare_off, 3), cut(fixed, 5), u.width = crop[2], u.height = crop[3];
    }
    pixels = std::size_t(crop[2]) * std::size_t(crop[3]), ask.width = crop[2], ask.height = crop[3];
  }
  if (finish) write_unfinished(out + "/unfinished", whole, *unfinished, *finish, output, looks[0].name(), choices.primaries, fixed, effects.names.size(), opens, package->container().package_hash.hex());
  if (terms && !all.stages.empty()) {
    std::filesystem::create_directories(out);
    std::vector<float> f(std::size_t(ask.height) * std::size_t(ask.width) * 22);
    std::atomic<int> next = 0;
    std::vector<std::jthread> pool;
    for (int i = 0; i < ask.threads; ++i)
      pool.emplace_back([&] {
        for (int y; (y = next++) < ask.height;)
          for (int x = 0; x < ask.width; ++x)
            if (const auto one = all.stages[0]->terms((crop[0] + x + 0.5) / whole[0], (crop[1] + y + 0.5) / whole[1], double(whole[0]) / whole[1]))
              std::copy(one->begin(), one->end(), f.begin() + std::ptrdiff_t(std::size_t(y) * std::size_t(ask.width) + std::size_t(x)) * 22);
      });
    pool.clear();
    write_raw(out + "/terms.f32", f.data(), f.size() * sizeof(float));
  }
  if (fronts && !all.stages.empty()) {
    std::filesystem::create_directories(out);
    std::vector<float> f;
    for (int y = 0; y < ask.height; ++y)
      for (int x = 0; x < ask.width; ++x) {
        const scene::Stage::Front one = all.stages[0]->front((crop[0] + x + 0.5) / whole[0], (crop[1] + y + 0.5) / whole[1], double(whole[0]) / whole[1]);
        f.insert(f.end(), {float(one.depth), float(one.normal.x), float(one.normal.y), float(one.normal.z)});
      }
    write_raw(out + "/fronts.f32", f.data(), f.size() * sizeof(float));
  }
  std::size_t broken = 0;
  const std::string whole_out = out;
  for (std::size_t l = 0; l < looks.size(); ++l) {
    const scene::Picture& shown = l ? picture.others[l - 1] : picture;
    const std::string out = l ? whole_out + "/" + looks[l].name() : whole_out;
    std::filesystem::create_directories(out);
    write_raw(out + "/picture.f32", shown.value.data(), shown.value.size() * sizeof(float));
    if (pq && ask.only.empty()) write_pq(out + "/pq.f32", shown.value);
    if (!drawing.bent.empty()) write_raw(out + "/bent.f32", drawing.bent.data(), drawing.bent.size() * sizeof(float));
    write_raw(out + "/error.f32", shown.error.data(), shown.error.size() * sizeof(float));
    if (!shown.by_pixel.empty()) {
      write_raw(out + "/picture_pixel.f32", shown.by_pixel.data(), shown.by_pixel.size() * sizeof(float));
      write_raw(out + "/error_pixel.f32", shown.by_pixel_error.data(), shown.by_pixel_error.size() * sizeof(float));
    }
    write_raw(out + "/points.u32", picture.samples.data(), picture.samples.size() * sizeof(std::uint32_t));
    if (linear) {
      write_raw(out + "/radiance.f32", picture.radiance.data(), picture.radiance.size() * sizeof(float));
      write_raw(out + "/radiance_error.f32", picture.radiance_error.data(), picture.radiance_error.size() * sizeof(float));
    }
    ImageU8 png{ask.width, ask.height, 3, std::vector<std::uint8_t>(pixels * 3)};
    std::uint32_t fewest = 0xFFFFFFFFu, highest = 0;
    double points = 0;
    const std::vector<float>& seen = drawing.bent.empty() ? shown.value : drawing.bent;
    std::size_t drawn = 0, above = 0;
    for (std::size_t i = 0; i < pixels; ++i) {
      if (!picture.samples[i]) continue;
      ++drawn, points += picture.samples[i];
      fewest = std::min(fewest, picture.samples[i]), highest = std::max(highest, picture.samples[i]);
      float error = 0;
      for (std::size_t k = 0; k < 3; ++k) png.v[i * 3 + k] = std::isfinite(seen[i * 3 + k]) ? to_code(seen[i * 3 + k]) : 255, error = std::max(error, shown.error[i * 3 + k]);
      bool whole = true;
      for (std::size_t k = 0; k < 3; ++k) whole &= std::isfinite(shown.value[i * 3 + k]) && std::isfinite(shown.error[i * 3 + k]);
      broken += !whole, above += !whole || error > ask.tolerance;
    }
    write_png(out + "/picture.png", png);

    cli::Json j;
    j.obj();
    j.kv("package", package->container().package_hash.hex()).kv("scene", std::filesystem::path(file).stem().string());
    j.kv("frame", (long long)frame).kv("width", ask.width).kv("height", ask.height);
    if (crop[2]) j.key("crop").obj().kv("x", crop[0]).kv("y", crop[1]).kv("of_width", whole[0]).kv("of_height", whole[1]).end();
    if (exact) j.kv("shutter", "exact").kv("angle", angle).kv("instants", instants);
    else if (steps > 1) j.key("shutter").obj().kv("steps", steps).kv("angle", angle).end();
    else j.key("shutter").obj().kv("steps", 1).end();
    j.kv("look", looks[l].name()).kv("look_definition", looks[l].definition()).kv("primaries", choices.primaries == scene::Primaries::Srgb ? "srgb" : "rec2020").kv("look_at", ask.look_at == scene::LookAt::Place ? "place" : "pixel");
    if (pq) j.kv("output", "pq").kv("primaries_of_picture", ask.only.empty() ? "rec2020" : flat ? "srgb: before the finish" : "srgb: before the finish, held at white");
    if (effects.made) {
      j.key("effects").arr();
      for (const std::string& n : effects.names) j.val(n);
      j.end();
      if (!ask.only.empty()) j.kv("effects_are", "not done to a part of the frame: --finish-of");
    }
    if (!flat || says_finish) {
      j.key("finish").obj().kv("is", says_finish ? ask.only.empty() ? "finish-2" : "not laid on a part of the frame: --finish-of" : reading.undrawn.contains("finish") || choices.leave_out.contains("finish") ? "left out" : "none");
      if (finish_given) j.kv("given", "--finish");
      if (says_finish) {
        const auto of = [&](const char* name, const scene::Vec& v) { j.key(name).arr().val(v.x).val(v.y).val(v.z).end(); };
        j.kv("exposure", finish->exposure).kv("bloom", finish->bloom).kv("bloom_from", finish->bloom_from).kv("halation", finish->halation).kv("glare", finish->glare).kv("corners", finish->corners);
        j.kv("contrast", finish->contrast).kv("contrast_around", finish->contrast_around).kv("saturation", finish->saturation), of("tint_darks", finish->darks), of("tint_lights", finish->lights);
        // The spread light is a pixel's mean, told by so many parts of each pixel's side; what the bloom takes is taken at each place.
        j.kv("grain_stated_not_drawn", finish->grain).kv("dither", "none").kv("spread", "a pixel's mean").kv("cells", unfinished->cells).kv("cells_leave", "under 0.0034 of the narrowest glow's height");
        if (!flat) j.kv("comes_over_3d", "by the look's shoulder, at each place and moment");
      }
      j.end();
    }
    // How much of the errors stated is what the look of a mean over few points may leave, in codes.
    if (!flat && ask.look_at == scene::LookAt::Place) j.key("look_bias").obj().kv("mean", shown.look_bias).kv("most", shown.look_bias_most).end();
    if (!flat && ask.look_at == scene::LookAt::Place) j.kv("shown_before_light", "keeps its part");  // root I4 with F and V, of 2026-12-25
    j.kv("held_at_opening", held || (!exact && steps <= 1)).kv("renderer", kRenderer);
    if (choices.all_light && !sends.empty()) j.kv("stated_fills_left_out", reading.stated_fills.size()).kv("fill_light", *sends.rbegin()).kv("fill_light_least", *sends.begin()).kv("fill_light_said_by", choices.surfaces_send ? "the caller" : reading.says_what_surfaces_send ? "the package" : "nobody").kv("color_past_range", "matte");
    else if (!all.stages.empty()) j.kv("fill_rule", "measured-" + std::to_string(int(choices.fill_rule) + 1)).kv("fill_reach", all.stages[0]->world().fill.reach).kv("fill_whole", choices.fill_whole).kv("sent_light_places", all.stages[0]->world().fill.places.size()).kv("color_past_range", "matte");
    std::set<std::uint32_t> past_range;  // the surfaces whose stated colour, or a corner's, is so at an instant; palettes are not looked into
    for (const auto& stage : all.stages)
      for (const scene::Body& b : stage->world().bodies) {
        const auto past = [](const scene::Vec& c) { return std::min({c.x, c.y, c.z}) < 0 || std::max({c.x, c.y, c.z}) > 1; };
        const auto& corners = b.shape->colors;
        if (corners.empty() ? past(b.color) : std::any_of(corners.begin(), corners.end(), [&](const scene::Vec& c) { return past(b.color * c); })) past_range.insert(b.node);
      }
    j.kv("surfaces_stated_past_range", past_range.size());
    if (flat) j.kv("world_layers", drawing.layers);
    else {  // the lens at the first instant and at the last
      const scene::Camera &a = all.stages.front()->world().camera, &z = all.stages.back()->world().camera;
      const auto both = [&](const char* name, double first, double last) { j.key(name).arr().val(first).val(last).end(); };
      both("aperture", a.aperture, z.aperture), both("focus_distance", std::max(a.focus, a.near), std::max(z.focus, z.near));
      both("lens_shift_x", a.shift[0], z.shift[0]), both("lens_shift_y", a.shift[1], z.shift[1]);  // of the picture's height
    }
    j.kv("light", choices.all_light ? "all" : "page").kv("mirror", choices.all_light ? "all" : neighbours ? "neighbours" : "sky").kv("mirror_steps", choices.mirror_steps);
    if (ask.places.empty()) j.kv("pixel", "whole");
    else j.kv("pixel", std::to_string(ask.places.size()) + " places");
    j.kv("least", int(ask.least) * scene::kBatches);
    if (!flat && has_clear())
      j.key("thrown_light").obj().kv("ways", (unsigned long long)thrown.many).kv("over_pixels", thrown.radius).end();
    // A light that comes to a pixel by less than about so much of the lens, the shutter, its area or the directions from what
    // it shows may be missing from it, and from the errors stated: the pixels with the fewest points met it with a chance of 19 in 20.
    if (!flat && drawn) j.kv("least_share", 3.0 / fewest);
    j.kv("seed", (unsigned long long)ask.seed).kv("tolerance", ask.tolerance).kv("samples_times", int(ask.times));
    j.key("samples").obj().kv("min", drawn ? int(fewest) : 0).kv("mean", drawn ? points / double(drawn) : 0).kv("max", int(highest)).end();
    j.kv("pixels", drawn).kv("pixels_above_tolerance", above).kv("pixels_not_finite", broken);
    if (finish) j.kv("step_change_covers", "the picture before its finish, up to white");
    j.key("step_change").obj();  // before the finish; rms over a sixteenth of the pixels, in codes
    for (const Change& c : changes[l]) j.kv(c.name, c.rms).kv(c.name + "_largest", c.largest).kv(c.name + "_noise", c.noise);
    j.end();
    j.kv("formula_surfaces", reading.formulas).kv("formula_departure_pixels", reading.departure).kv("formula_finer", choices.finer);
    j.kv("samples_read_as_curves", reading.curves).kv("tables_read_as_steps", reading.steps);
    if (reading.compared[0] + reading.compared[1] > 0)
      j.key("samples_compared").obj().kv("read_by_eval", std::size_t(reading.compared[0])).kv("written_out", std::size_t(reading.compared[1])).kv("largest_value_difference", reading.compared[2]).kv("largest_slope_difference", reading.compared[3]).end();
    j.kv("flat", flat).kv("traced_curves", reading.traced).kv("traced_departure_pixels", reading.traced_departure);
    j.kv("overlay", flat || std::any_of(all.overlays.begin(), all.overlays.end(), [](const auto& p) { return p != nullptr; }));
    if (!all.stages.empty()) j.kv("camera_exposure", all.stages[0]->world().camera.exposure());
    j.kv("cards", flat ? 0 : all.stages[0]->world().cards.size()).kv("card_paths", choices.card_paths).kv("cards_mirror", choices.cards_mirror).kv("card_chords_pixels", reading.chords);
    if (!flat && !all.stages[0]->world().air.empty()) {
      // Seen by the eye and in mirrors, there as far as `far` where a way meets nothing; nothing that lights a surface is dimmed by it.
      std::size_t covers = 0;
      for (const scene::Density& d : all.stages[0]->world().air) covers += d.covers;
      j.key("air").obj().kv("light", all.stages[0]->world().air.size() - covers).kv("mist", covers).kv("dims", choices.all_light ? "all light" : "what is seen").end();
    }
    if (!flat && !all.stages[0]->world().lines.empty()) j.key("lines").obj().kv("curves", all.stages[0]->world().lines.size()).kv("seen_by", "the eye alone").kv("joints", "round").end();
    if (const auto& own = reading.shaders; !own.types.empty()) {
      const auto list = [](const std::set<std::string>& of) {
        std::string all;
        for (const std::string& s : of) all += (all.empty() ? "" : " ") + s;
        return all;
      };
      j.key("shaders").obj().kv("types", list(own.types)).kv("compiler", scene::Code::compiler()).kv("module", own.module).kv("shared", list(own.shared)).end();
    }
    if (!reading.hidden.empty()) {
      std::string all;
      for (const auto& [one, many] : reading.hidden) all += (all.empty() ? "" : ",") + one + " " + std::to_string(many);
      j.kv("hidden", all);
    }
    if (!unlit.empty()) {
      std::string all;
      for (const std::string& one : unlit) all += (all.empty() ? "" : ",") + one;
      j.kv("without", all);
    }
    j.key("left_out").obj();
    for (const auto& [kind, nodes] : reading.undrawn) j.kv(kind, nodes.size());
    j.end();
    j.kv("rays", (unsigned long long)picture.rays).kv("seconds", picture.seconds).kv("threads", ask.threads);
    j.end();
    write_raw(out + "/record.json", j.text().data(), j.text().size());
    std::printf("%zu pixels in %.1f s, %.0f points each, %.1f million rays a second; %zu above %g codes%s%s\n", drawn, picture.seconds,
                drawn ? points / double(drawn) : 0, double(picture.rays) / std::max(picture.seconds, 1e-9) / 1e6, above, ask.tolerance, looks.size() > 1 ? ", " : "", looks.size() > 1 ? looks[l].name().c_str() : "");
  }
  if (broken) throw std::runtime_error(std::to_string(broken) + " pixels are no numbers");
  return 0;
}

}  // namespace

int main(int argc, char** argv) {
  try {
    return run(argc, argv);
  } catch (const std::invalid_argument& e) {
    std::fprintf(stderr, "pld-exact-frame: %s\n\n%s", e.what(), kUsage);
    for (const auto& [k, what] : scene::may_leave_out()) std::fprintf(stderr, "      %-18s %s\n", k.c_str(), what.c_str());
    return 2;
  } catch (const Refused& e) {
    std::fprintf(stderr, "pld-exact-frame: %s\n", e.what());
    return 3;
  } catch (const std::exception& e) {
    std::fprintf(stderr, "pld-exact-frame: %s\n", e.what());
    return 1;
  }
}
