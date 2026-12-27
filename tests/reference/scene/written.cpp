#include "written.h"

#include <dlfcn.h>
#include <fcntl.h>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>

#include <atomic>
#include <bit>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <regex>
#include <sstream>
#include <thread>

#include "palladion/reference/picture.h"
#include "world.h"

extern char** environ;

namespace palladion::reference::scene {
namespace {
namespace fs = std::filesystem;

/// As the caller below declares them, in 32-bit numbers with nothing between them.
struct ToldWords {
  float at[3], at_x[3], at_y[3], own[3], own_x[3], own_y[3], normal[3], normal_x[3], normal_y[3], flat[3], to_eye[3];
  float uv[2], uv_x[2], uv_y[2], uv2[2], uv2_x[2], uv2_y[2];
  float color[4], tangent[4], base[3], value, frame, steps;
  std::uint32_t front, cut;
};
struct AnsweredWords {
  float base[3], light[3], normal[3], metalness, roughness, open, share, spread;
  std::uint32_t bends, alone;
};
struct ArrivingWords {
  struct {
    float arrives, facing, light[3], to[3];
  } lamps[Arriving::kLamps];
  float together, open, shine, around[3], rest[3], highlight[3], unshaded[3];
};
struct TexelWords {
  std::uint32_t xy[2], extent[2], before[2], index, count, seed, asks;  // 0: the texel; 1: how many passes; 2: a pass's size
};
struct FrameWords {
  float colour[4];
  std::uint32_t xy[2], extent[2], frame[2], before[2], index, count, seed, asks;  // 0: the pixel; 1: how many passes; 2: a pass's size
  float height;
  std::int32_t reach;
};
struct PaintWords {
  float at[2], at_x[2], at_y[2], box[2], box_x[2], box_y[2];
  std::uint32_t seed;
};
struct RowWords {
  std::uint32_t run, runs, seed, asks;  // 1: how many rows a call gives
};
/// What a call that makes rows reads and writes.
struct RowsBeside {
  const float* eye;
  const float* const* points;
  const std::uint32_t* counts;
  void* rows;            // room for the author's own
  std::uint32_t *put, *words;  // which were put, and one more, that one past the call's was; and then their numbers, as many words to a row as its fields have
};
struct MadeWords {
  std::uint32_t v[4];
};
struct Given {
  const std::uint32_t* words;
  void* const* textures;
  void* const* samplers;
  const void* beside;  // of a painted surface what arrives; of a pass the texture of the one before, and of a frame's then the frame
  const void* formulas;
};
/// The formulas of a shader, by whose first member its code asks them.
struct Asks {
  void (*call)(const void*, int, const float*, float*) = [](const void* self, int which, const float* x, float* out) {
    const Asks& a = *static_cast<const Asks*>(self);
    const std::array<double, 4> at{x[0], x[1], x[2], x[3]};
    std::array<double, 4> v{};
    a.of[std::size_t(which)](at.data(), v.data());
    if (a.color[std::size_t(which)])
      for (std::size_t k = 0; k < 3; ++k) v[k] = decode(v[k]);
    for (std::size_t k = 0; k < 4; ++k) out[k] = float(v[k]);
  };
  std::vector<Code::Formula> of;
  std::vector<char> color;
};

// The answer's fields as they are, which the module keeps from other modules.
constexpr const char* kReads = R"(
public extension Material {
    public float3 exact_base() { return base; }
    public float3 exact_light() { return radiance; }
    public float4 exact_rest() { return float4(metal, roughness, open, share); }
    public SpreadNormal exact_normal() { return bent; }
    public uint2 exact_marks() { return uint2(bends ? 1u : 0u, alone ? 1u : 0u); }
}
)";
constexpr const char* kReadsPainted = R"(
public extension Answer {
    public float4 exact_colour() { return float4(colour, share); }
    public bool exact_light() { return light; }
}
)";
// What arrives, in words, and as a painted surface is told of it: exact places have no pixel, over which an amount would change.
constexpr const char* kArrives = R"(
struct LampWords { float arrives, facing; float3 light, to; };
struct ArrivingWords { LampWords lamps[4]; float together, open, shine; float3 around, rest, highlight, unshaded; };
Arriving arriving(ArrivingWords* w) {
    Arriving a;
    for (int k = 0; k < 4; ++k) {
        a.lamps[k].arrives = Amount(w.lamps[k].arrives); a.lamps[k].facing = Amount(w.lamps[k].facing);
        a.lamps[k].light = w.lamps[k].light; a.lamps[k].toLamp = w.lamps[k].to;
    }
    a.together = Amount(w.together); a.open = Amount(w.open); a.shine = Amount(w.shine);
    a.around = w.around; a.rest = w.rest; a.highlight = w.highlight; a.unshaded = w.unshaded;
    return a;
}
)";
constexpr const char* kGiven = "struct Given { uint* words; Tex2D* textures; Sampler* samplers; void* beside; uint* formulas; };\n";
// In place of the module's: our own two textures, one that is asked by a place, in its bits, and one by a sample's number.
constexpr const char* kGrid = R"(public struct FieldGrid {
    internal Tex2D places, samples;
    internal int3 count;
    internal float3 first, step;
    internal bool open;  // its fourth number is an alpha, by which the others count
    public __init(Tex2D places, Tex2D samples, int3 count, float3 first, float3 step, bool open) { this.places = places; this.samples = samples; this.count = count; this.first = first; this.step = step; this.open = open; }
    float4 at<let D : int>(float3 place) { return places.Load(int3(asint(place.x), asint(place.y), asint(place.z))); }
    float4 sample<let D : int>(int3 index) { return samples.Load(index); }
    // Over the whole cell, by places two to a sample, up to 128 along a side.
    float4 mean<let D : int>(float2 place, float2 right, float2 down) {
        const float2 grain = abs(step.xy);
        const int across = clamp(int(ceil(2.0 * length(right / grain))), 1, 128), below = clamp(int(ceil(2.0 * length(down / grain))), 1, 128);
        float4 all = 0.0;
        for (int j = 0; j < below; ++j)
            for (int i = 0; i < across; ++i) {
                const float4 v = at<D>(float3(place + right * ((float(i) + 0.5) / float(across) - 0.5) + down * ((float(j) + 0.5) / float(below) - 0.5), 0.0));
                all += open ? float4(v.rgb * v.a, v.a) : v;
            }
        all /= float(across * below);
        if (open) all.rgb /= all.a > 0.0 ? all.a : 1.0;
        return all;
    }
})";
constexpr const char* kTexelCaller = R"(
struct Told { uint2 xy, extent, before; uint index, count, seed, asks; };
struct Answered { uint4 v; };
)";
constexpr const char* kFrameCaller = R"(
struct Told { float4 colour; uint2 xy, extent, frame, before; uint index, count, seed, asks; float height; int reach; };
struct Answered { uint4 v; };
FramePoint place(Told* t) {
    if (all(t.extent == t.frame)) return FramePoint(int2(t.xy), int2(t.extent), t.height);
    return FramePoint(int2(t.xy), int2(t.extent), int2(t.frame), t.height);
}
)";
// In place of the module's, whose own ways to a card's memory nothing here has.
constexpr const char* kPoints = R"(public struct Points {
    public uint count;
    internal float* exact;
    PosedPoint read(int i, int from) {
        PosedPoint o = {};
        if (count == 0u) return o;
        const int k = 12 * clamp(i, 0, int(count) - 1) + from;
        o.place = float3(exact[k], exact[k + 1], exact[k + 2]);
        o.normal = float3(exact[k + 3], exact[k + 4], exact[k + 5]);
        return o;
    }
    public PosedPoint at(int i) { return read(i, 0); }
    public PosedPoint local(int i) { return read(i, 6); }
}
public Points exact_points(float* of, uint count) { Points p; p.count = count; p.exact = of; return p; }
)";
constexpr const char* kRowsOut = R"(public struct Rows<T> {
    internal T* exact;
    internal uint* marks;
    internal uint most;
    [mutating] public void put(int i, T row) {
        if (i < 0 || uint(i) >= most) { marks[most] = 1u; return; }
        exact[i] = row; marks[i] = 1u;
    }
    [mutating] public void put(T row) { put(0, row); }
}
public Rows<T> exact_rows<T>(T* rows, uint* marks, uint most) { Rows<T> r; r.exact = rows; r.marks = marks; r.most = most; return r; }
)";
constexpr const char* kEye = R"(
public Eye exact_eye(float* of) { Eye e; e.exact = of; return e; }
)";
constexpr const char* kRowsCaller = R"(
struct Told { uint run, runs, seed, asks; };
struct Answered { uint4 v; };
)";
// In place of the module's: a formula is worked out by who holds it, `of`. One that isn't given has none.
constexpr const char* kFormula = R"(float4 exact_formula(uint* of, int which, float4 x) { __target_switch { case cpp: __intrinsic_asm "exact_formula"; } }
public struct FormulaCall {
    internal uint* of;
    internal int held;  // one more than which, so that nothing is none
    internal property int which { get { return held - 1; } }
    public __init(int which) { this.held = which + 1; this.of = nullptr; }
    public __init(int which, uint* of) { this.held = which + 1; this.of = of; }
    internal float4 at(float4 x) { return held > 0 ? exact_formula(of, held - 1, x) : float4(0.0); }
}
public void exact_give<T : IFieldValue>(inout Formula1<T> f, int k, uint* of) { f = Formula1<T>(FormulaCall(k, of)); }
public void exact_give<T : IFieldValue>(inout Formula2<T> f, int k, uint* of) { f = Formula2<T>(FormulaCall(k, of)); }
public void exact_give<T : IFieldValue>(inout Formula3<T> f, int k, uint* of) { f = Formula3<T>(FormulaCall(k, of)); }
public void exact_give<T : IFieldValue>(inout Formula4<T> f, int k, uint* of) { f = Formula4<T>(FormulaCall(k, of)); })";
constexpr const char* kPaintCaller = R"(
struct Told { float2 at, at_x, at_y, box, box_x, box_y; uint seed; };
struct Answered { uint4 v; };
)";
constexpr const char* kCaller = R"(
struct Told {
    float3 at, at_x, at_y, own, own_x, own_y, normal, normal_x, normal_y, flat, to_eye;
    float2 uv, uv_x, uv_y, uv2, uv2_x, uv2_y;
    float4 color, tangent;
    float3 base;
    float value, frame, steps;
    uint front, cut;
};
struct Answered {
    float3 base, light, normal;
    float metalness, roughness, open, share, spread;
    uint bends, alone;
};
MaterialPoint place(Told* t) {
    MaterialPoint p;
    p.position = t.at; p.positionX = t.at_x; p.positionY = t.at_y;
    p.own = t.own; p.ownX = t.own_x; p.ownY = t.own_y;
    p.normal = t.normal; p.normalX = t.normal_x; p.normalY = t.normal_y;
    p.flatNormal = t.flat; p.toEye = t.to_eye; p.front = t.front != 0u;
    p.uv = t.uv; p.uvX = t.uv_x; p.uvY = t.uv_y;
    p.uv2 = t.uv2; p.uv2X = t.uv2_x; p.uv2Y = t.uv2_y;
    p.color = t.color; p.value = t.value; p.base = t.base; p.frame = t.frame; p.tangent = t.tangent; p.steps = t.steps;
    p.cut = (t.cut & 1u) != 0u;
    p.insideGiven = (t.cut & 2u) != 0u;
    return p;
}
)";
// Its textures are ours: a place between texels is read as the light page reads an image, whatever a pixel would cover.
constexpr const char* kRound = R"(
template <class T> struct Whole2D : Texture2D<T> {
  Whole2D() = default;
  Whole2D(const Texture2D<T>& t) : Texture2D<T>(t) {}
  T SampleGrad(SamplerState s, const float2& at, const float2&, const float2&) const { return this->SampleLevel(s, at, 0.0f); }
};
typedef void LoadCall(const void*, int, int, int, float*);
typedef void ReadCall(const void*, const void*, float, float, float*);
struct Ours : ITexture {
  const void* of; unsigned w, h; LoadCall* load; ReadCall* read;
  Ours(const void* of, unsigned w, unsigned h, LoadCall* load, ReadCall* read) : of(of), w(w), h(h), load(load), read(read) {}
  TextureDimensions GetDimensions(int) override { TextureDimensions d; d.reset(); d.shape = SLANG_TEXTURE_2D; d.width = w, d.height = h, d.numberOfLevels = 1; return d; }
  void Load(const int32_t* v, void* out, size_t size) override { float o[4]; load(of, v[0], v[1], v[2], o); memcpy(out, o, size < 16 ? size : 16); }
  void Sample(SamplerState s, const float* at, void* out, size_t size) override { SampleLevel(s, at, 0, out, size); }
  void SampleLevel(SamplerState s, const float* at, float, void* out, size_t size) override { float o[4]; read(of, s.state, at[0], at[1], o); memcpy(out, o, size < 16 ? size : 16); }
};
static Vector<float, 4> exact_formula(uint32_t* of, int which, Vector<float, 4> x) {
  float at[4] = {x.x, x.y, x.z, x.w}, o[4];
  (*reinterpret_cast<void (*const*)(const void*, int, const float*, float*)>(of))(of, which, at, o);
  Vector<float, 4> v;
  v.x = o[0], v.y = o[1], v.z = o[2], v.w = o[3];
  return v;
}
#define Texture2D Whole2D
#include "code.cpp"
#undef Texture2D
extern "C" void* exact_texture(const void* of, unsigned w, unsigned h, LoadCall* load, ReadCall* read) { return static_cast<ITexture*>(new Ours(of, w, h, load, read)); }
extern "C" void exact_free(void* t) { delete static_cast<Ours*>(static_cast<ITexture*>(t)); }
template <class G, class T, class A> void on(void (*call)(G*, T*, A*), void* g, void* t, void* a) {
  static_assert(sizeof(T) == TOLD && sizeof(A) == ANSWERED);
  call(static_cast<G*>(g), static_cast<T*>(t), static_cast<A*>(a));
}
extern "C" void exact_ask(void* g, void* t, void* a) { on(exact_call, g, t, a); }
)";

