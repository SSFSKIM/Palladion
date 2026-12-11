// The command line's parsers on the inputs a mistyped flag or a hand-written descriptor file
// gives: no prefix read as a value, no overflow, no lossy conversion.
#include <gtest/gtest.h>

#include <cmath>
#include <fstream>
#include <limits>

#include "args.h"
#include "json.h"

namespace args = palladion::daemon::cli::args;
namespace json = palladion::daemon::cli::json;

namespace {

TEST(CliArgs, WholeTakesTheWholeToken) {
  EXPECT_EQ(args::whole("0"), 0);
  EXPECT_EQ(args::whole("9223372036854775807"), std::numeric_limits<std::int64_t>::max());
  for (const char* bad : {"", "5oops", "-1", "+1", " 1", "1 ", "9223372036854775808", "99999999999999999999"})
    EXPECT_FALSE(args::whole(bad)) << bad;
}

TEST(CliArgs, FrameList) {
  std::string e;
  EXPECT_EQ(args::frame_list("0,5,10-12", e), (std::vector<std::int64_t>{0, 5, 10, 11, 12}));
  for (const char* bad : {"5oops", "1,,2", "3-1", "-2", "1-", "a-b", ""}) EXPECT_FALSE(args::frame_list(bad, e)) << bad;
  // A range ending at the largest frame number neither overflows nor loops.
  EXPECT_EQ(args::frame_list("9223372036854775806-9223372036854775807", e),
            (std::vector<std::int64_t>{9223372036854775806, 9223372036854775807}));
  EXPECT_FALSE(args::frame_list("0-9223372036854775807", e));
  // The bound is on the whole list, not on each range.
  EXPECT_TRUE(args::frame_list("0-9", e, 10));
  EXPECT_FALSE(args::frame_list("0-9,10", e, 10));
}

TEST(CliArgs, Point) {
  EXPECT_EQ(args::point("3,4"), std::make_pair(3u, 4u));
  EXPECT_EQ(args::point("4294967295,0"), std::make_pair(4294967295u, 0u));
  for (const char* bad : {"-1,2", "4294967296,0", "1", "1,2,3", "1,", "x,1"}) EXPECT_FALSE(args::point(bad)) << bad;
}

TEST(CliArgs, Seconds) {
  EXPECT_EQ(args::seconds("2.5"), 2.5);
  EXPECT_EQ(args::seconds("0"), 0.0);
  for (const char* bad : {"-1", "inf", "nan", "1e999", "3s", "", " 1", "0x10"}) EXPECT_FALSE(args::seconds(bad)) << bad;
}

TEST(CliArgs, IntegerFromTheLiteral) {
  EXPECT_EQ(args::integer("42"), 42);
  EXPECT_EQ(args::integer("-3"), -3);
  EXPECT_EQ(args::integer("-9223372036854775808"), std::numeric_limits<std::int64_t>::min());
  for (const char* bad : {"1e-400", "0.5", "1e3", "9223372036854775808", "-", "", "+1", "--1", "1.0"})
    EXPECT_FALSE(args::integer(bad)) << bad;
}

std::optional<args::FrameDescriptor> desc(const char* text) {
  std::string error;
  const std::optional<json::Value> v = json::parse(text, error);
  EXPECT_TRUE(v) << text << ": " << error;
  return v ? args::descriptor(*v) : std::nullopt;
}

TEST(CliArgs, AFrameDescriptorIsExactlyOneOfTwoForms) {
  const auto i = desc(R"({"v": 1, "frame": -2})");  // the daemon, not the parser, refuses it off the grid
  ASSERT_TRUE(i && i->frame);
  EXPECT_EQ(*i->frame, -2);
  const auto a = desc(R"({"v": 1, "anchor": "shots/a", "edge": "end", "offset": -1})");
  ASSERT_TRUE(a && !a->frame);
  EXPECT_EQ(a->anchor, "shots/a");
  EXPECT_TRUE(a->end);
  EXPECT_EQ(a->offset, -1);
  const auto z = desc(R"({"v": 1, "anchor": "a\u0000b", "edge": "start", "offset": 0})");  // a NUL is kept
  ASSERT_TRUE(z);
  EXPECT_EQ(z->anchor, std::string("a\0b", 3));
  const auto s = desc(R"({"edge": "start", "anchor": "x", "v": 1})");  // offset 0 when absent
  ASSERT_TRUE(s && !s->frame);
  EXPECT_FALSE(s->end);
  EXPECT_EQ(s->offset, 0);
  for (const char* bad : {
           R"({"frame": 3})", R"({"v": 2, "frame": 3})", R"({"v": "1", "frame": 3})", R"({"v": 1, "frame": 1.5})",
           R"({"v": 1, "frame": 1e3})", R"({"v": 1, "frame": 3, "note": "x"})",  // an unknown member
           R"({"v": 1, "frame": 3, "anchor": "a", "edge": "start"})",           // both forms
           R"({"v": 1, "anchor": "a"})", R"({"v": 1, "anchor": "a", "edge": "middle"})",
           R"({"v": 1, "anchor": 7, "edge": "start"})", R"({"v": 1, "anchor": "a", "edge": "start", "ofset": 2})",
           R"({"v": 1, "anchor": "a", "edge": "start", "offset": 0.5})", R"({"v": 1})", R"([1])", R"(3)",
           R"({"v": 1.0, "frame": 3})", R"({"v": 1.00000000000000001, "frame": 3})", R"({"v": 1, "frame": 07})",
           R"({"v": 1, "anchor": "a", "edge": "start", "offset": -01})"})
    EXPECT_FALSE(desc(bad)) << bad;
}

TEST(CliArgs, PackageHashFromTheHeader) {
  const auto path = std::filesystem::temp_directory_path() / "pld_cli_parse_test.pldn";
  std::string header(128, '\0');
  header.replace(0, 4, "PLDN");
  header[8] = 1;  // built
  for (int i = 0; i < 32; ++i) header[48 + i] = char(i * 8);
  std::ofstream(path, std::ios::binary) << header;
  std::string e;
  EXPECT_EQ(args::package_hash(path, e), "0008101820283038404850586068707880889098a0a8b0b8c0c8d0d8e0e8f0f8");
  header[8] = 0;  // the wire form carries no hash
  std::ofstream(path, std::ios::binary) << header;
  EXPECT_FALSE(args::package_hash(path, e));
  std::filesystem::remove(path);
  EXPECT_FALSE(args::package_hash(path, e));
}

TEST(CliJson, SurrogatePairsDecodeToOneCodePoint) {
  std::string e;
  auto v = json::parse(R"("😀 é")", e);
  ASSERT_TRUE(v) << e;
  EXPECT_EQ(v->text, "\xF0\x9F\x98\x80 \xC3\xA9");
  for (const char* bad : {R"("\ud83d")", R"("\ud83dx")", R"("\ude00")", R"("\ud83dA")", R"("\u12g4")", R"("\u12")"})
    EXPECT_FALSE(json::parse(bad, e)) << bad;
}

}  // namespace
