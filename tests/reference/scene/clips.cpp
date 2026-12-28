#include "clips.h"

#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <map>
#include <mutex>
#include <sstream>

#include "palladion/ir/footage.h"
#include "palladion/reference/scene_picture.h"

extern char** environ;

namespace palladion::reference::scene {
namespace {
namespace fs = std::filesystem;

double linear(double v) { return v <= 0.04045 ? v / 12.92 : std::pow((v + 0.055) / 1.055, 2.4); }
double encoded(double v) { return v <= 0.0031308 ? 12.92 * v : 1.055 * std::pow(v, 1 / 2.4) - 0.055; }
double held(double v) { return std::clamp(v, 0.0, 1.0); }

using M3 = std::array<std::array<double, 3>, 3>;
M3 inverse(const M3& m) {
  const auto minor = [&](int r, int c) {
    const int a = (r + 1) % 3, b = (r + 2) % 3, d = (c + 1) % 3, e = (c + 2) % 3;
    return m[std::size_t(a)][std::size_t(d)] * m[std::size_t(b)][std::size_t(e)] - m[std::size_t(a)][std::size_t(e)] * m[std::size_t(b)][std::size_t(d)];
  };
  const double det = m[0][0] * minor(0, 0) + m[0][1] * minor(0, 1) + m[0][2] * minor(0, 2);
  M3 out{};
  for (int r = 0; r < 3; ++r)
    for (int c = 0; c < 3; ++c) out[std::size_t(r)][std::size_t(c)] = minor(c, r) / det;
  return out;
}
// From light over primaries at these places to XYZ, white being D65.
M3 to_xyz(const std::array<double, 6>& xy) {
  M3 m{};
  for (std::size_t k = 0; k < 3; ++k) m[0][k] = xy[2 * k] / xy[2 * k + 1], m[1][k] = 1, m[2][k] = (1 - xy[2 * k] - xy[2 * k + 1]) / xy[2 * k + 1];
  const std::array<double, 3> white{0.3127 / 0.3290, 1, (1 - 0.3127 - 0.3290) / 0.3290};
  const M3 back = inverse(m);
  for (std::size_t k = 0; k < 3; ++k) {
    const double s = back[k][0] * white[0] + back[k][1] * white[1] + back[k][2] * white[2];
    for (auto& row : m) row[k] *= s;
  }
  return m;
}
std::array<double, 6> places(unsigned primaries) {
  switch (primaries) {
    case 1: case 2: return {0.640, 0.330, 0.300, 0.600, 0.150, 0.060};
    case 5: return {0.640, 0.330, 0.290, 0.600, 0.150, 0.060};
    case 6: case 7: return {0.630, 0.340, 0.310, 0.595, 0.155, 0.070};
    case 9: return {0.708, 0.292, 0.170, 0.797, 0.131, 0.046};
    case 12: return {0.680, 0.320, 0.265, 0.690, 0.150, 0.060};
    default: throw Refused("footage over primaries " + std::to_string(primaries) + " of H.273");
  }
}

// ST 2084, of cd/m2.
double pq(double light) {
  const double y = std::pow(std::max(light, 0.0) / 10000, 2610 / 16384.0);
  return std::pow((3424 / 4096.0 + 2413 / 128.0 * y) / (1 + 2392 / 128.0 * y), 2523 / 32.0);
}
double from_pq(double v) {
  const double p = std::pow(std::max(v, 0.0), 32 / 2523.0);
  return 10000 * std::pow(std::max(p - 3424 / 4096.0, 0.0) / (2413 / 128.0 - 2392 / 128.0 * p), 16384 / 2610.0);
}
constexpr double kPaper = 203, kScreen = 1000;
// BT.2390's roll-off from a screen of 1,000 cd/m2 to one whose peak is paper's white.
double rolled(double light) {
  const double top = pq(kScreen), e = std::min(pq(light) / top, 1.0), most = pq(kPaper) / top, knee = 1.5 * most - 0.5;
  if (e < knee) return light;
  const double t = (e - knee) / (1 - knee), t2 = t * t, t3 = t2 * t;
  return from_pq(top * ((2 * t3 - 3 * t2 + 1) * knee + (t3 - 2 * t2 + t) * (1 - knee) + (3 * t2 - 2 * t3) * most));
}
// A pixel of PQ or HLG as light over its own primaries, paper at 1.
void shown_flat(std::array<double, 3>& c, bool hlg) {
  if (hlg) {
    constexpr double a = 0.17883277, b = 1 - 4 * a;
    const double k = 0.5 - a * std::log(4 * a);
    for (double& v : c) v = v <= 0.5 ? v * v / 3 : (std::exp((v - k) / a) + b) / 12;
    const double y = 0.2627 * c[0] + 0.6780 * c[1] + 0.0593 * c[2], gain = y > 0 ? kScreen * std::pow(y, 0.2) : 0;
    for (double& v : c) v *= gain;
  } else {
    for (double& v : c) v = from_pq(v);
  }
  const double most = std::max({c[0], c[1], c[2]}), part = most > 0 ? rolled(most) / most / kPaper : 0;
  for (double& v : c) v *= part;
}

// What a program writes; a file of its own beside, since a frame may be large.
std::string said_by(const std::vector<std::string>& words) {
  char name[] = "/tmp/pld-exact-clip.XXXXXX";
  const int file = mkstemp(name);
  if (file < 0) throw std::runtime_error("no file to write a clip's frame to");
  std::vector<char*> argv;
  for (const std::string& w : words) argv.push_back(const_cast<char*>(w.c_str()));
  argv.push_back(nullptr);
  posix_spawn_file_actions_t to;
  posix_spawn_file_actions_init(&to);
  posix_spawn_file_actions_adddup2(&to, file, 1);
  pid_t pid = 0;
  const int failed = posix_spawnp(&pid, argv[0], &to, nullptr, argv.data(), environ);
  posix_spawn_file_actions_destroy(&to);
  int status = 0;
  if (!failed) waitpid(pid, &status, 0);
  close(file);
  std::ifstream in(name, std::ios::binary);
  std::string out{std::istreambuf_iterator<char>(in), {}};
  unlink(name);
  if (failed || !WIFEXITED(status) || WEXITSTATUS(status) != 0) throw std::runtime_error(words[0] + " doesn't read " + words.back());
  return out;
}

// A file, as it is asked for its frames.
struct File {
  std::string path, format;
  std::vector<double> times;  // of its frames, in seconds, as they are decoded
  explicit File(const fs::path& at) : path(at.string()) {
    if (!fs::exists(at)) throw Refused("footage whose file is not in the store: " + path);
    format = said_by({"ffprobe", "-v", "error", "-select_streams", "v:0", "-show_entries", "stream=pix_fmt", "-of", "csv=p=0", path});
    format = format.substr(0, format.find_first_of(",\r\n"));
  }
  std::int64_t frame_near(double seconds) {  // after the first's
    if (times.empty()) {
      // Those that the decoder gives, by which ffmpeg counts them too, in the file's own ticks.
      const std::string tick = said_by({"ffprobe", "-v", "error", "-select_streams", "v:0", "-show_entries", "stream=time_base", "-of", "csv=p=0", path});
      const std::size_t over = tick.find('/');
      if (over == std::string::npos) throw Refused("footage whose frames have no times");
      const double by = std::stod(tick) / std::stod(tick.substr(over + 1));
      std::istringstream in(said_by({"ffprobe", "-v", "error", "-select_streams", "v:0", "-show_entries", "frame=best_effort_timestamp", "-of", "csv=p=0", path}));
      for (std::string line; std::getline(in, line);) {
        if (line.empty()) continue;
        if (line[0] == 'N') throw Refused("footage with a frame that has no time");
        times.push_back(double(std::stoll(line)) * by);
        if (times.size() > 1 && !(times.back() > times[times.size() - 2])) throw Refused("footage whose frames don't follow one another in time");
      }
      if (times.empty()) throw Refused("footage whose frames have no times");
    }
    std::size_t best = 0;
    for (std::size_t k = 1; k < times.size(); ++k)
      if (std::fabs(times[k] - times[0] - seconds) < std::fabs(times[best] - times[0] - seconds) - 1e-9) best = k;
    return std::int64_t(best);
  }
  ClipFrame frame(std::int64_t n, int width, int height) const {
    ClipFrame f{.width = width, .height = height, .y = {}, .cb = {}, .cr = {}, .alpha = {}};
    // Its planes as they are; what is packed is asked for by planes, of the same numbers.
    std::string held_as = format, name = format;
    static const std::array<const char*, 10> packed{"rgb24", "bgr24", "rgba", "bgra", "argb", "abgr", "rgb0", "bgr0", "0rgb", "0bgr"};
    if (std::find(packed.begin(), packed.end(), format) != packed.end()) held_as = name = format.find('a') != std::string::npos ? "gbrap" : "gbrp";
    if (format == "rgb48le" || format == "rgba64le" || format == "rgb48be" || format == "rgba64be") held_as = name = format.find('a') != std::string::npos ? "gbrap16le" : "gbrp16le";
    if (name.ends_with("le")) {
      std::size_t from = name.size() - 2;
      while (from > 0 && name[from - 1] >= '0' && name[from - 1] <= '9') --from;
      f.bits = from < name.size() - 2 ? std::stoi(name.substr(from)) : 0, name.resize(from);
    }
    const bool grey = name == "gray", rgb = name == "gbrp" || name == "gbrap", alpha = name.starts_with("yuva") || name == "gbrap";
    f.half_across = f.half_down = false;
    if (name == "yuv420p" || name == "yuvj420p" || name == "yuva420p") f.half_across = f.half_down = true;
    else if (name == "yuv422p" || name == "yuvj422p" || name == "yuva422p") f.half_across = true;
    else if (!grey && !rgb && name != "yuv444p" && name != "yuvj444p" && name != "yuva444p") throw Refused("footage whose pixels are held as " + format);
    if (f.bits < 8 || f.bits > 16) throw Refused("footage whose pixels are held as " + format);
    std::vector<std::string> ask{"ffmpeg", "-hide_banner", "-loglevel", "error", "-noautorotate", "-i", "file:" + path, "-map", "0:v:0", "-vf", "select=eq(n\\," + std::to_string(n) + ")", "-fps_mode", "passthrough", "-frames:v", "1"};
    if (held_as != format) ask.insert(ask.end(), {"-pix_fmt", held_as});
    ask.insert(ask.end(), {"-f", "rawvideo", "-"});
    const std::string raw = said_by(ask);
    const std::size_t w = std::size_t(width), h = std::size_t(height), cw = f.half_across ? (w + 1) / 2 : w, ch = f.half_down ? (h + 1) / 2 : h, wide = f.bits > 8 ? 2 : 1;
    if (raw.size() != (w * h * (alpha ? 2 : 1) + (grey ? 0 : 2 * cw * ch)) * wide) throw Refused("footage whose frame " + std::to_string(n) + " is of another size than the package says");
    std::size_t at = 0;
    const auto plane = [&](std::vector<std::uint16_t>& to, std::size_t count) {
      to.resize(count);
      for (std::uint16_t& v : to) {
        v = std::uint8_t(raw[at]);
        if (wide == 2) v = std::uint16_t(v | std::uint8_t(raw[at + 1]) << 8);
        at += wide;
      }
    };
    plane(f.y, w * h);
    if (!grey) plane(f.cb, cw * ch), plane(f.cr, cw * ch);
    if (alpha) plane(f.alpha, w * h);
    return f;
  }
};
}  // namespace

namespace {
/// Where black lies in a frame's numbers, how far white from it, and how much a colour's difference may be.
struct Range {
  double black, luma, chroma, middle, most;
  Range(int bits, bool full) {
    const double scale = double(1 << (bits - 8));
    most = double((1 << bits) - 1), black = full ? 0 : 16 * scale, luma = full ? most : 219 * scale, chroma = full ? most : 224 * scale, middle = 128 * scale;
  }
};
}  // namespace

std::vector<double> brightness(const ClipFrame& f, const ClipColour& c) {
  const Range r(f.bits, c.full);
  std::vector<double> out;
  const bool rgb = c.matrix == 0 && !f.cb.empty();
  for (std::size_t p = 0; p < f.y.size(); ++p) out.push_back(held(((rgb ? 0.7152 * f.y[p] + 0.0722 * f.cb[p] + 0.2126 * f.cr[p] : double(f.y[p])) - r.black) / r.luma));
  return out;
}

std::vector<double> colours(const ClipFrame& f, const ClipColour& c, const std::vector<double>& under) {
  const auto [black, luma, chroma, middle, most] = Range(f.bits, c.full);
  double kr = 0, kb = 0;
  if (c.matrix == 1) kr = 0.2126, kb = 0.0722;
  else if (c.matrix == 5 || c.matrix == 6) kr = 0.299, kb = 0.114;
  else if (c.matrix == 9) kr = 0.2627, kb = 0.0593;
  else if (c.matrix == 0 ? f.half_across || f.half_down : !f.cb.empty()) throw Refused("footage by matrix " + std::to_string(c.matrix) + " of H.273");
  const bool pq_file = c.transfer == 16, hlg = c.transfer == 18;
  if (!pq_file && !hlg && c.transfer != 1 && c.transfer != 2 && c.transfer != 6 && c.transfer != 13 && c.transfer != 14 && c.transfer != 15) throw Refused("footage by transfer " + std::to_string(c.transfer) + " of H.273");
  const auto from = places(c.primaries), own = places(1);
  const bool other = from != own;
  M3 to{};
  if (other) {
    const M3 a = to_xyz(from), b = inverse(to_xyz(own));
    for (std::size_t r = 0; r < 3; ++r)
      for (std::size_t k = 0; k < 3; ++k) to[r][k] = b[r][0] * a[0][k] + b[r][1] * a[1][k] + b[r][2] * a[2][k];
  }
  const int cw = f.half_across ? (f.width + 1) / 2 : f.width, ch = f.half_down ? (f.height + 1) / 2 : f.height;
  if ((f.half_across || f.half_down) && c.chroma_at > 2) throw Refused("footage whose chroma lies at place " + std::to_string(c.chroma_at) + " of H.273");
  // Where the first sample sits, in pixels of luma from the middle of the first.
  const double across = f.half_across && c.chroma_at == 1 ? 0.5 : 0, down = f.half_down && c.chroma_at != 2 ? 0.5 : 0;
  const auto spread = [&](const std::vector<std::uint16_t>& plane, int x, int y) {
    const double u = std::clamp((x - across) / (f.half_across ? 2 : 1), 0.0, cw - 1.0), v = std::clamp((y - down) / (f.half_down ? 2 : 1), 0.0, ch - 1.0);
    const int i = int(u), j = int(v), i1 = std::min(i + 1, cw - 1), j1 = std::min(j + 1, ch - 1);
    const auto at = [&](int p, int q) { return double(plane[std::size_t(q) * std::size_t(cw) + std::size_t(p)]); };
    const double a = at(i, j) + (at(i1, j) - at(i, j)) * (u - i), b = at(i, j1) + (at(i1, j1) - at(i, j1)) * (u - i);
    return (a + (b - a) * (v - j) - middle) / chroma;
  };
  std::vector<double> out;
  out.reserve(f.y.size() * 3);
  for (int y = 0; y < f.height; ++y)
    for (int x = 0; x < f.width; ++x) {
      const std::size_t p = std::size_t(y) * std::size_t(f.width) + std::size_t(x);
      const double l = (double(f.y[p]) - black) / luma;
      double r = l, g = l, b = l;
      if (c.matrix == 0 && !f.cb.empty()) r = (double(f.cr[p]) - black) / luma, b = (double(f.cb[p]) - black) / luma;
      else if (!f.cb.empty()) {
        const double cb = spread(f.cb, x, y), cr = spread(f.cr, x, y);
        r = l + 2 * (1 - kr) * cr, b = l + 2 * (1 - kb) * cb, g = (l - kr * r - kb * b) / (1 - kr - kb);
      }
      if (!under.empty()) {
        const double by = under[p] > 0 ? 1 / under[p] : 0;
        r *= by, g *= by, b *= by;
      }
      std::array<double, 3> v{held(r), held(g), held(b)};
      if (pq_file || hlg) shown_flat(v, hlg);
      else if (other)
        for (double& k : v) k = linear(k);
      if (other) {
        const auto was = v;
        for (std::size_t k = 0; k < 3; ++k) v[k] = to[k][0] * was[0] + to[k][1] * was[1] + to[k][2] * was[2];
      }
      if (other || pq_file || hlg)
        for (double& k : v) k = encoded(held(k));
      out.insert(out.end(), v.begin(), v.end());
    }
  return out;
}

std::array<double, 12> match(const std::vector<double>& got, const std::vector<double>& wanted) {
  std::array<std::array<double, 7>, 4> a{};
  const std::size_t n = got.size() / 3;
  for (std::size_t p = 0; p < n; ++p) {
    const std::array<double, 4> x{got[3 * p], got[3 * p + 1], got[3 * p + 2], 1};
    for (std::size_t i = 0; i < 4; ++i) {
      for (std::size_t j = 0; j < 4; ++j) a[i][j] += x[i] * x[j];
      for (std::size_t c = 0; c < 3; ++c) a[i][4 + c] += x[i] * (wanted[3 * p + c] - got[3 * p + c]);
    }
  }
  for (std::size_t i = 0; i < 4; ++i) a[i][i] += 0.01 * double(n);
  for (std::size_t i = 0; i < 4; ++i)  // a positive definite matrix: no row has to change its place
    for (std::size_t r = 0; r < 4; ++r) {
      if (r == i) continue;
      const double f = a[r][i] / a[i][i];
      for (std::size_t k = 0; k < 7; ++k) a[r][k] -= f * a[i][k];
    }
  std::array<double, 12> m{};
  for (std::size_t c = 0; c < 3; ++c)
    for (std::size_t i = 0; i < 4; ++i) m[4 * c + i] = (i == c ? 1 : 0) + (n > 0 ? a[i][4 + c] / a[i][i] : 0);
  return m;
}

struct Clips::Store {
  fs::path blobs;
  std::mutex mutex;
  std::map<std::string, File> files;
  std::map<ir::Hash, std::array<double, 12>> matches;  // by the name of a clip's pictures
  std::map<ir::Hash, std::shared_ptr<const reference::Pixels>> pictures;

