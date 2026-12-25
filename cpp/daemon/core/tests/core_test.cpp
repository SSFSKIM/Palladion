// palladiond's core: the engine build id, the job registry, the typeset cache and the
// `measure` job, in process. The daemon as a process is tested in tests/py/.
#include <gtest/gtest.h>

#include <blake3.h>

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <limits>
#include <map>
#include <memory>
#include <set>
#include <unistd.h>

#include "palladion/daemon/core/build_id.h"
#include "palladion/daemon/core/driver_cache.h"
#include "palladion/daemon/core/item_outline.h"
#include "palladion/daemon/core/jobs.h"
#include "palladion/daemon/core/measure.h"
#include "palladion_typeset.h"

namespace fs = std::filesystem;
namespace pd = palladion::daemon;
namespace wire = palladion::daemon::wire;

namespace {

class TempDir {
 public:
  TempDir() {
    std::string tmpl = (fs::temp_directory_path() / "pld-core-XXXXXX").native();
    path_ = ::mkdtemp(tmpl.data());
  }
  ~TempDir() { fs::remove_all(path_); }
  const fs::path& path() const { return path_; }

 private:
  fs::path path_;
};

void write_file(const fs::path& p, std::string_view bytes) {
  std::ofstream(p, std::ios::binary) << bytes;
}

const std::string kBuild(64, 'a');

struct Item {
  wire::MeasureKind kind = wire::MeasureKind::Math;
  std::string source;
  float wrap_width = 0;
  bool structure = false;
  std::string environment;  // TexParagraph
  std::vector<std::uint32_t> markers;
};

pd::Bytes measure_payload(const std::vector<Item>& items) {
  flatbuffers::FlatBufferBuilder fbb;
  std::vector<flatbuffers::Offset<wire::MeasureItem>> offsets;
  for (const Item& it : items) {
    offsets.push_back(wire::CreateMeasureItemDirect(fbb, it.kind, it.source.c_str(), "", 0, false, it.wrap_width,
                                                    it.structure, it.environment.empty() ? nullptr : it.environment.c_str(),
                                                    it.markers.empty() ? nullptr : &it.markers));
  }
  fbb.Finish(wire::CreateMeasureRequestDirect(fbb, &offsets));
  return {fbb.GetBufferPointer(), fbb.GetBufferPointer() + fbb.GetSize()};
}

pd::Bytes run_measure_bytes(const pd::JobRegistry& registry, const pd::Roots& roots, const pd::Bytes& payload) {
  const pd::JobRegistry::Job* job = registry.find("measure");
  EXPECT_TRUE(job->verify(payload));
  return job->run(pd::JobRequest{"measure", roots, payload, {}, kBuild}).payload;
}

std::vector<pd::MeasureValue> run_measure(const pd::JobRegistry& registry, const pd::Roots& roots,
                                          const pd::Bytes& payload) {
  const pd::Bytes reply = run_measure_bytes(registry, roots, payload);
  EXPECT_TRUE(pd::ipc::verify_root<wire::MeasureReply>(reply));
  const auto* r = flatbuffers::GetRoot<wire::MeasureReply>(reply.data());
  std::vector<pd::MeasureValue> out;
  for (const wire::MeasureResult* m : *r->results()) {
    pd::MeasureValue v{m->status(), m->message()->str(), m->width(), m->height(), m->depth(), {}, {}};
    v.ink = {m->ink()->x0(), m->ink()->y0(), m->ink()->x1(), m->ink()->y1()};
    if (const wire::MeasureStructure* st = m->structure()) {
      pd::MeasureStructure& o = v.structure.emplace();
      for (const auto* k : *st->kinds()) o.kinds.push_back(k->str());
      for (const auto* n : *st->nodes()) o.nodes.push_back(*n);
      for (const auto* it : *st->items()) o.items.push_back(*it);
    }
    out.push_back(v);
  }
  return out;
}

// One request straight through the library, for comparison with what the job returns.
struct Direct {
  std::unique_ptr<PldTsResults, decltype(&pld_typeset_free)> arena{nullptr, &pld_typeset_free};
  const PldTsContent* content = nullptr;
};

Direct typeset_directly(std::uint32_t kind, std::string_view source) {
  PldTsRequest req{};
  req.kind = kind;
  req.source = {source.data(), source.size()};
  PldTsResults* raw = nullptr;
  EXPECT_EQ(pld_typeset_batch(&req, 1, &raw), PLD_TS_OK);
  Direct d;
  d.arena.reset(raw);
  EXPECT_EQ(raw->results[0].status, PLD_TS_OK);
  d.content = &raw->results[0].content;
  return d;
}

pd::MeasureValue measure_one(const pd::JobRegistry& r, const pd::Roots& roots, wire::MeasureKind kind,
                             const std::string& source) {
  auto v = run_measure(r, roots, measure_payload({{kind, source, 0, true}}));
  EXPECT_EQ(v.size(), 1u);
  EXPECT_EQ(v[0].status, PLD_TS_OK) << source << ": " << v[0].message;
  EXPECT_TRUE(v[0].structure.has_value());
  return v[0];
}

using Sig = std::array<std::uint8_t, 32>;
Sig sig_of(const wire::MeasuredItem& it) {
  Sig s;
  std::copy(it.signature()->begin(), it.signature()->end(), s.begin());
  return s;
}

// The signatures of the items whose source text, cut from `source` by their range, is `text`.
std::vector<Sig> sigs_of_text(const pd::MeasureValue& v, std::string_view source, std::string_view text) {
  std::vector<Sig> out;
  for (const auto& it : v.structure->items) {
    if (it.source_start() == PLD_TS_NONE) continue;
    if (source.substr(it.source_start(), it.source_end() - it.source_start()) == text) out.push_back(sig_of(it));
  }
  return out;
}

std::size_t count_files(const fs::path& dir, bool temporaries) {
  std::size_t n = 0;
  if (!fs::exists(dir)) return 0;
  for (const auto& e : fs::recursive_directory_iterator(dir)) {
    if (!e.is_regular_file()) continue;
    const bool tmp = e.path().filename().native().ends_with(".tmp");
    n += tmp == temporaries;
  }
  return n;
}

void register_from_another_library(pd::JobRegistry& r) {
  r.add("test.registrar", pd::Replay::No, pd::any_payload, [](const pd::JobRequest&) { return pd::JobReply{}; });
}
PALLADION_DAEMON_JOBS(register_from_another_library);

}  // namespace