void write(const fs::path& to, const std::string& text) {
  fs::create_directories(to.parent_path());
  if (!(std::ofstream(to, std::ios::binary) << text)) throw std::runtime_error("cannot write " + to.string());
}
std::string read(const fs::path& from) {
  std::ifstream in(from, std::ios::binary);
  return {std::istreambuf_iterator<char>(in), {}};
}
/// Runs a program in `where`; what it says goes to `said`. True where it ends well.
bool run(const std::vector<std::string>& words, const fs::path& where, std::string& said) {
  std::vector<char*> argv;
  for (const std::string& w : words) argv.push_back(const_cast<char*>(w.c_str()));
  argv.push_back(nullptr);
  const std::string log = where / "said";
  posix_spawn_file_actions_t to;
  posix_spawn_file_actions_init(&to);
  posix_spawn_file_actions_addopen(&to, 1, log.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0600);
  posix_spawn_file_actions_adddup2(&to, 1, 2);
  pid_t pid = 0;
  const int failed = posix_spawnp(&pid, argv[0], &to, nullptr, argv.data(), environ);
  posix_spawn_file_actions_destroy(&to);
  if (failed) {
    said = words[0] + ": " + std::strerror(failed);
    return false;
  }
  int status = 0;
  waitpid(pid, &status, 0);
  said = read(log);
  return WIFEXITED(status) && WEXITSTATUS(status) == 0;
}
fs::path slang() {
  const char* named = std::getenv("SLANG_DIR");
  return named && *named ? named : PALLADION_SLANG_DIR;
}