  static std::string digest(const schema::ScenePackage& p, std::uint32_t blob) {
    std::string s;
    if (blob != 0xFFFFFFFFu)
      for (const std::uint8_t x : *p.blobs()->Get(blob)->digest()->bytes()) s += "0123456789abcdef"[x >> 4], s += "0123456789abcdef"[x & 15];
    return s;
  }
  fs::path path(const std::string& digest) const { return blobs / "sha256" / digest.substr(0, 2) / digest; }

  std::shared_ptr<const reference::Pixels> picture(const schema::ScenePackage& package, const schema::Footage& footage, const ir::Hash& name) {
    std::scoped_lock lock(mutex);
    if (const auto had = pictures.find(name); had != pictures.end()) return had->second;
    const auto clip = ir::footage_of(package, footage);
    const auto n = clip ? clip->frame_of(name) : std::nullopt;
    if (!n) throw Refused("footage without a file, or without a time");
    const schema::ClipFile& f = *clip->file;
    const auto opened = [&](const schema::ClipFile& of) -> File& {
      const std::string which = digest(package, of.blob());
      return files.try_emplace(which, path(which)).first->second;
    };
    const auto told = [](const schema::ClipFile& of) { return ClipColour{of.primaries(), of.transfer(), of.matrix(), of.full_range(), of.chroma_location()}; };
    File& file = opened(f);
    const ClipColour colour = told(f);
    const int w = int(f.width()), h = int(f.height());
    const auto of = [&](std::int64_t k) {
      if (f.uneven()) k = file.frame_near(double(k) * double(f.rate()->den()) / double(f.rate()->num()));
      return file.frame(k, w, h);
    };
    if (!matches.contains(clip->name)) {
      std::vector<double> got, wanted;
      for (const bool end : {false, true}) {
        const std::string still = clip->clip ? digest(package, end ? clip->clip->last() : clip->clip->first()) : "";
        if (still.empty()) continue;
        const auto have = colours(of(end ? f.frames() - 1 : 0), colour);
        const std::string raw = said_by({"ffmpeg", "-hide_banner", "-loglevel", "error", "-i", "file:" + path(still).string(), "-frames:v", "1", "-vf", "scale=" + std::to_string(w) + ":" + std::to_string(h) + ":flags=lanczos", "-pix_fmt", "rgb24", "-f", "rawvideo", "-"});
        if (raw.size() != have.size()) throw Refused("a picture that a clip's end was made from, which can't be read");
        got.insert(got.end(), have.begin(), have.end());
        for (const char c : raw) wanted.push_back(std::uint8_t(c) / 255.0);
      }
      matches[clip->name] = match(got, wanted);
    }
    const std::array<double, 12>& m = matches.at(clip->name);
    const ClipFrame frame = of(*n);
    std::vector<double> alpha;
    if (const schema::ClipFile* m = f.alpha() != schema::ClipAlpha::None ? f.matte() : nullptr) {
      // The frame nearest to the moment that the picture's stands for, both after their first; of two as near the earlier.
      if (m->width() != f.width() || m->height() != f.height() || m->turned() != f.turned()) throw Refused("footage whose matte is of another size, or turned otherwise");
      File& other = opened(*m);
      const double seconds = double(*n) * double(f.rate()->den()) / double(f.rate()->num());
      const std::int64_t k = m->uneven() ? other.frame_near(seconds) : std::clamp<std::int64_t>(std::int64_t(std::ceil(seconds * double(m->rate()->num()) / double(m->rate()->den()) - 0.5 - 1e-6)), 0, m->frames() - 1);
      alpha = brightness(other.frame(k, w, h), told(*m));
    } else if (f.alpha() != schema::ClipAlpha::None) {
      if (frame.alpha.empty()) throw Refused("footage whose alpha its file does not hold where it is read: " + file.format);
      for (const std::uint16_t a : frame.alpha) alpha.push_back(a / double((1 << frame.bits) - 1));
    }
    const std::vector<double> v = colours(frame, colour, f.alpha() == schema::ClipAlpha::Premultiplied ? alpha : std::vector<double>{});
    const int turned = f.turned() & 3;
    auto out = std::make_shared<reference::Pixels>();
    out->width = turned & 1 ? h : w, out->height = turned & 1 ? w : h;
    out->rgba.resize(std::size_t(w) * std::size_t(h) * 4, 255);
    for (int y = 0; y < h; ++y)
      for (int x = 0; x < w; ++x) {
        const double* c = &v[(std::size_t(y) * std::size_t(w) + std::size_t(x)) * 3];
        unsigned bayer = 0;
        for (int bit = 0; bit < 3; ++bit) bayer |= unsigned((x ^ y) >> bit & 1) << (5 - 2 * bit) | unsigned(y >> bit & 1) << (4 - 2 * bit);
        const double up = frame.bits > 8 ? (bayer + 0.5) / 64 : 0.5;
        const int px = turned == 0 ? x : turned == 1 ? h - 1 - y : turned == 2 ? w - 1 - x : y, py = turned == 0 ? y : turned == 1 ? x : turned == 2 ? h - 1 - y : w - 1 - x;
        if (!alpha.empty()) out->rgba[(std::size_t(py) * std::size_t(out->width) + std::size_t(px)) * 4 + 3] = std::uint8_t(alpha[std::size_t(y) * std::size_t(w) + std::size_t(x)] * 255 + 0.5);
        for (std::size_t q = 0; q < 3; ++q)
          out->rgba[(std::size_t(py) * std::size_t(out->width) + std::size_t(px)) * 4 + q] = std::uint8_t(held(m[4 * q] * c[0] + m[4 * q + 1] * c[1] + m[4 * q + 2] * c[2] + m[4 * q + 3]) * 255 + up);
      }
    return pictures[name] = out;
  }
};

fs::path Clips::usual_blobs() {
  const auto env = [](const char* name) { const char* v = std::getenv(name); return std::string(v ? v : ""); };
  if (const std::string said = env("PALLADION_BLOB_ROOT"); !said.empty()) return said;
  if (const std::string own = env("PALLADION_HOME"); !own.empty()) return fs::path(own) / "blobs";
  const std::string data = env("XDG_DATA_HOME");
  return (data.empty() ? fs::path(env("HOME")) / ".local/share" : fs::path(data)) / "palladion/blobs";
}
Clips::Clips(fs::path blobs) : store_(std::make_shared<Store>()) {
  store_->blobs = std::move(blobs);
  pictures_of_footage([this](const ir::Container& package, std::uint32_t footage, const ir::Hash& name) { return picture(*package.package(), footage, name); });
}
std::shared_ptr<const reference::Pixels> Clips::picture(const schema::ScenePackage& package, std::uint32_t footage, const ir::Hash& name) const {
  return store_->picture(package, *package.composition()->nodes()->Get(footage)->kind_as_Footage(), name);
}
Clips::~Clips() { pictures_of_footage({}); }

}  // namespace palladion::reference::scene