TEST(BuildId, FollowsTheBytesOfTheFile) {
  TempDir dir;
  write_file(dir.path() / "a", "the same bytes");
  write_file(dir.path() / "b", "the same bytes");
  write_file(dir.path() / "c", "the same bytes!");
  EXPECT_EQ(pd::build_id_of_file(dir.path() / "a"), pd::build_id_of_file(dir.path() / "b"));
  EXPECT_NE(pd::build_id_of_file(dir.path() / "a"), pd::build_id_of_file(dir.path() / "c"));
  EXPECT_THROW(pd::build_id_of_file(dir.path() / "missing"), std::runtime_error);
  const std::string hex = pd::to_hex(pd::build_id_of_self());
  EXPECT_EQ(hex.size(), 64u);
  EXPECT_EQ(hex.find_first_not_of("0123456789abcdef"), std::string::npos);
  EXPECT_EQ(pd::build_id_of_self(), pd::build_id_of_self());
}

#ifndef __APPLE__
TEST(DriverCache, IsTheDaemonsOwnFolderUnlessSomebodySaidWhere) {
  const std::vector<std::string> names{"__GL_SHADER_DISK_CACHE", "__GL_SHADER_DISK_CACHE_PATH", "__GL_SHADER_DISK_CACHE_SIZE",
                                       "XDG_CACHE_HOME", "HOME"};
  std::map<std::string, std::string> before;
  for (const std::string& n : names)
    if (const char* v = std::getenv(n.c_str())) before[n] = v;
  const auto after = [&](const std::map<std::string, std::string>& set) {
    for (const std::string& n : names) ::unsetenv(n.c_str());
    for (const auto& [n, v] : set) ::setenv(n.c_str(), v.c_str(), 1);
    pd::own_driver_cache();
    std::map<std::string, std::string> out;
    for (const std::string& n : names)
      if (const char* v = std::getenv(n.c_str())) out[n] = v;
    return out;
  };
  const TempDir dir;
  const std::string root = dir.path();
  const auto home = after({{"HOME", root}});
  EXPECT_EQ(home.at(names[1]), root + "/.cache/palladion/driver");
  EXPECT_TRUE(fs::is_directory(home.at(names[1])));
  EXPECT_GT(std::stoull(home.at(names[2])), 1ull << 30) << "no more room than the driver gives all programs together";
  EXPECT_EQ(after({{"HOME", root}, {"XDG_CACHE_HOME", root + "/x"}}).at(names[1]), root + "/x/palladion/driver");
  EXPECT_EQ(after({{"HOME", root}, {names[2], "5"}}).at(names[2]), "5");
  // Said already, or no place to be had: as it was.
  for (const std::map<std::string, std::string>& kept :
       {std::map<std::string, std::string>{{"HOME", root}, {names[0], "0"}}, {{"HOME", root}, {names[1], "/elsewhere"}}, {{"HOME", "/dev/null"}}, {}})
    EXPECT_EQ(after(kept), kept);
  for (const std::string& n : names) ::unsetenv(n.c_str());
  for (const auto& [n, v] : before) ::setenv(n.c_str(), v.c_str(), 1);
}
#endif

TEST(JobRegistry, RefusesDuplicatesAndListsNamesSorted) {
  pd::JobRegistry r;
  pd::register_builtin_jobs(r, false);
  EXPECT_EQ(r.names(), (std::vector<std::string>{"import_svg", "measure", "shape", "shutdown", "trace_picture"}));
  EXPECT_EQ(r.replayable_names(), (std::vector<std::string>{"import_svg", "measure", "shape", "trace_picture"}));
  EXPECT_THROW(r.add("measure", pd::Replay::Yes, pd::any_payload, [](const pd::JobRequest&) { return pd::JobReply{}; }),
               std::logic_error);
  EXPECT_THROW(r.add("", pd::Replay::No, pd::any_payload, [](const pd::JobRequest&) { return pd::JobReply{}; }), std::logic_error);
  EXPECT_EQ(r.find("test.hang"), nullptr);
  pd::JobRegistry t;
  pd::register_builtin_jobs(t, true);
  EXPECT_NE(t.find("test.hang"), nullptr);
  EXPECT_NE(t.find("test.hold"), nullptr);
  EXPECT_NE(t.find("test.echo"), nullptr);
  EXPECT_NE(t.find("test.pause_store"), nullptr);
}

TEST(JobRegistry, LinkedLibrariesRegisterThemselves) {
  pd::JobRegistry r;
  pd::run_registrars(r);
  EXPECT_NE(r.find("test.registrar"), nullptr);
}

TEST(JobRegistry, AFlatBufferJobVerifiesItsPayload) {
  pd::JobRegistry r;
  pd::register_builtin_jobs(r, false);
  const pd::JobRegistry::Job* measure = r.find("measure");
  EXPECT_TRUE(measure->verify(measure_payload({{wire::MeasureKind::Math, "x^2"}})));
  EXPECT_FALSE(measure->verify({}));
  EXPECT_FALSE(measure->verify(pd::Bytes{1, 2, 3, 4, 5, 6, 7, 8, 9}));
  auto truncated = measure_payload({{wire::MeasureKind::Math, "x^2"}});
  truncated.resize(truncated.size() / 2);
  EXPECT_FALSE(measure->verify(truncated));
}

TEST(TypesetCache, KeysCoverTheBuildAndEveryField) {
  const pd::TypesetCache cache("/nowhere", kBuild);
  const pd::MeasureInput base{1, 0, 0, 0.0f, "", "x^2"};
  const pd::CacheKey k = cache.key(base);
  auto changed = [&](auto edit) {
    pd::MeasureInput in = base;
    edit(in);
    return cache.key(in) != k;
  };
  EXPECT_TRUE(changed([](auto& in) { in.kind = 2; }));
  EXPECT_TRUE(changed([](auto& in) { in.flags = 1; }));
  EXPECT_TRUE(changed([](auto& in) { in.weight = 700; }));
  EXPECT_TRUE(changed([](auto& in) { in.wrap_width = -0.0f; }));
  EXPECT_TRUE(changed([](auto& in) { in.font = "Palladion Text"; }));
  EXPECT_TRUE(changed([](auto& in) { in.source = "x^3"; }));
  // Fields are length-delimited: moving a byte between font and source changes the key.
  EXPECT_NE(cache.key({2, 0, 0, 0.0f, "ab", "c"}), cache.key({2, 0, 0, 0.0f, "a", "bc"}));
  EXPECT_NE(pd::TypesetCache("/nowhere", std::string(64, 'b')).key(base), k);
}

