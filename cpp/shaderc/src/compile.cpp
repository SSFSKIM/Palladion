#include "compile.h"

#include <sys/resource.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include <algorithm>
#include <array>
#include <csignal>
#include <cctype>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <functional>
#include <map>
#include <regex>
#include <span>
#include <stdexcept>
#include <utility>

#include "modules.h"
#include "palladion/shaderc/passes.h"
#include "palladion/shaderc/spirv.h"
#include "said.h"
#include "splice.h"
#include "trim.h"
#include "wrapper.h"

namespace palladion::shaderc {
namespace {

using Slang::ComPtr;
using slang::TypeReflection;

constexpr const char* kWrapperFile = "pld_wrapper.slang";
const std::string kMetalHead = "#pragma METAL fp contract(off)\n";
/// Metal's text as a package holds it. Metal's tanh overflows and gives no number for what lies far out (50), where Vulkan's is 1 or -1: a
/// text that asks for one is given it held, as the engine's own formulas have it (shaders/expr/expr_interp.slang).
std::string metal_text(const std::string& text) {
  static const std::regex asks("\\btanh\\s*\\(");
  if (!std::regex_search(text, asks)) return kMetalHead + text;
  return kMetalHead + "#include <metal_stdlib>\ntemplate <typename T> inline T pld_tanh(T x) { return metal::select(metal::tanh(x), metal::sign(x), metal::abs(x) > T(10)); }\n"
                      "#define tanh pld_tanh\n" + text;
}
/// How often a line of sight asks something in space that is no march: for whole, halves of it 14 times, and 6 more where it has no
/// end (palladion.space, drawAlong). One whose answer is the same for every part of the ray only once more for each of two.
constexpr std::uint64_t kAskedRay = 21, kAskedWithoutPlace = 3;

std::string blob_text(slang::IBlob* b) { return b ? std::string(static_cast<const char*>(b->getBufferPointer()), b->getBufferSize()) : std::string(); }

/// Text with its comments and strings blanked, so that a word found there is code.
std::string code_of(const std::string& s) {
  std::string o = s;
  for (std::size_t i = 0; i < s.size();) {
    const auto blank_to = [&](std::size_t end) {
      for (end = std::min(end, s.size()); i < end; ++i)
        if (s[i] != '\n') o[i] = ' ';
    };
    if (s.compare(i, 2, "//") == 0) blank_to(s.find('\n', i));
    else if (s.compare(i, 2, "/*") == 0) blank_to(s.find("*/", i + 2) == s.npos ? s.size() : s.find("*/", i + 2) + 2);
    else if (s[i] == '"') {
      std::size_t k = i + 1;
      while (k < s.size() && s[k] != '"' && s[k] != '\n') k += s[k] == '\\' ? 2 : 1;
      blank_to(k + 1);
    } else ++i;
  }
  return o;
}

std::uint32_t line_at(const std::string& s, std::size_t at) { return 1 + std::uint32_t(std::count(s.begin(), s.begin() + std::ptrdiff_t(at), '\n')); }

int answers_to = -1;  // where this process's answer is written

double seconds_of(clockid_t clock) {
  timespec t{};
  ::clock_gettime(clock, &t);
  return double(t.tv_sec) + 1e-9 * double(t.tv_nsec);
}
double processor_of(int who) {
  rusage r{};
  ::getrusage(who, &r);
  return double(r.ru_utime.tv_sec + r.ru_stime.tv_sec) + 1e-6 * double(r.ru_utime.tv_usec + r.ru_stime.tv_usec);
}

class Job {
 public:
  using Files = std::map<std::string, std::string, std::less<>>;
  Job(slang::IGlobalSession& compiler, slang::ISession& session, Files& files, const Shells& shells, const wire::CompileT& request, std::string ours = "")
      : compiler_(compiler), session_(session), files_(files), shells_(shells), q_(request), ours_(std::move(ours)), out_(std::make_unique<wire::CompiledT>()) {
    out_->kernel = "";
    main_ = q_.files.empty() ? std::string() : q_.files[0]->path;
    const std::string code = q_.files.empty() ? std::string() : code_of(q_.files[0]->text);
    std::smatch found;
    if (std::regex_search(code, found, std::regex("\\b(struct|class|enum|typealias)\\s+" + std::regex_replace(q_.type_name, std::regex("[^A-Za-z0-9_]"), "") + "\\b")))
      declared_ = line_at(code, std::size_t(found.position(0)));
  }

  std::unique_ptr<wire::CompiledT> run() {
    // From no more of the file than the type needs, beside the check of all of it; and from all of it where the first did not come out well,
    // so that a fault is found and told in one way alone.
    std::optional<Beside> quick;
    if (std::string less = q_.files.empty() || !text_.empty() ? std::string() : trimmed(q_.files[0]->text, code_of(q_.files[0]->text), q_.type_name); !less.empty())
      quick.emplace(*this, [this, less] {
        files_[main_] = less;
        Job job(compiler_, session_, files_, shells_, q_);
        job.text_ = less, job.began_ = began_;
        const auto got = job.run();
        flatbuffers::FlatBufferBuilder b;
        b.Finish(wire::Compiled::Pack(b, got.get()));
        return std::string(reinterpret_cast<const char*>(b.GetBufferPointer()), b.GetSize());
      });
    const auto told = [&](const char* name, bool (Job::*part)()) {
      const Step step(*this, name);
      return (this->*part)();
    };
    if (told("read words", &Job::words) && told("read types", &Job::types) && told("read fields", &Job::fields)) {
      if (const std::string answer = quick && !faulty() ? quick->get() : std::string(); !answer.empty())
        if (std::unique_ptr<wire::CompiledT> got(flatbuffers::GetRoot<wire::Compiled>(answer.data())->UnPack()); !got->codes.empty()) {
          for (auto& m : got->messages) say(m->text, m->file, m->line, m->error);
          got->messages = std::move(out_->messages);
          got->stages.insert(got->stages.begin(), std::make_move_iterator(out_->stages.begin()), std::make_move_iterator(out_->stages.end()));
          got->processor = processor_of(RUSAGE_SELF) + processor_of(RUSAGE_CHILDREN);
          return got;
        }
      code();
    }
    if (std::any_of(out_->messages.begin(), out_->messages.end(), [](const auto& m) { return m->error; })) out_->codes.clear(), out_->examined.clear();
    out_->processor = processor_of(RUSAGE_SELF) + processor_of(RUSAGE_CHILDREN);
    return std::move(out_);
  }

 private:
  /// A stage of the answer, for as long as it lives (shaderc.fbs Stage).
  class Step {
   public:
    Step(Job& job, std::string name) : job_(job), of_(std::make_unique<wire::StageT>()) {
      of_->name = std::move(name);
      of_->from = seconds_of(CLOCK_MONOTONIC) - job.began_;
      double all = 0;
      job.compiler_.getCompilerElapsedTime(&all, &optimiser_);
    }
    Step(const Step&) = delete;
    ~Step() {
      if (of_) job_.out_->stages.push_back(ended());
    }
    void words(std::size_t bytes) { of_->words = std::uint32_t(bytes / 4); }
    std::unique_ptr<wire::StageT> ended() {
      double all = 0, optimiser = 0;
      job_.compiler_.getCompilerElapsedTime(&all, &optimiser);
      of_->wall = seconds_of(CLOCK_MONOTONIC) - job_.began_ - of_->from;
      of_->processor = seconds_of(CLOCK_PROCESS_CPUTIME_ID) - processor_, of_->optimiser = optimiser - optimiser_;
      return std::move(of_);
    }

   private:
    Job& job_;
    std::unique_ptr<wire::StageT> of_;
    double processor_ = seconds_of(CLOCK_PROCESS_CPUTIME_ID), optimiser_ = 0;
  };

  bool say(std::string text, std::string file = {}, std::uint32_t line = 0, bool error = true) {
    auto m = std::make_unique<wire::MessageT>();
    m->error = error;
    m->file = file.empty() ? main_ : std::move(file);
    m->line = file.empty() && !line ? declared_ : line;
    m->text = std::move(text);
    for (const auto& had : out_->messages)
      if (had->file == m->file && had->line == m->line && had->text == m->text) return !error;
    out_->messages.push_back(std::move(m));
    return !error;
  }

  struct Row {
    std::string code, severity, file, text;
    std::uint32_t line = 0;
  };
  /// The compiler's messages, each a row: code, severity, file, line, column, their ends, text. An error's own row says
  /// what is wrong in general and its span what is wrong there.
  void take(slang::IBlob* rows) {
    std::vector<Row> all;
    const std::string s = blob_text(rows);
    for (std::size_t i = 0; i < s.size();) {
      std::size_t end = s.find('\n', i);
      if (end == s.npos) end = s.size();
      std::vector<std::string> f;
      for (std::size_t a = i;;) {
        const std::size_t t = f.size() < 7 ? std::min(s.find('\t', a), end) : end;
        f.push_back(s.substr(a, t - a));
        if (t >= end) break;
        a = t + 1;
      }
      i = end + 1;
      if (f.size() == 8) all.push_back({f[0], f[1], f[2], f[7], std::uint32_t(std::strtoul(f[3].c_str(), nullptr, 10))});
    }
    const auto theirs = [&](const Row& r) { return std::any_of(q_.files.begin(), q_.files.end(), [&](const auto& f) { return f->path == r.file; }); };
    bool placed = false;
    std::string general;
    for (std::size_t k = 0; k < all.size(); ++k) {
      const Row& r = all[k];
      const bool error = r.severity == "error" || r.severity == "fatal error";
      if (!error && r.severity != "warning") continue;
      // That an import failed, or that it stops: another row says why. E39999 is also a call that fits no function, and that is the reason itself.
      if ((r.code == "E39999" && r.text.starts_with("import")) || r.code.ends_with("E40003")) continue;
      std::string text = r.text;
      if (k + 1 < all.size() && all[k + 1].severity == "span" && !all[k + 1].text.empty()) text = all[k + 1].text;
      while (!text.empty() && (text.back() == '.' || text.back() == '\n')) text.pop_back();
      const auto from = all.begin() + std::ptrdiff_t(k) + 1, until = std::find_if(from, all.end(), [](const Row& n) { return n.severity != "note" && n.severity != "span"; });  // its notes
      if (!theirs(r) && error && r.code == "E36107") {  // of a function some target lacks: a note of it says which, and where it is used
        const auto use = std::find_if(all.begin() + std::ptrdiff_t(k), all.end(), [&](const Row& n) {
          return n.severity == "note" && n.text.starts_with("see using of '") && theirs(n);
        });
        if (use != all.end()) {
          const std::string name = use->text.substr(14, use->text.rfind('\'') - 14);
          static const std::regex slope("(.*\\.)?(ddx|ddy|fwidth|Sample|SampleBias|SampleCmp|CalculateLevelOfDetail).*");
          say(name.find("DescriptorHandle") != name.npos || name == "vector.init" ? "makes a texture's or a sampler's handle, or takes one apart; a handle is a field of Params as it is"
              : std::regex_match(name, slope)                                    ? kSlope
                                                                                 : "uses " + name + ", which Vulkan and Metal do not both have where a package's shader runs",
              use->file, use->line);
          placed = true;
          continue;
        }
      }
      const std::string clear = r.code == "E31211" ? kSlope : spelled(text);  // its own words are of the kernel's threads
      if (theirs(r)) {
        const std::string takes = r.code == "E39999" ? candidates({from, until}, text.find("arguments to call") != text.npos) : std::string();
        say(clear + wanted(text, r.file, r.line) + (takes.empty() ? "" : "; " + takes) + (error ? offered(clear) : ""), r.file, r.line, error), placed |= error;
      } else if (error) {
        // In code that is not the author's, for something in theirs: a note may say what.
        if (const auto use = std::find_if(from, until, theirs); use != until) say(clear + offered(clear), use->file, use->line), placed = true;
        else if (general.empty()) general = clear;
      }
    }
    if (!placed && !general.empty()) {
      const bool closed = general.find("not accessible") != general.npos;
      say(general + (closed ? "; in a file that marks its names public, the shader, its Params and each field are public too" : kNoPlace));
    }
  }