using Wrap = Code::Sampler::Wrap;
/// What the code's textures read: a load of a texel and a sample at a place.
struct Read {
  std::uint32_t width = 1, height = 1;
  virtual ~Read() = default;
  virtual void load(int x, int y, int z, float* out) const = 0;
  virtual void sample(const Code::Sampler&, float, float, float* out) const { std::fill_n(out, 4, 0.0f); }
  static void loads(const void* self, int x, int y, int z, float* out) { static_cast<const Read*>(self)->load(x, y, z, out); }
  static void samples(const void* self, const void* sampler, float u, float v, float* out) { static_cast<const Read*>(self)->sample(*static_cast<const Code::Sampler*>(sampler), u, v, out); }
};
/// As the light page reads an image, from its upper left corner.
struct Texels : Read {
  Code::Texture texture;
  std::array<float, 256> light{};
  explicit Texels(Code::Texture t) : texture(std::move(t)) {
    if (texture.numbers) width = texture.numbers->width, height = texture.numbers->height;
    else width = texture.image->width, height = texture.image->height;
    for (std::size_t k = 0; k < 256; ++k) light[k] = float(texture.color ? decode(double(k) / 255) : double(k) / 255);
  }
  static double wrapped(double k, std::uint32_t n, Wrap w) {
    if (w == Wrap::Clamp) return std::clamp(k, 0.0, double(n - 1));
    const double round = w == Wrap::Repeat ? n : 2.0 * n, in = k - round * std::floor(k / round);
    return in < n ? in : round - 1 - in;
  }
  std::array<double, 4> texel(double x, double y) const {
    const std::size_t at = std::size_t(y) * width + std::size_t(x);
    if (const Numbers* n = texture.numbers.get()) {
      std::array<double, 4> v{0, 0, 0, 1};
      for (unsigned k = 0; k < n->channels; ++k) v[k] = std::bit_cast<float>(n->words[at * n->channels + k]);
      return v;
    }
    const std::uint8_t* t = &texture.image->texels[at * 4];
    return {light[t[0]], light[t[1]], light[t[2]], t[3] / 255.0};
  }
  void load(int x, int y, int, float* out) const override {  // past an edge there is nothing
    const bool in = x >= 0 && y >= 0 && std::uint32_t(x) < width && std::uint32_t(y) < height;
    if (const Numbers* n = texture.numbers.get(); n && n->whole) {
      std::uint32_t v[4] = {0, 0, 0, in};
      for (unsigned k = 0; in && k < n->channels; ++k) v[k] = n->words[(std::size_t(y) * width + std::size_t(x)) * n->channels + k];
      std::memcpy(out, v, sizeof v);
      return;
    }
    const auto v = in ? texel(x, y) : std::array<double, 4>{};
    for (std::size_t k = 0; k < 4; ++k) out[k] = float(v[k]);
  }
  void sample(const Code::Sampler& s, float u, float v, float* out) const override {
    const double x = double(u) * width, y = double(v) * height;
    const auto at = [&](double a, double b) { return texel(wrapped(a, width, s.u), wrapped(b, height, s.v)); };
    if (!(std::isfinite(x) && std::isfinite(y))) return void(std::fill_n(out, 4, 0.0f));
    if (!s.smooth) {
      const auto one = at(std::floor(x), std::floor(y));
      for (std::size_t k = 0; k < 4; ++k) out[k] = float(one[k]);
      return;
    }
    const double a = std::floor(x - 0.5), b = std::floor(y - 0.5), p = x - 0.5 - a, q = y - 0.5 - b;
    const auto c = at(a, b), d = at(a + 1, b), e = at(a, b + 1), f = at(a + 1, b + 1);
    for (std::size_t k = 0; k < 4; ++k) out[k] = float((c[k] * (1 - p) + d[k] * p) * (1 - q) + (e[k] * (1 - p) + f[k] * p) * q);
  }
};
/// A grid, asked by a place whose numbers come as their bits, or by a sample's numbers.
struct Gridded : Read {
  std::shared_ptr<const Grid> grid;
  bool places;
  Gridded(std::shared_ptr<const Grid> g, bool places) : grid(std::move(g)), places(places) {}
  void load(int x, int y, int z, float* out) const override {
    const std::array<int, 3> given{x, y, z};
    std::array<double, 3> at{};
    for (std::size_t k = 0; k < grid->axes.size(); ++k) at[k] = places ? (double(std::bit_cast<float>(given[k])) - grid->axes[k].first) / grid->axes[k].step : given[k];
    const auto v = grid->at(at);
    for (std::size_t k = 0; k < 4; ++k) out[k] = float(v[k]);
  }
};

/// A float as 16 bits hold it: to the nearest, ties to even.
float halved(float v) {
  if (v == 0 || !std::isfinite(v)) return v;
  const double unit = std::ldexp(1.0, std::max(std::ilogb(v), -14) - 10), to = std::nearbyint(v / unit) * unit;
  return std::abs(to) >= 65536 ? std::copysign(INFINITY, v) : float(to);
}

void put(float (&to)[3], const Vec& v) { to[0] = float(v.x), to[1] = float(v.y), to[2] = float(v.z); }
void put(float (&to)[2], const std::array<double, 2>& v) { to[0] = float(v[0]), to[1] = float(v[1]); }
Vec vec(const float (&v)[3]) { return {v[0], v[1], v[2]}; }
}  // namespace

std::array<double, 4> Grid::mixed(const Of& of, const std::array<double, 3>& samples, unsigned wide, bool value) const {
  std::array<std::array<std::int64_t, 2>, 3> index{};
  std::array<double, 3> way{};
  std::size_t stride = 1;
  std::array<std::size_t, 3> strides{};
  for (std::size_t k = 0; k < axes.size(); ++k) {
    const Axis& axis = axes[k];
    const double q = std::clamp(samples[k], -1e9, 1e9), low = std::floor(nearest && value ? q + 0.5 : q);
    way[k] = nearest && value ? 0 : q - low;
    for (std::int64_t e = 0; e < 2; ++e) {
      const std::int64_t i = std::int64_t(low) + e, n = axis.count;
      if (axis.past == Axis::Past::Pad) index[k][std::size_t(e)] = std::clamp<std::int64_t>(i, 0, n - 1);
      else {
        const std::int64_t round = axis.past == Axis::Past::Repeat ? n : std::max<std::int64_t>(2 * (n - 1), 1), r = ((i % round) + round) % round;
        index[k][std::size_t(e)] = axis.past == Axis::Past::Repeat ? r : std::min(r, round - r);
      }
    }
    strides[k] = stride, stride *= std::size_t(axis.count);
  }
  std::array<double, 4> out{};
  for (unsigned corner = 0; corner < 1u << axes.size(); ++corner) {
    double much = 1;
    std::size_t at = 0;
    for (std::size_t k = 0; k < axes.size(); ++k) {
      const std::size_t e = corner >> k & 1;
      much *= e ? way[k] : 1 - way[k], at += std::size_t(index[k][e]) * strides[k];
    }
    if (much == 0) continue;
    const double alpha = weighed && value ? of(at * wide + 3) : 1;
    for (unsigned j = 0; j < wide; ++j) out[j] += much * of(at * wide + j) * (j < 3 ? alpha : 1);
  }
  return out;
}
std::array<double, 4> Grid::at(std::array<double, 3> q) const {
  std::array<double, 4> v{};
  if (between == Between::Still) v = mixed(now, q, width, true);
  else if (between == Between::Followed) {
    const unsigned n = unsigned(axes.size());
    const auto was = mixed(from, q, n, false), is = mixed(to, q, n, false);
    std::array<double, 3> a = q, b = q;
    for (std::size_t k = 0; k < n; ++k) a[k] -= was[k] * share * seconds / axes[k].step, b[k] += is[k] * (1 - share) * seconds / axes[k].step;
    const auto x = mixed(now, a, width, true), y = mixed(next, b, width, true);
    for (std::size_t j = 0; j < 4; ++j) v[j] = x[j] * (1 - share) + y[j] * share;
  } else {
    const auto x = mixed(now, q, width, true), y = mixed(next, q, width, true);
    const double w = share;
    if (between == Between::Mixed)
      for (std::size_t j = 0; j < 4; ++j) v[j] = x[j] * (1 - w) + y[j] * w;
    else {  // the cubic through both with these slopes
      const auto a = mixed(from, q, width, false), b = mixed(to, q, width, false);
      for (std::size_t j = 0; j < 4; ++j)
        v[j] = x[j] * (1 + 2 * w) * (1 - w) * (1 - w) + y[j] * w * w * (3 - 2 * w) + seconds * (a[j] * w * (1 - w) * (1 - w) - b[j] * w * w * (1 - w));
    }
  }
  if (weighed)
    for (std::size_t j = 0; j < 3; ++j) v[j] = v[3] > 0 ? v[j] / v[3] : 0;
  if (encoded)
    for (std::size_t j = 0; j < 3; ++j) v[j] = std::copysign(decode(std::abs(v[j])), v[j]);
  return v;
}