TEST(TypesetCache, StoresAtomicallyAndRejectsBadEntries) {
  TempDir dir;
  const pd::TypesetCache cache(dir.path(), kBuild);
  const pd::CacheKey key = cache.key({1, 0, 0, 0.0f, "", "x"});
  const pd::CacheKey other = cache.key({1, 0, 0, 0.0f, "", "y"});
  const pd::MeasureValue value{0, "", 1.5f, 0.75f, 0.25f, {0.1f, -0.25f, 1.4f, 0.75f}, {}};
  const pd::MeasureInput x{1, 0, 0, 0.0f, "", "x"};
  const pd::MeasureInput y{1, 0, 0, 0.0f, "", "y"};
  EXPECT_FALSE(cache.load(key, x));
  cache.store(key, value);
  EXPECT_EQ(cache.load(key, x), value);
  EXPECT_EQ(count_files(dir.path(), true), 0u);
  EXPECT_EQ(count_files(dir.path(), false), 1u);

  // An entry stored under another key's name is a miss, and so is a torn one.
  fs::create_directories(cache.path_of(other).parent_path());
  fs::copy_file(cache.path_of(key), cache.path_of(other));
  EXPECT_FALSE(cache.load(other, y));
  const auto size = fs::file_size(cache.path_of(key));
  fs::resize_file(cache.path_of(key), size - 3);
  EXPECT_FALSE(cache.load(key, x));
  // Storing again replaces it.
  cache.store(key, value);
  EXPECT_EQ(cache.load(key, x), value);
}

TEST(Measure, AnswersThroughTheLibraryAndThenFromTheCache) {
  TempDir dir;
  pd::JobRegistry r;
  pd::register_builtin_jobs(r, false);
  const pd::Roots roots{"/", dir.path(), "", ""};
  const std::vector<Item> items = {
      {wire::MeasureKind::Math, R"(\frac{a}{b} + x^2)"},
      {wire::MeasureKind::Text, "Hello"},
      {wire::MeasureKind::Text, "bad wrap", -1.0f},
      {static_cast<wire::MeasureKind>(0), "not a kind"},
  };
  const auto first = run_measure(r, roots, measure_payload(items));
  ASSERT_EQ(first.size(), 4u);

  const std::vector<pd::MeasureInput> direct_in = {
      {PLD_TS_MATH, 0, 0, 0.0f, "", items[0].source},
      {PLD_TS_TEXT, 0, 0, 0.0f, "", items[1].source},
      {PLD_TS_TEXT, 0, 0, -1.0f, "", items[2].source},
  };
  const auto direct = pd::measure_uncached(direct_in);
  EXPECT_EQ(first[0], direct[0]);
  EXPECT_EQ(first[1], direct[1]);
  EXPECT_EQ(first[2], direct[2]);
  EXPECT_EQ(first[0].status, PLD_TS_OK);
  EXPECT_GT(first[0].width, 1.0f);
  EXPECT_GT(first[0].height, 0.5f);
  EXPECT_GT(first[0].depth, 0.2f);  // the fraction's denominator
  EXPECT_EQ(first[1].status, PLD_TS_OK);
  EXPECT_EQ(first[2].status, PLD_TS_ERR_INVALID);
  EXPECT_EQ(first[3].status, PLD_TS_ERR_INVALID);
  EXPECT_EQ(count_files(dir.path() / "typeset", false), 3u);  // the bad kind is not cached
  EXPECT_EQ(count_files(dir.path() / "typeset", true), 0u);

  // The second answer comes from the cache: an entry rewritten under the same key is
  // what the job returns.
  const pd::TypesetCache cache(dir.path() / "typeset", kBuild);
  const pd::CacheKey key = cache.key(direct_in[0]);
  pd::MeasureValue planted = direct[0];
  planted.width = 123.0f;
  cache.store(key, planted);
  const auto second = run_measure(r, roots, measure_payload(items));
  EXPECT_EQ(second[0], planted);
  EXPECT_EQ(second[1], first[1]);
}

TEST(Measure, NeedsACacheRoot) {
  pd::JobRegistry r;
  pd::register_builtin_jobs(r, false);
  const pd::Roots roots{};
  const auto payload = measure_payload({{wire::MeasureKind::Math, "x"}});
  EXPECT_THROW(r.find("measure")->run(pd::JobRequest{"measure", roots, payload, {}, kBuild}), pd::JobError);
}

// ------------------------------------------------------------------- structure (K3.g)

TEST(MeasureStructure, AnItemWithoutTheFlagKeepsItsKeyAndItsBytes) {
  // The key without the flag is the derivation it had before the flag existed.
  const pd::TypesetCache cache("/nowhere", kBuild);
  const pd::MeasureInput plain{PLD_TS_MATH, 0, 0, 0.0f, "", "x^2"};
  blake3_hasher h;
  blake3_hasher_init(&h);
  auto put_u32 = [&](std::uint32_t v) {
    const std::uint8_t b[4] = {std::uint8_t(v), std::uint8_t(v >> 8), std::uint8_t(v >> 16), std::uint8_t(v >> 24)};
    blake3_hasher_update(&h, b, 4);
  };
  auto put_bytes = [&](std::string_view s) {
    put_u32(static_cast<std::uint32_t>(s.size()));
    blake3_hasher_update(&h, s.data(), s.size());
  };
  put_bytes("palladion.typeset-cache/1");
  put_bytes(kBuild);
  for (std::uint32_t v : {PLD_TS_MATH, 0u, 0u, 0u}) put_u32(v);
  put_bytes("");
  put_bytes("x^2");
  pd::CacheKey before;
  blake3_hasher_finalize(&h, before.data(), before.size());
  EXPECT_EQ(cache.key(plain), before);
  pd::MeasureInput structured = plain;
  structured.structure = true;
  EXPECT_NE(cache.key(structured), before);

  // A reply without the flag is the same bytes whether or not the same item was asked
  // with the flag first (the structured miss stores both entries, and the plain one is
  // what a plain miss stores), and holds no structure field.
  TempDir a, b;
  pd::JobRegistry r;
  pd::register_builtin_jobs(r, false);
  const std::vector<Item> items = {{wire::MeasureKind::Math, R"(\frac{a}{b} + x^2)"}, {wire::MeasureKind::Text, "Hi"}};
  std::vector<Item> flagged = items;
  for (Item& it : flagged) it.structure = true;
  const pd::Roots ra{"/", a.path(), "", ""}, rb{"/", b.path(), "", ""};
  const pd::Bytes fresh = run_measure_bytes(r, ra, measure_payload(items));
  EXPECT_EQ(count_files(a.path() / "typeset", false), 2u);
  run_measure(r, rb, measure_payload(flagged));
  EXPECT_EQ(count_files(b.path() / "typeset", false), 4u);  // both kinds of entry
  const pd::Bytes after = run_measure_bytes(r, rb, measure_payload(items));
  EXPECT_EQ(after, fresh);
  EXPECT_EQ(run_measure_bytes(r, ra, measure_payload(items)), fresh);  // and from its own cache
  const auto* reply = flatbuffers::GetRoot<wire::MeasureReply>(fresh.data());
  for (const wire::MeasureResult* m : *reply->results()) {
    EXPECT_EQ(m->structure(), nullptr);
  }
}