  /// What the functions are that a call did not fit, by the notes of its message: the engine's and the author's as they are declared, and where `any`
  /// is asked for, the compiler's own first one.
  std::string candidates(std::span<const Row> notes, bool any) const {
    std::vector<std::string> all;
    std::string builtin;
    for (const Row& n : notes) {
      if (n.severity != "note" || !n.text.starts_with("candidate: ")) continue;
      std::string how;
      for (const auto& f : q_.files)
        if (f->path == n.file) how = declared_at(f->text, n.line);
      for (const EngineModule& m : modules())
        if (m.path == n.file) how = declared_at(m.text, n.line);
      if (how.empty()) {
        if (builtin.empty()) builtin = spelled(n.text.substr(11)), builtin.erase(0, builtin.starts_with("func ") ? 5 : 0);
      } else if (all.size() < 4 && std::ranges::find(all, how) == all.end()) {
        all.push_back(how);
      }
    }
    if (all.empty() && any && !builtin.empty()) all.push_back(builtin);
    std::string s;
    for (const std::string& one : all) s += (s.empty() ? "it is `" : " or `") + one + "`";
    return s;
  }

  /// After "member 'eval' does not match interface requirement": which interface, and what it asks for, in the module's own words.
  std::string wanted(const std::string& text, const std::string& file, std::uint32_t line) const {
    static const std::regex member("^member '(\\w+)' does not match interface requirement"), type("\\bstruct\\s+\\w+\\s*:\\s*([\\w\\s,]+)\\{"), one("\\w+");
    std::smatch name;
    if (!std::regex_search(text, name, member)) return {};
    std::string interfaces, says;
    for (const auto& f : q_.files) {
      if (f->path != file) continue;
      const std::string code = code_of(f->text);
      for (std::sregex_iterator i(code.begin(), code.end(), type), end; i != end; ++i)
        if (line_at(code, std::size_t(i->position())) <= line) interfaces = (*i)[1];
    }
    for (std::sregex_iterator i(interfaces.begin(), interfaces.end(), one), end; i != end; ++i)
      for (const EngineModule& m : modules()) {
        const std::string whole(m.text);
        const std::size_t from = whole.find("public interface " + i->str() + " {"), until = whole.find("\n}", from);
        if (from == whole.npos) continue;
        std::smatch asked;
        const std::string body = whole.substr(from, until - from);
        if (std::regex_search(body, asked, std::regex("static [^;]*\\b" + name[1].str() + "\\b[^;]*;"))) says = "; " + i->str() + " asks for `" + asked.str() + "`";
      }
    return says;
  }

  /// What a shader's text may not say: the code of a target of its own, which is read in the SPIR-V alone.
  bool words() {
    static const std::regex word("\\b(__(target|stage_switch|specialized|intrinsic|require|magic|glsl|spirv|metal|hlsl|wgsl|cuda)[A-Za-z0-9_]*|spirv_asm)\\b");
    static const std::regex engine("\\bimport\\s+\"?palladion[./]graph\\b");
    bool ok = !q_.files.empty() || say("has no source");
    for (const auto& f : q_.files) {
      if (f->path.starts_with("palladion/")) ok = say("is named as a module of the engine's", f->path);
      const std::string code = code_of(f->text);
      for (std::sregex_iterator i(f->text.begin(), f->text.end(), engine), end; i != end; ++i)  // its name may be in quotes, which `code` lacks
        if (const auto at = std::size_t(i->position()); code[at] == 'i')
          ok = say("imports a module of palladion.graph, the engine's own; a package's shader imports palladion.shader", f->path, line_at(code, at));
      for (std::sregex_iterator i(code.begin(), code.end(), word), end; i != end; ++i)
        ok = say("uses " + i->str() + ", which can make one backend's code another's; a package's shader is one text for both", f->path, line_at(code, std::size_t(i->position())));
    }
    return ok;
  }

  bool types() {
    ComPtr<slang::IBlob> d;
    slang::IModule* author = session_.loadModule(main_.c_str(), d.writeRef());
    take(d);
    if (!author) return out_->messages.empty() ? say(kNoReason) : false;
    // A module of ours that sees both the author's names and the interfaces.
    const std::string look = std::string(q_.space ? "import palladion.space;\n" : "import palladion.shader;\n") + "import \"" + main_ + "\";\n";
    seen_ = session_.loadModuleFromSourceString((ours_ + "pld_look").c_str(), (ours_ + "pld_look.slang").c_str(), look.c_str(), d.writeRef());
    take(d);
    if (!seen_) return out_->messages.empty() ? say(kNoReason) : false;
    layout_ = seen_->getLayout(0, d.writeRef());
    TypeReflection* type = layout_->findTypeByName(q_.type_name.c_str());
    if (!type || type->getKind() != TypeReflection::Kind::Struct) {
      std::string has;
      slang::DeclReflection* r = author->getModuleReflection();
      for (unsigned k = 0; k < r->getChildrenCount(); ++k)
        if (auto* c = r->getChild(k); c->getKind() == slang::DeclReflection::Kind::Struct && c->getName()) has += (has.empty() ? "" : ", ") + std::string(c->getName());
      return say("has no type " + q_.type_name + (has.empty() ? "" : "; its types are " + has));
    }
    const auto is = [&](const char* interface) { return layout_->isSubType(type, layout_->findTypeByName(interface)); };
    if (q_.texel) {
      point_ = kDataTexel;
      repeats_ = is("IDataPasses"), sized_ = is("IPassSize");
      if (repeats_ == is("IDataTexel")) return say(q_.type_name + (repeats_ ? " is an IDataTexel and an IDataPasses; it is one of them" : " is no IDataTexel and no IDataPasses, which a texture is made by"));
      return passes() && texel();
    }
    if (q_.material) {
      const bool painted = is("IPaintedSurface");
      point_ = painted ? kPainted : kMaterial;
      placed_ = is("ILitAtPlace");
      if (painted != is("ISurfaceMaterial")) return true;
      return say(q_.type_name + (painted ? " is an ISurfaceMaterial and an IPaintedSurface; it is one of them" : " is no ISurfaceMaterial and no IPaintedSurface, one of which a surface wears"));
    }
    if (q_.space) {
      point_ = kAlongRay;
      return is("IAlongRay") || say(q_.type_name + " is no IAlongRay, which something in space is: import palladion.space;");
    }
    if (q_.matter) {
      point_ = kMatter;
      return is("IMatter") || say(q_.type_name + " is no IMatter, which what a body is made of is");
    }
    if (q_.paint) {
      point_ = kPaint;
      return is("IPaint") || say(q_.type_name + " is no IPaint, which a shape's paint is");
    }
    const int of = is("IFrameEffect") + is("IFrameFilter") + (repeats_ = is("IFramePasses"));
    sized_ = is("IPassSize");
    point_ = is("IFrameEffect") ? kFrameEffect : kFrameFilter;
    if (of != 1) return say(q_.type_name + (of ? " is several of IFrameEffect, IFrameFilter and IFramePasses; it is one of them" : " is no IFrameEffect, IFrameFilter or IFramePasses, one of which an effect is"));
    return passes();
  }
  bool passes() {
    if (sized_ && !repeats_) return say(q_.type_name + " is an IPassSize, and runs once; what has passes is an IFramePasses or an IDataPasses");
    return true;
  }

  static std::string full_name(TypeReflection* t) {
    ComPtr<slang::IBlob> n;
    t->getFullName(n.writeRef());
    std::string s = blob_text(n);
    while (!s.empty() && !s.back()) s.pop_back();
    return s;
  }

  bool texel() {
    TypeReflection* t = layout_->findTypeByName((q_.type_name + ".Texel").c_str());
    const std::string name = t ? full_name(t) : std::string();
    static const std::map<std::string, Format> known = {{"float", kHalf}, {"vector<float,2>", kHalf2}, {"vector<float,4>", kHalf4}, {"uint", kUint1}, {"vector<uint,2>", kUint2}, {"vector<uint,4>", kUint4}};
    const auto at = known.find(name);
    if (at == known.end()) return say(q_.type_name + "'s Texel is " + (name.empty() ? "not known" : name) + "; a texture holds float, float2, float4, uint, uint2 or uint4");
    format_ = at->second;
    if (q_.full && format_ <= kHalf4) format_ = Format(format_ + kFloat1);
    out_->format = format_;
    return true;
  }

