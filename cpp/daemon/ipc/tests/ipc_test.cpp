// The framing and message verification of palladiond's protocol (K3.c: malformed
// frames are rejected without a crash; the sanitize build runs this under ASan).
#include <algorithm>
#include <gtest/gtest.h>

#include <cstdlib>
#include <cstring>
#include <random>

#include <sys/stat.h>
#include <unistd.h>

#include <filesystem>
#include <stdexcept>

#include "palladion/daemon/ipc/frame.h"
#include "palladion/daemon/ipc/frame_path.h"
#include "palladion/daemon/ipc/socket.h"
#include "palladion/daemon/ipc/wire.h"

namespace ipc = palladion::daemon::ipc;
namespace wire = palladion::daemon::wire;

namespace {

std::vector<std::uint8_t> hello_body() {
  flatbuffers::FlatBufferBuilder fbb;
  auto hello = wire::CreateHelloDirect(fbb, "00", "11", "test");
  fbb.Finish(wire::CreateMessage(fbb, wire::Body::Hello, hello.Union()), wire::MessageIdentifier());
  return {fbb.GetBufferPointer(), fbb.GetBufferPointer() + fbb.GetSize()};
}

}  // namespace

TEST(FrameReader, SplitsAStreamFedOneByteAtATime) {
  const std::vector<std::uint8_t> a{1, 2, 3};
  const std::vector<std::uint8_t> b(1000, 7);
  std::vector<std::uint8_t> stream = ipc::encode_frame(ipc::FrameType::Message, a);
  const auto rb = ipc::encode_frame(ipc::FrameType::Resource, b);
  stream.insert(stream.end(), rb.begin(), rb.end());
  const auto empty = ipc::encode_frame(ipc::FrameType::Resource, {});
  stream.insert(stream.end(), empty.begin(), empty.end());

  ipc::FrameReader reader;
  std::vector<ipc::Frame> frames;
  std::string error;
  for (std::uint8_t byte : stream) {
    reader.feed(std::span(&byte, 1));
    ipc::Frame f;
    while (reader.next(f, error) == ipc::FrameReader::Status::Frame) frames.push_back(std::move(f));
  }
  ASSERT_EQ(frames.size(), 3u);
  EXPECT_EQ(frames[0].type, ipc::FrameType::Message);
  EXPECT_EQ(frames[0].body, a);
  EXPECT_EQ(frames[1].type, ipc::FrameType::Resource);
  EXPECT_EQ(frames[1].body, b);
  EXPECT_TRUE(frames[2].body.empty());
  EXPECT_EQ(reader.buffered(), 0u);
}