TEST(MeasureStructure, CarriesTheLibrarysNodesAndEveryItemInItsOrder) {
  TempDir dir;
  pd::JobRegistry r;
  pd::register_builtin_jobs(r, false);
  const pd::Roots roots{"/", dir.path(), "", ""};
  const std::string src = R"(\frac{a}{b} + \left( x_i^2 \right) + {}' + \sqrt{y})";
  const pd::MeasureValue v = measure_one(r, roots, wire::MeasureKind::Math, src);
  const Direct d = typeset_directly(PLD_TS_MATH, src);
  const pd::MeasureStructure& st = *v.structure;

  // The node table, unchanged: parent, range and kind of every node in order.
  ASSERT_EQ(st.nodes.size(), d.content->syntax_count);
  for (std::size_t i = 0; i < st.nodes.size(); ++i) {
    const PldTsSyntaxNode& n = d.content->syntax[i];
    EXPECT_EQ(st.nodes[i].parent(), n.parent);
    EXPECT_EQ(st.nodes[i].source_start(), n.source_start);
    EXPECT_EQ(st.nodes[i].source_end(), n.source_end);
    EXPECT_EQ(st.kinds.at(st.nodes[i].kind()), std::string_view(n.kind.ptr, n.kind.len));
  }
  // Each kind once.
  EXPECT_EQ(std::set<std::string>(st.kinds.begin(), st.kinds.end()).size(), st.kinds.size());
  // Parents first, and the children of a node in written order.
  ASSERT_FALSE(st.nodes.empty());
  EXPECT_EQ(st.nodes[0].parent(), PLD_TS_NONE);
  std::map<std::uint32_t, std::uint32_t> last_start;  // parent -> start of its previous child with a range
  for (std::size_t i = 1; i < st.nodes.size(); ++i) {
    EXPECT_LT(st.nodes[i].parent(), i);
    if (st.nodes[i].source_start() == PLD_TS_NONE) continue;
    auto [it, fresh] = last_start.try_emplace(st.nodes[i].parent(), st.nodes[i].source_start());
    if (!fresh) {
      EXPECT_LE(it->second, st.nodes[i].source_start()) << "node " << i;
      it->second = st.nodes[i].source_start();
    }
  }

  // Every item, in the library's order, its values bit for bit.
  ASSERT_EQ(st.items.size(), d.content->item_count);
  bool saw_rule = false;
  int rectangles = 0;
  for (std::size_t i = 0; i < st.items.size(); ++i) {
    const PldTsItem& li = d.content->items[i];
    const wire::MeasuredItem& it = st.items[i];
    EXPECT_EQ(it.node(), li.node) << i;
    EXPECT_EQ(it.source_start(), li.source_start) << i;
    EXPECT_EQ(it.source_end(), li.source_end) << i;
    EXPECT_EQ(std::bit_cast<std::uint32_t>(it.x()), std::bit_cast<std::uint32_t>(li.transform[4])) << i;
    EXPECT_EQ(std::bit_cast<std::uint32_t>(it.y()), std::bit_cast<std::uint32_t>(li.transform[5])) << i;
    EXPECT_EQ(it.rule(), (li.flags & PLD_TS_ITEM_RULE) != 0) << i;
    const bool drawn = !std::isnan(li.ink[0]);
    EXPECT_EQ(it.inked(), drawn) << i;
    const float want[4] = {drawn ? li.ink[0] : 0.0f, drawn ? li.ink[1] : 0.0f, drawn ? li.ink[2] : 0.0f,
                           drawn ? li.ink[3] : 0.0f};
    const float got[4] = {it.ink().x0(), it.ink().y0(), it.ink().x1(), it.ink().y1()};
    EXPECT_EQ(std::memcmp(want, got, sizeof want), 0) << "item " << i << "'s ink, bit for bit";
    EXPECT_NE(sig_of(it), Sig{}) << "item " << i << " has no signature";
    // The flag is the one function's verdict on the bytes the signature hashes.
    EXPECT_EQ(it.rectangle(), pd::outline_is_rectangle(pd::item_outline(*d.arena, li))) << i;
    saw_rule = saw_rule || it.rule();
    rectangles += it.rectangle();
  }
  EXPECT_TRUE(saw_rule);  // the fraction bar and the radical's bar
  EXPECT_EQ(rectangles, 2);  // the same two: every glyph here has curves
}

TEST(MeasureStructure, TextHasNoNodesAndAnItemPerCharacter) {
  TempDir dir;
  pd::JobRegistry r;
  pd::register_builtin_jobs(r, false);
  const pd::Roots roots{"/", dir.path(), "", ""};
  const pd::MeasureValue v = measure_one(r, roots, wire::MeasureKind::Text, "Hello world");
  EXPECT_TRUE(v.structure->nodes.empty());
  EXPECT_TRUE(v.structure->kinds.empty());
  const Direct d = typeset_directly(PLD_TS_TEXT, "Hello world");
  ASSERT_EQ(v.structure->items.size(), d.content->item_count);
  for (const auto& it : v.structure->items) {
    EXPECT_EQ(it.node(), PLD_TS_NONE);
    EXPECT_EQ(it.source_end(), it.source_start() + 1);  // one byte, one character
  }
  // The two l's of "Hello" and the l of "world" share a signature; H and e do not.
  const auto ls = sigs_of_text(v, "Hello world", "l");
  ASSERT_EQ(ls.size(), 3u);
  EXPECT_EQ(ls[0], ls[1]);
  EXPECT_EQ(ls[0], ls[2]);
  EXPECT_NE(sigs_of_text(v, "Hello world", "H").at(0), sigs_of_text(v, "Hello world", "e").at(0));
}