  bool fields() {
    out_->point = point_;
    out_->line = declared_;
    TypeReflection* params = layout_->findTypeByName((q_.type_name + ".Params").c_str());
    if (!params || params->getKind() != TypeReflection::Kind::Struct) return say(q_.type_name + "'s Params is no struct");
    bool ok = true;
    for (unsigned k = 0; k < params->getFieldCount(); ++k) {
      slang::VariableReflection* v = params->getFieldByIndex(k);
      TypeReflection* t = v->getType();
      auto f = std::make_unique<wire::FieldT>();
      f->name = v->getName() ? v->getName() : "";
      const std::string name = full_name(t);
      const auto refuse = [&](const std::string& why) { ok = say("Params' field \"" + f->name + "\" is a " + name + "; " + why, main_, field_line(f->name)); };
      std::uint32_t elements = 1;
      if (t->getKind() == TypeReflection::Kind::Array) {
        elements = std::uint32_t(t->getElementCount());
        t = t->getElementType();
        if (!elements || elements > 1024) {
          refuse("an array has 1 to 1024 entries; a longer table is a texture, made by an IDataTexel");
          continue;
        }
      }
      const std::string of = full_name(t);
      constexpr const char* kinds = "a field is float, int, uint, bool, a vector or matrix of them, an array of those, a Tex2D, a Tex2DUint, a Sampler, or numbers on a grid, a Field1, Field2 or Field3, or a function of the script's: a Formula1 to Formula4";
      if (std::smatch grid; std::regex_match(of, grid, std::regex("(?:shader\\.)?Field([123])<\\s*(float|vector<float,\\s*([234])>)\\s*>"))) {
        f->type = std::uint8_t(kField1 + (grid[1].str()[0] - '1'));
        f->size = std::uint8_t(grid[3].matched ? grid[3].str()[0] - '0' : 1);
        if (elements > 1 || t != v->getType()) {
          refuse("numbers on a grid are a field of their own, not an array's");
          continue;
        }
        if (v->getUserAttributeCount()) refuse("[Color] and [Range] are not for numbers on a grid: a column of colours arrives as light by itself");
        out_->fields.push_back(std::move(f)), tables_.emplace_back();
        continue;
      }
      if (std::smatch rule; std::regex_match(of, rule, std::regex("(?:shader\\.)?Formula([1-4])<\\s*(float|vector<float,\\s*([234])>)\\s*>"))) {
        const int takes = rule[1].str()[0] - '0', gives = rule[3].matched ? rule[3].str()[0] - '0' : 1;
        if (elements > 1 || t != v->getType()) {
          refuse("a formula is a field of its own, not an array's");
          continue;
        }
        FormulaField field{f->name, "Formula" + rule[1].str() + "<float" + (gives > 1 ? std::to_string(gives) : "") + ">"};
        for (unsigned a = 0; a < v->getUserAttributeCount(); ++a)
          if (std::string_view(v->getUserAttributeByIndex(a)->getName()) == "Color" && gives >= 3) field.color = true;
          else refuse("[Color] is for one that gives a float3 or a float4, and [Range] is for numbers");
        const auto given = std::ranges::find(q_.formulas, f->name, [](const auto& x) { return x->field; });
        if (given != q_.formulas.end()) {
          field.which = int(given - q_.formulas.begin());
          const auto counted = [](int n) { return std::to_string(n) + (n == 1 ? " number" : " numbers"); };
          if ((*given)->takes != takes || (*given)->gives != gives)
            refuse("the function that the script gives takes " + counted((*given)->takes) + " and gives " + std::to_string((*given)->gives) + ": a Formula" + std::to_string((*given)->takes) + "<float" + ((*given)->gives > 1 ? std::to_string((*given)->gives) : "") + ">");
        } else {
          field.which = -1 - int(std::ranges::count_if(formulas_, [](const FormulaField& x) { return x.which < 0; }));
        }
        formulas_.push_back(std::move(field));
        continue;
      }
      Table table;
      if (of == "DescriptorHandle<Texture2D<vector<float,4>>>" || of == "DescriptorHandle<Texture2D<uint>>" || of == "DescriptorHandle<SamplerState>") {
        f->type = of == "DescriptorHandle<SamplerState>" ? kSampler : of == "DescriptorHandle<Texture2D<uint>>" ? kTextureUint : kTexture;
        if (elements > 1) {
          refuse("textures and samplers are fields of their own, not an array's");
          continue;
        }
      } else {
        using K = TypeReflection::Kind;
        const K kind = t->getKind();
        const auto scalar = t->getScalarType();
        if ((kind != K::Scalar && kind != K::Vector && kind != K::Matrix) || (scalar != TypeReflection::Float32 && scalar != TypeReflection::Int32 && scalar != TypeReflection::UInt32 && scalar != TypeReflection::Bool)) {
          refuse(kinds);
          continue;
        }
        f->type = scalar == TypeReflection::Float32 ? kFloat : scalar == TypeReflection::Int32 ? kInt : scalar == TypeReflection::UInt32 ? kUint : kBool;
        f->size = std::uint8_t(kind == K::Scalar ? 1 : kind == K::Vector ? t->getElementCount() : t->getColumnCount());
        table.rows = kind == K::Matrix ? t->getRowCount() : 1;
        if (t != v->getType()) table.entries = elements;
        f->elements = elements * table.rows;
      }
      for (unsigned a = 0; a < v->getUserAttributeCount(); ++a) {
        slang::UserAttribute* mark = v->getUserAttributeByIndex(a);
        const std::string_view is = mark->getName();
        if (is == "Color") {
          if (f->type != kTexture && !(f->type == kFloat && f->size >= 3)) refuse("[Color] is for a float3, a float4 or a Tex2D");
          else f->color = true;
        } else if (is == "Range") {
          float low = 0, high = 0;
          const bool plain = SLANG_SUCCEEDED(mark->getArgumentValueFloat(0, &low)) && SLANG_SUCCEEDED(mark->getArgumentValueFloat(1, &high));
          if (f->type > kUint) refuse("[Range] is for numbers");
          else if (!plain) refuse("its [Range] is written as something else than two plain numbers");
          else if (!(low <= high)) refuse("its [Range] ends before it begins");
          else f->ranged = true, f->low = low, f->high = high;
        }
      }
      out_->fields.push_back(std::move(f)), tables_.push_back(table);
    }
    for (const auto& g : q_.formulas) {
      if (std::ranges::none_of(formulas_, [&](const FormulaField& f) { return f.name == g->field; })) {
        const auto is = std::ranges::find(out_->fields, g->field, [](const auto& f) { return f->name; });
        ok = say(is == out_->fields.end() ? "Params has no field \"" + g->field + "\", for which the script gives a function"
                                          : "Params' field \"" + g->field + "\" is given a function, and is none: a Formula" + std::to_string(g->takes) + "<float" + (g->gives > 1 ? std::to_string(g->gives) : "") + "> is",
                 main_, field_line(g->field));
      }
      if (!g->given) continue;
      auto f = std::make_unique<wire::FieldT>();
      f->name = g->field + kGivenField, f->type = kFloat, f->elements = g->given;
      out_->fields.push_back(std::move(f)), tables_.emplace_back();
    }
    return ok;
  }

  // The first line in which a field's name stands before its end: where Params declares it, or near enough.
  std::uint32_t field_line(const std::string& name) const {
    const std::string code = code_of(q_.files[0]->text);
    std::smatch found;
    return std::regex_search(code, found, std::regex("\\b" + name + "\\s*(\\[[^\\]]*\\]\\s*)*[;,=]")) ? line_at(code, std::size_t(found.position(0))) : declared_;
  }

  /// The texts round the type that are compiled. Shell and Part together are Far (splice.h), and those of a place PlaceFar; of an asker, Shell and Part;
  /// FirstShell and Part are First, a surface's kernel for its first answers alone. BeforePacking is Near with the answer as the author's code gives it.
  enum class Of { Near, Far, Passes, Place, PlaceFar, Asker, Shell, Part, PlaceShell, PlacePart, First, FirstShell, BeforePacking };
  static bool is_far(Of of) { return of == Of::Far || of == Of::PlaceFar || of == Of::Asker || of == Of::Part || of == Of::PlacePart || of == Of::First; }
  std::string text_of(Of of, std::size_t asker = 0, bool marked = false) const {
    const bool place = of == Of::Place || of == Of::PlaceFar || of == Of::PlaceShell || of == Of::PlacePart, shell = of == Of::Shell || of == Of::PlaceShell || of == Of::FirstShell, far = is_far(of) || shell;
    Kernel kernel{point_, format_, is_far(of) && !in_place_.empty() ? in_place_ : main_, q_.type_name, q_.frame_height, repeats_, sized_, placed_, q_.seed, out_->reads, (out_->reads & ~(kLetsThrough | kUsesBase | kDrawsByPlace)) | std::uint32_t(out_->lamps) << 8, of == Of::BeforePacking, {}, {}};  // no more than is told: a shell is one for all that say the same
    kernel.first = of == Of::First || of == Of::FirstShell;
    if (!shell) formula_code(kernel, formulas_, q_.formulas, marked);
    kernel.role = shell ? Role::Shell : of == Of::Part || of == Of::PlacePart ? Role::Part : Role::Whole;
    if (kernel.role == Role::Part) return part_wrapper(kernel, out_->fields, tables_, place);
    if (of == Of::Passes) return passes_wrapper(kernel, out_->fields, tables_);
    if (point_ == kMatter) return far ? kAskers[asker].wrapper(kernel, out_->fields, tables_) : matter_wrapper(kernel, out_->fields, tables_);
    return place ? place_wrapper(kernel, out_->fields, tables_, far) : wrapper(kernel, out_->fields, tables_, far);
  }
  /// One of them, linked. Null after its message.
  ComPtr<slang::IComponentType> linked(Of of, std::size_t asker = 0, bool marked = false) {
    static constexpr const char* names[] = {"near", "far", "passes", "place", "place_far", "asker", "shell", "part", "place_shell", "place_part", "first", "first_shell", "before_packing"};
    const std::string text = text_of(of, asker, marked);
    const std::string name = names[int(of)] + (point_ == kMatter && of != Of::Near ? std::to_string(asker) : "") + (is_far(of) && !in_place_.empty() ? "_in_place" : "") + (marked ? "_marked" : "");
    const Step step(*this, "link " + name);
    ComPtr<slang::IBlob> d;
    slang::IModule* m = session_.loadModuleFromSourceString((ours_ + "pld_" + name).c_str(), (ours_ + name + "/" + kWrapperFile).c_str(), text.c_str(), d.writeRef());
    take(d);
    ComPtr<slang::IEntryPoint> entry;
    if (!m || SLANG_FAILED(m->findEntryPointByName(kEntry, entry.writeRef()))) {
      if (out_->messages.empty()) say(kNoReason);
      return nullptr;
    }
    slang::IComponentType* parts[] = {m, entry};
    ComPtr<slang::IComponentType> both, all;
    session_.createCompositeComponentType(parts, 2, both.writeRef(), d.writeRef());
    if (both) both->link(all.writeRef(), d.writeRef());
    if (!all) take(d);
    called_[all.get()] = name;
    return all;
  }