struct Code::Library {
  void* library = nullptr;
  void* (*texture)(const void*, unsigned, unsigned, void (*)(const void*, int, int, int, float*), void (*)(const void*, const void*, float, float, float*)) = nullptr;
  void (*free)(void*) = nullptr;
  void (*ask)(void*, void*, void*) = nullptr;
  ~Library() {
    if (library) dlclose(library);
  }
};

/// The values it is called with.
struct Code::Held {
  std::shared_ptr<const Library> code;  // it outlives what is made in it
  std::vector<std::uint32_t> words;
  std::vector<std::unique_ptr<const Read>> reads;
  std::vector<Sampler> samplers;
  std::vector<void*> textures, states;
  Asks asks;
  Held() = default;
  Held(const Held&) = delete;
  ~Held() {
    for (void* t : textures) code->free(t);
  }
  void* texture(const Read& of) const { return code->texture(&of, of.width, of.height, Read::loads, Read::samples); }
  void reads_by(std::unique_ptr<const Read> of) {
    reads.push_back(std::move(of));
    textures.push_back(texture(*reads.back()));
  }
  void ask(const void* beside, void* told, void* answered) const {
    Given given{words.data(), textures.data(), states.data(), beside, &asks};
    code->ask(&given, told, answered);
  }
};

namespace {
template <class Held>
struct Asked : Written {
  Held held;
  bool paints = false;
  bool painted() const override { return paints; }
  Shown shown(const Told& t, const Arriving& a) const override {
    ArrivingWords w{};
    for (std::size_t k = 0; k < Arriving::kLamps; ++k) {
      w.lamps[k].arrives = float(a.lamps[k].arrives), w.lamps[k].facing = float(a.lamps[k].facing);
      put(w.lamps[k].light, a.lamps[k].light), put(w.lamps[k].to, a.lamps[k].to);
    }
    w.together = float(a.together), w.open = float(a.open), w.shine = float(a.shine);
    put(w.around, a.around), put(w.rest, a.rest), put(w.highlight, a.highlight), put(w.unshaded, a.unshaded);
    const AnsweredWords o = asked(t, &w);
    const Shown out{vec(o.base), o.alone != 0, o.share};
    if (!finite(out.color) || !std::isfinite(out.opacity)) throw std::runtime_error("a painted surface's shader answers with what is no number");
    return out;
  }
  AnsweredWords asked(const Told& t, const ArrivingWords* arriving) const {
    ToldWords w{};
    put(w.at, t.at), put(w.at_x, t.at_x), put(w.at_y, t.at_y), put(w.own, t.own), put(w.own_x, t.own_x), put(w.own_y, t.own_y);
    put(w.normal, t.normal), put(w.normal_x, t.normal_x), put(w.normal_y, t.normal_y), put(w.flat, t.flat), put(w.to_eye, t.to_eye);
    put(w.uv, t.uv[0]), put(w.uv_x, t.uv_x[0]), put(w.uv_y, t.uv_y[0]), put(w.uv2, t.uv[1]), put(w.uv2_x, t.uv_x[1]), put(w.uv2_y, t.uv_y[1]);
    w.color[0] = float(t.color.x), w.color[1] = float(t.color.y), w.color[2] = float(t.color.z), w.color[3] = float(t.alpha);
    w.tangent[0] = float(t.tangent.x), w.tangent[1] = float(t.tangent.y), w.tangent[2] = float(t.tangent.z), w.tangent[3] = float(t.hand);
    put(w.base, t.base), w.value = float(t.value), w.frame = float(t.frame), w.steps = float(Told::kFiner), w.front = t.front, w.cut = (t.cut ? 1u : 0u) | (t.inside_given ? 2u : 0u);
    AnsweredWords a{};
    held.ask(arriving, &w, &a);
    return a;
  }
  Answered at(const Told& t) const override {
    const AnsweredWords a = asked(t, nullptr);
    Answered out{.base = vec(a.base), .light = vec(a.light), .metalness = a.metalness, .roughness = a.roughness, .shaded = a.open, .opacity = a.share, .spread = a.spread, .alone = a.alone != 0};
    if (a.bends) out.normal = vec(a.normal);
    if (!(finite(out.base) && finite(out.light) && std::isfinite(out.metalness) && std::isfinite(out.roughness) && std::isfinite(out.shaded) && std::isfinite(out.opacity) &&
          std::isfinite(out.spread) && (!out.normal || finite(*out.normal))))
      throw std::runtime_error("a surface's shader answers with what is no number");
    return out;
  }
};
/// The code is told of a place in the body, in the words of one on a surface: `own` the place at rest, `frame` how wide what is asked
/// for is there, `value` the time, `at` how deep it lies, `steps` the seed's bits, and what is stated of the whole body in `base`, `flat` (the way) and `normal` (light).
template <class Held>
struct AskedWithin : Written {
  Held held;
  Matter matter;
  Answered at(const Told& t) const override {
    ToldWords w{};
    w.at[0] = float(t.depth);
    put(w.own, matter.rest.point(t.own)), put(w.base, t.base), put(w.normal, matter.light);
    w.frame = float(std::max(length(matter.rest.direction(t.own_x)), length(matter.rest.direction(t.own_y))));
    w.value = float(matter.seconds), w.steps = std::bit_cast<float>(matter.seed);
    AnsweredWords a{};
    held.ask(nullptr, &w, &a);
    if (!(finite(vec(a.base)) && finite(vec(a.light)) && finite(vec(a.normal)))) throw std::runtime_error("what a body is made of answers with what is no number");
    if (largest(vec(a.normal)) > 0) throw std::runtime_error("what a body is made of answers with a way for light in it, which is not drawn");
    return {.base = vec(a.base), .light = vec(a.light), .metalness = matter.metalness, .roughness = matter.roughness};
  }
};
}  // namespace

namespace {
/// The fields of the type's Params that a formula may be given for, by its declaration.
std::vector<std::string> formulas_named(const std::vector<Code::File>& files, const std::string& type) {
  std::vector<std::string> out;
  for (const Code::File& f : files) {
    std::smatch at;
    if (!std::regex_search(f.text, at, std::regex("\\bstruct\\s+" + type + "\\b"))) continue;
    const std::size_t params = f.text.find("struct Params", std::size_t(at.position())), end = params == std::string::npos ? params : f.text.find('}', params);
    if (end == std::string::npos) continue;
    const std::string body = std::regex_replace(f.text.substr(params, end - params), std::regex("//[^\n]*"), "");
    const std::regex declares("\\bFormula[1-4]\\s*<\\s*float[2-4]?\\s*>\\s*([\\w\\s,]+);"), word("\\w+");
    for (std::sregex_iterator k(body.begin(), body.end(), declares), none; k != none; ++k) {
      const std::string names = (*k)[1];
      for (std::sregex_iterator n(names.begin(), names.end(), word); n != none; ++n) out.push_back(n->str());
    }
    return out;
  }
  return out;
}
}  // namespace

std::string Code::compiler() {
  static const std::string version = [] {
    std::string said;
    const fs::path where = fs::temp_directory_path() / ("exact-slang-" + std::to_string(getpid()));
    fs::create_directories(where);
    const bool well = run({slang() / "bin" / "slangc", "-v"}, where, said);
    fs::remove_all(where);
    if (!well) throw Refused("a package's shader, with no slangc to read it: " + said);
    return "slangc " + said.substr(0, said.find_last_not_of(" \n\r") + 1);
  }();
  return version;
}

