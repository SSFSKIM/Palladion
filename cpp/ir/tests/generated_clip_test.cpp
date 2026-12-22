// Generated video clips (package.fbs GeneratedClip; C3 AD12): the validation stage's refusals,
// each PACKAGE_INVALID naming the clip's index and key; a package with a bound clip and an
// unbound one builds; and `key` and `blob` are inside the package hash (a frame descriptor's
// anchor names the key, and PACKAGE_CHANGED must see either change).
#include <gtest/gtest.h>

#include <array>
#include <fstream>
#include <initializer_list>
#include <limits>
#include <sstream>
#include <stdexcept>
#include <string_view>

#include "palladion/eval/validate.h"
#include "palladion/ir/build.h"
#include "palladion/ir/container.h"
#include "scene_build.h"

namespace et = palladion::eval::test;
namespace ir = palladion::ir;
namespace S = palladion::schema;
using palladion::eval::kFlicksPerSecond;

namespace {

constexpr std::int64_t kF = kFlicksPerSecond / 30;  // Flicks per frame at 30 fps
constexpr std::uint32_t kUnbound = 0xFFFFFFFFu;

void name_blob(et::Package& p, std::uint8_t fill, std::string role) {
  std::array<std::uint8_t, 32> bytes;
  bytes.fill(fill);
  auto b = std::make_unique<S::BlobT>();
  b->digest = std::make_unique<S::BlobDigest>(S::BlobHashAlgorithm::Sha256, flatbuffers::span<const std::uint8_t, 32>(bytes));
  b->size = 1000;
  b->role = std::move(role);
  p.pkg->blobs.push_back(std::move(b));
}

std::unique_ptr<S::ClipFileT> file(std::uint32_t blob, std::int64_t rate = 30, bool sound = false) {
  auto f = std::make_unique<S::ClipFileT>();
  f->blob = blob;
  f->frames = 5 * rate;
  f->rate = std::make_unique<S::Rational>(rate, 1);
  f->width = 1280, f->height = 720;
  f->primaries = 1, f->transfer = 13, f->matrix = 6;
  f->sound = sound;
  return f;
}

void clip(et::Package& p, std::string key, std::uint32_t interval, std::int64_t duration, std::uint32_t blob) {
  auto c = std::make_unique<S::GeneratedClipT>();
  c->key = std::move(key);
  c->interval = interval;
  c->duration = duration;
  if (blob != kUnbound) c->file = file(blob);
  p.pkg->composition->generated.push_back(std::move(c));
}

std::int64_t up(std::int64_t flicks) { return (flicks + kF - 1) / kF * kF; }

// Two 5 s clips (150 frames, exactly) in sequence, the first bound to a "generated-video" blob
// and the second not; and a 2.4 s one beside them, its leaf rounded up to 72 frames.
et::Package scene(std::string first = "shots/intro", std::string second = "shots/outro",
                  std::uint8_t video = 0x11) {
  et::Package p(30);
  name_blob(p, video, "generated-video");
  const std::int64_t five = kFlicksPerSecond * 5, odd = kFlicksPerSecond * 12 / 5 + 1;
  const std::uint32_t a = p.fixed(up(five), "clip"), b = p.fixed(up(five), "clip");
  const std::uint32_t c = p.fixed(up(odd), "clip");
  p.t().root = p.par({p.seq({a, b}), c});
  clip(p, std::move(first), a, five, 0);
  clip(p, std::move(second), b, five, kUnbound);
  clip(p, "shots/aside", c, odd, kUnbound);
  return p;
}

std::string build_messages(et::Package& p) {
  ir::Diagnostics d;
  EXPECT_FALSE(ir::build_package(p.wire(), d));
  EXPECT_TRUE(d.contains("PACKAGE_INVALID")) << et::messages(d);
  return et::messages(d);
}

bool says(const std::string& messages, const std::string& what) {
  return messages.find(what) != std::string::npos;
}

TEST(GeneratedClip, ABoundAndAnUnboundClipBuild) {
  et::Package p = scene();
  ir::Diagnostics d;
  auto built = ir::build_package(p.wire(), d);
  ASSERT_TRUE(built) << et::messages(d);
  auto c = ir::parse_container(built->file, ir::Verify::Full, d);
  ASSERT_TRUE(c) << et::messages(d);
  const auto* g = c->package()->composition()->generated();
  ASSERT_TRUE(g && g->size() == 3);
  EXPECT_EQ(g->Get(0)->key()->str(), "shots/intro");
  ASSERT_TRUE(g->Get(0)->file());
  EXPECT_EQ(g->Get(0)->file()->blob(), 0u);
  EXPECT_EQ(g->Get(0)->first(), kUnbound);
  EXPECT_FALSE(g->Get(1)->file());
}

TEST(GeneratedClip, AKeyOutsideTheIdGrammarIsRefused) {
  for (const char* key : {"", "Shots/intro", "shots//intro", "/intro", "intro/", "_intro", "shots/a b",
                          "shots/intro.json", "shots.json/intro"}) {
    et::Package p = scene(key);
    const std::string m = build_messages(p);
    EXPECT_TRUE(says(m, "generated clip 0 \"" + std::string(key) + "\": its key is not an asset id")) << key << ": " << m;
  }
  et::Package longest = scene(std::string(200, 'a'));
  ir::Diagnostics d;
  EXPECT_TRUE(ir::build_package(longest.wire(), d)) << et::messages(d);
  et::Package too_long = scene(std::string(201, 'a'));
  EXPECT_TRUE(says(build_messages(too_long), "its key is not an asset id"));
  for (const char* key : {"a", "0", "shots/intro-2.mp4_v", "a/b/c", "x.jsonl"}) EXPECT_TRUE(palladion::eval::is_asset_id(key)) << key;
}

// The shared vectors of C6's id grammar (tests/data/asset_ids.txt, whose header gives the format;
// the materializer's tests hold its own copy to the same file).
struct IdVector {
  bool accept = false;
  std::string id, reason;
  int line = 0;
};

// The file's id field decoded: "\\\\" is a backslash, "\\x" and exactly two lowercase hex digits one byte,
// any other byte itself. Throws, naming `line`, on any other backslash sequence.
// A lowercase hex digit's value, else -1.
int hex_digit(char c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1; }

std::string unescape_id(const std::string& f, int line) {
  std::string id;
  for (std::size_t i = 0; i < f.size(); ++i) {
    if (f[i] != '\\') {
      id += f[i];
    } else if (i + 1 < f.size() && f[i + 1] == '\\') {
      id += '\\';
      ++i;
    } else if (i + 3 < f.size() && f[i + 1] == 'x' && hex_digit(f[i + 2]) >= 0 && hex_digit(f[i + 3]) >= 0) {
      id += char(hex_digit(f[i + 2]) * 16 + hex_digit(f[i + 3]));
      i += 3;
    } else {
      throw std::runtime_error("asset_ids.txt line " + std::to_string(line) + ": a backslash not followed by \\\\ or \\xHH");
    }
  }
  return id;
}

// Whether `s` is UTF-8 as a strict decoder (Python's) takes it: no overlong form, no surrogate,
// nothing above U+10FFFF, no truncated sequence.
bool valid_utf8(std::string_view s) {
  for (std::size_t i = 0; i < s.size();) {
    const unsigned char b = s[i];
    int more = 0;
    unsigned char lo = 0x80, hi = 0xBF;  // the bounds of the first continuation byte
    if (b < 0x80) {
      more = 0;
    } else if (b >= 0xC2 && b <= 0xDF) {
      more = 1;
    } else if (b >= 0xE0 && b <= 0xEF) {
      more = 2;
      if (b == 0xE0) lo = 0xA0;
      if (b == 0xED) hi = 0x9F;
    } else if (b >= 0xF0 && b <= 0xF4) {
      more = 3;
      if (b == 0xF0) lo = 0x90;
      if (b == 0xF4) hi = 0x8F;
    } else {
      return false;
    }
    if (more > static_cast<int>(s.size() - i - 1)) return false;  // truncated
    for (int k = 1; k <= more; ++k) {
      const unsigned char c = s[i + k];
      if (c < (k == 1 ? lo : 0x80) || c > (k == 1 ? hi : 0xBF)) return false;
    }
    i += 1 + more;
  }
  return true;
}

// The vectors of the file's text. Throws, naming the line, on a malformed line, and when there are none.
std::vector<IdVector> parse_id_vectors(std::istream& in) {
  std::vector<IdVector> out;
  std::string line;
  for (int n = 1; std::getline(in, line); ++n) {
    // The file's contract, checked on every physical line, comments included.
    for (const char c : line) {
      if (static_cast<unsigned char>(c) >= 0x80)
        throw std::runtime_error("asset_ids.txt line " + std::to_string(n) + ": not ASCII");
      if (c == '\r')
        throw std::runtime_error("asset_ids.txt line " + std::to_string(n) + ": a carriage return (lines end in LF alone)");
    }
    if (line.empty() || line[0] == '#') continue;
    std::vector<std::string> fields;
    std::size_t from = 0;
    for (std::size_t tab; (tab = line.find('\t', from)) != std::string::npos; from = tab + 1)
      fields.push_back(line.substr(from, tab - from));
    fields.push_back(line.substr(from));
    IdVector v;
    v.line = n;
    v.accept = fields[0] == "accept";
    if (!(v.accept ? fields.size() == 2 : fields[0] == "refuse" && fields.size() == 3))
      throw std::runtime_error("asset_ids.txt line " + std::to_string(n) + ": not accept<TAB>id or refuse<TAB>id<TAB>reason");
    v.id = unescape_id(fields[1], n);
    if (!valid_utf8(v.id))
      throw std::runtime_error("asset_ids.txt line " + std::to_string(n) + ": the unescaped id is not valid UTF-8");
    if (!v.accept) v.reason = fields[2];
    out.push_back(std::move(v));
  }
  if (out.empty()) throw std::runtime_error("asset_ids.txt holds no vectors");
  return out;
}

std::vector<IdVector> id_vectors() {
  std::ifstream in(PALLADION_ASSET_ID_VECTORS, std::ios::binary);
  if (!in) throw std::runtime_error(std::string("cannot read ") + PALLADION_ASSET_ID_VECTORS);
  return parse_id_vectors(in);
}

TEST(GeneratedClip, TheIdGrammarHoldsToTheSharedVectors) {
  const std::vector<IdVector> vectors = id_vectors();
  EXPECT_GE(vectors.size(), 60u);
  for (const IdVector& v : vectors)
    EXPECT_EQ(palladion::eval::is_asset_id(v.id), v.accept)
        << "asset_ids.txt line " << v.line << (v.accept ? ": accepted" : ": refused, " + v.reason);
}

// The reader's escapes are the materializer test's: a backslash, or \x and exactly two lowercase hex
// digits; anything else fails at its line, as does a file of no vectors.
TEST(GeneratedClip, TheVectorReaderTakesOnlyItsOwnEscapes) {
  EXPECT_EQ(unescape_id("a\\\\b\\x0a\\xc3\\xa9", 1), "a\\b\n\xc3\xa9");
  for (const char* bad : {"a\\x0g", "a\\x0", "a\\x", "a\\x0A", "a\\xA0", "a\\q", "a\\", "a\\x-1", "a\\x 1", "a\\x+1"}) {
    std::istringstream in(std::string("# header\naccept\ta\n\nrefuse\t") + bad + "\twhy\n");
    try {
      parse_id_vectors(in);
      ADD_FAILURE() << bad << " was read";
    } catch (const std::exception& e) {
      EXPECT_NE(std::string(e.what()).find("line 4"), std::string::npos) << bad << ": " << e.what();
    }
  }
  for (const char* none : {"", "# only a comment\n\n"}) {
    std::istringstream in(none);
    EXPECT_THROW(parse_id_vectors(in), std::runtime_error) << "no vectors";
  }
}

// The fixture's contract, failing at the named line: the file is ASCII (comments included), its lines
// end in LF alone, and every unescaped id is valid UTF-8 (as Python's strict decoder takes it). The
// materializer test feeds the same rows.
TEST(GeneratedClip, TheVectorReaderHoldsTheFilesContract) {
  struct Case {
    const char* text;
    int line;
    const char* what;
  };
  for (const Case& c : std::initializer_list<Case>{
      {"# header\naccept\ta\n\nrefuse\t\\xff\twhy\n", 4, "UTF-8"},
      {"# header\naccept\ta\n\nrefuse\ta\\xc3\twhy\n", 4, "UTF-8"},
      {"# header\naccept\ta\n\nrefuse\t\\xc0\\x80\twhy\n", 4, "UTF-8"},
      {"# header\naccept\ta\n\nrefuse\t\\xed\\xa0\\x80\twhy\n", 4, "UTF-8"},
      {"# header\naccept\ta\n\nrefuse\t\\xf4\\x90\\x80\\x80\twhy\n", 4, "UTF-8"},
      {"# header\r\naccept\ta\n", 1, "carriage return"},
      {"# header\naccept\ta\r\n", 2, "carriage return"},
      {"# header\n\r\naccept\ta\n", 2, "carriage return"},
      {"# caf\xe9" "\naccept\ta\n", 1, "ASCII"},
      {"# header\naccept\ta\n\nrefuse\tb\twhy \xe9" "\n", 4, "ASCII"},
       }) {
    std::istringstream in{std::string(c.text)};
    try {
      parse_id_vectors(in);
      ADD_FAILURE() << c.text << " was read";
    } catch (const std::exception& e) {
      const std::string m = e.what();
      EXPECT_TRUE(m.find("line " + std::to_string(c.line) + ":") != std::string::npos && m.find(c.what) != std::string::npos)
          << c.text << ": " << m;
    }
  }
}

TEST(GeneratedClip, ADuplicateKeyIsRefused) {
  et::Package p = scene("shots/same", "shots/same");
  EXPECT_TRUE(says(build_messages(p), "generated clip 1 \"shots/same\": its key is another generated clip's"));
}

TEST(GeneratedClip, AnIntervalOutOfRangeOrNotUnderTheRootIsRefused) {
  {
    et::Package p = scene();
    p.pkg->composition->generated[1]->interval = 999;
    EXPECT_TRUE(says(build_messages(p), "generated clip 1 \"shots/outro\": its interval 999 is not an interval under "
                                        "the timing's root"));
  }
  {
    et::Package p = scene();
    const std::uint32_t stray = p.fixed(up(kFlicksPerSecond * 5), "not under the root");
    p.pkg->composition->generated[0]->interval = stray;
    EXPECT_TRUE(says(build_messages(p), "generated clip 0 \"shots/intro\": its interval " + std::to_string(stray) +
                                            " is not an interval under the timing's root"));
  }
}

TEST(GeneratedClip, AnIntervalThatIsNotALeafIsRefused) {
  et::Package p = scene();
  p.pkg->composition->generated[0]->interval = p.t().root;  // the Parallel group
  EXPECT_TRUE(says(build_messages(p), "generated clip 0 \"shots/intro\": its interval is not a leaf"));
}

TEST(GeneratedClip, ALeafNotFixedAtTheDurationRoundedUpIsRefused) {
  {
    et::Package p = scene();
    p.pkg->composition->generated[0]->duration += 1;  // now rounds up to 151 frames
    EXPECT_TRUE(says(build_messages(p), "generated clip 0 \"shots/intro\": its interval's min, preferred and max "
                                        "must all be its duration rounded up to the frame grid (" +
                                            std::to_string(151 * kF) + " Flicks)"));
  }
  for (int bound = 0; bound < 3; ++bound) {  // min, preferred or max alone off the rounded length
    et::Package p = scene();
    S::IntervalT& iv = *p.t().intervals[p.pkg->composition->generated[2]->interval];
    (bound == 0 ? iv.min : bound == 1 ? iv.preferred : iv.max) += bound == 0 ? -kF : kF;
    EXPECT_TRUE(says(build_messages(p), "generated clip 2 \"shots/aside\": its interval's min, preferred and max"))
        << bound;
  }
  {
    et::Package p = scene();  // the exact length, not rounded up to the grid
    S::IntervalT& iv = *p.t().intervals[p.pkg->composition->generated[2]->interval];
    iv.min = iv.preferred = iv.max = p.pkg->composition->generated[2]->duration;
    EXPECT_TRUE(says(build_messages(p), "generated clip 2 \"shots/aside\": its interval's min, preferred and max"));
  }
  {
    et::Package p = scene();
    p.pkg->composition->generated[0]->duration = std::numeric_limits<std::int64_t>::max();
    EXPECT_TRUE(says(build_messages(p), "generated clip 0 \"shots/intro\": its duration rounded up to the frame "
                                        "grid is not representable"));
  }
}

TEST(GeneratedClip, ADurationThatIsNotPositiveIsRefused) {
  for (std::int64_t duration : {std::int64_t(0), std::int64_t(-kF)}) {
    et::Package p = scene();
    p.pkg->composition->generated[1]->duration = duration;
    EXPECT_TRUE(says(build_messages(p), "generated clip 1 \"shots/outro\": its duration is not positive")) << duration;
  }
}

TEST(GeneratedClip, ABlobOutOfRangeOrOfAnotherRoleIsRefused) {
  {
    et::Package p = scene();
    p.pkg->composition->generated[1]->file = file(1);  // one blob in the table
    EXPECT_TRUE(says(build_messages(p), "generated clip 1 \"shots/outro\": its blob 1 is not in the package's blob "
                                        "table"));
  }
  for (const char* role : {"narration", "generated-image", ""}) {
    et::Package p = scene();
    p.pkg->blobs[0]->role = role;
    EXPECT_TRUE(says(build_messages(p), "generated clip 0 \"shots/intro\": its blob's role is not \"generated-video\""))
        << role;
  }
}

TEST(GeneratedClip, AFileThatCannotBeReadRightlyIsRefused) {
  const auto refused = [](const std::string& why, auto change) {
    et::Package p = scene();
    change(*p.pkg->composition->generated[0]);
    const std::string m = build_messages(p);
    EXPECT_TRUE(says(m, "generated clip 0 \"shots/intro\": " + why)) << m;
  };
  using C = S::GeneratedClipT;
  refused("its file has no frames or no size", [](C& c) { c.file->frames = 0; });
  refused("its file has no frames or no size", [](C& c) { c.file->height = 0; });
  refused("its file's frame rate is not positive", [](C& c) { c.file->rate.reset(); });
  refused("its file's frame rate is not positive", [](C& c) { c.file->rate = std::make_unique<S::Rational>(30, 0); });
  refused("its file's colour is not specified", [](C& c) { c.file->matrix = 2; });
  refused("its file's colour is not specified", [](C& c) { c.file->primaries = 0; });
  refused("its file's colour is not specified, or not that of video planes", [](C& c) { c.file->matrix = 0; });
  refused("its interpolated blob's role is not \"interpolated-video\"", [](C& c) { c.interpolated = file(0, 60); });
  refused("its interpolated file is marked as having sound", [](C& c) { c.interpolated = file(0, 60, true); });
  refused("its first frame's blob 7 is not in the package's blob table", [](C& c) { c.first = 7; });
  refused("its last frame's blob's role is not \"conditioning-frame\"", [](C& c) { c.last = 0; });
  refused("it has an interpolated file or a conditioning frame and no file of its own", [](C& c) { c.file.reset(), c.first = 0; });
}

TEST(GeneratedClip, AnInterpolatedAndConditionedClipBuilds) {
  et::Package p = scene();
  name_blob(p, 0x22, "conditioning-frame"), name_blob(p, 0x33, "interpolated-video");
  S::GeneratedClipT& c = *p.pkg->composition->generated[0];
  c.file->sound = true, c.interpolated = file(2, 60), c.first = c.last = 1;
  ir::Diagnostics d;
  EXPECT_TRUE(ir::build_package(p.wire(), d)) << et::messages(d);
}

ir::Hash hash_of(et::Package& p) {
  ir::Diagnostics d;
  auto built = ir::build_package(p.wire(), d);
  EXPECT_TRUE(built) << et::messages(d);
  return built ? built->package_hash : ir::Hash{};
}

// Two packages that differ only by keys swapped between two equal clips (same interval length,
// same duration) resolve an anchor differently, so they must not share a package hash.
TEST(GeneratedClip, KeysSwappedBetweenEqualClipsMoveThePackageHash) {
  et::Package a = scene("shots/intro", "shots/outro"), b = scene("shots/outro", "shots/intro");
  et::Package again = scene("shots/intro", "shots/outro");
  EXPECT_EQ(hash_of(a), hash_of(again));
  EXPECT_NE(hash_of(a), hash_of(b));
}

TEST(GeneratedClip, TheBoundBlobIsInThePackageHash) {
  et::Package bound = scene(), unbound = scene(), other = scene();
  unbound.pkg->composition->generated[0]->file.reset();
  name_blob(other, 0x22, "generated-video");  // the second blob in the table
  other.pkg->composition->generated[0]->file->blob = 1;
  et::Package both = scene();
  name_blob(both, 0x22, "generated-video");  // the same table as `other`, the clip on the first
  EXPECT_NE(hash_of(bound), hash_of(unbound));
  EXPECT_NE(hash_of(other), hash_of(both));
}

}  // namespace