  /// The kernel that is shipped, or one of those that ask a Matter, with the arrays of Params read where they lie. An author's text that does with one what a type
  /// of tables.slang does not allow, as to hand it on whole, is taken as it is, and copies them.
  ComPtr<slang::IComponentType> linked_far(Of of, std::size_t asker = 0) {
    in_place_.clear();
    if (std::string text = in_place(); !text.empty()) {
      const std::size_t name = main_.rfind('/') == main_.npos ? 0 : main_.rfind('/') + 1;
      in_place_ = main_.substr(0, name) + "pld_in_place_" + main_.substr(name);
      files_[in_place_] = std::move(text);
      auto before = std::exchange(out_->messages, {});
      auto all = linked(of, asker);
      const bool ok = all && std::none_of(out_->messages.begin(), out_->messages.end(), [](const auto& m) { return m->error; });
      out_->messages = std::move(before);
      if (ok) return all;
      in_place_.clear();
      for (Table& t : tables_) t.in_place = false;
    }
    return linked(of, asker);
  }

  /// The author's text with each array that its Params declares as a type of tables.slang instead, which says so in tables_.
  /// Empty where there is none. An array that is ever named but to read an entry or its count stays as it is: what takes it
  /// whole may be another function than the one that takes such a type. Loops all through, as std::regex goes a level deeper
  /// with each character of a long comment.
  std::string in_place() {
    std::vector<bool> whole(tables_.size());
    std::vector<std::size_t> declared(tables_.size());
    std::string out = in_place_but(whole, declared);
    const std::string code = out.empty() ? std::string() : code_of(text_.empty() ? q_.files[0]->text : text_);
    bool any = false;
    for (std::size_t k = 0; k < tables_.size() && !out.empty(); ++k) {
      if (!tables_[k].in_place) continue;
      const std::string& name = out_->fields[k]->name;
      for (const auto& f : q_.files) {
        const std::string other = f == q_.files[0] ? std::string() : code_of(f->text);
        const std::string& c = f == q_.files[0] ? code : other;
        const bool bare = find_word(c, "extension") != c.npos;  // which names a field without what holds it, as Params itself does
        for (std::size_t at = find_word(c, name); at != c.npos && !whole[k]; at = find_word(c, name, at + 1)) {
          if (&c == &code && at == declared[k]) continue;
          std::size_t before = at;
          while (before && std::isspace(static_cast<unsigned char>(c[before - 1]))) --before;
          if (!bare && !(&c == &code && params_from_ < at && at < params_to_) && !(before && (c[before - 1] == '.' || c[before - 1] == '>'))) continue;
          const std::size_t next = past_blanks(c, at + name.size());
          whole[k] = !(c.compare(next, 1, "[") == 0 || (c.compare(next, 1, ".") == 0 && word_at(c, past_blanks(c, next + 1), "getCount")));
        }
      }
      any = any || whole[k];
    }
    if (!any) return out;
    for (Table& t : tables_) t.in_place = false;
    return in_place_but(whole, declared);
  }

  static bool of_word(char c) { return std::isalnum(static_cast<unsigned char>(c)) || c == '_'; }
  static std::size_t past_blanks(const std::string& s, std::size_t at) {
    while (at < s.size() && std::isspace(static_cast<unsigned char>(s[at]))) ++at;
    return at;
  }
  static bool word_at(const std::string& s, std::size_t at, std::string_view word) {
    return at < s.size() && s.compare(at, word.size(), word) == 0 && (!at || !of_word(s[at - 1])) && (at + word.size() >= s.size() || !of_word(s[at + word.size()]));
  }
  static std::size_t find_word(const std::string& s, std::string_view word, std::size_t from = 0) {
    std::size_t at = s.find(word, from);
    while (at != s.npos && !word_at(s, at, word)) at = s.find(word, at + 1);
    return at;
  }

  /// in_place(), but for the fields that `whole` says. `declared`: where the text declares each that it takes.
  std::string in_place_but(const std::vector<bool>& whole, std::vector<std::size_t>& declared) {
    const std::string& text = text_.empty() ? q_.files[0]->text : text_;
    const std::string code = code_of(text);
    std::size_t import = code.npos;  // past it
    for (std::size_t at = find_word(code, "import"); at != code.npos && import == code.npos; at = find_word(code, "import", at + 1)) {
      std::size_t name = past_blanks(text, at + 6);  // which may be in quotes, and `code` lacks those
      name += text.compare(name, 1, "\"") == 0;
      if (word_at(text, name, "palladion") && (word_at(text, name + 10, "shader") || word_at(text, name + 10, "space"))) import = code.find(';', at);
    }
    if (import++ == code.npos) return {};
    // The end of what opens at `at`.
    const auto closing = [&](std::size_t at) {
      int deep = 0;
      for (; at < code.size(); ++at)
        if (code[at] == '{') ++deep;
        else if (code[at] == '}' && !--deep) break;
      return at;
    };
    const auto opening = [&](std::size_t from, std::size_t to, const std::string& name) {
      for (std::size_t at = find_word(code, "struct", from); at < to; at = find_word(code, "struct", at + 1)) {
        if (!word_at(code, past_blanks(code, at + 6), name)) continue;
        if (const std::size_t brace = code.find_first_of(";{}", at); brace < to && code[brace] == '{') return brace;
      }
      return code.npos;
    };
    const std::size_t type = opening(import, code.size(), q_.type_name);
    if (type == code.npos) return {};
    const std::size_t params = opening(type, closing(type), "Params");
    if (params == code.npos) return {};
    const std::size_t end = closing(params);
    params_from_ = params, params_to_ = end;
    std::string out = text.substr(0, import) + " import palladion.graph.tables;" + text.substr(import, params + 1 - import);
    bool some = false;
    // One statement after another, a function's body the end of one; and in it, its marks, its type, and its names with what
    // follows each.
    for (std::size_t from = params + 1; from < end;) {
      std::size_t to = from;
      for (int deep = 0; to < end; ++to) {
        const char c = code[to];
        if (c == ';' && !deep) break;
        if (c == '{' || c == '(') ++deep;
        else if ((c == '}' || c == ')') && !--deep && c == '}') break;
      }
      std::size_t at = from;  // past the marks
      for (;;) {
        at = past_blanks(code, at);
        if (at < to && code[at] == '[') at = std::min(code.find(']', at), to - 1) + 1;
        else if (word_at(code, at, "public")) at += 6;
        else break;
      }
      const std::string mark = at < to ? code.substr(from, at - from) : std::string();
      std::string kind, all;
      bool known = to < end && code[to] == ';' && at < to && of_word(code[at]), any = false;
      std::vector<Table*> here;
      for (std::size_t a = at; known && a <= to;) {
        std::size_t b = a;
        for (int deep = 0; b < to && (deep || code[b] != ','); ++b) deep += code[b] == '<' || code[b] == '[' ? 1 : code[b] == '>' || code[b] == ']' ? -1 : 0;
        const auto trimmed = [&](std::size_t last) {
          while (last > a && std::isspace(static_cast<unsigned char>(code[last - 1]))) --last;
          return last;
        };
        std::size_t last = trimmed(b);
        std::string entries;
        if (last > a && code[last - 1] == ']') {
          const std::size_t open = code.rfind('[', last);
          if (!(known = open != code.npos && open > a)) break;
          entries = code.substr(open, last - open), last = trimmed(open);
        }
        std::size_t first = last;
        while (first > a && of_word(code[first - 1])) --first;
        const std::string name = code.substr(first, last - first);
        const std::size_t rest = trimmed(first);  // of the first, its type
        if (a == at) kind = code.substr(a, rest - a);
        const auto field = std::find_if(out_->fields.begin(), out_->fields.end(), [&](const auto& f) { return f->name == name; });
        if (!(known = !name.empty() && (a == at ? !kind.empty() : rest == a) && field != out_->fields.end())) break;
        const std::size_t k = std::size_t(field - out_->fields.begin());
        const std::string table = whole[k] ? std::string() : table_type(**field, tables_[k]);
        if (!table.empty()) here.push_back(&tables_[k]), declared[k] = first;
        all += mark + (table.empty() ? kind + " " + name + entries : table + " " + name) + ";";
        any |= !table.empty();
        a = b + 1;
      }
      if (known && any) {
        // On as many lines as it had, as the lines are told where the text that is meant does not compile.
        std::replace(all.begin(), all.end(), '\n', ' ');
        out += all + std::string(std::size_t(std::count(code.begin() + std::ptrdiff_t(from), code.begin() + std::ptrdiff_t(to), '\n')), '\n');
        for (Table* t : here) t->in_place = true;
        some = true;
      } else {
        out += text.substr(from, std::min(to + 1, end) - from);
      }
      from = to + 1;
    }
    return some ? out + text.substr(end) : std::string();
  }

  static constexpr SlangInt kShipped = 0, kMetal = 1, kPlain = 2;  // the session's targets
  std::string emit(slang::IComponentType* program, SlangInt target) {
    Step step(*this, called_[program] + (target == kMetal ? " metal" : target == kPlain ? " unoptimised" : " spirv"));
    ComPtr<slang::IBlob> code, d;
    program->getEntryPointCode(0, target, code.writeRef(), d.writeRef());
    if (code && target != kMetal) step.words(code->getBufferSize());
    take(d);
    if (!code && out_->messages.empty()) say(target == kMetal ? "gives no Metal code" : "gives no SPIR-V");
    return blob_text(code);
  }