TEST(MeasureStructure, ASignatureIsFreeOfSizeAndPlace) {
  TempDir dir;
  pd::JobRegistry r;
  pd::register_builtin_jobs(r, false);
  const pd::Roots roots{"/", dir.path(), "", ""};
  // Two places in one equation, and a second equation.
  const std::string one = "x + y + x";
  const std::string two = R"(\frac{1}{x})";
  const auto v1 = measure_one(r, roots, wire::MeasureKind::Math, one);
  const auto v2 = measure_one(r, roots, wire::MeasureKind::Math, two);
  const auto xs = sigs_of_text(v1, one, "x");
  ASSERT_EQ(xs.size(), 2u);
  EXPECT_EQ(xs[0], xs[1]);
  EXPECT_EQ(sigs_of_text(v2, two, "x").at(0), xs[0]);
  EXPECT_NE(sigs_of_text(v1, one, "y").at(0), xs[0]);  // another letter
  // Two sizes of one font: cmr12's k at \large (12pt) and, in the superscript, at \Large
  // (14.4pt) keeps its glyph (a math letter in a script takes the script-style alternate, and
  // a text run there LaTeX's cmr7, each another glyph: the wire's comment says so).
  const std::string sized = R"(\text{\large k}^{\text{\Large k}})";
  const auto vs = measure_one(r, roots, wire::MeasureKind::Math, sized);
  ASSERT_EQ(vs.structure->items.size(), 2u);
  const auto& base = vs.structure->items[0];
  const auto& sup = vs.structure->items[1];
  EXPECT_EQ(sig_of(base), sig_of(sup));
  EXPECT_GT(sup.y(), base.y());  // raised, and larger, but the same signature
  // Across equations: the same text letter alone.
  const auto alone = measure_one(r, roots, wire::MeasureKind::Math, R"(\text{\large k})");
  EXPECT_EQ(sig_of(alone.structure->items.at(0)), sig_of(base));
}

TEST(MeasureStructure, RulesAndAssembliesCarrySignatures) {
  TempDir dir;
  pd::JobRegistry r;
  pd::register_builtin_jobs(r, false);
  const pd::Roots roots{"/", dir.path(), "", ""};
  auto rules = [&](const std::string& src) {
    const auto v = measure_one(r, roots, wire::MeasureKind::Math, src);
    std::vector<wire::MeasuredItem> out;
    for (const auto& it : v.structure->items) {
      if (it.rule()) out.push_back(it);
    }
    return out;
  };
  // Equal bars in two places of one equation, and in a second equation, have one
  // signature; a bar of another length, and the same bar at script size, have another.
  const auto two = rules(R"(\frac{a}{b} + \frac{a}{b})");
  ASSERT_EQ(two.size(), 2u);
  EXPECT_NE(two[0].x(), two[1].x());
  EXPECT_EQ(sig_of(two[0]), sig_of(two[1]));
  const auto again = rules(R"(x + \frac{a}{b})");
  ASSERT_EQ(again.size(), 1u);
  EXPECT_EQ(sig_of(again[0]), sig_of(two[0]));
  const auto longer = rules(R"(\frac{abcd}{b})");
  ASSERT_EQ(longer.size(), 1u);
  EXPECT_NE(sig_of(longer[0]), sig_of(two[0]));
  const auto script = rules(R"(x^{\frac{a}{b}})");
  ASSERT_EQ(script.size(), 1u);
  EXPECT_NE(sig_of(script[0]), sig_of(two[0]));

  // A delimiter taller than the face's largest variant is one glyph assembly, an inked
  // item with a signature of its own.
  const std::string src = R"(\left( \begin{matrix} 1 \\ 2 \\ 3 \\ 4 \\ 5 \\ 6 \\ 7 \\ 8 \end{matrix} \right))";
  const auto v = measure_one(r, roots, wire::MeasureKind::Math, src);
  const auto opens = sigs_of_text(v, src, "(");
  ASSERT_EQ(opens.size(), 1u);
  EXPECT_NE(opens[0], Sig{});
  EXPECT_NE(opens[0], sigs_of_text(v, src, ")").at(0));
}

TEST(MeasureStructure, ARulesOriginIsTheLeftEndOfItsCentreLine) {
  // The header's rule (Drawing): a horizontal rule's origin is its left end, halfway
  // between its ink box's top and bottom. Read from the wire, against the library's box
  // as the same reply carries it.
  TempDir dir;
  pd::JobRegistry r;
  pd::register_builtin_jobs(r, false);
  const pd::Roots roots{"/", dir.path(), "", ""};
  const std::string src = R"(x + \frac{a}{b})";
  const auto v = measure_one(r, roots, wire::MeasureKind::Math, src);
  const Direct d = typeset_directly(PLD_TS_MATH, src);
  std::size_t bars = 0;
  for (std::size_t i = 0; i < v.structure->items.size(); ++i) {
    const auto& it = v.structure->items[i];
    if (!it.rule()) continue;
    ++bars;
    ASSERT_TRUE(it.inked());
    const wire::Ink& k = it.ink();
    EXPECT_EQ(k.x0(), d.content->items[i].ink[0]);
    EXPECT_EQ(k.y1(), d.content->items[i].ink[3]);
    EXPECT_GT(it.x(), 0.5f) << "the bar stands after x +, not at the content's origin";
    EXPECT_NEAR(it.x(), k.x0(), 1e-5);
    EXPECT_NEAR(it.y(), 0.5 * (double(k.y0()) + double(k.y1())), 1e-5);
  }
  EXPECT_EQ(bars, 1u);
}

// The kind names C3's reader compares by value. They are the library parser's and may
// change with Y6's version; a rename fails here. Extend the table as readers depend on
// more names, and keep it to those.
TEST(MeasureStructure, TheKindNamesReadersDependOnAreTheLibrarys) {
  static const char* const kPinned[] = {
      "ItemCurly",       "ItemAttachComponent", "ItemCmd",       "ClauseCommandName", "ItemBegin",
      "ClauseArgument",  "ItemText",            "TokenWord",     "ItemNewLine",       "TokenAmpersand",
      "TokenCaret",      "TokenUnderscore",     "TokenApostrophe",
  };
  TempDir dir;
  pd::JobRegistry r;
  pd::register_builtin_jobs(r, false);
  const pd::Roots roots{"/", dir.path(), "", ""};
  const std::string src =
      R"({a+b} + x_i^2 + f' + \sqrt{y} + \text{word} + \begin{matrix} 1 & 2 \\ 3 & 4 \end{matrix})";
  const auto v = measure_one(r, roots, wire::MeasureKind::Math, src);
  const std::set<std::string> kinds(v.structure->kinds.begin(), v.structure->kinds.end());
  for (const char* name : kPinned) EXPECT_TRUE(kinds.contains(name)) << name << " is not a kind of " << src;
}