Code::Code(const std::string& module, const std::vector<File>& files, const std::string& type, std::vector<Field> fields, Kind kind, Texel texel, std::vector<Field> row)
    : fields_(std::move(fields)), row_(std::move(row)), kind_(kind), texel_(texel) {
  if (files.empty()) throw std::runtime_error("a shader without a file");
  const bool painted = kind == Kind::Painted, makes = kind == Kind::Texel || kind == Kind::Passes;
  const bool frame = kind == Kind::Frame || kind == Kind::FrameFilter || kind == Kind::FramePasses, paint = kind == Kind::Paint, rows = kind == Kind::Rows, of_surface = !makes && !frame && !paint && !rows;
  if (makes && (texel.channels == 3 || texel.channels < 1 || texel.channels > 4 || (texel.whole && texel.half))) throw std::runtime_error("a texture of texels that there are none of");
  // Numbers on a grid are read by our own reading of the page, and what the engine packs them into is none of ours.
  std::string text = module;
  bool grids = false;
  for (const Field& f : fields_) grids = grids || f.type == Field::Type::Grid;
  if (grids) {
    const std::size_t from = text.find("public struct FieldGrid {"), to = from == std::string::npos ? from : text.find("\n}", from);
    if (to == std::string::npos) throw Refused("a shader that reads numbers on a grid, by a module that keeps them in another way");
    text.replace(from, to + 2 - from, kGrid);
  }
  // A field for a formula may be left without one, which the package then says nothing of.
  const bool asks = std::ranges::any_of(files, [](const File& f) { return std::regex_search(f.text, std::regex("\\bFormula[1-4]\\s*<")); });
  if (asks) {
    const std::size_t from = text.find("public struct FormulaCall {"), to = from == std::string::npos ? from : text.find("\n}", from);
    if (to == std::string::npos) throw Refused("a shader that asks a formula, by a module that asks it in another way");
    text.replace(from, to + 2 - from, kFormula);
  }
  if (rows) {
    const auto other = [] { return Refused("a shader that makes rows, by a module that gives them in another way"); };
    const auto in_place = [&](const std::string& begins, const std::string& ours) {
      const std::size_t from = text.find(begins), to = from == std::string::npos ? from : text.find("\n}", from);
      if (to == std::string::npos) throw other();
      text.replace(from, to + 2 - from, ours);
    };
    in_place("public struct Points {", kPoints), in_place("public struct Rows<T> {", kRowsOut);
    in_place("public Points pldPoints(", ""), in_place("public Eye pldEye(", kEye), in_place("public Rows<T> pldRowsFrom<T>(", "");
    const std::size_t eye = text.find("public struct Eye {"), end = eye == std::string::npos ? eye : text.find("\n}", eye);
    if (end == std::string::npos) throw other();
    std::string own = text.substr(eye, end - eye);
    const std::size_t none = own.find("internal uint none;");
    if (none == std::string::npos) throw other();
    own.replace(none, 19, "internal float* exact;\n    float4 exact_row(int k) { return float4(exact[4 * k], exact[4 * k + 1], exact[4 * k + 2], exact[4 * k + 3]); }");
    for (std::size_t at; (at = own.find("PldRows.eye(")) != std::string::npos;) own.replace(at, 12, "exact_row(");
    text.replace(eye, end - eye, own);
  }
  // Before a point had `steps`, how wide its pixel is followed from its changes alone, which are a 1024th here.
  const bool counted = module.find("float steps;") != std::string::npos;
  if (!counted && of_surface && kind != Kind::Matter)
    for (const File& f : files)
      if (std::regex_search(f.text, std::regex("\\.\\s*pixel\\b"))) throw Refused("a shader that asks how wide a pixel is, built before a point said how many of its changes go to one");
  // Palladion's own field colours leave a line off ground that is flat over a pixel of the frame, and are told of a 1024th of it.
  std::vector<File> texts = files;
  if (!makes)
    for (File& f : texts)
      if (f.text.find("struct NumberColours {") != std::string::npos) {
        const std::string flat = "smoothstep(1e-5, 1e-4, change / lines)";
        const std::size_t at = f.text.find(flat);
        if (at == std::string::npos) throw Refused("a field's colours whose lines leave flat ground out in another way");
        f.text.replace(at, flat.size(), "smoothstep(1e-5, 1e-4, " + std::to_string(PaintedPlace::kFiner) + " * change / lines)");
      }
  std::string caller = "import palladion.shader;\nimport \"" + files[0].path + "\";\n";
  caller += kGiven;
  if (makes) caller += kTexelCaller;
  else if (frame) caller += kFrameCaller;
  else if (paint) caller += kPaintCaller;
  else if (rows) caller += kRowsCaller + ("struct Beside { float* eye; float** points; uint* counts; " + type + ".Row* rows; uint* put; uint* words; };\n");
  else {
    std::string surface = kCaller;
    const auto lacks = [&](const char* field, const char* line) {
      if (module.find(field) != std::string::npos) return;
      const std::size_t at = surface.find(line);
      surface.erase(at, std::strlen(line));
    };
    lacks("float steps;", " p.steps = t.steps;"), lacks("public bool cut;", "    p.cut = (t.cut & 1u) != 0u;\n"), lacks("public bool insideGiven;", "    p.insideGiven = (t.cut & 2u) != 0u;\n");
    caller += surface;
  }
  if (painted) caller += kArrives;
  const std::string held = (texel.whole ? "uint" : "float") + (texel.channels > 1 ? std::to_string(texel.channels) : "");
  // A type whose passes have sizes says so by an interface beside its own; one that doesn't has them all as large as the last.
  if (kind == Kind::Passes || kind == Kind::FramePasses)
    caller += "int2 sized<T : IPassSize>(T.Params p, Pass pass, int2 extent) { return T.size(p, pass, extent); }\n";
  caller += "export __extern_cpp void exact_call(Given* g, Told* t, Answered* o) {\n    " + type + ".Params p;\n";
  if (asks)  // one that isn't given answers so
    for (const std::string& name : formulas_named(files, type))
      if (std::ranges::none_of(fields_, [&](const Field& f) { return f.type == Field::Type::Formula && f.name == name; })) caller += "    exact_give(p." + name + ", -1, g.formulas);\n";
  std::size_t word = 0, textures = 0, samplers = 0, meshes = 0, formulas = 0;
  if (rows) caller += "    if (t.asks == 1u) { o.v = uint4(uint(" + type + "::run), 0u, 0u, 0u); return; }\n    Beside* beside = (Beside*)g.beside;\n";
  for (const Field& f : fields_) {
    if (f.type == Field::Type::Formula) {
      caller += "    exact_give(p." + f.name + ", " + std::to_string(formulas++) + ", g.formulas);\n";
      continue;
    }
    if (f.type == Field::Type::Points || f.type == Field::Type::Eye) {
      const std::string k = std::to_string(meshes);
      if (!rows || f.elements != 1) throw Refused("a shader that is given the points of a mesh or the eye, and makes no rows");
      caller += "    p." + f.name + " = " + (f.type == Field::Type::Eye ? "exact_eye(beside.eye)" : "exact_points(beside.points[" + k + "], beside.counts[" + k + "])") + ";\n";
      meshes += f.type == Field::Type::Points;
      continue;
    }
    if (f.type == Field::Type::Grid) {
      if (f.elements != 1 || f.axes < 1 || f.axes > 3) throw std::runtime_error(type + "." + f.name + ": a grid that there is none of");
      const auto three = [&](const char* name, const char* as) {
        std::string v = name;
        for (int j = 0; j < 3; ++j) v += (j ? ", " : "(") + std::string(as) + "(g.words[" + std::to_string(word++) + "])";
        return v + ")";
      };
      const std::string count = three("int3", "int"), first = three("float3", "asfloat"), step = three("float3", "asfloat");
      caller += "    p." + f.name + " = Field" + std::to_string(f.axes) + "<float" + (f.size > 1 ? std::to_string(f.size) : "") + ">(FieldGrid(g.textures[" + std::to_string(textures) + "], g.textures[" +
                std::to_string(textures + 1) + "], " + count + ", " + first + ", " + step + ", g.words[" + std::to_string(word++) + "] != 0u));\n";
      textures += 2;
      continue;
    }
    if (f.type == Field::Type::Whole) {
      for (unsigned k = 0; k < f.elements; ++k)
        caller += "    p." + f.name + (f.elements > 1 ? "[" + std::to_string(k) + "]" : "") + " = ((Tex2DUint*)g.textures)[" + std::to_string(textures++) + "];\n";
      continue;
    }
    if (f.type == Field::Type::Texture || f.type == Field::Type::Sampler) {
      const bool texture = f.type == Field::Type::Texture;
      for (unsigned k = 0; k < f.elements; ++k)
        caller += "    p." + f.name + (f.elements > 1 ? "[" + std::to_string(k) + "]" : "") + " = g." + (texture ? "textures[" : "samplers[") + std::to_string(texture ? textures++ : samplers++) + "];\n";
      continue;
    }
    for (unsigned k = 0; k < f.elements; ++k) {
      std::string value;
      for (unsigned j = 0; j < f.size; ++j) {
        const std::string raw = "g.words[" + std::to_string(word++) + "]";
        value += (j ? ", " : "") + (f.type == Field::Type::Float ? "asfloat(" + raw + ")" : f.type == Field::Type::Int ? "int(" + raw + ")" : f.type == Field::Type::Uint ? raw : raw + " != 0u");
      }
      const char* name = f.type == Field::Type::Float ? "float" : f.type == Field::Type::Int ? "int" : f.type == Field::Type::Uint ? "uint" : "bool";
      caller += "    p." + f.name + (f.elements > 1 ? "[" + std::to_string(k) + "]" : "") + " = " + (f.size > 1 ? name + std::to_string(f.size) + "(" + value + ")" : value) + ";\n";
    }
  }
  const std::string sizes = "    if (t.asks == 2u) { o.v = uint4(uint2(sized<" + type + ">(p, Pass(int(t.index), int(t.count)), int2(t.extent))), 0u, 0u); return; }\n";
  if (makes) {
    if (kind == Kind::Passes)
      caller += "    if (t.asks == 1u) { o.v = uint4(uint(" + type + ".passes(p, int2(t.extent))), 0u, 0u, 0u); return; }\n//sizes\n";
    caller += "    const " + held + " v = " + type + ".eval(p, t.xy, t.extent, " +
              (kind == Kind::Passes ? "Pass(int(t.index), int(t.count)), Texels<" + held + ">(*(DescriptorHandle<Texture2D<" + held + ">>*)g.beside, int2(t.before)), " : "") + "t.seed);\n    o.v = uint4(0u);\n";
    for (unsigned k = 0; k < texel.channels; ++k) {
      const std::string of = texel.channels > 1 ? std::string("v.") + "xyzw"[k] : "v";
      caller += std::string("    o.v.") + "xyzw"[k] + " = " + (texel.whole ? of : "asuint(" + of + ")") + ";\n";
    }
    caller += "}\n";
  } else if (frame) {
    if (kind == Kind::FramePasses)
      caller += "    if (t.asks == 1u) { o.v = uint4(uint(" + type + ".passes(p, int2(t.extent), t.height / float(t.extent.y))), 0u, 0u, 0u); return; }\n//sizes\n";
    caller += "    o.v = asuint(" + type + ".eval(p, place(t), " +
              (kind == Kind::Frame         ? "t.colour, "
               : kind == Kind::FrameFilter ? "FrameIn(((Tex2D*)g.beside)[1], int2(t.xy), int2(t.extent), t.reach), "
                                           : "Pass(int(t.index), int(t.count)), Picture(((Tex2D*)g.beside)[0], int2(t.before)), Picture(((Tex2D*)g.beside)[1], int2(t.frame)), ") + "t.seed));\n}\n";
  } else if (rows) {
    std::size_t each = 0;
    for (const Field& f : row_) each += f.size;
    caller += "    RunPlace at;\n    at.run = t.run; at.runs = t.runs;\n    const uint most = uint(" + type + "::run);\n    Rows<" + type + ".Row> rows = exact_rows<" + type +
              ".Row>(beside.rows, beside.put, most);\n    " + type + "::eval(p, at, rows, t.seed);\n    for (uint i = 0u; i < most; ++i) {\n        if (beside.put[i] == 0u) continue;\n        const " + type +
              ".Row row = beside.rows[i];\n        uint* w = beside.words + " + std::to_string(each) + "u * i;\n";
    std::size_t k = 0;
    for (const Field& f : row_)
      for (unsigned j = 0; j < f.size; ++j) caller += "        w[" + std::to_string(k++) + "] = asuint(row." + f.name + (f.size > 1 ? std::string(".") + "xyzw"[j] : "") + ");\n";
    caller += "    }\n}\n";
  } else if (paint) {
    // A point that says how wide the whole pixel is has it from how many of its changes go to one; of an older one only the change is asked.
    const std::size_t point = module.find("public struct PaintPoint {"), steps = module.find("public float steps;", point);
    const bool counts = point != std::string::npos && steps < module.find("\n}", point);
    caller += "    PaintPoint at = PaintPoint(t.at, t.at_x, t.at_y, t.box, t.box_x, t.box_y);\n" + (counts ? "    at.steps = " + std::to_string(PaintedPlace::kFiner) + ";\n" : std::string()) +
              "    o.v = asuint(" + type + ".eval(p, at, t.seed));\n}\n";
  } else if (painted)
    caller += "    const Answer a = " + type + ".eval(p, place(t), arriving((ArrivingWords*)g.beside));\n    const float4 c = a.exact_colour();\n    o.base = c.rgb; o.share = c.a; o.alone = a.exact_light() ? 1u : 0u;\n}\n";
  else if (kind == Kind::Matter)
    caller += "    InsidePoint at;\n    at.place = t.own; at.width = t.frame; at.seconds = t.value; at.depth = t.at.x;\n    const Matter m = " + type +
              ".at(p, at, asuint(t.steps)).over(t.base, t.flat, t.normal);\n    o.base = m.color; o.light = m.light; o.normal = m.way;\n}\n";
  else caller += "    Material m = " + type + ".eval(p, place(t));\n    const float4 rest = m.exact_rest();\n    const SpreadNormal n = m.exact_normal();\n    const uint2 marks = m.exact_marks();\n"
            "    o.base = m.exact_base(); o.light = m.exact_light(); o.normal = n.direction; o.spread = n.spread;\n"
            "    o.metalness = rest.x; o.roughness = rest.y; o.open = rest.z; o.share = rest.w; o.bends = marks.x; o.alone = marks.y;\n}\n";
  std::string name = fs::temp_directory_path() / "exact-shader-XXXXXX";
  if (!mkdtemp(name.data())) throw std::runtime_error("no room for a shader's code in " + name);
  const struct Gone {
    fs::path where;
    ~Gone() {
      std::error_code ignored;
      fs::remove_all(where, ignored);
    }
  } gone{name};
  const fs::path& where = gone.where;
  for (const File& f : files) {
    const fs::path path = fs::path(f.path).lexically_normal();
    if (path.is_absolute() || path.empty() || *path.begin() == "..") throw std::runtime_error("a shader's file outside its own: " + f.path);
    write(where / "of" / path, f.text);
  }
  write(where / "module" / "palladion" / "shader.slang", text + (of_surface ? kReads : "") + (painted ? kReadsPainted : ""));
  // What the module includes for its packing, which nothing here calls: an answer's fields are read as they are given.
  write(where / "module" / "palladion" / "light_colour.slang", "float3 toLight(float3 c) { return c; }\n");
  write(where / "round.cpp", "#include \"" + (slang() / "include" / "slang-cpp-prelude.h").string() + "\"\n#include <cstring>\n#define TOLD " + std::to_string(makes ? sizeof(TexelWords) : frame ? sizeof(FrameWords) : paint ? sizeof(PaintWords) : rows ? sizeof(RowWords) : sizeof(ToldWords)) + "\n#define ANSWERED " + std::to_string(of_surface ? sizeof(AnsweredWords) : sizeof(MadeWords)) + "\n" + kRound);
  std::string said;
  const auto made = [&](const std::string& call) {
    write(where / "call.slang", call);
    return run({slang() / "bin" / "slangc", where / "call.slang", "-target", "cpp", "-I", where / "module", "-I", where / "of", "-o", where / "code.cpp"}, where, said);
  };
  const std::size_t sized = caller.find("//sizes\n");
  sizes_ = sized != std::string::npos && made(std::string(caller).replace(sized, 8, sizes));
  if (!sizes_ && !made(caller))
    throw Refused("the shader " + type + ", which slangc does not make C++ of: " + said);
  const char* cxx = std::getenv("CXX");
  if (!run({cxx && *cxx ? cxx : "c++", "-std=c++17", "-O2", "-ffp-contract=off", "-shared", "-fPIC", "-w", "-o", where / "code.so", where / "round.cpp"}, where, said))
    throw Refused("the shader " + type + ", whose C++ does not compile: " + said.substr(0, 4000));
  auto library = std::make_shared<Library>();
  library->library = dlopen((where / "code.so").c_str(), RTLD_NOW | RTLD_LOCAL);
  if (!library->library) throw std::runtime_error(std::string("a shader's code: ") + dlerror());
  const auto find = [&](auto& to, const char* what) {
    to = reinterpret_cast<std::decay_t<decltype(to)>>(dlsym(library->library, what));
    if (!to) throw std::runtime_error(std::string("a shader's code lacks ") + what);
  };
  find(library->texture, "exact_texture"), find(library->free, "exact_free"), find(library->ask, "exact_ask");
  library_ = std::move(library);
}
Code::~Code() = default;