  /// What is made of a text in a child beside this process's own work: the compiler is one thread's. Its messages stay there, as what is made here has
  /// the same, or is made again where that failed. One that nobody asked for the answer of is ended.
  class Beside {
   public:
    Beside(Job& job, std::function<std::string()> make) : job_(job), make_(std::move(make)) {
      int fd[2];
      if (::pipe(fd)) return;
      child_ = ::fork();
      if (child_ == 0) {
        ::close(fd[0]);
        if (answers_to >= 0) ::close(answers_to);  // or who waits for the end of that answer waits for this process too
        answers_to = fd[1];
        job_.out_->stages.clear();
        wire::CompiledT mine;
        const std::string text = quietly();
        mine.examined.assign(text.begin(), text.end()), mine.stages = std::move(job_.out_->stages);
        flatbuffers::FlatBufferBuilder b;
        b.Finish(wire::Compiled::Pack(b, &mine));
        for (std::size_t k = 0; k < b.GetSize();) {
          const ssize_t n = ::write(fd[1], b.GetBufferPointer() + k, b.GetSize() - k);
          if (n <= 0) ::_exit(1);
          k += std::size_t(n);
        }
        ::_exit(0);
      }
      ::close(fd[1]);
      if (child_ < 0) ::close(fd[0]);
      else from_ = fd[0];
    }
    ~Beside() {
      if (done_ || child_ <= 0) return;
      ::kill(child_, SIGKILL), ::close(from_);
      ::waitpid(child_, nullptr, 0);
    }
    Beside(const Beside&) = delete;

    /// Empty where there is none.
    const std::string& get() {
      // Made here where the machine makes no more processes, and where it ended this one: on macOS under AddressSanitizer
      // some are killed. Never where it had used up its time.
      if (!done_ && !take()) text_ = quietly();
      return text_;
    }

   private:
    /// What the child wrote, once; false: it could not.
    bool take() {
      if (std::exchange(done_, true) || child_ < 0) return child_ >= 0;
      std::string all;
      char some[1 << 16];
      for (ssize_t n; (n = ::read(from_, some, sizeof some)) > 0;) all.append(some, std::size_t(n));
      ::close(from_);
      int status = 0;
      ::waitpid(child_, &status, 0);
      if (!status && !all.empty()) {
        const std::unique_ptr<wire::CompiledT> theirs(flatbuffers::GetRoot<wire::Compiled>(all.data())->UnPack());
        text_.assign(theirs->examined.begin(), theirs->examined.end());
        for (auto& s : theirs->stages) job_.out_->stages.push_back(std::move(s));
      }
      return !status || (WIFSIGNALED(status) && WTERMSIG(status) == SIGXCPU);
    }

    std::string quietly() {
      auto before = std::exchange(job_.out_->messages, {});
      std::string text = make_();
      if (std::any_of(job_.out_->messages.begin(), job_.out_->messages.end(), [](const auto& m) { return m->error; })) text.clear();
      job_.out_->messages = std::move(before);
      return text;
    }

    Job& job_;
    const std::function<std::string()> make_;
    pid_t child_ = -1;
    int from_ = -1;
    bool done_ = false;
    std::string text_;
  };
  std::function<std::string()> emits(const ComPtr<slang::IComponentType>& program, SlangInt target) {
    return [this, program, target] { return emit(program, target); };
  }
  std::function<std::string()> makes(Of of, SlangInt target, std::size_t asker = 0) {
    return [this, of, target, asker] {
      const auto program = is_far(of) ? linked_far(of, asker) : linked(of, asker);
      return program ? emit(program, target) : std::string();
    };
  }

  std::vector<std::uint32_t> shell_of(Of of, std::size_t asker) {
    return shells_.get(text_of(of, asker), [&] {
      const auto program = linked(of, asker);
      return words_of(program ? emit(program, kShipped) : std::string());
    });
  }

  /// The SPIR-V of a kernel that is shipped: `part`, the author's code alone, put into the engine's, which is kept from one edit to the next; or where
  /// the two do not fit, or none is there, all of it compiled at once, which is there where `compiled` is. Empty after its message.
  std::string ship(Of whole, std::optional<Beside>& part, bool differ, std::size_t asker = 0, Beside* compiled = nullptr) {
    Fault why;
    const auto own = part ? parse(words_of(part->get()), why, true) : std::nullopt;
    if (own) {
      const Of of = whole == Of::PlaceFar ? Of::PlaceShell : whole == Of::First ? Of::FirstShell : Of::Shell;
      const auto shell = [&] {
        const Step step(*this, "shell");
        auto before = std::exchange(out_->messages, {});
        auto words = shell_of(of, asker);
        for (const auto& m : out_->messages) std::fprintf(stderr, "pld-shaderc: the engine's part of a kernel: %s\n", m->text.c_str());
        out_->messages = std::move(before);
        return parse(words, why, true);
      }();
      const Step step(*this, "splice");
      std::string no = shell ? "" : "the engine's part does not compile";
      if (const auto all = shell ? spliced(*shell, *own, {kAsk, kOwnWords}, {"walkMet"}, no) : std::nullopt)
        if (const auto p = parse(*all, why, true)) return as_bytes(shipped(*p, differ));
      std::fprintf(stderr, "pld-shaderc: \"%s\" is compiled whole: %s\n", q_.type_name.c_str(), no.empty() ? why.what.c_str() : no.c_str());
    }
    std::string code = compiled ? compiled->get() : std::string();
    if (code.empty()) code = makes(whole, kShipped, asker)();
    if (code.empty()) return {};
    const auto p = parse_any(words_of(code));
    return p ? as_bytes(shipped(*p, differ)) : std::string();
  }

  std::vector<Fault> scanned(const Module& m, const Given& with) {
    const Step step(*this, "scan");
    return scan(m, with);
  }
  Work priced(const Module& plain, const Given& with) {
    const Step step(*this, "price");
    return work(plain, with);
  }

  static std::vector<std::uint32_t> words_of(const std::string& bytes) {
    std::vector<std::uint32_t> words(bytes.size() / 4);
    if (!words.empty()) std::memcpy(words.data(), bytes.data(), words.size() * 4);
    return words;
  }

  /// Metal's text alone of each kernel (shaderc.fbs Compile.spirv). What is wrong with the shader otherwise is the other answer's to say.
  void metal_only() {
    const Block block = block_of(out_->fields, repeats_, point_);
    if (block.painted || point_ == kMatter || (block.surface && may_be_asked_once())) {  // what it looks at decides what it is handed, or which kernels it has
      std::optional<Beside> raw;
      if (block.painted && !placed_) raw.emplace(*this, makes(Of::BeforePacking, kShipped));
      const auto pushed = linked(Of::Near);
      Fault why;
      const auto m = pushed ? parse(words_of(emit(pushed, kShipped)), why) : std::nullopt;
      if (!m) return;
      const Given with = given(block);
      if (!scanned(*m, with).empty()) return;
      if (point_ == kMatter) looks_at(*m, with);
      else if (!reads(*m, with, block)) return;
      if (raw) affine(*raw, with);
    }
    struct One {
      std::vector<std::unique_ptr<wire::CodeT>>& to;
      std::string kernel;
      std::unique_ptr<Beside> text;
    };
    std::vector<One> all;
    const auto from = [&](Of of, std::size_t asker = 0) { return std::make_unique<Beside>(*this, makes(of, kMetal, asker)); };
    for (std::size_t a = 0; point_ == kMatter && a < std::size(kAskers); ++a)
      if (q_.asks >> a & 1u) all.push_back({out_->codes, kAskers[a].kernel(), from(Of::Asker, a)});
    if (point_ != kMatter) all.push_back({out_->codes, "", from(block.far ? Of::Far : Of::Near)});
    if (asked_again(block)) all.push_back({out_->codes, kernel_name(point_, format_, repeats_) + std::string(kFirst), from(Of::First)});
    if (placed_) all.push_back({out_->places, "", from(Of::PlaceFar)});
    out_->kernel = point_ == kMatter ? kAskers[0].kernel() : kernel_name(point_, format_, repeats_);
    for (One& x : all) {
      const std::string& text = x.text->get();
      if (text.empty()) return no_metal();
      auto& c = *x.to.emplace_back(std::make_unique<wire::CodeT>());
      const std::string code = metal_text(text);
      c.metal = true, c.entry = kEntry, c.kernel = x.kernel, c.code.assign(code.begin(), code.end());
    }
  }