TEST(MeasureStructure, ACachedStructureIsCheckedBeforeUse) {
  TempDir dir;
  pd::JobRegistry r;
  pd::register_builtin_jobs(r, false);
  const pd::Roots roots{"/", dir.path(), "", ""};
  const std::string src = "a + b";
  const auto first = measure_one(r, roots, wire::MeasureKind::Math, src);
  const pd::TypesetCache cache(dir.path() / "typeset", kBuild);
  pd::MeasureInput in{PLD_TS_MATH, 0, 0, 0.0f, "", src, true};
  const pd::CacheKey key = cache.key(in);
  EXPECT_EQ(cache.load(key, in), first);
  pd::MeasureInput plain = in;
  plain.structure = false;
  EXPECT_FALSE(cache.load(key, plain));  // an entry with a structure answers no plain item

  // Each malformation is refused by check_value, and a planted one is a miss that the
  // job measures again.
  auto broken = [&](auto edit) {
    pd::MeasureValue v = first;
    edit(*v.structure);
    return pd::check_value(in, v);
  };
  auto item = [](const wire::MeasuredItem& it, std::uint32_t node, std::uint32_t s, std::uint32_t e, bool inked,
                 wire::Ink ink) {
    return wire::MeasuredItem(node, s, e, it.x(), it.y(), it.rule(), it.rectangle(), inked, ink,
                              flatbuffers::span<const std::uint8_t, 32>(it.signature()->data(), 32), it.line());
  };
  EXPECT_EQ(pd::check_value(in, first), "");
  EXPECT_NE(broken([](auto& st) { st.nodes[1] = wire::SyntaxNode(5, 0, 1, 0); }), "");          // a later parent
  EXPECT_NE(broken([](auto& st) { st.nodes[0] = wire::SyntaxNode(0, 0, 5, 0); }), "");          // a root with a parent
  EXPECT_NE(broken([](auto& st) { st.nodes[1] = wire::SyntaxNode(0, 0, 1, 99); }), "");         // no such kind
  EXPECT_NE(broken([](auto& st) { st.nodes[1] = wire::SyntaxNode(0, 0, 6, 0); }), "");          // past the source
  EXPECT_NE(broken([](auto& st) { st.nodes[1] = wire::SyntaxNode(0, PLD_TS_NONE, 1, 0); }), "");  // half unknown
  EXPECT_NE(broken([&](auto& st) { st.items[0] = item(st.items[0], 999, 0, 1, true, {}); }), "");  // no such node
  EXPECT_NE(broken([&](auto& st) { st.items[0] = item(st.items[0], 1, 2, 1, true, {}); }), "");    // reversed range
  EXPECT_NE(broken([&](auto& st) { st.items[0] = item(st.items[0], 1, 0, 1, false, wire::Ink(0, 0, 1, 1)); }), "");
  EXPECT_NE(broken([&](auto& st) { st.items[0] = item(st.items[0], 1, 0, 1, true, wire::Ink(1, 0, 0, 1)); }), "");
  EXPECT_NE(broken([&](auto& st) {  // a rectangle with no ink
    const wire::MeasuredItem& it = st.items[0];
    st.items[0] = wire::MeasuredItem(it.node(), it.source_start(), it.source_end(), it.x(), it.y(), it.rule(), true,
                                     false, wire::Ink(), flatbuffers::span<const std::uint8_t, 32>(it.signature()->data(), 32),
                                     it.line());
  }), "");
  EXPECT_NE(broken([&](auto& st) {
    st.items[0] = item(st.items[0], 1, 0, 1, true, wire::Ink(0, 0, std::numeric_limits<float>::infinity(), 1));
  }), "");
  pd::MeasureValue none = first;
  none.structure.reset();
  EXPECT_NE(pd::check_value(in, none), "");
  EXPECT_EQ(pd::check_value(plain, none), "");
  pd::MeasureInput text{PLD_TS_TEXT, 0, 0, 0.0f, "", src, true};
  EXPECT_NE(pd::check_value(text, first), "");  // nodes in a text result

  // A verified entry whose kind table points many entries at one string is a miss,
  // refused before the strings are copied.
  {
    flatbuffers::FlatBufferBuilder fbb;
    const auto name = fbb.CreateString(std::string(64, 'k'));
    const std::vector<flatbuffers::Offset<flatbuffers::String>> many(1000, name);
    const auto kinds = fbb.CreateVector(many);
    const auto st = wire::CreateMeasureStructure(fbb, kinds);
    const auto result = wire::CreateMeasureResult(fbb, 0, fbb.CreateString(""), 0, 0, 0, nullptr, st);
    fbb.Finish(wire::CreateTypesetCacheEntry(fbb, fbb.CreateVector(key.data(), key.size()), result));
    write_file(cache.path_of(key), std::string_view(reinterpret_cast<const char*>(fbb.GetBufferPointer()), fbb.GetSize()));
    ASSERT_TRUE(pd::ipc::verify_root<wire::TypesetCacheEntry>(
        std::span<const std::uint8_t>(fbb.GetBufferPointer(), fbb.GetSize())));
    EXPECT_FALSE(cache.load(key, in));
  }

  pd::MeasureValue planted = first;
  planted.structure->nodes[1] = wire::SyntaxNode(7, 0, 1, 0);
  cache.store(key, planted);
  EXPECT_FALSE(cache.load(key, in));
  EXPECT_EQ(measure_one(r, roots, wire::MeasureKind::Math, src), first);
  EXPECT_EQ(cache.load(key, in), first);  // replaced
}

TEST(MeasureStructure, AFailedItemHasNoStructure) {
  TempDir dir;
  pd::JobRegistry r;
  pd::register_builtin_jobs(r, false);
  const pd::Roots roots{"/", dir.path(), "", ""};
  const auto v = run_measure(r, roots, measure_payload({{wire::MeasureKind::Text, "bad wrap", -1.0f, true},
                                                        {static_cast<wire::MeasureKind>(9), "no kind", 0, true}}));
  ASSERT_EQ(v.size(), 2u);
  for (const auto& m : v) {
    EXPECT_EQ(m.status, PLD_TS_ERR_INVALID);
    EXPECT_FALSE(m.structure.has_value());
  }
}

