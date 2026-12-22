#include "salt.h"

#include <chrono>
#include <variant>
#include <type_traits>
#include <thread>
#include <atomic>
#include <climits>
#include <cstdlib>
#include <fcntl.h>
#include <sys/param.h>
#include <unistd.h>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <algorithm>
#include <map>
#include <set>
#include <stdexcept>

#include "arms.h"
#include "kinds.h"
#include "palladion/shaders/pld_graph_cost_salt_shaders.h"

namespace palladion::graph::check {
namespace {

namespace cs = palladion::graph::cost_salt;

constexpr std::uint32_t kOpTypeInt = 21, kOpConstant = 43;

/// Calls `f(word index of the literal)` for each 32-bit unsigned OpConstant whose value is the sentinel.
template <typename F>
void each_sentinel(const std::uint8_t* bytes, std::size_t size, F&& f) {
  const std::size_t n = size / 4;
  const auto word = [&](std::size_t i) {
    std::uint32_t w;
    std::memcpy(&w, bytes + i * 4, 4);
    return w;
  };
  if (n < 5) return;
  std::set<std::uint32_t> uint32_types;
  for (std::size_t i = 5; i < n;) {
    const std::uint32_t w = word(i), count = w >> 16, op = w & 0xFFFF;
    if (!count || i + count > n) return;
    if (op == kOpTypeInt && count == 4 && word(i + 2) == 32 && word(i + 3) == 0) uint32_types.insert(word(i + 1));
    if (op == kOpConstant && count == 4 && uint32_types.count(word(i + 1)) && word(i + 3) == kSaltSentinel) f(i + 3);
    i += count;
  }
}

const std::string kSentinelText = std::to_string(kSaltSentinel) + "U";

bool token_char(char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_'; }

/// Positions of the sentinel's literal as a whole token.
std::vector<std::size_t> sentinel_positions(const std::string& msl) {
  std::vector<std::size_t> out;
  for (std::size_t p = msl.find(kSentinelText); p != std::string::npos; p = msl.find(kSentinelText, p + 1)) {
    const std::size_t end = p + kSentinelText.size();
    if ((p == 0 || !token_char(msl[p - 1])) && (end == msl.size() || !token_char(msl[end]))) out.push_back(p);
  }
  return out;
}

bool same_entries(const gpu::ShaderModule& a, const gpu::ShaderModule& b) {
  if (a.entries.size() != b.entries.size() || a.noContract != b.noContract || a.mutationSafe != b.mutationSafe)
    return false;
  for (std::size_t i = 0; i < a.entries.size(); ++i) {
    const gpu::ShaderEntry &x = a.entries[i], &y = b.entries[i];
    if (x.name != y.name || x.stage != y.stage || std::memcmp(x.threads, y.threads, sizeof x.threads) != 0 ||
        x.pushIndex != y.pushIndex || x.pushMask != y.pushMask)
      return false;
  }
  return true;
}

std::string stem(const std::string& id) {
  const std::size_t c = id.rfind("::");
  return c == std::string::npos ? id : id.substr(c + 2);
}

std::uint64_t fnv(std::uint64_t h, const void* p, std::size_t n) {
  const auto* b = static_cast<const std::uint8_t*>(p);
  for (std::size_t i = 0; i < n; ++i) h = (h ^ b[i]) * 0x100000001b3ull;
  return h;
}

}  // namespace

std::size_t sentinels(const std::vector<std::uint8_t>& spirv) {
  std::size_t n = 0;
  each_sentinel(spirv.data(), spirv.size(), [&](std::size_t) { ++n; });
  return n;
}

std::size_t sentinels(const std::string& msl) { return sentinel_positions(msl).size(); }

std::shared_ptr<const gpu::ShaderModule> salted(const gpu::ShaderModule& copy, std::uint32_t salt, std::string* error) {
  const auto fail = [&](std::string m) -> std::shared_ptr<const gpu::ShaderModule> {
    if (error) *error = "module '" + copy.id + "': " + std::move(m);
    return nullptr;
  };
  if (salt < kSaltFloor) return fail("a salt is at least 0xF0000000, so no dispatch reaches it");
  auto m = std::make_shared<gpu::ShaderModule>(copy);
  std::vector<std::size_t> at;
  each_sentinel(m->spirv.data(), m->spirv.size(), [&](std::size_t i) { at.push_back(i); });
  if (at.size() != 1) return fail(std::to_string(at.size()) + " sentinel constants in its SPIR-V, not one");
  std::memcpy(m->spirv.data() + at[0] * 4, &salt, 4);
  const std::vector<std::size_t> pos = sentinel_positions(m->msl);
  if (pos.size() != 1) return fail(std::to_string(pos.size()) + " sentinel literals in its Metal text, not one");
  m->msl.replace(pos[0], kSentinelText.size(), std::to_string(salt) + "U");
  char suffix[16];
  std::snprintf(suffix, sizeof suffix, "~salt%08x", salt);
  m->id += suffix;
  return m;
}

static const std::map<std::string, std::shared_ptr<const gpu::ShaderModule>>& salted_copies() {
  static const std::map<std::string, std::shared_ptr<const gpu::ShaderModule>> copies = {
      {"kinds", cs::kinds()},           {"ops", cs::ops()},
      {"fused", cs::fused()},           {"fused_hw8", cs::fused_hw8()},
      {"fused_hw16", cs::fused_hw16()}, {"pkg_texel", cs::pkg_texel()},
      {"pkg_texel_h16", cs::pkg_texel_h16()}, {"pkg_effect", cs::pkg_effect()},
      {"pkg_grain", cs::pkg_grain()},   {"pkg_filter", cs::pkg_filter()},
      {"effect_encode", cs::effect_encode()}, {"grain_encode", cs::grain_encode()}};
  return copies;
}

std::string module_stem(const std::string& id) {
  const std::string s = stem(id);
  return s.substr(0, s.find('~'));
}

bool write_msl(const std::string& dir, const std::vector<std::shared_ptr<const gpu::ShaderModule>>& modules,
               std::string* error) {
  std::set<std::string> stems;
  for (const auto& m : modules) {
    const std::string st = module_stem(m->id);
    const auto fail = [&](const std::string& why) {
      if (error) *error = "module '" + m->id + "': " + why;
      return false;
    };
    if (m->msl.empty()) return fail("no Metal Shading Language");
    if (!stems.insert(st).second) return fail("a second module of the stem '" + st + "'");
    const std::string path = dir + "/" + st + ".metal";
    std::FILE* f = std::fopen(path.c_str(), "wb");
    if (!f) return fail(std::string("its file cannot be opened: ") + std::strerror(errno));
    const bool wrote = std::fwrite(m->msl.data(), 1, m->msl.size(), f) == m->msl.size();
    if (std::fclose(f) != 0 || !wrote) return fail("its file cannot be written");
  }
  return true;
}

std::vector<std::vector<std::uint8_t>> read_metallibs(const std::string& dir,
                                                      const std::vector<std::shared_ptr<const gpu::ShaderModule>>& modules,
                                                      std::string* error) {
  std::vector<std::vector<std::uint8_t>> out;
  for (const auto& m : modules) {
    const std::string name = module_stem(m->id) + ".metallib";
    const auto fail = [&](const std::string& why) {
      if (error) *error = "module '" + m->id + "': " + name + " " + why;
      return std::vector<std::vector<std::uint8_t>>{};
    };
    std::FILE* f = std::fopen((dir + "/" + name).c_str(), "rb");
    if (!f) return fail(std::string("cannot be opened: ") + std::strerror(errno));
    std::vector<std::uint8_t> bytes;
    std::uint8_t buf[1 << 16];
    for (std::size_t k; (k = std::fread(buf, 1, sizeof buf, f)) > 0;) bytes.insert(bytes.end(), buf, buf + k);
    const bool bad = std::ferror(f) != 0;
    std::fclose(f);
    if (bad) return fail("cannot be read");
    if (bytes.empty()) return fail("is empty");
    out.push_back(std::move(bytes));
  }
  return out;
}

std::vector<std::shared_ptr<const gpu::ShaderModule>> salted_modules(std::uint32_t salt, std::string* error) {
  std::vector<std::shared_ptr<const gpu::ShaderModule>> out;
  for (const auto& [name, copy] : salted_copies()) {
    std::shared_ptr<const gpu::ShaderModule> s = salted(*copy, salt, error);
    if (!s) return {};
    out.push_back(std::move(s));
  }
  return out;
}

std::shared_ptr<const RegistrySnapshot> salted_world(std::uint32_t salt, std::string* error) {
  const auto& copies = salted_copies();
  std::map<const gpu::ShaderModule*, std::shared_ptr<const gpu::ShaderModule>> made;
  const ModuleOf of = [&](const std::shared_ptr<const gpu::ShaderModule>& m) {
    if (auto it = made.find(m.get()); it != made.end()) return it->second;
    const auto c = copies.find(stem(m->id));
    if (c == copies.end()) throw std::runtime_error("no salted copy of module '" + m->id + "'");
    if (!same_entries(*m, *c->second))
      throw std::runtime_error("the salted copy of module '" + m->id + "' declares other entries or marks");
    std::string e;
    std::shared_ptr<const gpu::ShaderModule> s = salted(*c->second, salt, &e);
    if (!s) throw std::runtime_error(e);
    made.emplace(m.get(), s);
    return s;
  };
  try {
    Registry r;
    register_check(r, of);
    return r.freeze();
  } catch (const std::exception& e) {
    if (error) *error = e.what();
    return nullptr;
  }
}

std::uint64_t text_hash(const std::vector<PipelineDecl>& decls) {
  std::map<std::string, const gpu::ShaderModule*> by_id;
  for (const PipelineDecl& d : decls) std::visit([&](const auto& x) { by_id[x.module->id] = x.module.get(); }, d);
  std::uint64_t h = 0xcbf29ce484222325ull;
  for (const auto& [id, m] : by_id) {
    h = fnv(h, id.data(), id.size());
    h = fnv(h, m->spirv.data(), m->spirv.size());
    h = fnv(h, m->msl.data(), m->msl.size());
  }
  return h;
}

std::string physical(const std::string& path) {
  char out[PATH_MAX];
  return realpath(path.c_str(), out) ? std::string(out) : std::string();
}

std::string cache_relative(const std::string& dir, const std::string& file) {
  if (!dir.empty() && file.size() > dir.size() && file.compare(0, dir.size(), dir) == 0 && file[dir.size()] == '/')
    return "<cache dir>/" + file.substr(dir.size() + 1);
  return "a file outside the cache directory";
}

std::vector<std::string> open_files_containing(const std::string& marker) {
  std::vector<std::string> out;
  for (int fd = 0; fd < getdtablesize(); ++fd) {
    char p[PATH_MAX];
#ifdef __APPLE__
    if (fcntl(fd, F_GETPATH, p) == -1) continue;
#else
    const std::string link = "/proc/self/fd/" + std::to_string(fd);
    const ssize_t n = readlink(link.c_str(), p, sizeof p - 1);
    if (n <= 0) continue;
    p[n] = 0;
#endif
    if (std::string(p).find(marker) == std::string::npos) continue;
    const std::string real = physical(p);
    out.push_back(real.empty() ? std::string(p) : real);
  }
  return out;
}

std::vector<std::string> apple_parts(const char* env, std::string* error) {
  const auto fail = [&](std::string m) {
    if (error) *error = std::move(m);
    return std::vector<std::string>();
  };
  if (!env || !*env) return fail("PALLADION_GRAPH_COST_APPLE_PARTS names no entry of Apple's cache");
  std::vector<std::string> out;
  const std::string v = env, prefix = "com.apple.";
  for (std::size_t p = 0; p <= v.size();) {
    const std::size_t e = std::min(v.find(' ', p), v.size());
    const std::string n = v.substr(p, e - p);
    p = e + 1;
    if (n.empty()) continue;
    bool ok = n.size() > prefix.size() && n.compare(0, prefix.size(), prefix) == 0;
    for (std::size_t i = prefix.size(); ok && i < n.size(); ++i) ok = n[i] >= 'a' && n[i] <= 'z';
    if (!ok) return fail("PALLADION_GRAPH_COST_APPLE_PARTS holds '" + n + "', not an exact name of Apple's cache");
    out.push_back(n);
  }
  if (out.empty()) return fail("PALLADION_GRAPH_COST_APPLE_PARTS names no entry of Apple's cache");
  return out;
}

AppleOpen apple_open(const std::string& dir, const std::string& id, const std::vector<std::string>& parts,
                     const std::vector<std::string>& files) {
  AppleOpen out;
  out.inside.assign(parts.size(), 0);
  std::set<std::string> named, outside;
  for (const std::string& f : files) {
    if (dir.empty() || f.size() <= dir.size() || f.compare(0, dir.size(), dir) != 0 || f[dir.size()] != '/') continue;
    std::vector<std::string> comp;  // the path's components below dir
    for (std::size_t p = dir.size() + 1; p <= f.size();) {
      const std::size_t e = std::min(f.find('/', p), f.size());
      comp.push_back(f.substr(p, e - p));
      p = e + 1;
    }
    bool apple = false;
    for (const std::string& c : comp)
      for (const std::string& part : parts) apple = apple || c == part;
    if (!apple) continue;
    bool in = false;
    for (std::size_t i = 0; !in && i < parts.size(); ++i)
      if (comp.size() > 2 && comp[0] == id && comp[1] == parts[i]) {
        if (named.insert(cache_relative(dir, f)).second) ++out.inside[i];  // a file, not a descriptor
        in = true;
      }
    if (!in && outside.insert(f).second && !out.outside++) out.first_outside = cache_relative(dir, f);
  }
  out.inside_files.assign(named.begin(), named.end());
  return out;
}

Pool create_on_pool(gpu::Device& d, const std::vector<PipelineDecl>& decls, std::uint32_t threads) {
  Pool out;
  out.made.resize(decls.size());
  std::atomic<std::size_t> next{0};
  const auto t0 = std::chrono::steady_clock::now();
  {
    std::vector<std::thread> pool;
    for (std::uint32_t t = 0; t < threads; ++t)
      pool.emplace_back([&] {
        for (std::size_t i = next++; i < decls.size(); i = next++)
          out.made[i] = std::visit(
              [&](const auto& x) -> std::shared_ptr<gpu::Pipeline> {
                if constexpr (std::is_same_v<std::decay_t<decltype(x)>, gpu::ComputePipelineDesc>)
                  return d.computePipeline(x);
                else
                  return d.renderPipeline(x);
              },
              decls[i]);
      });
    for (std::thread& t : pool) t.join();
  }
  out.ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
  // Read after the join: a count read while creations run is no consistent snapshot.
  std::set<const gpu::Pipeline*> distinct;
  for (const auto& p : out.made) p ? void(distinct.insert(p.get())) : void(++out.refused);
  out.distinct = distinct.size();
  return out;
}

Dispatched dispatch_every(const Exec& ex) {
  Dispatched out;
  const Pipelines& set = *ex.pipelines;
  const RegistrySnapshot& reg = ex.registry ? *ex.registry : *world();
  std::vector<std::pair<std::string, const std::vector<gpu::Pipeline*>*>> all;  // every entry of the set, with a name
  for (const auto& i : reg.implementations())
    if (const auto* p = set.of(*i)) all.push_back({i->kind + "/" + i->id, p});
  for (const FusedForm* f : reg.fused_forms())
    if (const auto* p = set.of(*f)) all.push_back({"/" + f->id, p});
  std::set<const gpu::Pipeline*> distinct;
  for (const auto& [name, ps] : all)
    for (const gpu::Pipeline* p : *ps) distinct.insert(p);
  out.held = set.size();
  out.distinct = distinct.size();
  std::set<std::pair<std::string, std::string>> used;
  std::uint64_t h = 0xcbf29ce484222325ull;
  bool first = true;
  const auto run_all = [&](const std::vector<Run>& runs, bool coverage) {
    for (const Run& r : runs) {
      const auto t0 = std::chrono::steady_clock::now();
      const Outcome o = execute(ex, r);
      const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
      // The first run alone, judged where it ran: failed or waited for room, it has no figure (take.h, ColdSample).
      if (first) out.first = coldSample(r.name, o.error, o.room_waits, ms), first = false;
      if (!o.error.empty() && out.error.empty()) out.error = r.name + ": " + o.error;
      for (std::size_t k = 0; k < o.implementations.size(); ++k) used.insert({o.kinds[k], o.implementations[k]});
      h = fnv(h, r.name.data(), r.name.size());
      for (const Capture& c : o.captures) h = fnv(h, c.bytes.data(), c.bytes.size());
      Dispatched::RunDigest d;
      d.name = r.name;
      d.coverage = coverage;
      d.digest = fnv(0xcbf29ce484222325ull, r.name.data(), r.name.size());
      for (const Capture& c : o.captures) d.digest = fnv(d.digest, c.bytes.data(), c.bytes.size());
      std::set<std::string> kinds;
      for (std::size_t k = 0; k < o.implementations.size(); ++k)
        kinds.insert(k < o.kinds.size() && !o.kinds[k].empty() ? o.kinds[k] : "fused:" + o.implementations[k]);
      for (const std::string& k : kinds)
        d.hardware = d.hardware || k.find(".hw8.") != std::string::npos || k.find(".hw16.") != std::string::npos;
      d.kinds.assign(kinds.begin(), kinds.end());
      out.runs.push_back(std::move(d));
    }
  };
  const auto count = [&] {
    std::size_t n = 0;
    for (const auto& [kind, id] : used)
      if (const auto* p = set.of(kind, id)) n += p->size();
    return n;
  };
  run_all(acceptance_runs(), false);
  out.by_job = count();
  run_all(coverage_runs(), true);
  out.by_all = count();
  out.digest = h;
  for (const auto& [name, ps] : all) {
    const std::size_t slash = name.find('/');
    if (used.count({name.substr(0, slash), name.substr(slash + 1)})) continue;
    for (const gpu::Pipeline* p : *ps) out.undispatched.push_back(p->label());
  }
  return out;
}

}  // namespace palladion::graph::check