  void code() {
    if (!q_.spirv) return metal_only();
    if (point_ == kMatter) return matter();
    const Block block = block_of(out_->fields, repeats_, point_);
    if (block.far && !block.surface && block.textures > block.most_textures()) {
      say("reads " + std::to_string(block.textures) + " textures; one that has more than " + std::to_string(block.most_bytes()) + " bytes of Params, a texture or a sampler 8 of them, reads " +
          std::to_string(block.most_textures()) + " at the most");
      return;
    }
    const bool later = block.painted;  // once it is known what of its light it looks at, as that alone lies there
    // What of the kernels that are shipped is the author's alone waits for nothing.
    std::optional<Beside> part, all, metal, metal_first, place_part, place_near, place_plain, counts, counts_plain, raw;
    if (!whole_ && (block.surface || block.paint || block.space)) part.emplace(*this, makes(Of::Part, kShipped));
    if (block.far && !part && !later) all.emplace(*this, makes(Of::Far, kShipped));
    if (repeats_) counts.emplace(*this, makes(Of::Passes, kShipped)), counts_plain.emplace(*this, makes(Of::Passes, kPlain));
    if (q_.metal && block.far && !later) metal.emplace(*this, makes(Of::Far, kMetal));
    if (placed_) {
      if (!whole_) place_part.emplace(*this, makes(Of::PlacePart, kShipped));
      place_near.emplace(*this, makes(Of::Place, kShipped)), place_plain.emplace(*this, makes(Of::Place, kPlain));
    }
    if (block.painted && !placed_) raw.emplace(*this, makes(Of::BeforePacking, kShipped));
    const auto pushed = linked(Of::Near);
    if (!pushed) return;
    out_->kernel = kernel_name(point_, format_, repeats_);
    if (q_.metal && !block.far) metal.emplace(*this, emits(pushed, kMetal));
    std::optional<Beside> marked, marked_rule;
    mark(marked, Of::Near);
    if (repeats_) mark(marked_rule, Of::Passes);
    Beside plain(*this, emits(pushed, kPlain));
    const std::string spirv = emit(pushed, kShipped);
    const std::vector<std::uint32_t> words = words_of(spirv);
    Fault why;
    std::optional<Module> m;
    if (missing(marked) || missing(marked_rule)) return;
    if (counts && counts->get().empty()) return void(makes(Of::Passes, kShipped)());  // for its messages
    if (!words.empty()) {
      m = parse(words, why);
      if (!m) fault(why);
    }
    if (m) {
      const Given with = given(block);
      const std::vector<Fault> faults = scanned(*m, with);
      for (const Fault& f : faults) fault(f);
      if (faults.empty() && (block.surface || block.paint) && !reads(*m, with, block)) return;
      if (faults.empty() && raw) affine(*raw, with);
      if (faults.empty() && later && q_.metal) metal.emplace(*this, makes(Of::Far, kMetal));
      const auto loops = faults.empty() ? parse(words_of(plain.get()), why, true) : std::nullopt;
      if (loops) {
        if (block.surface && draws_by_place(*loops, with)) out_->reads |= kDrawsByPlace;
        const Work all = priced(*loops, with);
        for (const Fault& f : all.faults) fault(f);
        for (const Fault& f : all.advice) fault(f, false);
        if (block.space && without_place(*m, with)) out_->reads |= kWithoutPlace;
        const std::uint64_t asked = out_->reads & kWithoutPlace ? kAskedWithoutPlace : block.space && !asked_once(*m, with, block) ? kAskedRay : 1;
        out_->operations = asked * all.operations, out_->texture_reads = asked * all.reads;
      } else if (faults.empty()) {
        fault(why);
      }
    }
    const auto push = [&](bool metal_code, std::string_view code) {
      auto c = std::make_unique<wire::CodeT>();
      c->metal = metal_code;
      c->entry = kEntry;
      c->code.assign(code.begin(), code.end());
      out_->codes.push_back(std::move(c));
    };
    std::string first;
    if (m) {
      out_->examined.assign(spirv.begin(), spirv.end());
      if (block.far) {
        if (faulty()) return;
        // The two kernels of a surface take one part, and the engine's part of each is there from the second edit on.
        const bool two = asked_again(block);
        std::optional<Beside> other;
        if (two && !part) other.emplace(*this, makes(Of::First, kShipped));
        else if (two && !shells_.has(text_of(Of::FirstShell))) other.emplace(*this, [this] { return as_bytes(shell_of(Of::FirstShell, 0)); });
        if (two && q_.metal) metal_first.emplace(*this, makes(Of::First, kMetal));
        if (const std::string code = ship(Of::Far, part, block.surface, 0, all ? &*all : nullptr); !code.empty()) push(false, code);
        if (two) {
          if (other && part) (void)other->get();
          first = ship(Of::First, part, true, 0, part ? nullptr : &*other);
        }
      } else {
        push(false, as_bytes(shipped(*m)));
      }
    }
    if (counts) count(words_of(counts->get()), words_of(counts_plain->get()), block);
    if (placed_ && m) place(*place_near, *place_plain, place_part);
    if (metal) {
      if (const std::string& text = metal->get(); text.empty()) no_metal();
      else push(true, metal_text(text));
    }
    if (!first.empty()) push(false, first), out_->codes.back()->kernel = out_->kernel + kFirst;
    if (metal_first) {
      if (const std::string& text = metal_first->get(); text.empty()) no_metal();
      else push(true, metal_text(text)), out_->codes.back()->kernel = out_->kernel + kFirst;
    }
  }

  /// A surface's shader whose points may be asked at more than one place has a second kernel, for the first answers alone (wrapper.cpp, first_surface).
  bool asked_again(const Block& block) const { return block.surface && !(out_->reads & kAskedOnce); }
  /// Whether `reads` may say so: false where every one in its files is 0 or made of the mesh's four names, and of no other, which may stand for anything. What it is, reads() finds out, for which the
  /// examined kernel has to be there.
  bool may_be_asked_once() const {
    static const std::regex any("\\breads\\s*="), plain("\\breads\\s*=\\s*(0u?|kReads(Uv2?|Color|Value)(\\s*\\|\\s*kReads(Uv2?|Color|Value))*)\\s*[;,]");
    for (const auto& f : q_.files) {
      const std::string code = code_of(f->text);
      const auto count = [&](const std::regex& of) { return std::distance(std::sregex_iterator(code.begin(), code.end(), of), std::sregex_iterator()); };
      if (count(any) != count(plain)) return true;
    }
    return false;
  }

  /// Whether a painted answer is proved to go straight with its lamps' shares, by which what arrives there is gathered. What `raw` has wrong, if anything,
  /// is not the author's to hear.
  void affine(Beside& raw, const Given& with) {
    if (out_->reads & kLetsThrough) return;
    Fault why;
    if (const auto m = parse(words_of(raw.get()), why); m && scan(*m, with).empty() && affine_shares(*m, with)) out_->reads |= kAffineShares;
  }

  bool faulty() const {
    return std::any_of(out_->messages.begin(), out_->messages.end(), [](const auto& m) { return m->error; });
  }

  void no_metal() {
    if (!faulty()) say("does not compile for Metal, and does for Vulkan");
  }

  /// The wrapper again with the formulas that the script doesn't give marked, where there are any (formula_code): only to be looked at, since
  /// a constant of that kind moves what else the kernel is laid out by.
  void mark(std::optional<Beside>& to, Of of) {
    if (std::ranges::none_of(formulas_, [](const FormulaField& f) { return f.which < 0; })) return;
    if (const auto program = linked(of, 0, true)) to.emplace(*this, emits(program, kShipped));
  }
  /// Whether the code hangs on the answer of one of those, about which it then speaks. One that is asked behind `given` is gone from the
  /// code: whether it is there is known as this is compiled.
  bool missing(std::optional<Beside>& marked) {
    if (!marked) return false;
    const std::vector<std::uint32_t> code = words_of(marked->get());
    bool any = false;
    for (std::size_t at = 5; at < code.size() && code[at] >> 16; at += code[at] >> 16)
      if ((code[at] & 0xffffu) == 71 && code[at] >> 16 == 4 && code[at + 2] == 1 && code[at + 3] > kMissing)  // OpDecorate, SpecId
        for (const FormulaField& f : formulas_)
          if (f.which == int(kMissing) - int(code[at + 3])) {
            say("Params' field \"" + f.name + "\" is a " + f.type + "; the script gives no function for it; where that is meant, the shader asks `p." + f.name + ".given` first", main_, field_line(f.name));
            any = true;
          }
    return any;
  }

  /// What a body is made of: it is asked at one place, held to what every shader is, and what it looks at is found out; then each kernel
  /// that asks it is made, with that and no more.
  void matter() {
    std::optional<Beside> part;
    if (!whole_) part.emplace(*this, makes(Of::Part, kShipped));
    const auto pushed = linked(Of::Near);
    if (!pushed) return;
    std::optional<Beside> marked;
    mark(marked, Of::Near);
    Beside plain(*this, emits(pushed, kPlain));
    const std::string spirv = emit(pushed, kShipped);
    Fault why;
    if (missing(marked)) return;
    const auto m = parse(words_of(spirv), why);
    if (!m) return fault(why);
    const Given with = given(block_of(out_->fields, false, kMatter));
    const std::vector<Fault> faults = scanned(*m, with);
    for (const Fault& f : faults) fault(f);
    if (!faults.empty()) return;
    const auto loops = parse(words_of(plain.get()), why, true);
    if (!loops) return fault(why);
    const Work all = priced(*loops, with);
    for (const Fault& f : all.faults) fault(f);
    for (const Fault& f : all.advice) fault(f, false);
    out_->operations = all.operations, out_->texture_reads = all.reads;
    if (!all.faults.empty()) return;
    const std::size_t own = out_->fields.size();
    looks_at(*m, with);
    // What the engine tells of lies behind the author's numbers and before the numbers of grids and the handles: those it moved.
    if (part && out_->fields.size() > own && std::any_of(out_->fields.begin(), out_->fields.begin() + std::ptrdiff_t(own), [](const auto& f) { return f->type > kBool; }))
      part.emplace(*this, makes(Of::Part, kShipped));
    if (draws_by_place(*loops, with)) out_->reads |= kDrawsByPlace;
    out_->examined.assign(spirv.begin(), spirv.end());
    out_->kernel = kAskers[0].kernel();
    for (std::size_t a = 0; a < std::size(kAskers); ++a) {
      if (!(q_.asks >> a & 1u)) continue;
      std::optional<Beside> metal;
      if (q_.metal) metal.emplace(*this, makes(Of::Asker, kMetal, a));
      const auto push = [&](bool metal_code, std::string_view code) {
        auto c = std::make_unique<wire::CodeT>();
        c->metal = metal_code, c->entry = kEntry, c->kernel = kAskers[a].kernel(), c->code.assign(code.begin(), code.end());
        out_->codes.push_back(std::move(c));
      };
      if (const std::string code = ship(Of::Asker, part, true, a); !code.empty()) push(false, code);
      else return;
      if (metal) {
        if (const std::string& text = metal->get(); text.empty()) no_metal();
        else push(true, metal_text(text));
      }
    }
  }

  /// What a Matter's code looks at, by which the kernels that ask it are made: its `reads`, and among its fields what the engine tells of.
  void looks_at(const Module& m, const Given& with) {
    const std::vector<bool> used = pushed_leaves_read(m, with);
    out_->reads = (used[kInDepth] ? kReadsDepth : 0) | (used[kInOne] ? kGivesWay : 0) | (used[kInColor] || used[kInColor + 1] || used[kInColor + 2] ? kUsesBase : 0);
    if (used[kInPlace] || used[kInPlace + 1] || used[kInPlace + 2] || used[kInWidth]) {
      out_->fields.push_back(std::make_unique<wire::FieldT>()), tables_.emplace_back();
      out_->fields.back()->name = kRestField, out_->fields.back()->type = kFloat, out_->fields.back()->size = 4, out_->fields.back()->elements = 3;
    }
    for (const auto& f : kInsideFields) {
      if (std::none_of(used.begin() + f.word, used.begin() + f.word + f.size, [](bool b) { return b; })) continue;
      out_->fields.push_back(std::make_unique<wire::FieldT>()), tables_.emplace_back();
      out_->fields.back()->name = f.name, out_->fields.back()->type = kFloat, out_->fields.back()->size = std::uint8_t(f.size);
    }
  }