TEST(MeasureStructure, AReplyPastTheFrameLimitIsRefusedNamingTheItem) {
  TempDir dir;
  pd::JobRegistry r;
  pd::register_builtin_jobs(r, false);
  const pd::Roots roots{"/", dir.path(), "", ""};
  // 60000 letters: 60000 items of 76 bytes, about 4.6 MB a structure. The first request
  // measures it once; the second asks for it 20 times from the cache, and the reply
  // passes 64 MiB at the 15th (item 14).
  const std::string text(60000, 'a');
  const auto one = measure_one(r, roots, wire::MeasureKind::Text, text);
  ASSERT_EQ(one.structure->items.size(), 60000u);
  const std::vector<Item> many(20, Item{wire::MeasureKind::Text, text, 0, true});
  try {
    run_measure_bytes(r, roots, measure_payload(many));
    ADD_FAILURE() << "no refusal";
  } catch (const pd::JobError& e) {
    EXPECT_NE(std::string(e.what()).find("at request item 14 "), std::string::npos) << e.what();
  }
  // The same items without the structure fit.
  const std::vector<Item> plain(20, Item{wire::MeasureKind::Text, text, 0, false});
  EXPECT_EQ(run_measure(r, roots, measure_payload(plain)).size(), 20u);
  // Items are answered in order: what lies more than a chunk past the refusal is never
  // measured (no entry appears for it).
  std::vector<Item> then = many;
  for (int k = 0; k < 200; ++k) then.push_back({wire::MeasureKind::Math, "y_{" + std::to_string(k) + "}", 0, true});
  const std::size_t before = count_files(dir.path() / "typeset", false);
  EXPECT_THROW(run_measure_bytes(r, roots, measure_payload(then)), pd::JobError);
  EXPECT_EQ(count_files(dir.path() / "typeset", false), before);
  // The reply encoder without the daemon (pld-measure's) refuses at the same item, and a
  // reply it is not told is structured is not held to the budget.
  const std::vector<pd::MeasureValue> values(20, one);
  try {
    pd::encode_reply(values, true);
    ADD_FAILURE() << "no refusal";
  } catch (const pd::JobError& e) {
    EXPECT_NE(std::string(e.what()).find("at request item 14 "), std::string::npos) << e.what();
  }
  EXPECT_GT(pd::encode_reply(std::vector<pd::MeasureValue>(2, one), true).size(), 0u);
}

// ------------------------------------------------------------- Tex paragraphs (K3 2b)

namespace {

// A Tex paragraph straight through the library (PLD_TS_TEX), with its structure.
pd::MeasureValue tex_directly(std::string_view source, std::string_view environment,
                              const std::vector<std::uint32_t>& markers, bool structure) {
  pd::MeasureInput in;
  in.kind = PLD_TS_TEX;
  in.source = source;
  in.environment = environment;
  in.markers = markers;
  in.structure = structure;
  return pd::measure_uncached(std::span(&in, 1))[0];
}

Item tex_item(std::string source, std::vector<std::uint32_t> markers, bool structure,
              std::string environment = "center") {
  Item it;
  it.kind = wire::MeasureKind::TexParagraph;
  it.source = std::move(source);
  it.structure = structure;
  it.environment = std::move(environment);
  it.markers = std::move(markers);
  return it;
}

}  // namespace

TEST(MeasureKind, EachWireKindIsMeasuredAsItsLibraryKindByTable) {
  EXPECT_EQ(pd::library_kind(wire::MeasureKind::Math), PLD_TS_MATH);
  EXPECT_EQ(pd::library_kind(wire::MeasureKind::Text), PLD_TS_TEXT);
  // The wire's 3 is the library's 4: a cast would send the paragraph as a layout tree.
  EXPECT_EQ(static_cast<std::uint32_t>(wire::MeasureKind::TexParagraph), PLD_TS_LAYOUT);
  EXPECT_EQ(pd::library_kind(wire::MeasureKind::TexParagraph), PLD_TS_TEX);
  for (const std::uint8_t k : {0, 4, 5, 255}) EXPECT_FALSE(pd::library_kind(static_cast<wire::MeasureKind>(k))) << int(k);

  // Through the job: a paragraph is answered as PLD_TS_TEX answers it, each item with its line;
  // a math item's lines are the library's none.
  TempDir dir;
  pd::JobRegistry r;
  pd::register_builtin_jobs(r, false);
  const pd::Roots roots{"/", dir.path(), "", ""};
  const std::string source = R"(Swap rows $\Rightarrow$ the sign flips)";
  const auto got = run_measure(r, roots, measure_payload({tex_item(source, {}, true), {wire::MeasureKind::Math, "x", 0, true}}));
  ASSERT_EQ(got.size(), 2u);
  ASSERT_EQ(got[0].status, PLD_TS_OK) << got[0].message;
  EXPECT_EQ(got[0], tex_directly(source, "center", {}, true));
  ASSERT_FALSE(got[0].structure->items.empty());
  for (const auto& it : got[0].structure->items) EXPECT_EQ(it.line(), 0u);
  EXPECT_EQ(got[0].structure->kinds.front(), "TexParagraph");
  for (const auto& it : got[1].structure->items) EXPECT_EQ(it.line(), PLD_TS_NONE);

  // An unknown wire kind never reaches the library and is refused by its number.
  const auto refused = run_measure(r, roots, measure_payload({{static_cast<wire::MeasureKind>(7), "x"}}));
  ASSERT_EQ(refused.size(), 1u);
  EXPECT_EQ(refused[0].status, PLD_TS_ERR_INVALID);
  EXPECT_NE(refused[0].message.find("not wire kind 7"), std::string::npos) << refused[0].message;
  // Every kind the table lists is taken.
  for (const wire::MeasureKind k : {wire::MeasureKind::Math, wire::MeasureKind::Text, wire::MeasureKind::TexParagraph}) {
    pd::MeasureInput in;
    in.kind = *pd::library_kind(k);
    EXPECT_FALSE(pd::refused_kind(in));
  }
}

TEST(MeasureKind, AMathOrTextItemReadsNoParagraphField) {
  // The paragraph's fields are unread for the other kinds: the same key and the same answer.
  TempDir a, b;
  pd::JobRegistry r;
  pd::register_builtin_jobs(r, false);
  Item math{wire::MeasureKind::Math, R"(\frac{a}{b})", 0, true};
  Item marked = math;
  marked.environment = "center";
  marked.markers = {1, 3};
  const pd::Roots ra{"/", a.path(), "", ""}, rb{"/", b.path(), "", ""};
  EXPECT_EQ(run_measure_bytes(r, ra, measure_payload({math})), run_measure_bytes(r, rb, measure_payload({marked})));
  const pd::Bytes payload = measure_payload({marked});
  const auto* m = flatbuffers::GetRoot<wire::MeasureRequest>(payload.data());
  const pd::MeasureInput in = pd::measure_input(*m->items()->Get(0));
  EXPECT_TRUE(in.environment.empty());
  EXPECT_TRUE(in.markers.empty());
}

