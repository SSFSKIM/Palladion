#include "shader_stage.h"

#include <algorithm>
#include <iterator>
#include <array>
#include <atomic>
#include <bit>
#include <cmath>
#include <list>
#include <map>
#include <mutex>
#include <optional>
#include <set>
#include <stdexcept>
#include <tuple>

#include "palladion/curve/shape_key.h"
#include "palladion/eval/body_places.h"
#include "palladion/eval/reads.h"
#include "palladion/eval/scene.h"
#include "palladion/eval/shaders.h"
#include "palladion/eval/tables.h"
#include "palladion/ir/container.h"
#include "palladion/render/expr/emit.h"
#include "palladion/render/expr/lowering.h"
#include "palladion/scene/hashes.h"
#include "palladion/scene/row_maps.h"
#include "palladion/scene/shader_says.h"
#include "palladion/scene/shaders.h"

namespace palladion::daemon::jobs::detail {
namespace {

namespace S = palladion::schema;
namespace W = palladion::shaderc::wire;
using Reply = std::shared_ptr<const W::ReplyT>;

// The messages' numbers are the schema's (shaderc.fbs).
static_assert(int(S::ShaderFieldType::Float) == 0 && int(S::ShaderFieldType::Bool) == 3 && int(S::ShaderFieldType::Texture) == 4 &&
              int(S::ShaderFieldType::TextureUint) == 5 && int(S::ShaderFieldType::Sampler) == 6 && int(S::ShaderFieldType::Field1) == 7 && int(S::ShaderFieldType::Field3) == 9 &&
              int(S::ShaderFieldType::Points) == 10 && int(S::ShaderFieldType::Eye) == 11);
static_assert(int(S::ShaderPoint::DataTexel) == 0 && int(S::ShaderPoint::FrameEffect) == 1 && int(S::ShaderPoint::FrameFilter) == 2 &&
              int(S::ShaderPoint::SurfaceMaterial) == 3 && int(S::ShaderPoint::PaintedSurface) == 4 && int(S::ShaderPoint::Paint) == 5 && int(S::ShaderPoint::AlongRay) == 6 && int(S::ShaderPoint::Matter) == 7 && int(S::ShaderPoint::DataRow) == 8);
static_assert(int(S::TexelFormat::Half) == 0 && int(S::TexelFormat::Half4) == 2 && int(S::TexelFormat::Float) == 3 && int(S::TexelFormat::Uint) == 6 && int(S::TexelFormat::Uint4) == 8);

std::atomic<std::uint64_t> g_asked{0};

/// The compiler's answer to a request, kept while it is among the latest asked for. What is asked twice at once, as the
/// build of a frame and that of its scene do, is answered once.
Reply ask(const W::RequestT& q) {
  using Key = std::array<std::uint8_t, 32>;
  static std::mutex m;
  static std::list<std::pair<Key, std::shared_future<Reply>>> kept;  // the latest first
  flatbuffers::FlatBufferBuilder b;
  b.Finish(W::Request::Pack(b, &q));
  const Key key = curve::sha256(std::span(b.GetBufferPointer(), b.GetSize()));
  std::promise<Reply> mine;
  std::shared_future<Reply> theirs;
  {
    const std::lock_guard lock(m);
    const auto i = std::find_if(kept.begin(), kept.end(), [&](const auto& k) { return k.first == key; });
    if (i != kept.end()) {
      kept.splice(kept.begin(), kept, i);
      theirs = kept.front().second;
    } else {
      kept.emplace_front(key, mine.get_future().share());
      if (kept.size() > 256) kept.pop_back();
    }
  }
  if (theirs.valid()) {
    try {
      if (Reply r = theirs.get(); r->ended == W::Ended::Well) return r;
    } catch (const std::exception&) {
    }
    // What failed the other one may have been its moment's fault: this one's failure is to be its own.
    g_asked.fetch_add(1, std::memory_order_relaxed);
    return shaderc::Client::shared().ask(q);
  }
  const auto forget = [&] {
    const std::lock_guard lock(m);
    std::erase_if(kept, [&](const auto& k) { return k.first == key; });
  };
  try {
    Reply r = shaderc::Client::shared().ask(q);
    g_asked.fetch_add(1, std::memory_order_relaxed);
    if (r->ended != W::Ended::Well) forget();  // a busy machine's fault, it may be
    mine.set_value(r);
    return r;
  } catch (...) {
    forget();
    mine.set_exception(std::current_exception());
    throw;
  }
}

template <class T>
std::vector<std::uint8_t> packed(const T& t) {
  flatbuffers::FlatBufferBuilder b;
  b.ForceDefaults(true);
  b.Finish(T::TableType::Pack(b, &t));
  return {b.GetBufferPointer(), b.GetBufferPointer() + b.GetSize()};
}

/// A key as the record holds it: absent where there is none.
std::unique_ptr<S::Hash256> recorded(const ir::Hash& h) {
  return h.is_zero() ? nullptr : std::make_unique<S::Hash256>(flatbuffers::span<const std::uint8_t, 32>(h.bytes.data(), 32));
}

/// Which of the compiler's questions a shader of this point is asked with.
bool is_material(S::ShaderPoint p) { return eval::on_surface(p) && p != S::ShaderPoint::Matter; }

bool full(S::TexelFormat f) { return f >= S::TexelFormat::Float && f <= S::TexelFormat::Float4; }

void say(ir::Diagnostics& d, const ir::DiagnosticCode& code, const S::Node& node, std::string text, const std::string& file = {}, std::uint32_t line = 0) {
  ir::Diagnostic& x = d.add(code, std::move(text));
  x.node_id = node.id();
  x.file = file;
  x.line = line;
  if (const S::Provenance* p = node.provenance(); file.empty() && p) {
    x.file = p->file() ? p->file()->str() : "";
    x.line = p->line();
  }
}

/// Of a Matter's fields those that its Params doesn't have (package.fbs BakedShader.fields).
bool engines(const W::FieldT& f) {
  return f.name == eval::kSecondsField || f.name == eval::kInsideWayField || f.name == eval::kInsideLightField || f.name == eval::kInsideRestField;
}
/// Their numbers, taken out of a call's words, with 0 for those that the type doesn't look at: CheckValues.inside. How the surface lies
/// in its body isn't among them: the trial asks at places of the body at rest.
std::vector<float> taken_out(std::vector<std::uint32_t>& words, const W::CompiledT& code) {
  std::vector<float> out;
  std::map<std::string, std::vector<float>> told;
  std::size_t at = 0;
  for (const auto& f : code.fields) {
    if (!eval::holds_numbers(S::ShaderFieldType(f->type))) continue;
    const std::size_t n = std::size_t(f->size) * f->elements;
    if (!engines(*f)) {
      at += n;
      continue;
    }
    for (std::size_t k = 0; k < n; ++k) told[f->name].push_back(std::bit_cast<float>(words[at + k]));
    words.erase(words.begin() + std::ptrdiff_t(at), words.begin() + std::ptrdiff_t(at + n));
  }
  for (const auto& [name, size] : {std::pair{eval::kSecondsField, 1}, {eval::kInsideWayField, 3}, {eval::kInsideLightField, 3}}) {
    auto& of = told[name];
    of.resize(std::size_t(size));
    out.insert(out.end(), of.begin(), of.end());
  }
  return out;
}

/// What went wrong with the compiler itself, if anything did.
std::string trouble(const Reply& r, const std::string& type, const char* what) {
  if (r->ended == W::Ended::Well) return {};
  return "the shader compiler " + std::string(r->ended == W::Ended::OutOfTime ? "ran out of its time" : "crashed twice") + " as it " + what + " \"" + type + "\"";
}

/// The fields of `type` that its text states and never names again: what the scene gives them changes nothing.
/// By the words alone, so that a field is told of only where nothing could read it.
struct Unread {
  std::string field, file;
  std::uint32_t line = 0;
};
std::vector<Unread> unread_fields(const S::ShaderSource& source, std::string_view type, const std::vector<std::unique_ptr<W::FieldT>>& fields) {
  struct Word {
    std::string_view text;
    std::uint32_t file, line;
    bool directive;  // it stands in one, as in a #define
  };
  std::vector<Word> words;  // the names, and { } ; between them
  const auto letter = [](char c) { return c == '_' || (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); };
  for (std::uint32_t f = 0; f < source.files()->size(); ++f) {
    const std::string_view t = source.files()->Get(f)->text() ? source.files()->Get(f)->text()->string_view() : "";
    if (t.find("##") != t.npos) return {};  // a macro may put a field's name together
    std::uint32_t line = 1;
    bool directive = false;
    for (std::size_t i = 0; i < t.size();) {
      const std::size_t from = i;
      if (t[i] == '#') directive = true;
      if (t[i] == '\n' && !t.substr(0, i).ends_with('\\') && !t.substr(0, i).ends_with("\\\r")) directive = false;
      if (t.substr(i, 2) == "//") i = std::min(t.find('\n', i), t.size());
      else if (t.substr(i, 2) == "/*") i = std::min(t.find("*/", i + 2), t.size() - 2) + 2;
      else if (t[i] == '"' || t[i] == '\'') {
        for (++i; i < t.size() && t[i] != t[from] && t[i] != '\n'; ++i) i += t[i] == '\\' && i + 1 < t.size() && t[i + 1] != '\n';
        if (i < t.size() && t[i] == t[from]) ++i;
      } else if (letter(t[i])) {
        while (i < t.size() && letter(t[i])) ++i;
        words.push_back({t.substr(from, i - from), f, line, directive});
      } else {
        if (t[i] == '{' || t[i] == '}' || t[i] == ';') words.push_back({t.substr(i, 1), f, line, directive});
        ++i;
      }
      line += std::uint32_t(std::count(t.begin() + std::ptrdiff_t(from), t.begin() + std::ptrdiff_t(i), '\n'));
    }
  }
  struct Body {
    std::size_t name, from, to;  // its name, and its { and }
    bool has(std::size_t i) const { return i > from && i < to; }
  };
  const auto body = [&](std::size_t i) -> std::optional<Body> {  // of the struct that the word at `i` begins
    if (i + 2 >= words.size() || words[i].text != "struct") return std::nullopt;
    Body b{i + 1, i + 2, 0};
    while (b.from < words.size() && words[b.from].text != "{" && words[b.from].text != ";") ++b.from;
    if (b.from == words.size() || words[b.from].text == ";") return std::nullopt;
    int depth = 1;
    for (b.to = b.from + 1; b.to < words.size(); ++b.to)
      if (depth += words[b.to].text == "{" ? 1 : words[b.to].text == "}" ? -1 : 0; !depth) return b;
    return std::nullopt;
  };
  const auto says = [&](const Body& b, std::string_view w) {  // what it is made from included
    return std::any_of(words.begin() + std::ptrdiff_t(b.name + 1), words.begin() + std::ptrdiff_t(b.to), [&](const Word& x) { return x.text == w; });
  };
  // Another shader's type of the same text has fields of its own, by the same names perhaps: its words are left out where
  // neither of the two speaks of the other, by its name or by another name given to it.
  std::optional<Body> own, stated;  // the type, and its own Params
  std::vector<Body> others;
  for (std::size_t i = 0; i < words.size(); ++i) {
    const auto b = body(i);
    if (!b) continue;
    (words[b->name].text == type ? own.emplace(*b) : others.emplace_back(*b));
    i = b->to;
  }
  if (own)
    for (std::size_t i = own->from; i < own->to && !stated; ++i)
      if (words[i].text == "struct" && words[i + 1].text == "Params") stated = body(i);
  bool renamed = false;
  for (std::size_t i = 0; i < words.size(); ++i) {
    if (words[i].text != "typealias" && words[i].text != "typedef") continue;
    for (; i < words.size() && words[i].text != ";"; ++i) renamed |= words[i].text == type;
  }
  std::erase_if(others, [&](const Body& b) { return !stated || renamed || !says(b, "Params") || says(b, type) || says(*own, words[b.name].text); });
  std::vector<Unread> all;
  for (const auto& f : fields) {
    // A sampler has a value without the scene's; a name that says so is there to fill a place.
    if (S::ShaderFieldType(f->type) == S::ShaderFieldType::Sampler || f->name.starts_with("unused") || f->name.starts_with("pad") || f->name.starts_with("_")) continue;
    std::vector<std::size_t> at;
    for (std::size_t i = 0; i < words.size(); ++i)
      if (words[i].text == f->name) at.push_back(i);
    if (std::ranges::any_of(at, [&](std::size_t i) { return words[i].directive; })) continue;  // it may stand for more than itself
    if (stated && std::ranges::any_of(at, [&](std::size_t i) { return stated->has(i); }))
      std::erase_if(at, [&](std::size_t i) { return std::ranges::any_of(others, [&](const Body& b) { return b.has(i); }); });
    if (at.size() == 1) all.push_back({f->name, source.files()->Get(words[at[0]].file)->path()->str(), words[at[0]].line});
  }
  return all;
}

}  // namespace

std::uint64_t ShaderStage::asked() { return g_asked.load(std::memory_order_relaxed); }

ShaderStage::ShaderStage(ir::PackageBuild& build) {
  const S::Composition& comp = *build.view().composition();
  std::set<std::tuple<ir::Hash, std::string, ir::Hash, bool, bool, bool, bool, bool, bool, bool>> had;
  std::optional<eval::Graph> whole;
  keys_.resize(comp.nodes()->size());
  for (std::uint32_t i = 0; i < comp.nodes()->size(); ++i) {
    const S::Shader* s = comp.nodes()->Get(i)->kind_as_Shader();
    if (!s) continue;
    const bool texel = s->point() == S::ShaderPoint::DataTexel, material = is_material(s->point()), space = s->point() == S::ShaderPoint::AlongRay, matter = s->point() == S::ShaderPoint::Matter, paint = s->point() == S::ShaderPoint::Paint, rows = s->point() == S::ShaderPoint::DataRow;
    const ir::Hash hash = ir::blake3(build.resource(s->source()->index()));  // two nodes may hold one text twice
    const std::vector<eval::FieldFormula> formulas = eval::formulas_of(comp, i, whole);
    const ir::Hash key = keys_[i] = eval::formula_key(formulas);
    if (!had.insert({hash, s->type_name()->str(), key, texel, texel && full(s->format()), material, paint, space, matter, rows}).second) continue;
    Source& x = sources_.emplace_back();
    x.source = s->source()->index();
    x.hash = hash;
    x.type = s->type_name()->str();
    x.formulas = key;
    x.texel = texel;
    x.full = texel && full(s->format());
    x.material = material, x.space = space, x.matter = matter, x.paint = paint, x.rows = rows;
    x.node = i;
    auto q = std::make_shared<W::RequestT>();
    q->compile = std::make_unique<W::CompileT>();
    for (const S::ShaderFile* f : *flatbuffers::GetRoot<S::ShaderSource>(build.resource(x.source).data())->files()) {
      q->compile->files.push_back(std::make_unique<W::FileT>());
      q->compile->files.back()->path = f->path()->str();
      q->compile->files.back()->text = f->text() ? f->text()->str() : "";
      if (q->compile->files.back()->text.find("// advice: off\n") != std::string::npos) x.quiet.insert(f->path()->str());
    }
    x.file = q->compile->files[0]->path;
    q->compile->type_name = x.type;
    q->compile->texel = x.texel;
    q->compile->full = x.full;
    q->compile->material = x.material;
    q->compile->paint = x.paint;
    q->compile->space = x.space;
    q->compile->matter = x.matter;
    q->compile->rows = x.rows;
    if (matter) q->compile->seed = scene::shader_seed(x.type);
    q->compile->frame_height = comp.frame_size() ? comp.frame_size()->y() : 8;
    q->compile->metal = true;
    std::uint32_t given = 0;
    for (const eval::FieldFormula& f : formulas) {
      auto& to = *q->compile->formulas.emplace_back(std::make_unique<W::FormulaT>());
      to.field = f.field, to.takes = f.takes, to.gives = std::uint32_t(f.outputs.size()), to.given = f.given;
      std::string why;
      if (const auto lowered = render::expr::lower_place(f.graph, f.outputs, f.takes + f.given, why)) to.body = render::expr::emit_slang(*lowered, f.takes, given);
      else x.fault = "the formula that \"" + f.field + "\" is given " + why;
      given += f.given;
    }
    x.reply = std::async(std::launch::async, [q] { return ask(*q); });
  }
}

ShaderStage::~ShaderStage() = default;

bool ShaderStage::write(ir::PackageBuild& build, ir::Diagnostics& d) {
  if (sources_.empty()) return true;
  bool ok = true;
  std::string version;
  for (const Source& x : sources_)
    if (!x.fault.empty()) say(d, ir::code("SHADER_SOURCE"), *build.view().composition()->nodes()->Get(x.node), x.fault), ok = false;
  if (!ok) return false;
  try {
    for (Source& x : sources_) x.got = x.reply.get();
    version = shaderc::Client::shared().version();
  } catch (const std::runtime_error& e) {
    say(d, ir::code("SHADER_COMPILER"), *build.view().composition()->nodes()->Get(sources_[0].node), e.what());
    return false;
  }
  std::set<std::tuple<ir::Hash, std::string, std::uint32_t, std::string>> told;  // a file is compiled for each type of it
  for (const Source& x : sources_) {
    const S::Node& node = *build.view().composition()->nodes()->Get(x.node);
    if (const std::string t = trouble(x.got, x.type, "compiled"); !t.empty()) {
      say(d, ir::code("SHADER_COMPILER"), node, t);
      ok = false;
      continue;
    }
    for (const auto& m : x.got->compiled->messages) {
      ok = ok && !m->error;
      if (!told.emplace(x.hash, m->file, m->line, m->text).second || (!m->error && x.quiet.contains(m->file))) continue;
      say(d, m->error ? ir::code("SHADER_SOURCE") : ir::code("SHADER_ADVICE"), node, m->text, m->file, m->line);
    }
    if (!ok) continue;
    for (const Unread& u : unread_fields(*flatbuffers::GetRoot<S::ShaderSource>(build.resource(x.source).data()), x.type, x.got->compiled->fields)) {
      const std::string text = "\"" + x.type + "\" is given `" + u.field + "` and never reads it: whatever the scene gives, the picture is the same";
      if (told.emplace(x.hash, u.file, u.line, text).second) say(d, ir::code("SHADER_FIELD_UNREAD"), node, text, u.file, u.line);
    }
  }
  if (!ok) return false;

  const auto binary = [&](const W::CodeT& c) {
    S::ShaderBinaryT b;
    b.entry = c.entry;
    b.code = c.code;
    return build.add_resource(packed(b));
  };
  S::ShaderSourceT module;
  module.files.push_back(std::make_unique<S::ShaderFileT>());
  module.files[0]->path = "palladion/shader.slang";
  module.files[0]->text = std::string(shaderc::published_module());
  auto made = std::make_unique<S::ShaderBuildT>();
  made->module_ = std::make_unique<S::ResourceRef>(build.add_resource(packed(module)));
  made->compiler = version;
  made->generator = std::make_unique<S::Hash256>(flatbuffers::span<const std::uint8_t, 32>(shaderc::generator().data(), 32));

  // A row for each source and type, in the order of the first node naming each; its codes by kernel, then target.
  std::vector<std::unique_ptr<S::BakedShaderT>> rows;
  std::map<std::tuple<ir::Hash, std::string, ir::Hash>, std::size_t> row_of;
  for (const Source& x : sources_) {
    const W::CompiledT& c = *x.got->compiled;
    const auto [at, fresh] = row_of.try_emplace({x.hash, x.type, x.formulas}, rows.size());
    if (fresh) {
      auto& r = *rows.emplace_back(std::make_unique<S::BakedShaderT>());
      r.source = std::make_unique<S::ResourceRef>(x.source);
      r.type_name = x.type;
      r.formula_key = recorded(x.formulas);
      r.point = S::ShaderPoint(c.point);
      if (!c.passes.empty()) {
        S::ShaderBinaryT b;
        b.entry = "csPackage";
        b.code = c.passes;
        r.passes = std::make_unique<S::ResourceRef>(build.add_resource(packed(b)));
      }
      r.operations = c.operations;
      r.texture_reads = c.texture_reads;
      r.reads = c.reads;
      r.lamps = c.lamps;
      r.run = c.run;
      for (const auto& [from, to] : {std::pair{&c.fields, &r.fields}, {&c.outputs, &r.outputs}})
        for (const auto& f : *from) {
          auto& o = *to->emplace_back(std::make_unique<S::ShaderFieldT>());
          o.name = f->name, o.type = S::ShaderFieldType(f->type), o.size = f->size, o.elements = f->elements, o.color = f->color;
          if (f->ranged) o.range = std::make_unique<S::Vec2>(f->low, f->high);
        }
    }
    for (const auto& code : c.codes) {
      auto& o = *rows[at->second]->codes.emplace_back(std::make_unique<S::ShaderCodeT>());
      o.kernel = code->kernel.empty() ? c.kernel : code->kernel;
      o.target = code->metal ? S::ShaderTarget::Metal : S::ShaderTarget::Spirv;
      o.code = std::make_unique<S::ResourceRef>(binary(*code));
    }
    for (const auto& code : c.places) {
      auto& o = *rows[at->second]->codes.emplace_back(std::make_unique<S::ShaderCodeT>());
      o.kernel = eval::kPlaceKernel;
      o.target = code->metal ? S::ShaderTarget::Metal : S::ShaderTarget::Spirv;
      o.code = std::make_unique<S::ResourceRef>(binary(*code));
    }
  }
  for (auto& r : rows)
    std::stable_sort(r->codes.begin(), r->codes.end(), [](const auto& a, const auto& b) { return std::pair(a->kernel, a->target) < std::pair(b->kernel, b->target); });

  S::ScenePackageT& pkg = build.object();
  for (std::size_t i = 0; i < pkg.composition->nodes.size(); ++i) {
    S::ShaderT* s = pkg.composition->nodes[i]->kind.AsShader();
    if (!s) continue;
    const ir::Hash hash = ir::blake3(build.resource(s->source->index()));
    const auto x = std::find_if(sources_.begin(), sources_.end(), [&](const Source& y) {
      return y.hash == hash && y.type == s->type_name && y.formulas == keys_[i] && y.texel == (s->point == S::ShaderPoint::DataTexel) && y.full == (y.texel && full(s->format)) &&
             y.space == (s->point == S::ShaderPoint::AlongRay) && y.matter == (s->point == S::ShaderPoint::Matter) && y.material == is_material(s->point) && y.paint == (s->point == S::ShaderPoint::Paint) && y.rows == (s->point == S::ShaderPoint::DataRow);
    });
    const W::CompiledT& c = *x->got->compiled;
    s->source = std::make_unique<S::ResourceRef>(*rows[row_of.at({x->hash, x->type, x->formulas})]->source);  // the one its row names
    s->point = S::ShaderPoint(c.point);
    s->formula_key = recorded(x->formulas);
    if (x->texel) s->format = S::TexelFormat(c.format);
    for (const auto& f : c.fields)
      if (S::ShaderFieldType(f->type) == S::ShaderFieldType::Sampler && std::none_of(s->samplers.begin(), s->samplers.end(), [&](const auto& t) { return t->field == f->name; })) {
        s->samplers.push_back(std::make_unique<S::ShaderSamplerT>());
        s->samplers.back()->field = f->name;
      }
  }
  if (!pkg.baked) pkg.baked = std::make_unique<S::BakedT>();
  pkg.baked->shaders = std::move(rows);
  pkg.baked->shader_build = std::move(made);
  return true;
}

const ShaderStage::Source* ShaderStage::source_of(const ir::Container& package, const scene::ShaderCall& c) const {
  const S::BakedShader& row = *package.package()->baked()->shaders()->Get(c.shader);
  const auto i = std::find_if(sources_.begin(), sources_.end(), [&](const Source& x) {
    return x.type == row.type_name()->string_view() && x.formulas == eval::key_of(row.formula_key()) && x.texel == (c.point == S::ShaderPoint::DataTexel) && x.full == (x.texel && full(c.format)) &&
           x.material == is_material(c.point) && x.space == (c.point == S::ShaderPoint::AlongRay) && x.matter == (c.point == S::ShaderPoint::Matter) && x.paint == (c.point == S::ShaderPoint::Paint) && x.rows == (c.point == S::ShaderPoint::DataRow) &&
           x.hash == package.resources[row.source()->index()].hash;
  });
  return i == sources_.end() ? nullptr : &*i;
}

std::unique_ptr<const eval::OpensShaderSays> ShaderStage::says() const {
  if (sources_.empty()) return nullptr;
  return scene::shader_says([this](const ir::Hash& source, std::string_view type, const ir::Hash& formulas, S::ShaderPoint point, bool full) -> std::span<const std::uint8_t> {
    const auto x = std::ranges::find_if(sources_, [&](const Source& y) {
      return y.hash == source && y.type == type && y.formulas == formulas && y.matter == (point == S::ShaderPoint::Matter) && y.material == is_material(point) && y.space == (point == S::ShaderPoint::AlongRay) &&
             y.paint == (point == S::ShaderPoint::Paint) && y.rows == (point == S::ShaderPoint::DataRow) && y.texel == (point == S::ShaderPoint::DataTexel) && y.full == (y.texel && full);
    });
    return x == sources_.end() ? std::span<const std::uint8_t>() : std::span<const std::uint8_t>(x->got->compiled->examined);
  });
}

bool ShaderStage::check(const ir::BuiltPackage& built, ir::Diagnostics& d) const {
  if (sources_.empty()) return true;
  auto container = ir::parse_container(built.file, ir::Verify::Structure, d);
  if (!container) return false;
  const auto scene = eval::SceneEvaluator::create(*container, d);
  if (!scene) return false;
  const auto calls = scene::shader_calls(*scene, d);
  if (!calls) return false;
  const S::ScenePackage& pkg = *container->package();
  const S::Composition& comp = *pkg.composition();
  const double frame_height = comp.frame_size() ? comp.frame_size()->y() : 8, frame_width = comp.frame_size() ? comp.frame_size()->x() : frame_height * 16 / 9;
  // A pixel of a shader with several passes stands on all that they did before, so that its frame is a small one.
  const auto tried = [&](std::uint32_t height) { return std::pair(std::clamp(2 * std::uint32_t(std::lround(height * frame_width / frame_height / 2)), 2u, 4096u), height); };

  const auto row_of = [&](const scene::ShaderCall& c) -> const S::BakedShader& { return *pkg.baked()->shaders()->Get(c.shader); };
  const auto resource = [&](const ir::Hash& r) {
    const auto i = std::ranges::find(container->resources, r, [](const auto& x) { return x.hash; }) - container->resources.begin();
    return container->resource(std::size_t(i));
  };
  std::map<ir::Hash, std::vector<std::array<double, 2>>> known;  // of samples of numbers on a grid
  const auto bounds = [&](const scene::FieldSample& s) -> const std::vector<std::array<double, 2>>& {
    const auto [at, fresh] = known.try_emplace(s.hash);
    if (fresh) at->second = scene::bounds(s, resource);
    return at->second;
  };
  // Of a shader that draws in space, the box round those of all things that it draws; none where one of them is everywhere.
  const auto box_of = [&](std::uint32_t row) {
    std::vector<float> box;
    for (const S::Node* n : *comp.nodes()) {
      const S::Density* a = n->kind_as_Density();
      if (!a || a->shader() == 0xFFFFFFFFu || eval::baked_shader(pkg, a->shader()) != std::int64_t(row)) continue;
      if (!a->low()) return std::vector<float>();
      const float own[] = {float(a->low()->x()), float(a->low()->y()), float(a->low()->z()), float(a->high()->x()), float(a->high()->y()), float(a->high()->z())};
      if (box.empty()) box.assign(own, own + 6);
      for (std::size_t k = 0; k < 6; ++k) box[k] = k < 3 ? std::min(box[k], own[k]) : std::max(box[k], own[k]);
    }
    return box;
  };
  // Of what bodies are made of: places in some of those that a call is about, in some of the frames that make it. A question tries some
  // forty places in all, so there are as many bodies: of each call a few, spread over its bodies and its frames together.
  using Probe = std::tuple<std::int64_t, std::uint32_t, bool>;  // the frame, 0 for what is the same in all, the Surface, inside
  std::map<Probe, std::vector<eval::BodyPlace>> bodies;
  std::map<std::uint32_t, std::size_t> matters;  // the calls of a Matter's code
  for (const scene::MetCall& c : *calls)
    if (c.call->point == S::ShaderPoint::Matter) ++matters[c.call->shader];
  std::vector<std::vector<Probe>> probes(calls->size());
  std::map<std::uint32_t, bool> varies;
  for (std::size_t c = 0, turn = 0; c < calls->size(); ++c) {
    const scene::MetCall& met = (*calls)[c];
    if (met.call->point != S::ShaderPoint::Matter) continue;
    std::size_t all = 0;
    for (const auto& f : met.from) all += f.bodies->size() * f.frames.size();
    for (std::size_t want = std::min(std::clamp<std::size_t>(48 / matters[met.call->shader], 3, 12), all), k = 0; k < want; ++k, ++turn) {
      const double part = double(turn) * 0.6180339887498949;
      std::size_t at = all <= want ? k : std::min(std::size_t((part - std::floor(part)) * double(all)), all - 1);
      auto of = met.from.begin();
      while (at >= of->bodies->size() * of->frames.size()) at -= of->bodies->size() * of->frames.size(), ++of;
      const auto [node, inside] = (*of->bodies)[at / of->frames.size()];
      const auto [same, fresh] = varies.try_emplace(node);
      if (fresh) same->second = eval::body_varies(*scene, node);
      const Probe probe{same->second ? of->frames[at % of->frames.size()] : 0, node, inside};
      if (std::ranges::find(probes[c], probe) == probes[c].end()) probes[c].push_back(probe), bodies.try_emplace(probe);
    }
  }
  std::optional<std::pair<std::int64_t, eval::EvaluatedScene>> now;  // one at a time: a scene is large
  for (auto& [probe, places] : bodies) {
    const auto [frame, node, inside] = probe;
    if (!now || now->first != frame) now.reset(), now.emplace(frame, scene->evaluate(scene->grid().frame_start(frame)));
    places = eval::body_places(*container, *scene, now->second, node, inside, 40, varies[node] ? 1 << 14 : 1 << 20);  // a million triangles take seconds
  }
  now.reset();
  const auto places_of = [&](std::size_t call) {
    std::vector<const std::vector<eval::BodyPlace>*> of;
    for (const Probe& p : probes[call])
      if (const auto& places = bodies[p]; !places.empty()) of.push_back(&places);
    std::vector<float> out;
    for (std::size_t k = 0; !of.empty() && k < 64 / of.size() + 1; ++k)
      for (const auto* body : of) {
        const eval::BodyPlace& p = (*body)[k % body->size()];
        out.insert(out.end(), {p.at[0], p.at[1], p.at[2], p.depth});
      }
    return out;
  };
  // The tables of a question, each once, whatever in it reads them and at however many moments. Of a longer one than kLongest
  // numbers the first rows, the last and some between.
  constexpr std::size_t kLongest = 1 << 20, kBands = 4;
  struct Tables {
    std::map<ir::Hash, std::uint32_t> had;
    std::vector<std::unique_ptr<W::CheckTableT>> all;
  };
  const auto table = [&](const scene::FieldSample& s, Tables& of) {
    const auto [at, fresh] = of.had.try_emplace(s.hash, std::uint32_t(of.all.size()) + 1);
    if (!fresh) return at->second;
    W::CheckTableT& t = *of.all.emplace_back(std::make_unique<W::CheckTableT>());
    t.width = s.count[0], t.height = s.count[1], t.parts = std::uint8_t(s.width), t.single = s.bits != 16;
    const std::size_t row = std::size_t(t.width) * t.parts, bands = row * t.height <= kLongest ? 1 : kBands;
    t.deep = bands == 1 ? t.height : std::uint32_t(kLongest / kBands / row);
    for (std::size_t k = 0; k < bands; ++k) {
      t.bands.push_back(bands == 1 ? 0 : std::uint32_t(k * (t.height - t.deep) / (bands - 1)));
      const std::vector<float> some = scene::numbers(s, resource, t.bands.back() * row, t.deep * row);
      t.numbers.insert(t.numbers.end(), some.begin(), some.end());
    }
    return at->second;
  };
  // What each maker of rows reads and gives where it stands in the scene, by its row in Baked.shaders: a kind of type may have several.
  struct Stand {
    std::uint32_t node;
    std::unique_ptr<W::CheckStandT> is;
  };
  std::map<std::uint32_t, std::vector<Stand>> stands;
  std::optional<eval::EvaluatedScene> opening;
  const auto points_of = [&](std::uint32_t node, std::uint32_t frame) {
    auto p = std::make_unique<W::CheckPointsT>();
    const S::Surface& s = *comp.nodes()->Get(node)->kind_as_Surface();
    const auto* skinned = s.source_as_SkinnedMesh();
    const auto* sampled = s.source_as_SampledMesh();
    const auto& mesh = *flatbuffers::GetRoot<S::ShapeMesh>(container->resource((skinned ? skinned->mesh() : sampled->mesh())->index()).data());
    p->count = mesh.points();
    if (skinned) {
      // Its points at rest, by the author's numbers, with the mean of their triangles' normals.
      const auto& skin = *flatbuffers::GetRoot<S::SkinData>(container->resource(skinned->skin()->index()).data());
      const std::size_t n = mesh.points();
      if (skin.rest() && skin.rest()->size() == 3 * n) {
        const auto* own = mesh.numbers();
        const auto number = [&](std::size_t point) { return own && own->size() == n ? std::size_t(own->Get(std::uint32_t(point))) : point; };
        const auto at = [&](std::size_t point, std::size_t c) { return double(skin.rest()->Get(std::uint32_t(3 * point + c))); };
        std::vector<double> normals(3 * n);
        const auto* corners = mesh.indices();
        for (std::uint32_t t = 0; corners && t + 2 < corners->size(); t += 3) {
          std::array<std::size_t, 3> of;
          for (std::uint32_t c = 0; c < 3; ++c) of[c] = mesh.vertices() && mesh.vertices()->size() ? mesh.vertices()->Get(corners->Get(t + c)) : corners->Get(t + c);
          std::array<double, 3> a, b;
          for (std::size_t c = 0; c < 3; ++c) a[c] = at(of[1], c) - at(of[0], c), b[c] = at(of[2], c) - at(of[0], c);
          for (const std::size_t point : of)
            for (std::size_t c = 0; c < 3; ++c) normals[3 * point + c] += a[(c + 1) % 3] * b[(c + 2) % 3] - a[(c + 2) % 3] * b[(c + 1) % 3];
        }
        p->places.resize(3 * n), p->normals.resize(3 * n);
        for (std::size_t k = 0; k < n; ++k) {
          const std::size_t to = number(k);
          if (to >= n) continue;  // the frame refuses it by name
          const double length = std::hypot(normals[3 * k], normals[3 * k + 1], normals[3 * k + 2]);
          for (std::size_t c = 0; c < 3; ++c) p->places[3 * to + c] = float(at(k, c)), p->normals[3 * to + c] = length > 0 ? float(normals[3 * k + c] / length) : c == 2;
        }
      }
    } else if (sampled->samples()) {
      std::array<double, 6> box{INFINITY, INFINITY, INFINITY, -INFINITY, -INFINITY, -INFINITY};
      for (const S::ShapeSample* x : *sampled->samples()) {
        if (!x->low() || !x->high()) continue;
        const double low[] = {x->low()->x(), x->low()->y(), x->low()->z()}, high[] = {x->high()->x(), x->high()->y(), x->high()->z()};
        for (std::size_t c = 0; c < 3; ++c) box[c] = std::min(box[c], low[c]), box[3 + c] = std::max(box[3 + c], high[c]);
      }
      if (std::ranges::all_of(box, [](double v) { return std::isfinite(v); })) p->box.assign(box.begin(), box.end());
    }
    if (!opening) opening = scene->evaluate(scene->grid().frame_start(0));
    const eval::Mat4 none{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
    try {
      const auto map = scene::row_map(frame < comp.nodes()->size() ? opening->nodes[frame].world : none, opening->nodes[node].world);
      p->to.assign(map.to_row.begin(), map.to_row.end());
    } catch (const std::invalid_argument&) {  // no size at the opening: where they lie is not known, then
      p->places.clear(), p->normals.clear(), p->box.clear();
    }
    return p;
  };
  const auto stands_of = [&](std::uint32_t row) -> const std::vector<Stand>& {
    const auto [to, fresh] = stands.try_emplace(row);
    if (!fresh) return to->second;
    const S::BakedShader& b = *pkg.baked()->shaders()->Get(row);
    for (std::uint32_t node = 0; node < comp.nodes()->size(); ++node) {
      const S::Shader* s = comp.nodes()->Get(node)->kind_as_Shader();
      if (!s || s->point() != S::ShaderPoint::DataRow || eval::baked_shader(pkg, node) != std::int64_t(row)) continue;
      Stand& stand = to->second.emplace_back();
      stand.node = node;
      stand.is = std::make_unique<W::CheckStandT>();
      if (b.fields())
        for (const S::ShaderField* f : *b.fields())
          if (f->type() == S::ShaderFieldType::Points)
            for (const S::ShaderPoints* p : *s->points())
              if (p->field()->string_view() == f->name()->string_view()) stand.is->points.push_back(points_of(p->surface(), s->frame()));
      for (std::uint32_t o = 0; o < b.outputs()->size(); ++o) stand.is->bounds.push_back(std::make_unique<W::CheckBoundsT>());
      for (const S::Node* n : *comp.nodes()) {
        const S::Table* t = n->kind_as_Table();
        if (!t || !t->columns()) continue;
        for (const S::Column* c : *t->columns()) {
          if (c->source() != S::ColumnSource::Made || c->maker() != node || c->output() >= stand.is->bounds.size() || !c->least() || !c->greatest()) continue;
          stand.is->calls = t->rows() / b.run();
          auto& to = *stand.is->bounds[c->output()];
          to.least.assign(c->least()->begin(), c->least()->end()), to.greatest.assign(c->greatest()->begin(), c->greatest()->end());
        }
      }
    }
    return to->second;
  };
  // The question of one call; what others give the same shader joins it.
  const auto question = [&](auto&& self, const scene::ShaderCall& c, Tables& tables) -> std::unique_ptr<W::CheckT> {
    auto q = std::make_unique<W::CheckT>();
    const Source* x = source_of(*container, c);
    const W::CompiledT& code = *x->got->compiled;
    q->examined = code.examined;
    q->point = code.point;
    q->type_name = x->type;
    q->type_file = x->file;
    q->type_line = code.line;
    for (const auto& f : code.fields)
      if (!engines(*f)) q->fields.push_back(std::make_unique<W::FieldT>(*f));
    const bool texel = c.point == S::ShaderPoint::DataTexel;
    q->passes = code.passes;
    q->operations = code.operations;
    q->reads = code.reads;
    q->lamps = code.lamps;
    q->examined_place = code.examined_place;
    q->frame_height = frame_height;
    q->run = code.run;
    for (const auto& f : code.outputs) q->outputs.push_back(std::make_unique<W::FieldT>(*f));
    if (c.point == S::ShaderPoint::AlongRay) q->box = box_of(c.shader);
    std::tie(q->width, q->height) = texel ? std::pair(c.width, c.height) : tried(code.passes.empty() ? 360 : 36);
    q->seed = c.seed;
    q->format = std::uint8_t(c.format);
    W::CheckValuesT& given = *q->scene.emplace_back(std::make_unique<W::CheckValuesT>());
    std::vector<bool> grids;  // by texture, whether its field is numbers on a grid
    for (const auto& f : code.fields)
      if (f->type == std::uint8_t(S::ShaderFieldType::Texture) || f->type == std::uint8_t(S::ShaderFieldType::TextureUint)) grids.push_back(false);
      else if (eval::grid_axes(S::ShaderFieldType(f->type))) grids.insert(grids.end(), scene::kFieldTextures, true);
    for (std::size_t k = 0; k < c.textures.size(); ++k) {
      const auto& t = c.textures[k];
      given.textures.push_back(std::make_unique<W::CheckTextureT>());
      if (t.made) given.textures.back()->maker = self(self, *t.made, tables);
      if (t.field) {  // its maker is asked by itself; what it gives is held to these
        auto& to = *given.textures.back();
        const eval::GridCopies shape = eval::GridCopies::of(eval::GridTexture::of({t.field->maker->width, t.field->maker->height, 1}));
        to.width = shape.width, to.height = shape.height;
        const std::size_t parts = std::array{1, 2, 4}[std::size_t(t.field->maker->format) % 3];
        to.least.assign(t.field->least.begin(), t.field->least.begin() + std::ptrdiff_t(parts)), to.greatest.assign(t.field->greatest.begin(), t.field->greatest.begin() + std::ptrdiff_t(parts));
      }
      if (t.sample && !grids[k]) {
        given.textures.back()->table = table(*t.sample, tables);
      } else if (t.sample) {
        auto& to = *given.textures.back();
        const eval::GridTexture shape = eval::GridTexture::of(t.sample->count);
        to.width = shape.width, to.height = shape.height;
        for (const auto& [low, high] : bounds(*t.sample)) to.least.push_back(float(low)), to.greatest.push_back(float(high));
      }
    }
    for (const auto& s : c.samplers) {
      given.samplers.push_back(std::make_unique<W::CheckSamplerT>());
      given.samplers.back()->smooth = s.smooth, given.samplers.back()->wrap_u = std::uint8_t(s.u), given.samplers.back()->wrap_v = std::uint8_t(s.v);
    }
    given.words = scene::params_words(row_of(c), c);
    if (c.point == S::ShaderPoint::Matter) given.inside = taken_out(given.words, code);
    given.reach = scene::reach_pixels(c, q->height, frame_height);
    return q;
  };
  struct Asked {
    std::size_t source;
    std::future<Reply> reply;
  };
  struct Question {
    std::size_t source = 0;
    std::shared_ptr<W::RequestT> whole;
    Tables tables;
  };
  std::map<std::tuple<std::uint32_t, std::uint32_t, std::uint32_t, S::TexelFormat>, Question> questions;
  for (std::size_t n = 0; n < calls->size(); ++n) {
    const auto& c = (*calls)[n].call;
    auto& [source, whole, tables] = questions[{c->shader, c->width, c->height, c->format}];
    auto q = question(question, *c, tables);
    if (c->point == S::ShaderPoint::Matter) q->scene[0]->places = places_of(n);
    if (c->point == S::ShaderPoint::DataRow) {  // once for each of the nodes that make it, whose tables and meshes may be others
      const auto& all = stands_of(c->shader);
      const std::unique_ptr<W::CheckValuesT> one = std::move(q->scene[0]);
      q->scene.clear();
      for (std::uint32_t k = 0; k < all.size(); ++k)
        if (std::ranges::binary_search((*calls)[n].rows, all[k].node)) q->scene.push_back(std::make_unique<W::CheckValuesT>(*one)), q->scene.back()->stand = k;
    }
    if (!whole) {
      whole = std::make_shared<W::RequestT>();
      source = std::size_t(source_of(*container, *c) - sources_.data());
      whole->check = std::move(q);
    } else {
      std::ranges::move(q->scene, std::back_inserter(whole->check->scene));
    }
  }
  for (auto& [_, q] : questions) q.whole->check->tables = std::move(q.tables.all);
  for (auto& [key, q] : questions)
    if (const auto at = stands.find(std::get<0>(key)); at != stands.end())
      for (Stand& s : at->second) q.whole->check->stands.push_back(std::move(s.is));
  std::vector<Asked> asked;
  for (auto& [_, q] : questions) asked.push_back({q.source, std::async(std::launch::async, [r = q.whole] { return ask(*r); })});
  bool ok = true;
  for (Asked& a : asked) {
    const Source& x = sources_[a.source];
    const S::Node& node = *comp.nodes()->Get(x.node);
    Reply r;
    try {
      r = a.reply.get();
    } catch (const std::runtime_error& e) {
      say(d, ir::code("SHADER_COMPILER"), node, e.what());
      return false;
    }
    if (const std::string t = trouble(r, x.type, "tried"); !t.empty()) {
      say(d, ir::code("SHADER_COMPILER"), node, t);
      ok = false;
      continue;
    }
    for (const auto& m : r->checked->messages) {
      if (!m->error && x.quiet.contains(m->file)) continue;
      say(d, m->error ? ir::code("SHADER_SOURCE") : ir::code("SHADER_ADVICE"), node, "\"" + x.type + "\" " + m->text, m->file, m->line);
      ok = ok && !m->error;
    }
  }
  return ok;
}

}  // namespace palladion::daemon::jobs::detail