  /// The kernel that asks where the light is asked, held to what every kernel is.
  void place(Beside& near, Beside& plain, std::optional<Beside>& part) {
    std::optional<Beside> metal, marked;
    if (q_.metal) metal.emplace(*this, makes(Of::PlaceFar, kMetal));
    mark(marked, Of::Place);
    std::string spirv = near.get();
    if (spirv.empty()) spirv = makes(Of::Place, kShipped)();  // for its messages
    if (spirv.empty()) return;
    Fault why;
    if (missing(marked)) return;
    const auto m = parse(words_of(spirv), why);
    if (!m) return fault(why);
    const Given with = given(block_of(out_->fields, false, kMaterial));  // it is told what stands there and no light
    const std::vector<Fault> faults = scanned(*m, with);
    for (const Fault& f : faults) fault(f);
    if (!faults.empty()) return;
    const auto loops = parse(words_of(plain.get()), why, true);
    if (!loops) return fault(why);
    const Work all = priced(*loops, with);
    for (const Fault& f : all.faults) fault(f);
    if (!all.faults.empty() || !without(pushed_leaves_read(*m, with), "place")) return;
    // It is priced with the other: both run once at each point.
    out_->operations += all.operations, out_->texture_reads += all.reads;
    const auto push = [&](bool metal_code, std::string_view code) {
      auto c = std::make_unique<wire::CodeT>();
      c->metal = metal_code, c->entry = kEntry, c->code.assign(code.begin(), code.end());
      out_->places.push_back(std::move(c));
    };
    if (const std::string code = ship(Of::PlaceFar, part, true); !code.empty()) push(false, code);
    out_->examined_place.assign(spirv.begin(), spirv.end());
    if (metal) {
      if (const std::string& text = metal->get(); text.empty()) no_metal();
      else push(true, metal_text(text));
    }
  }

  /// That code reads no more of the mesh than the type says. `in`: the function, where it is not `eval`.
  bool without(const std::vector<bool>& used, const std::string& in = {}) {
    struct Part {
      std::uint32_t flag, from, to;
      const char *name, *called;
    };
    static constexpr Part parts[] = {{1, kPointUv, kPointUv2, "kReadsUv", "uv"}, {2, kPointUv2, kPointColor, "kReadsUv2", "uv2"}, {4, kPointColor, kPointValue, "kReadsColor", "color"},
                                     {8, kPointValue, kPointTangent, "kReadsValue", "value"}, {1, kPointTangent, kPointBase, "kReadsUv", "tangent"}};
    for (const Part& p : parts)
      if (!(out_->reads & p.flag) && std::any_of(used.begin() + p.from, used.begin() + p.to, [](bool b) { return b; }))
        return say(std::string("reads the point's ") + p.called + (in.empty() ? "" : " in `" + in + "`") + ", and its `reads` is without " + p.name + ": it would be 0");
    return true;
  }

  /// Whether something in space is drawn by the direction alone: then it has no place among the solids, and the author is told.
  bool without_place(const Module& m, const Given& with) {
    const std::vector<bool> used = pushed_leaves_read(m, with);
    if (used[kRayNear] || used[kRayFar]) return false;
    say("looks at neither `ray.near` nor `ray.far`, so all of its light lies before every solid, and motion blur works it out up to eight times a frame where the camera moves in its box or near it: what is met at a "
        "distance `s` counts where `s >= ray.near && s < ray.far`",
        {}, 0, false);
    return true;
  }

  /// Whether something in space is asked for a line of sight once (palladion.space, alongOf), by a ray and a Params of zeros. One
  /// that gives nothing then is taken for a formula, whose dispatches are smaller than they need to be.
  bool asked_once(const Module& m, const Given& with, const Block& block) {
    std::vector<std::uint32_t> push(block.leaves());
    const auto put = [&](std::uint32_t at, float v) { push[at] = std::bit_cast<std::uint32_t>(v); };
    put(kRayFrom + 2, -4), put(kRayTowards + 2, 1), put(kRayNear, 3), put(kRayFar, 5), put(kRaySharp, 1), put(kRayFirst, .5f), push[kRayAsks] = 1;
    const Outcome o = Runner(m, with).run(push, {0, 0, 0}, {}, 4'000'000);
    return o.stored && !o.fault && std::bit_cast<float>(o.bits[0]) == 1;
  }

  /// What a paint says of itself: whether it is asked once a pixel, and what it reads of the stroke it is on, nothing yet.
  bool reads_stroke(const Module& m, const Given& with, const Block& block) {
    std::vector<std::uint32_t> push(block.leaves());
    push[kPaintAsks] = 1;
    const Outcome o = Runner(m, with).run(push, {0, 0, 0}, {}, 1000);
    if (!o.stored) return say("does not say whether it reads where along a stroke it is: static const uint reads = 0;");
    if (o.bits[0] == 32) return say("has a `reads` of kReadsStroke, and a paint is not told yet where along a stroke it is; static const uint reads = 0;");
    out_->reads = o.bits[0];
    return !o.bits[0] || o.bits[0] == 16 || say("has a `reads` of " + std::to_string(o.bits[0]) + "; a paint's is 0 or kAskedOnce");
  }

  /// What a surface's shader says it reads of the mesh and how many lamps it names, and that its code reads no more: a point
  /// lacks the rest.
  bool reads(const Module& m, const Given& with, const Block& block) {
    if (block.paint) return reads_stroke(m, with, block);
    const Step step(*this, "reads");
    std::vector<std::uint32_t> push(block.leaves());
    push[kPointAsks] = 1;
    const Outcome o = Runner(m, with).run(push, {0, 0, 0}, {}, 1000);
    if (!o.stored) return say("does not say what it reads of the mesh: static const uint reads = kReadsUv; or 0");
    out_->reads = o.bits[0];
    if (block.painted && o.bits[1] > kMostLamps) return say("has `lamps` of " + std::to_string(o.bits[1]) + "; a surface names 0 to " + std::to_string(kMostLamps) + ", and the light of the others is in light.together and light.rest");
    out_->lamps = std::uint8_t(o.bits[1]);
    if (out_->reads >= 32) return say("has a `reads` of " + std::to_string(out_->reads) + "; it is made of kReadsUv, kReadsUv2, kReadsColor, kReadsValue and kAskedOnce, or 0");
    const std::vector<bool> used = pushed_leaves_read(m, with);
    if (!without(used)) return false;
    // Of the points that an own pass writes, whose words the kernels that read them have to agree on: `place` is one of them.
    static const std::regex ways("\\bown[XY]\\b");
    // One that is asked at several places of a pixel is told `own` at each by those ways.
    if ((block.painted && !(out_->reads & kAskedOnce) && std::any_of(used.begin() + kPointOwn, used.begin() + kPointOwnX, [](bool b) { return b; })) || std::any_of(used.begin() + kPointOwnX, used.begin() + kPointNormal, [](bool b) { return b; }) ||
        (placed_ && std::any_of(q_.files.begin(), q_.files.end(), [](const auto& f) { return std::regex_search(code_of(f->text), ways); })))
      out_->reads |= kReadsOwnWays;
    if (used[kPointOne]) out_->reads |= kLetsThrough;
    if (std::any_of(used.begin() + kPointBase, used.begin() + kPointFrame, [](bool b) { return b; })) out_->reads |= kUsesBase;
    if (placed_) out_->reads |= kStatesPlace;
    if (const auto from = used.begin() + kPointWords; block.painted && std::any_of(from + out_->lamps * kLampWords, from + kMostLamps * kLampWords, [](bool b) { return b; }))
      return say("reads more of light.lamps than its `lamps`, which is " + std::to_string(out_->lamps) + ": the others would be dark");
    if (block.painted) {  // what it is told and looks at, so that the engine works out no more
      std::uint32_t at = kPointWords + kMostLamps * kLampWords, bit = kUsesFrom;
      for (const auto& p : kArrivingParts) {
        if (std::any_of(used.begin() + at, used.begin() + at + p.size, [](bool b) { return b; })) out_->reads |= 1u << bit;
        at += p.size, ++bit;
      }
    }
    return true;
  }

  /// The code of `passes` and `size`, held to what a shader's is.
  void count(const std::vector<std::uint32_t>& words, const std::vector<std::uint32_t>& plain, const Block& block) {
    Given with{kPassesWords + block.words, kPassesWords + block.words + 2, {}, {}};
    for (const EngineModule& m : modules()) with.engine_files.emplace_back(m.path);
    with.held = {{kPassesWidth, Type::Int, true, 1, kLargestExtent}, {kPassesHeight, Type::Int, true, 1, kLargestExtent}, {kPassesIndex, Type::Int, true, 0, kMostPasses}};
    ranges(with, kPassesWords);
    Fault why;
    const auto m = parse(words, why);
    if (!m) return fault(why);
    const std::vector<Fault> faults = scanned(*m, with);
    for (const Fault& f : faults) fault(f);
    if (!faults.empty()) return;
    const auto loops = parse(plain, why, true);
    if (!loops) return fault(why);
    const Work all = priced(*loops, with);
    for (const Fault& f : all.faults) fault(f);
    const std::string bytes = as_bytes(words);
    out_->passes.assign(bytes.begin(), bytes.end());
  }

  static std::string as_bytes(const std::vector<std::uint32_t>& w) { return std::string(reinterpret_cast<const char*>(w.data()), w.size() * 4); }
  std::optional<Module> parse_any(const std::vector<std::uint32_t>& words) {
    Fault why;
    auto m = parse(words, why, true);
    if (!m) fault(why);
    return m;
  }

  void fault(const Fault& f, bool error = true) {
    if (f.at.file.empty()) say(f.what, {}, 0, error);
    else say(f.what, f.at.file, f.at.line, error);
  }

