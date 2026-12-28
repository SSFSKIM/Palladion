// Decode a pass's arguments as the maker will see them, including a shutter step where only some inputs moved.
#include <gtest/gtest.h>

#include <bit>
#include <cmath>
#include <cstring>

#include "../src/arguments.h"

namespace palladion::render::rows {
namespace {

using Bytes = std::uint64_t;

template <class T>
T read(graph::TableRow table, Bytes address) {
  T value{};
  if (address < table.address || table.bytes.size() < sizeof(T) || address - table.address > table.bytes.size() - sizeof(T)) {
    ADD_FAILURE() << "outside pass table: " << address;
    return value;
  }
  std::memcpy(&value, table.bytes.data() + (address - table.address), sizeof(T));
  return value;
}

TEST(MadeRows, StepInEachRequestedColumnAndPoseInFieldOrder) {
  auto made = std::make_shared<scene::MadeRows>();
  made->rows = 8;
  made->columns = {{3, {-1, -2, -3}, {7, 8, 9}}, {2, {}, {1, 1}}, {1, {}, {1}}};
  made->eye = true;
  made->points = {{1, true}, {2, false}};
  for (std::uint32_t i = 0; i != 2; ++i) {
    auto call = std::make_shared<scene::ShaderCall>();
    call->point = schema::ShaderPoint::DataRow;
    call->point_counts = {2, 5};  // three posed vertices for two points: one UV seam
    call->values = {41 + i, std::bit_cast<std::uint32_t>(0.5f)};
    call->seed = 13 + i;
    auto& step = made->steps.emplace_back();
    step.call = call;
    step.maps.resize(2);
    step.maps[0].to_row[3] = float(5 + i);
    step.maps[1].normal_to_row[5] = float(7 + i);
  }
  Drawing d;
  d.made = made;
  d.layout.steps = 2, d.layout.rows = 8, d.layout.words = 64;
  d.layout.kept = {0, UINT64_MAX, 48};
  const ir::Hash mesh{{51}};
  d.groups.resize(2);
  d.sources = {{1, 32, {2, 3, true}, mesh}, {0, 64, {1, 5, false}, {}}};
  d.eyes.resize(1);
  d.eyes[0].from[1] = 11;
  d.eyes[0].projection[9] = 12;

  ASSERT_NO_THROW(detail::check(d, 256));
  // This resident table is indexed by the two author points, not the three posed vertices.
  ASSERT_NO_THROW(detail::check_order(d, 0, 8));
  EXPECT_THROW(detail::check_order(d, 0, 4), std::invalid_argument);
  EXPECT_THROW(detail::check(d, 255), std::invalid_argument);
  d.sources[0].layout.steps = 3;
  EXPECT_THROW(detail::check(d, 0), std::invalid_argument);
  d.sources[0].layout.steps = 2;
  d.layout.kept[2] = 49;
  EXPECT_THROW(detail::check(d, 0), std::invalid_argument);
  d.layout.kept[2] = 48;

  flatbuffers::FlatBufferBuilder b;
  schema::BakedShaderT baked;
  baked.point = schema::ShaderPoint::DataRow;
  using enum schema::ShaderFieldType;
  for (const auto type : {Uint, Points, Float, Eye, Points}) {
    auto& field = *baked.fields.emplace_back(std::make_unique<schema::ShaderFieldT>());
    field.type = type;
    field.color = type == Float;
  }
  b.Finish(schema::BakedShader::Pack(b, &baked));
  const auto& shader = *flatbuffers::GetRoot<schema::BakedShader>(b.GetBufferPointer());
  const Bytes groups[] = {0x1000, 0x2000};
  Drawings frame;
  frame.orders[mesh] = 2;
  const Bytes pins[] = {0x3000, 0x4000, 0x5000};
  std::vector<std::byte> data(detail::argument_bytes(d), std::byte{0xcd});
  const graph::TableRow table{data, 0x6000};
  detail::Arguments args;
  const auto run = args.pack(d, 1, shader, 3, table, 0x8000, groups, frame, pins);
  EXPECT_EQ(run.rows, 8u);
  EXPECT_EQ(run.code, 3u);
  EXPECT_EQ(run.seed, 14u);
  EXPECT_EQ(read<std::uint32_t>(table, run.params), 42u);
  EXPECT_NEAR(read<float>(table, run.params + 4), .21404114f, .000001f);
  EXPECT_EQ(read<package::EyeInput>(table, run.eye).from[1], 11);
  EXPECT_EQ(read<package::EyeInput>(table, run.eye).projection[9], 12);
  auto first = read<package::PointsInput>(table, run.points);
  auto second = read<package::PointsInput>(table, run.points + sizeof(first));
  EXPECT_EQ(first.positions, 0x2000u + 32 + 96);  // three vertices and their values, aligned to 16
  EXPECT_EQ(first.count, 2u);  // the inverse has one index per point, not per vertex
  EXPECT_EQ(first.stride, 24u);
  EXPECT_EQ(first.engine_of, 0x5000u);
  EXPECT_EQ(first.to_row[3], 6);
  EXPECT_EQ(second.positions, 0x1000u + 64);
  EXPECT_EQ(second.count, 5u);
  EXPECT_EQ(second.engine_of, 0u);
  EXPECT_EQ(second.normal_to_row[5], 8);
  ASSERT_EQ(run.columns.size(), 3u);
  EXPECT_EQ(run.columns[0].base, 0x8000u + 96);
  // A write missed by the build trial must break the strip, not pull it to the origin.
  EXPECT_TRUE(std::isnan(run.columns[0].absent));
  EXPECT_EQ(run.columns[2].absent, 0.f);
  EXPECT_EQ(run.columns[0].stride, 12u);
  EXPECT_EQ(run.columns[0].least[2], -3);
  EXPECT_EQ(run.columns[0].greatest[1], 8);
  EXPECT_EQ(run.columns[1].base, 0u);
  EXPECT_EQ(run.columns[2].base, 0x8000u + 192 + 32);
  EXPECT_EQ(run.columns[2].stride, 4u);
}

TEST(MadeRows, EyeCanMoveOverAHeldCallWithoutPosedInputs) {
  auto made = std::make_shared<scene::MadeRows>();
  made->rows = 2;
  made->columns = {{1, {}, {1}}};
  made->eye = true;
  auto call = std::make_shared<scene::ShaderCall>();
  call->point = schema::ShaderPoint::DataRow;
  call->seed = 71;
  made->steps.emplace_back().call = call;
  Drawing d;
  d.made = made;
  d.layout.steps = 3, d.layout.rows = 2, d.layout.words = 6;
  d.layout.kept = {0};
  d.eyes.resize(3);
  d.eyes[2].projection[4] = 81;
  flatbuffers::FlatBufferBuilder b;
  b.Finish(schema::CreateBakedShader(b));
  const auto& shader = *flatbuffers::GetRoot<schema::BakedShader>(b.GetBufferPointer());
  std::vector<std::byte> data(detail::argument_bytes(d));
  const graph::TableRow table{data, 0x1000};
  detail::Arguments args;
  auto run = args.pack(d, 2, shader, 0, table, 0x2000, {}, {}, {});
  EXPECT_EQ(run.points, 0u);
  EXPECT_EQ(run.params, 0u);
  EXPECT_EQ(run.seed, 71u);
  EXPECT_EQ(read<package::EyeInput>(table, run.eye).projection[4], 81);
  ASSERT_EQ(run.columns.size(), 1u);
  EXPECT_EQ(run.columns[0].base, 0x2010u);
}

TEST(MadeRows, ATableWithNoInputsNeedsOnlyTheColumnDescriptors) {
  auto made = std::make_shared<scene::MadeRows>();
  made->rows = 8;
  made->columns = {{3, {}, {1, 1, 1}}};
  made->steps.emplace_back().call = std::make_shared<scene::ShaderCall>();
  Drawing d;
  d.made = made;
  d.layout.rows = 8, d.layout.words = 24, d.layout.kept = {0};
  EXPECT_EQ(detail::argument_bytes(d), 0u);
  flatbuffers::FlatBufferBuilder b;
  b.Finish(schema::CreateBakedShader(b));
  detail::Arguments args;
  auto run = args.pack(d, 0, *flatbuffers::GetRoot<schema::BakedShader>(b.GetBufferPointer()), 1, {}, 0x2000, {}, {}, {});
  EXPECT_EQ(run.points, 0u);
  EXPECT_EQ(run.params, 0u);
  EXPECT_EQ(run.eye, 0u);
  ASSERT_EQ(run.columns.size(), 1u);
  EXPECT_EQ(run.columns[0].base, 0x2000u);
}

}  // namespace
}  // namespace palladion::render::rows