// A long body comes in many reads, the last of which may hold the start of the next frame.
TEST(FrameReader, SplitsAStreamCutAnywhere) {
  std::vector<std::uint8_t> stream;
  std::vector<std::vector<std::uint8_t>> bodies;
  for (const std::size_t size : {5u, 200'000u, 0u, 70'000u, 65'536u, 1u, 3u}) {
    std::vector<std::uint8_t>& body = bodies.emplace_back(size);
    for (std::size_t i = 0; i < size; ++i) body[i] = std::uint8_t(i * 31 + size);
    const auto frame = ipc::encode_frame(ipc::FrameType::Resource, body);
    stream.insert(stream.end(), frame.begin(), frame.end());
  }
  for (const std::size_t cut : {7u, 8u, 9u, 1000u, 65'536u, 200'016u, 1u << 20}) {
    ipc::FrameReader reader;
    std::size_t taken = 0, judged = 0, returned = 0;
    std::string error;
    const auto check = [&](ipc::FrameType, std::uint32_t length) {
      EXPECT_EQ(length, bodies[judged].size()) << cut;
      ++judged;
      return std::string();
    };
    for (std::size_t at = 0; at < stream.size(); at += cut) {
      reader.feed(std::span(stream).subspan(at, std::min(cut, stream.size() - at)));
      ipc::Frame f;
      while (reader.next(f, error, check) == ipc::FrameReader::Status::Frame) {
        ASSERT_LT(taken, bodies.size());
        EXPECT_TRUE(f.body == bodies[taken]) << cut << " " << taken;
        returned += ipc::kHeaderSize + bodies[taken++].size();
      }
      EXPECT_EQ(reader.buffered(), std::min(at + cut, stream.size()) - returned) << cut;
    }
    EXPECT_EQ(taken, bodies.size()) << cut;
    EXPECT_EQ(judged, bodies.size()) << cut << ": a header is judged once";
  }
}

TEST(FrameReader, RejectsBadHeadersAndStaysBroken) {
  struct Case {
    std::vector<std::uint8_t> header;
    const char* why;
  };
  const Case cases[] = {
      {{0, 0, 0, 0, 0, 0, 0, 0}, "type 0"},
      {{0, 0, 0, 0, 3, 0, 0, 0}, "type 3"},
      {{0, 0, 0, 0, 1, 0, 1, 0}, "reserved byte"},
      {{0xff, 0xff, 0xff, 0xff, 1, 0, 0, 0}, "a 4 GiB message"},
      {{0x01, 0x00, 0x00, 0x04, 1, 0, 0, 0}, "a message one byte over the limit"},
  };
  for (const Case& c : cases) {
    ipc::FrameReader reader;
    reader.feed(c.header);
    ipc::Frame f;
    std::string error;
    EXPECT_EQ(reader.next(f, error), ipc::FrameReader::Status::Malformed) << c.why;
    EXPECT_FALSE(error.empty()) << c.why;
    EXPECT_EQ(reader.next(f, error), ipc::FrameReader::Status::Malformed) << c.why;
  }
  // A resource frame may be large: the header alone is accepted and waits for its body.
  ipc::FrameReader reader;
  reader.feed(std::vector<std::uint8_t>{0xff, 0xff, 0xff, 0xff, 2, 0, 0, 0});
  ipc::Frame f;
  std::string error;
  EXPECT_EQ(reader.next(f, error), ipc::FrameReader::Status::NeedMore);
}

TEST(VerifyMessage, AcceptsAWellFormedMessage) {
  const auto body = hello_body();
  std::string error;
  const wire::Message* m = ipc::verify_message(body, error);
  ASSERT_NE(m, nullptr) << error;
  ASSERT_EQ(m->body_type(), wire::Body::Hello);
  EXPECT_EQ(m->body_as_Hello()->client()->str(), "test");
}

TEST(VerifyMessage, RejectsTruncatedCorruptedAndForeignBuffers) {
  const auto body = hello_body();
  std::string error;
  // A prefix fails, or (when only trailing padding is cut) still reads as the original.
  std::size_t rejected = 0;
  for (std::size_t n = 0; n < body.size(); ++n) {
    if (const wire::Message* m = ipc::verify_message(std::span(body.data(), n), error)) {
      EXPECT_EQ(m->body_as_Hello()->client()->str(), "test") << "prefix of " << n;
    } else {
      ++rejected;
    }
  }
  EXPECT_GE(rejected, body.size() - 8);
  auto foreign = body;
  foreign[4] = 'X';  // the file identifier
  EXPECT_EQ(ipc::verify_message(foreign, error), nullptr);
  auto bad_offset = body;
  bad_offset[0] = 0xf0;  // the root offset points past the end
  bad_offset[1] = 0xff;
  EXPECT_EQ(ipc::verify_message(bad_offset, error), nullptr);
}

TEST(VerifyMessage, RejectsAMissingOrUnknownBody) {
  std::string error;
  {
    flatbuffers::FlatBufferBuilder fbb;
    wire::MessageBuilder mb(fbb);
    fbb.Finish(mb.Finish(), wire::MessageIdentifier());
    EXPECT_EQ(ipc::verify_message(std::span(fbb.GetBufferPointer(), fbb.GetSize()), error), nullptr);
  }
  {
    flatbuffers::FlatBufferBuilder fbb;
    auto hello = wire::CreateHelloDirect(fbb, "00", "11", "test");
    fbb.Finish(wire::CreateMessage(fbb, static_cast<wire::Body>(200), hello.Union()), wire::MessageIdentifier());
    EXPECT_EQ(ipc::verify_message(std::span(fbb.GetBufferPointer(), fbb.GetSize()), error), nullptr);
    EXPECT_NE(error.find("unknown type"), std::string::npos) << error;
  }
}

TEST(VerifyMessage, SurvivesRandomAndMutatedBytes) {
  // Nothing here may crash or read out of bounds (ASan in the sanitize build); every
  // buffer either verifies or is rejected.
  std::mt19937 rng(20261207);
  const auto body = hello_body();
  std::string error;
  for (int i = 0; i < 20000; ++i) {
    std::vector<std::uint8_t> bytes;
    if (i % 2 == 0) {
      bytes.resize(rng() % 256);
      for (auto& b : bytes) b = static_cast<std::uint8_t>(rng());
      if (bytes.size() >= 8) std::memcpy(bytes.data() + 4, "PLDD", 4);
    } else {
      bytes = body;
      for (int k = 0; k < 4; ++k) bytes[rng() % bytes.size()] = static_cast<std::uint8_t>(rng());
    }
    if (const wire::Message* m = ipc::verify_message(bytes, error)) {
      // A verified message is safe to read in full.
      if (const auto* h = m->body_as_Hello()) {
        if (h->build_id()) (void)h->build_id()->str();
        if (h->client()) (void)h->client()->str();
      }
    }
  }
}

TEST(Protocol, IdentityIsAHexDigest) {
  const auto id = ipc::protocol_id();
  ASSERT_EQ(id.size(), 64u);
  EXPECT_EQ(id.find_first_not_of("0123456789abcdef"), std::string_view::npos);
}

TEST(FramePath, IsTheEnvironmentsAndInTheSocketsName) {
  const std::string id(64, 'a'), short_id(32, 'a');
  ::unsetenv(ipc::kFramePathVar);
  EXPECT_EQ(ipc::frame_path_from_env(), ipc::FramePath::Any);
  EXPECT_EQ(ipc::renderer_from_env(), "");
  EXPECT_EQ(ipc::socket_name(id, ipc::FramePath::Any), "palladiond-" + short_id + ".sock");
  for (const char* value : {"", "present"}) {  // one daemon has both
    ::setenv(ipc::kFramePathVar, value, 1);
    EXPECT_EQ(ipc::frame_path_from_env(), ipc::FramePath::Any);
    EXPECT_EQ(ipc::renderer_from_env(), value);
  }
  ::setenv(ipc::kFramePathVar, "loop", 1);
  EXPECT_EQ(ipc::frame_path_from_env(), ipc::FramePath::Loop);
  EXPECT_EQ(ipc::renderer_from_env(), "loop");
  EXPECT_EQ(ipc::socket_name(id, ipc::FramePath::Loop), "palladiond-loop-" + short_id + ".sock");
  for (const char* other : {"Loop", "Present", "loop ", "1"}) {
    ::setenv(ipc::kFramePathVar, other, 1);
    try {
      ipc::frame_path_from_env();
      ADD_FAILURE() << other << " was taken";
    } catch (const std::invalid_argument& e) {
      EXPECT_NE(std::string(e.what()).find(std::string("PALLADION_FRAME_PATH=") + other), std::string::npos) << e.what();
    }
  }
  ::unsetenv(ipc::kFramePathVar);
}

TEST(ListenUnix, RefusesADirectoryThatIsNotPrivate) {
  std::string tmpl = (std::filesystem::temp_directory_path() / "pld-ipc-XXXXXX").native();
  ASSERT_NE(::mkdtemp(tmpl.data()), nullptr);
  const std::filesystem::path dir(tmpl);
  std::string error;
  ASSERT_EQ(::chmod(dir.c_str(), 0755), 0);
  EXPECT_EQ(ipc::listen_unix(dir / "s.sock", error), -1);
  EXPECT_NE(error.find("mode 755"), std::string::npos) << error;
  EXPECT_FALSE(std::filesystem::exists(dir / "s.sock"));
  ASSERT_EQ(::chmod(dir.c_str(), 0700), 0);
  const int fd = ipc::listen_unix(dir / "s.sock", error);
  EXPECT_GE(fd, 0) << error;
  ::close(fd);
  std::filesystem::remove_all(dir);
}