void Code::hold(Held& out, Values values) const {
  out.code = library_;
  std::size_t at = 0, textures = 0, samplers = 0, grids = 0;
  const auto word = [&](float v) { out.words.push_back(std::bit_cast<std::uint32_t>(v)); };
  if (std::size_t(std::ranges::count_if(fields_, [](const Field& f) { return f.type == Field::Type::Grid; })) != values.grids.size()) throw std::runtime_error("a shader given other grids than it has");
  for (const Field& f : fields_) {
    if (f.type == Field::Type::Texture || f.type == Field::Type::Whole) {
      for (unsigned k = 0; k < f.elements; ++k) {
        if (textures == values.textures.size()) throw std::runtime_error("a shader given fewer textures than it has");
        Texture& t = values.textures[textures++];
        if (!t.image == !t.numbers || (t.numbers && t.numbers->whole) != (f.type == Field::Type::Whole)) throw std::runtime_error("a shader given a texture of another kind than its field");
        out.reads_by(std::make_unique<const Texels>(std::move(t)));
      }
    } else if (f.type == Field::Type::Grid) {
      const std::shared_ptr<const Grid> grid = values.grids[grids++];
      if (grid->axes.size() != f.axes || grid->width != f.size) throw std::runtime_error("a shader given a grid of another kind than its field");
      const auto axis = [&](std::size_t k) { return k < grid->axes.size() ? grid->axes[k] : Grid::Axis{}; };
      for (std::size_t k = 0; k < 3; ++k) out.words.push_back(std::uint32_t(axis(k).count));
      for (std::size_t k = 0; k < 3; ++k) word(float(axis(k).first));
      for (std::size_t k = 0; k < 3; ++k) word(float(axis(k).step));
      out.words.push_back(grid->weighed);
      out.reads_by(std::make_unique<const Gridded>(grid, true)), out.reads_by(std::make_unique<const Gridded>(grid, false));
    } else if (f.type == Field::Type::Sampler) samplers += f.elements;
    else if (f.type == Field::Type::Formula) out.asks.color.push_back(f.color);
    else if (f.type != Field::Type::Points && f.type != Field::Type::Eye)
      for (unsigned k = 0; k < f.size * f.elements; ++k) {
        if (at == values.numbers.size()) throw std::runtime_error("a shader given fewer numbers than it has");
        const double v = values.numbers[at++];
        if (f.type == Field::Type::Float) word(float(v));
        else if (f.type == Field::Type::Int) out.words.push_back(std::uint32_t(std::int32_t(std::clamp(std::nearbyint(v), -2147483648.0, 2147483647.0))));
        else if (f.type == Field::Type::Uint) out.words.push_back(std::uint32_t(std::clamp(std::nearbyint(v), 0.0, 4294967295.0)));
        else out.words.push_back(v != 0);
      }
  }
  out.asks.of = std::move(values.formulas);
  if (out.asks.of.size() != out.asks.color.size()) throw std::runtime_error("a shader given other formulas than it has");
  if (at != values.numbers.size() || textures != values.textures.size() || samplers != values.samplers.size()) throw std::runtime_error("a shader given other fields than it has");
  out.samplers = std::move(values.samplers);
  for (Sampler& s : out.samplers) out.states.push_back(&s);
}