TEST(TypesetCache, ATexParagraphIsKeyedByItsSourceEnvironmentAndMarkers) {
  const pd::TypesetCache cache("/nowhere", kBuild);
  const std::vector<std::uint32_t> one{1}, two{1, 2}, none;
  pd::MeasureInput base;
  base.kind = PLD_TS_TEX;
  base.source = "fi";
  base.environment = "center";
  const pd::CacheKey k = cache.key(base);
  auto key_with = [&](auto edit) {
    pd::MeasureInput in = base;
    edit(in);
    return cache.key(in);
  };
  EXPECT_NE(key_with([&](auto& in) { in.markers = one; }), k);
  EXPECT_NE(key_with([&](auto& in) { in.markers = one; }), key_with([&](auto& in) { in.markers = two; }));
  EXPECT_NE(key_with([](auto& in) { in.source = "fl"; }), k);
  EXPECT_NE(key_with([](auto& in) { in.environment = ""; }), k);
  EXPECT_NE(key_with([](auto& in) { in.structure = true; }), k);
  EXPECT_NE(key_with([&](auto& in) { in.structure = true; in.markers = one; }),
            key_with([&](auto& in) { in.markers = one; }));
  EXPECT_NE(pd::TypesetCache("/nowhere", std::string(64, 'b')).key(base), k);
  EXPECT_NE(key_with([](auto& in) { in.kind = PLD_TS_MATH; }), k);
  // Fields the paragraph does not read do not split its entries.
  EXPECT_EQ(key_with([](auto& in) { in.font = "Palladion Text"; in.weight = 700; in.flags = 1; in.wrap_width = 3; }), k);
  // Length-delimited: a byte moved between source and environment changes the key.
  EXPECT_NE(key_with([](auto& in) { in.source = "fic"; in.environment = "enter"; }), k);
}

TEST(TexParagraphCache, AMarkerSeparatesTheAnswersColdAndWarmInBothOrders) {
  // Tex("fi") and Tex("f", "i"): one source, a marker between f and i in the second, which stops
  // the ligature. A key that dropped the markers would answer one with the other's glyphs.
  const std::string source = "fi";
  const std::vector<std::uint32_t> unmarked, marked{1};
  const pd::MeasureValue lig = tex_directly(source, "center", unmarked, true);
  const pd::MeasureValue split = tex_directly(source, "center", marked, true);
  ASSERT_EQ(lig.status, PLD_TS_OK) << lig.message;
  ASSERT_EQ(split.status, PLD_TS_OK) << split.message;
  EXPECT_EQ(lig.structure->items.size(), 1u) << "the fi ligature";
  EXPECT_EQ(split.structure->items.size(), 2u) << "f and i apart";
  const pd::MeasureValue lig_plain = tex_directly(source, "center", unmarked, false);
  const pd::MeasureValue split_plain = tex_directly(source, "center", marked, false);
  EXPECT_NE(lig_plain.width, split_plain.width) << "no kern or ligature across a marker changes the width";

  pd::JobRegistry r;
  pd::register_builtin_jobs(r, false);
  for (const bool lig_first : {true, false}) {
    for (const bool structured_first : {true, false}) {
      SCOPED_TRACE(std::string(lig_first ? "fi first" : "f|i first") + (structured_first ? ", structured first" : ", plain first"));
      TempDir dir;
      const pd::Roots roots{"/", dir.path(), "", ""};
      const std::vector<std::uint32_t>& first = lig_first ? unmarked : marked;
      const std::vector<std::uint32_t>& second = lig_first ? marked : unmarked;
      auto want = [&](const std::vector<std::uint32_t>& m, bool structure) -> const pd::MeasureValue& {
        return m.empty() ? (structure ? lig : lig_plain) : (structure ? split : split_plain);
      };
      // Cold: the first of the pair, each kind of answer, then the second; warm: all four again,
      // in the other order. Each answer is its own, whatever was stored before it.
      std::vector<std::pair<const std::vector<std::uint32_t>*, bool>> asks;
      for (const auto* m : {&first, &second})
        for (const bool s : {structured_first, !structured_first}) asks.emplace_back(m, s);
      for (int pass = 0; pass < 2; ++pass) {
        for (const auto& [m, structure] : asks) {
          const auto got = run_measure(r, roots, measure_payload({tex_item(source, *m, structure)}));
          ASSERT_EQ(got.size(), 1u);
          EXPECT_EQ(got[0], want(*m, structure)) << "pass " << pass << ", markers " << m->size()
                                                 << (structure ? ", structured" : ", plain");
        }
        std::reverse(asks.begin(), asks.end());
      }
      // Four entries: plain and structured for each of the pair, none overwritten by another.
      EXPECT_EQ(count_files(dir.path() / "typeset", false), 4u);
      const pd::TypesetCache cache(dir.path() / "typeset", kBuild);
      for (const auto* m : {&unmarked, &marked})
        for (const bool s : {false, true}) {
          pd::MeasureInput in;
          in.kind = PLD_TS_TEX;
          in.source = source;
          in.environment = "center";
          in.markers = *m;
          in.structure = s;
          EXPECT_EQ(cache.load(cache.key(in), in), want(*m, s));
        }
    }
  }
}

TEST(MeasureStructure, ATexParagraphsItemsCarryTheirLinesInDisplayOrder) {
  // A forced break: two lines, every item of the second after every item of the first.
  const std::string source = R"(one $x$\\ two)";
  const pd::MeasureValue v = tex_directly(source, "center", {}, true);
  ASSERT_EQ(v.status, PLD_TS_OK) << v.message;
  std::set<std::uint32_t> lines;
  for (std::size_t i = 0; i < v.structure->items.size(); ++i) {
    lines.insert(v.structure->items[i].line());
    if (i) EXPECT_LE(v.structure->items[i - 1].line(), v.structure->items[i].line());
  }
  EXPECT_EQ(lines, (std::set<std::uint32_t>{0, 1}));

  // A cached entry whose lines break the order, or that a paragraph's items lack, is refused.
  pd::MeasureInput in;
  in.kind = PLD_TS_TEX;
  in.source = source;
  in.environment = "center";
  in.structure = true;
  EXPECT_EQ(pd::check_value(in, v), "");
  auto with_line = [&](std::size_t i, std::uint32_t line) {
    pd::MeasureValue w = v;
    const wire::MeasuredItem& it = w.structure->items[i];
    w.structure->items[i] = wire::MeasuredItem(it.node(), it.source_start(), it.source_end(), it.x(), it.y(), it.rule(),
                                               it.rectangle(), it.inked(), it.ink(),
                                               flatbuffers::span<const std::uint8_t, 32>(it.signature()->data(), 32), line);
    return w;
  };
  EXPECT_NE(pd::check_value(in, with_line(0, PLD_TS_NONE)), "");
  EXPECT_NE(pd::check_value(in, with_line(0, 1)), "") << "the first item on the second line, the next on the first";
  pd::MeasureInput math = in;
  math.kind = PLD_TS_MATH;
  pd::MeasureValue m = tex_directly("x", "center", {}, true);
  EXPECT_NE(pd::check_value(math, m), "") << "a line in a math result";
}