  Given given(const Block& b) const {
    Given g{b.handles_from(), b.leaves(), {}, {}};  // with the output and the frame
    for (const EngineModule& m : modules()) g.engine_files.emplace_back(m.path);
    // The wrapper's words but the seed are pixels, or passes; and two extents in one word, which are unpacked to 16 bits.
    for (std::uint32_t k = 0; !b.surface && !b.space && !b.paint && !b.inside && k < b.wrapper_words(); ++k) {
      if (k == 6 || (b.repeats && k >= kOwnExtent && k <= kBeforeExtent)) continue;
      const bool pass = b.repeats && k >= kPassIndex;
      g.held.push_back({k, Type::Int, pass, k == kPassCount && pass ? 1.0 : 0.0, pass ? double(kMostPasses) : Given::kMostExtent});
    }
    if (b.space)
      for (const auto& [k, low] : {std::pair{kRayNear, 0.0}, {kRayFar, 0.0}, {kRayWidth, 0.0}, {kRaySpread, 0.0}, {kRayOpening, 0.0}, {kRaySharp, 1e-6}, {kRayFirst, 0.0}})
        g.held.push_back({k, Type::Float, false, low, k == kRayFirst ? 1.0 : 1e38});
    if (b.inside) g.held.push_back({kInWidth, Type::Float, false, 0, 1e38});
    ranges(g, b.wrapper_words());
    return g;
  }
  void ranges(Given& g, std::uint32_t at) const {
    for (const auto& f : out_->fields) {
      if (f->type > kBool) continue;
      for (std::uint32_t k = 0; k < std::uint32_t(f->size) * f->elements; ++k, ++at)
        if (f->ranged) g.held.push_back({at, f->type == kFloat ? Type::Float : Type::Int, f->type == kInt, f->type == kFloat ? f->low : std::floor(f->low), f->type == kFloat ? f->high : std::ceil(f->high)});
    }
  }

  static constexpr const char* kNoReason = "does not compile, and the compiler says neither why nor where: this is only the line of its type, and what was changed last is the likeliest cause";
  static constexpr const char* kNoPlace = "; the compiler names no line of the shader's own for it, so this is the line of its type";
  static constexpr const char* kSlope = "takes a derivative (ddx, Sample), and neighbouring pixels are not together where it runs; what a pixel covers is passed in, for SampleGrad or resolved()";

  slang::IGlobalSession& compiler_;
  slang::ISession& session_;
  Files& files_;  // what the session finds
  const Shells& shells_;
  const bool whole_ = std::getenv("PALLADION_SHADER_WHOLE") != nullptr;  // for measurements: every kernel compiled at once, none put together
  const wire::CompileT& q_;
  const std::string ours_;  // before the names of the modules made here, which the session keeps
  std::unique_ptr<wire::CompiledT> out_;
  double began_ = seconds_of(CLOCK_MONOTONIC);
  std::map<slang::IComponentType*, std::string> called_;  // the kernels by what they are linked as
  std::string main_;
  std::string text_;  // what is compiled of its text, where that is not all of it
  std::uint32_t declared_ = 0;
  slang::IModule* seen_ = nullptr;
  slang::ProgramLayout* layout_ = nullptr;
  Point point_ = kDataTexel;
  Format format_ = kHalf4;
  bool repeats_ = false, sized_ = false, placed_ = false;
  std::vector<Table> tables_;  // by field
  std::vector<FormulaField> formulas_;
  std::string in_place_;       // the module of in_place(), or none
  std::size_t params_from_ = 0, params_to_ = 0;  // the braces of Params in the author's text, once in_place() has looked
};

}  // namespace

/// The only files there are: the engine's modules and those of the request.
/// A file is its path, in the code's lines too: Slang's own way with a plain file system names one by its last part.
class Compiler::Files final : public ISlangFileSystemExt {
 public:
  Job::Files all;

  SlangResult SLANG_MCALL queryInterface(SlangUUID const& u, void** o) override {
    *o = castAs(u);
    return *o ? SLANG_OK : SLANG_E_NO_INTERFACE;
  }
  uint32_t SLANG_MCALL addRef() override { return 1; }
  uint32_t SLANG_MCALL release() override { return 1; }
  void* SLANG_MCALL castAs(const SlangUUID& u) override {
    return u == ISlangFileSystemExt::getTypeGuid() || u == ISlangFileSystem::getTypeGuid() || u == ISlangCastable::getTypeGuid() || u == ISlangUnknown::getTypeGuid() ? this : nullptr;
  }
  SlangResult SLANG_MCALL loadFile(char const* path, ISlangBlob** out) override {
    const auto at = all.find(plain(path));
    if (at == all.end()) return SLANG_E_NOT_FOUND;
    *out = slang_createBlob(at->second.data(), at->second.size());
    return SLANG_OK;
  }
  SlangResult SLANG_MCALL getFileUniqueIdentity(const char* path, ISlangBlob** out) override {
    const std::string p = plain(path);
    return all.count(p) ? give(p, out) : SLANG_E_NOT_FOUND;
  }
  SlangResult SLANG_MCALL calcCombinedPath(SlangPathType from_type, const char* from, const char* path, ISlangBlob** out) override {
    const std::filesystem::path base(from);
    return give(plain(((from_type == SLANG_PATH_TYPE_FILE ? base.parent_path() : base) / path).generic_string()), out);
  }
  SlangResult SLANG_MCALL getPathType(const char* path, SlangPathType* out) override {
    if (!all.count(plain(path))) return SLANG_E_NOT_FOUND;
    *out = SLANG_PATH_TYPE_FILE;
    return SLANG_OK;
  }
  SlangResult SLANG_MCALL getPath(PathKind, const char* path, ISlangBlob** out) override { return give(plain(path), out); }
  void SLANG_MCALL clearCache() override {}
  SlangResult SLANG_MCALL enumeratePathContents(const char*, FileSystemContentsCallBack, void*) override { return SLANG_E_NOT_IMPLEMENTED; }
  OSPathKind SLANG_MCALL getOSPathKind() override { return OSPathKind::None; }

 private:
  static std::string plain(std::string_view path) { return std::filesystem::path(path).lexically_normal().generic_string(); }
  static SlangResult give(const std::string& s, ISlangBlob** out) {
    *out = slang_createBlob(s.c_str(), s.size() + 1);  // with its zero, which Slang reads to
    return SLANG_OK;
  }
};

Compiler::Compiler() : files_(std::make_unique<Files>()) {
  for (const EngineModule& m : modules()) files_->all.emplace(m.path, std::string(m.text));
  if (SLANG_FAILED(slang::createGlobalSession(global_.writeRef()))) throw std::runtime_error("the Slang compiler does not start");
  using O = slang::CompilerOptionName;
  const auto on = [](O name, int v) {
    slang::CompilerOptionEntry e;
    e.name = name;
    e.value.intValue0 = v;
    return e;
  };
  slang::CompilerOptionEntry never_set;
  never_set.name = O::WarningsAsErrors;
  never_set.value.kind = slang::CompilerOptionValueKind::String;
  never_set.value.stringValue0 = "41016";  // a variable read before it is set
  // tools/shaders/pld_shaderc.py's options, with the lines, which change nothing of the code (spirv.h's shipped).
  std::vector<slang::CompilerOptionEntry> options = {on(O::Optimization, SLANG_OPTIMIZATION_LEVEL_HIGH), on(O::VulkanUseEntryPointName, 1),
                                                     on(O::DebugInformation, SLANG_DEBUG_INFO_LEVEL_MINIMAL), on(O::EnableMachineReadableDiagnostics, 1),
                                                     on(O::LineDirectiveMode, SLANG_LINE_DIRECTIVE_MODE_NONE), never_set};
  // The third is for work() alone: what makes SPIR-V small drops a loop without an end and all after it, and in Metal's text
  // that loop stands.
  slang::CompilerOptionEntry plain = on(O::Optimization, SLANG_OPTIMIZATION_LEVEL_NONE);
  slang::TargetDesc targets[3] = {};
  targets[2].format = SLANG_SPIRV;
  targets[2].profile = global_->findProfile("spirv_1_5");
  targets[2].compilerOptionEntries = &plain;
  targets[2].compilerOptionEntryCount = 1;
  targets[0].format = SLANG_SPIRV;
  targets[0].profile = global_->findProfile("spirv_1_5");
  targets[1].format = SLANG_METAL;
  const char* here = "";
  slang::SessionDesc d = {};
  d.targets = targets;
  d.targetCount = 3;
  d.searchPaths = &here;
  d.searchPathCount = 1;
  d.fileSystem = files_.get();
  d.defaultMatrixLayoutMode = SLANG_MATRIX_LAYOUT_COLUMN_MAJOR;
  d.compilerOptionEntries = options.data();
  d.compilerOptionEntryCount = std::uint32_t(options.size());
  if (SLANG_FAILED(global_->createSession(d, session_.writeRef()))) throw std::runtime_error("the Slang compiler makes no session");
  ComPtr<slang::IBlob> why;
  shells_ = std::make_unique<Shells>(Shells::folder(), std::string(reinterpret_cast<const char*>(kGenerator.data()), kGenerator.size()) + global_->getBuildTagString());
  slang::IModule* published = session_->loadModule("palladion/shader", why.writeRef());
  slang::IModule* engine = published ? session_->loadModule("palladion/graph/rounding", why.writeRef()) : nullptr;
  if (engine) engine = session_->loadModule("palladion/graph/material_points", why.writeRef());
  for (const char* name : {"found_points", "tables", "skin_depth", "space_rays"})
    if (engine) engine = session_->loadModule((std::string("palladion/graph/") + name).c_str(), why.writeRef());
  if (engine) engine = session_->loadModule("palladion/space", why.writeRef());
  if (!engine) throw std::runtime_error("the engine's shader modules do not compile: " + blob_text(why));
  // One shader through to both targets, so that what the compiler loads when it first needs it is there for every child.
  wire::CompileT warm;
  warm.files.push_back(std::make_unique<wire::FileT>());
  warm.files[0]->path = "pld_warm.slang";
  warm.files[0]->text = "import palladion.shader;\nstruct PldWarm : IFrameEffect { struct Params { float x; }; static float4 eval(Params p, FramePoint at, float4 c, uint seed) { return c * p.x; } };\n";
  warm.type_name = "PldWarm";
  warm.frame_height = 8;
  for (const auto& f : warm.files) files_->all[f->path] = f->text;
  const auto done = Job(*global_, *session_, files_->all, *shells_, warm, "warm/").run();
  if (done->codes.empty()) throw std::runtime_error("the Slang compiler does not compile: " + (done->messages.empty() ? std::string("no message") : done->messages[0]->text));
}

Compiler::~Compiler() = default;

std::unique_ptr<wire::CompiledT> Compiler::compile(const wire::CompileT& q) {
  for (const auto& f : q.files) files_->all.emplace(f->path, f->text);  // the engine's own stay
  return Job(*global_, *session_, files_->all, *shells_, q).run();
}

void answer_goes_to(int fd) { answers_to = fd; }

}  // namespace palladion::shaderc