std::unique_ptr<const Written> Code::with(Values values) const {
  if (kind_ != Kind::Material && kind_ != Kind::Painted) throw std::runtime_error("what makes a texture is no surface's look");
  auto out = std::make_unique<Asked<Held>>();
  hold(out->held, std::move(values)), out->paints = kind_ == Kind::Painted;
  return out;
}

std::unique_ptr<const Written> Code::with(Values values, const Matter& matter) const {
  if (kind_ != Kind::Matter) throw std::runtime_error("a shader that says nothing of the inside of a body");
  auto out = std::make_unique<AskedWithin<Held>>();
  hold(out->held, std::move(values)), out->matter = matter;
  return out;
}

Code::MadeRows Code::rows(Values values, const Seen& seen, std::uint32_t seed, std::uint32_t count, std::uint32_t run, int threads) const {
  if (kind_ != Kind::Rows) throw std::runtime_error("a shader that makes no rows");
  Held held;
  hold(held, std::move(values));
  RowWords ask{.run = 0, .runs = 0, .seed = seed, .asks = 1};
  MadeWords says{};
  held.ask(nullptr, &ask, &says);
  if (says.v[0] != run || !run || count % run) throw std::runtime_error("a shader that gives other rows at a call than its package says");
  std::vector<const float*> points;
  std::vector<std::uint32_t> counts;
  for (const auto& p : seen.points) points.push_back(p.data()), counts.push_back(std::uint32_t(p.size() / 12));
  if (std::size_t(std::ranges::count_if(fields_, [](const Field& f) { return f.type == Field::Type::Points; })) != points.size()) throw std::runtime_error("a shader given the points of other meshes than it has");
  std::size_t each = 0;
  for (const Field& f : row_) each += f.size;
  MadeRows out;
  out.there.resize(count);
  for (const Field& f : row_) out.of.emplace_back(std::size_t(f.size) * count);
  const std::uint32_t runs = count / run;
  std::atomic<std::uint32_t> next = 0;
  std::atomic<bool> past = false, none = false;
  std::vector<std::jthread> pool;
  for (int n = 0; n < std::clamp(threads, 1, int(std::min(runs, 1024u))); ++n)
    pool.emplace_back([&] {
      std::vector<double> room(std::size_t(run) * (2 * row_.size() + 2));  // a field takes 16 bytes at most
      std::vector<std::uint32_t> put(run + 1), words(each * run);
      const RowsBeside beside{seen.eye.data(), points.data(), counts.data(), room.data(), put.data(), words.data()};
      for (std::uint32_t k; (k = next++) < runs;) {
        std::ranges::fill(put, 0);
        RowWords t{.run = k, .runs = runs, .seed = seed, .asks = 0};
        MadeWords o{};
        held.ask(&beside, &t, &o);
        if (put[run]) past = true;
        for (std::uint32_t i = 0; i < run; ++i) {
          if (!put[i]) continue;
          const std::uint32_t row = k * run + i, *w = &words[each * i];
          const auto number = [](Field::Type type, std::uint32_t bits) { return type == Field::Type::Float ? double(std::bit_cast<float>(bits)) : type == Field::Type::Int ? double(std::int32_t(bits)) : double(bits); };
          bool there = true;
          for (std::size_t f = 0, at = 0; f < row_.size(); at += row_[f++].size)
            if (row_[f].name == "there") there = w[at] != 0;
          if (!there) continue;
          out.there[row] = 1;
          for (std::size_t f = 0; f < row_.size(); ++f)
            for (unsigned j = 0; j < row_[f].size; ++j) {
              const double v = number(row_[f].type, *w++);
              if (!std::isfinite(v)) none = true;
              out.of[f][std::size_t(row_[f].size) * row + j] = v;
            }
        }
      }
    });
  pool.clear();
  if (past) throw Refused("a shader that puts a row past those of its call");
  if (none) throw Refused("a shader that makes rows with what is no number");
  return out;
}

