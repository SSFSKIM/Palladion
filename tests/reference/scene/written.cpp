#include "written.h"

#include <dlfcn.h>
#include <fcntl.h>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>

#include <cmath>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <regex>
#include <sstream>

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
  std::uint32_t front;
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
struct Given {
  const std::uint32_t* words;
  void* const* textures;
  void* const* samplers;
  const ArrivingWords* arriving;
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
constexpr const char* kCaller = R"(
struct Given { uint* words; Tex2D* textures; Sampler* samplers; void* arriving; };
struct Told {
    float3 at, at_x, at_y, own, own_x, own_y, normal, normal_x, normal_y, flat, to_eye;
    float2 uv, uv_x, uv_y, uv2, uv2_x, uv2_y;
    float4 color, tangent;
    float3 base;
    float value, frame, steps;
    uint front;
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
typedef void LoadCall(const void*, int, int, float*);
typedef void ReadCall(const void*, const void*, float, float, float*);
struct Ours : ITexture {
  const void* of; unsigned w, h; LoadCall* load; ReadCall* read;
  Ours(const void* of, unsigned w, unsigned h, LoadCall* load, ReadCall* read) : of(of), w(w), h(h), load(load), read(read) {}
  TextureDimensions GetDimensions(int) override { TextureDimensions d; d.reset(); d.shape = SLANG_TEXTURE_2D; d.width = w, d.height = h, d.numberOfLevels = 1; return d; }
  void Load(const int32_t* v, void* out, size_t size) override { float o[4]; load(of, v[0], v[1], o); memcpy(out, o, size < 16 ? size : 16); }
  void Sample(SamplerState s, const float* at, void* out, size_t size) override { SampleLevel(s, at, 0, out, size); }
  void SampleLevel(SamplerState s, const float* at, float, void* out, size_t size) override { float o[4]; read(of, s.state, at[0], at[1], o); memcpy(out, o, size < 16 ? size : 16); }
};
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
/// As the light page reads an image, from its upper left corner.
struct Texels {
  Code::Texture texture;
  std::array<float, 256> light{};
  explicit Texels(Code::Texture t) : texture(std::move(t)) {
    for (std::size_t k = 0; k < 256; ++k) light[k] = float(texture.color ? decode(double(k) / 255) : double(k) / 255);
  }
  static double wrapped(double k, std::uint32_t n, Wrap w) {
    if (w == Wrap::Clamp) return std::clamp(k, 0.0, double(n - 1));
    const double round = w == Wrap::Repeat ? n : 2.0 * n, in = k - round * std::floor(k / round);
    return in < n ? in : round - 1 - in;
  }
  std::array<double, 4> texel(double x, double y) const {
    const Image& i = *texture.image;
    const std::uint8_t* t = &i.texels[(std::size_t(y) * i.width + std::size_t(x)) * 4];
    return {light[t[0]], light[t[1]], light[t[2]], t[3] / 255.0};
  }
  static void load(const void* self, int x, int y, float* out) {  // past an edge there is nothing
    const Texels& t = *static_cast<const Texels*>(self);
    const Image& i = *t.texture.image;
    const bool in = x >= 0 && y >= 0 && std::uint32_t(x) < i.width && std::uint32_t(y) < i.height;
    const auto v = in ? t.texel(x, y) : std::array<double, 4>{};
    for (std::size_t k = 0; k < 4; ++k) out[k] = float(v[k]);
  }
  static void sample(const void* self, const void* sampler, float u, float v, float* out) {
    const Texels& t = *static_cast<const Texels*>(self);
    const Code::Sampler& s = *static_cast<const Code::Sampler*>(sampler);
    const Image& i = *t.texture.image;
    const double x = double(u) * i.width, y = double(v) * i.height;
    const auto at = [&](double a, double b) { return t.texel(wrapped(a, i.width, s.u), wrapped(b, i.height, s.v)); };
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

void put(float (&to)[3], const Vec& v) { to[0] = float(v.x), to[1] = float(v.y), to[2] = float(v.z); }
void put(float (&to)[2], const std::array<double, 2>& v) { to[0] = float(v[0]), to[1] = float(v[1]); }
Vec vec(const float (&v)[3]) { return {v[0], v[1], v[2]}; }
}  // namespace

struct Code::Library {
  void* library = nullptr;
  void* (*texture)(const void*, unsigned, unsigned, void (*)(const void*, int, int, float*), void (*)(const void*, const void*, float, float, float*)) = nullptr;
  void (*free)(void*) = nullptr;
  void (*ask)(void*, void*, void*) = nullptr;
  ~Library() {
    if (library) dlclose(library);
  }
};

namespace {
template <class Library>
struct Asked : Written {
  std::shared_ptr<const Library> code;  // it outlives what is made in it
  std::vector<std::uint32_t> words;
  std::vector<std::unique_ptr<const Texels>> texels;
  std::vector<Code::Sampler> samplers;
  std::vector<void*> textures, states;
  bool paints = false;
  ~Asked() override {
    for (void* t : textures) code->free(t);
  }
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
    put(w.base, t.base), w.value = float(t.value), w.frame = float(t.frame), w.steps = float(Told::kFiner), w.front = t.front;
    AnsweredWords a{};
    Given given{words.data(), textures.data(), states.data(), arriving};
    code->ask(&given, &w, &a);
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

Code::Code(const std::string& module, const std::vector<File>& files, const std::string& type, std::vector<Field> fields, bool painted)
    : fields_(std::move(fields)), painted_(painted) {
  if (files.empty()) throw std::runtime_error("a shader without a file");
  // Before a point had `steps`, how wide its pixel is followed from its changes alone, which are a 1024th here.
  const bool counted = module.find("float steps;") != std::string::npos;
  if (!counted)
    for (const File& f : files)
      if (std::regex_search(f.text, std::regex("\\.\\s*pixel\\b"))) throw Refused("a shader that asks how wide a pixel is, built before a point said how many of its changes go to one");
  std::string caller = "import palladion.shader;\nimport \"" + files[0].path + "\";\n";
  caller += counted ? kCaller : std::regex_replace(kCaller, std::regex(" p\\.steps = t\\.steps;"), "");
  if (painted) caller += kArrives;
  caller += "export __extern_cpp void exact_call(Given* g, Told* t, Answered* o) {\n    " + type + ".Params p;\n";
  std::size_t word = 0, textures = 0, samplers = 0;
  for (const Field& f : fields_) {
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
  if (painted)
    caller += "    const Answer a = " + type + ".eval(p, place(t), arriving((ArrivingWords*)g.arriving));\n    const float4 c = a.exact_colour();\n    o.base = c.rgb; o.share = c.a; o.alone = a.exact_light() ? 1u : 0u;\n}\n";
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
  write(where / "module" / "palladion" / "shader.slang", module + kReads + (painted ? kReadsPainted : ""));
  // What the module includes for its packing, which nothing here calls: an answer's fields are read as they are given.
  write(where / "module" / "palladion" / "light_colour.slang", "float3 toLight(float3 c) { return c; }\n");
  write(where / "call.slang", caller);
  write(where / "round.cpp", "#include \"" + (slang() / "include" / "slang-cpp-prelude.h").string() + "\"\n#include <cstring>\n#define TOLD " + std::to_string(sizeof(ToldWords)) + "\n#define ANSWERED " + std::to_string(sizeof(AnsweredWords)) + "\n" + kRound);
  std::string said;
  if (!run({slang() / "bin" / "slangc", where / "call.slang", "-target", "cpp", "-I", where / "module", "-I", where / "of", "-o", where / "code.cpp"}, where, said))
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

std::unique_ptr<const Written> Code::with(Values values) const {
  auto out = std::make_unique<Asked<Library>>();
  out->code = library_, out->paints = painted_;
  std::size_t at = 0, textures = 0, samplers = 0;
  for (const Field& f : fields_) {
    if (f.type == Field::Type::Texture) textures += f.elements;
    else if (f.type == Field::Type::Sampler) samplers += f.elements;
    else
      for (unsigned k = 0; k < f.size * f.elements; ++k) {
        if (at == values.numbers.size()) throw std::runtime_error("a shader given fewer numbers than it has");
        const double v = values.numbers[at++];
        std::uint32_t word = 0;
        if (f.type == Field::Type::Float) {
          const float single = float(v);
          std::memcpy(&word, &single, 4);
        } else if (f.type == Field::Type::Int) word = std::uint32_t(std::int32_t(std::clamp(std::nearbyint(v), -2147483648.0, 2147483647.0)));
        else if (f.type == Field::Type::Uint) word = std::uint32_t(std::clamp(std::nearbyint(v), 0.0, 4294967295.0));
        else word = v != 0;
        out->words.push_back(word);
      }
  }
  if (at != values.numbers.size() || textures != values.textures.size() || samplers != values.samplers.size()) throw std::runtime_error("a shader given other fields than it has");
  out->samplers = std::move(values.samplers);
  for (Sampler& s : out->samplers) out->states.push_back(&s);
  for (Texture& t : values.textures) {
    out->texels.push_back(std::make_unique<const Texels>(std::move(t)));
    const Image& i = *out->texels.back()->texture.image;
    out->textures.push_back(library_->texture(out->texels.back().get(), i.width, i.height, Texels::load, Texels::sample));
  }
  return out;
}

}  // namespace palladion::reference::scene