std::shared_ptr<const Numbers> Code::make(Values values, std::uint32_t seed, std::uint32_t width, std::uint32_t height, int threads) const {
  if (kind_ != Kind::Texel && kind_ != Kind::Passes) throw std::runtime_error("a surface's look makes no texture");
  Held held;
  hold(held, std::move(values));
  const auto asked = [&](std::uint32_t asks, std::uint32_t index, std::uint32_t count) {
    TexelWords t{.extent = {width, height}, .index = index, .count = count, .asks = asks};
    MadeWords o{};
    held.ask(nullptr, &t, &o);
    return o;
  };
  const bool several = kind_ == Kind::Passes;
  const std::int32_t passes = several ? std::int32_t(asked(1, 0, 0).v[0]) : 1;
  if (passes < 1 || passes > 4096) throw Refused("a texture's shader that asks for " + std::to_string(passes) + " passes, and may have 1 to 4096");
  std::shared_ptr<Numbers> before = std::make_shared<Numbers>(Numbers{.width = 0, .height = 0, .channels = texel_.channels, .whole = texel_.whole, .words = {}});
  for (std::uint32_t pass = 0; pass < std::uint32_t(passes); ++pass) {
    const bool last = pass + 1 == std::uint32_t(passes);
    auto made = std::make_shared<Numbers>(Numbers{.width = width, .height = height, .channels = texel_.channels, .whole = texel_.whole, .words = {}});
    if (several && sizes_ && !last) {
      const MadeWords size = asked(2, pass, std::uint32_t(passes));
      if (std::int32_t(size.v[0]) < 1 || std::int32_t(size.v[1]) < 1 || size.v[0] > 16384 || size.v[1] > 16384) throw Refused("a texture's shader, a pass of which has no size that a texture can have");
      made->width = size.v[0], made->height = size.v[1];
    }
    made->words.resize(std::size_t(made->width) * made->height * texel_.channels);
    const Texels reads(Texture{.image = {}, .numbers = before});
    void* const texture = held.texture(reads);
    std::atomic<std::uint32_t> row = 0;
    std::atomic<bool> none = false;
    {
      std::vector<std::jthread> pool;
      for (int n = 0; n < std::max(1, threads); ++n)
        pool.emplace_back([&] {
          for (std::uint32_t y; (y = row++) < made->height;)
            for (std::uint32_t x = 0; x < made->width; ++x) {
              TexelWords t{.xy = {x, y}, .extent = {made->width, made->height}, .before = {before->width, before->height}, .index = pass, .count = std::uint32_t(passes), .seed = seed, .asks = 0};
              MadeWords o{};
              held.ask(&texture, &t, &o);
              for (unsigned k = 0; k < texel_.channels; ++k) {
                if (!texel_.whole) {
                  float v = std::bit_cast<float>(o.v[k]);
                  if (last && texel_.half) v = halved(v);
                  if (!std::isfinite(v)) none = true;
                  o.v[k] = std::bit_cast<std::uint32_t>(v);
                }
                made->words[(std::size_t(y) * made->width + x) * texel_.channels + k] = o.v[k];
              }
            }
        });
    }
    library_->free(texture);
    if (none) throw Refused("a texture's shader that answers with what is no number");
    before = std::move(made);
  }
  return before;
}

Pixels Code::over(Values values, std::uint32_t seed, const Pixels& frame, double units, int reach, int threads) const {
  if (kind_ != Kind::Frame && kind_ != Kind::FrameFilter && kind_ != Kind::FramePasses) throw std::runtime_error("what is no effect changes no frame");
  if (frame.rgba.size() != std::size_t(frame.width) * frame.height * 4 || frame.rgba.empty()) throw std::runtime_error("a frame that lacks some of its colours");
  Held held;
  hold(held, std::move(values));
  const bool several = kind_ == Kind::FramePasses;
  FrameWords all{};
  all.extent[0] = all.frame[0] = all.before[0] = frame.width, all.extent[1] = all.frame[1] = all.before[1] = frame.height;
  all.count = 1, all.seed = seed, all.height = float(units), all.reach = reach;
  const auto asked = [&](std::uint32_t asks, std::uint32_t index, std::uint32_t count) {
    FrameWords t = all;
    t.asks = asks, t.index = index, t.count = count;
    MadeWords o{};
    held.ask(nullptr, &t, &o);
    return o;
  };
  if (several) all.count = asked(1, 0, 0).v[0];
  if (std::int32_t(all.count) < 1 || all.count > 4096) throw Refused("an effect that asks for " + std::to_string(std::int32_t(all.count)) + " passes, and may have 1 to 4096");
  const auto texture_of = [&](const Pixels& f) {
    std::vector<std::uint32_t> words(f.rgba.size());
    std::memcpy(words.data(), f.rgba.data(), words.size() * sizeof(float));
    return std::make_unique<const Texels>(Texture{.image = {}, .numbers = std::make_shared<const Numbers>(Numbers{.width = f.width, .height = f.height, .channels = 4, .words = std::move(words)})});
  };
  const auto itself = texture_of(frame);
  void* const whole = held.texture(*itself);
  Pixels before = frame;
  for (std::uint32_t pass = 0; pass < all.count; ++pass) {
    const bool last = pass + 1 == all.count;
    Pixels made{.width = frame.width, .height = frame.height, .rgba = {}};
    if (several && sizes_ && !last) {
      const MadeWords size = asked(2, pass, all.count);
      if (std::int32_t(size.v[0]) < 1 || std::int32_t(size.v[1]) < 1 || size.v[0] > 16384 || size.v[1] > 16384) throw Refused("an effect, a pass of which has no size that a picture can have");
      made.width = size.v[0], made.height = size.v[1];
    }
    made.rgba.resize(std::size_t(made.width) * made.height * 4);
    const std::unique_ptr<const Texels> reads = pass ? texture_of(before) : nullptr;
    void* const textures[2] = {reads ? held.texture(*reads) : whole, whole};
    std::atomic<std::uint32_t> row = 0;
    {
      std::vector<std::jthread> pool;
      for (int n = 0; n < std::max(1, threads); ++n)
        pool.emplace_back([&] {
          FrameWords t = all;
          t.extent[0] = made.width, t.extent[1] = made.height, t.before[0] = before.width, t.before[1] = before.height, t.index = pass;
          for (std::uint32_t y; (y = row++) < made.height;)
            for (std::uint32_t x = 0; x < made.width; ++x) {
              const std::size_t at = (std::size_t(y) * made.width + x) * 4;
              t.xy[0] = x, t.xy[1] = y;
              if (!several) std::copy_n(&frame.rgba[at], 4, t.colour);
              MadeWords o{};
              held.ask(textures, &t, &o);
              for (std::size_t k = 0; k < 4; ++k) {
                const float v = std::bit_cast<float>(o.v[k]);
                made.rgba[at + k] = std::isfinite(v) ? std::clamp(v, -kMostHanded, kMostHanded) : NAN;  // which no page says the meaning of
              }
            }
        });
    }
    if (reads) library_->free(textures[0]);
    before = std::move(made);
  }
  library_->free(whole);
  return before;
}

std::unique_ptr<const Painter> Code::painter(Values values, std::uint32_t seed) const {
  if (kind_ != Kind::Paint) throw std::runtime_error("what is no paint paints no shape");
  struct Paints : Painter {
    Held held;
    std::uint32_t seed = 0;
    std::array<double, 4> at(const PaintedPlace& p) const override {
      PaintWords t{};
      put(t.at, p.at), put(t.at_x, p.at_x), put(t.at_y, p.at_y), put(t.box, p.box), put(t.box_x, p.box_x), put(t.box_y, p.box_y), t.seed = seed;
      MadeWords o{};
      held.ask(nullptr, &t, &o);
      std::array<double, 4> v{};
      for (std::size_t k = 0; k < 4; ++k) {
        v[k] = std::bit_cast<float>(o.v[k]);
        if (!std::isfinite(v[k])) throw Refused("a paint that answers with what is no number");
        v[k] = std::clamp(v[k], 0.0, 1.0);
      }
      return v;
    }
  };
  auto out = std::make_unique<Paints>();
  hold(out->held, std::move(values)), out->seed = seed;
  return out;
}

}  // namespace palladion::reference::scene
