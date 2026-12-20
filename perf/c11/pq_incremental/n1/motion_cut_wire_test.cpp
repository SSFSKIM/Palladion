#include "motion_cut_wire.h"
#include <gtest/gtest.h>
#include <cmath>
#include <cstring>
#include <vector>

namespace palladion::pq::motion::cut::wire {
namespace {
using U=uint32_t;
using Bytes=std::vector<uint8_t>;

void verify(const Bytes& bytes,U strip,std::span<const Edge> expected) {
  size_t n=0;
  const U got=decode(bytes,[&](const Edge& e) {
    ASSERT_LT(n,expected.size());
    EXPECT_EQ(std::memcmp(&e,&expected[n],sizeof(Edge)),0)<<n;
    ++n;
  });
  EXPECT_EQ(strip,got);
  EXPECT_EQ(n,expected.size());
}

TEST(CutWire, ColdPackets) {
  const std::vector<Edge> expected{
    {0,0,65535,-0.f,0.f,1.f,1.f,.625f},
    {3,0,65535,0.f,0.f,1.f,1.f,.625f}, // signed zero is a real bit
    {4,0,65535,1.f,1.f,2.f,3.f,.625f},
    {7,0,65535,-0.f,-1.f,1.f,1.f,.625f},
    {8,0,65535,1.f,1.f,-0.f,-1.f,.625f}, // reverse direction
    {9,0,65535,1.f,1.f,-0.f,-1.f,std::nextafter(.625f,1.f)},
    {10,0,3,1.f,1.f,-0.f,-1.f,1.f},
    {143,0,3,1.f,1.f,-0.f,-1.f,1.f},
    {1919,0,0,1.f,3.f,9.f,2.f,1.f},
    {1918,1,0,1.f,3.f,9.f,2.f,1.f},
    {1917,2,0,1.f,3.f,9.f,2.f,1.f},
    {1916,3,0,1.f,3.f,9.f,2.f,1.f},
    {100,0,1,100.25f,0.f,100.25f,4.f,1.f},
    {100,1,1,100.25f,0.f,100.25f,4.f,1.f},
    {100,2,1,100.25f,0.f,100.25f,4.f,1.f},
    {200,0,2,200.f,0.f,204.f,4.f,1.f},
    {201,1,2,200.f,0.f,204.f,4.f,1.f},
    {202,2,2,200.f,0.f,204.f,4.f,1.f},
    {203,3,2,200.f,0.f,204.f,4.f,1.f},
  };
  Bytes first,empty;
  {
    Encoder tx;
    auto part=tx.encode(0,expected);
    first.assign(part.begin(),part.end());
    part=tx.encode(rows-1,{});
    empty.assign(part.begin(),part.end());
    EXPECT_EQ(tx.cost().bytes,first.size()+empty.size());
  }
  // Neither packet may borrow decoder history, source geometry or
  // an address outside the transmitted bytes.
  verify(empty,rows-1,{});
  verify(first,0,expected);
  auto ignore=[](const Edge&) {};
  for (size_t n=0;n<first.size();++n)
    EXPECT_THROW(decode(std::span<const uint8_t>(first.data(),n),ignore),std::runtime_error);
  first.push_back(0);
  EXPECT_THROW(decode(first,ignore),std::runtime_error);
}

TEST(CutWire, LongAndInterrupted) {
  std::vector<Edge> src;
  for (U x=0;x<width;++x) if (x!=90 && x!=200)
    src.push_back({uint16_t(x),height-1,40,-2.f,1079.5f,1930.f,1079.5f,1.f});
  Bytes packet;
  {
    Encoder tx;
    const auto part=tx.encode(rows-1,src);
    packet.assign(part.begin(),part.end());
    EXPECT_EQ(tx.cost().edges,src.size());
  }
  verify(packet,rows-1,src);
  // Three sparse runs should not pay even a byte per visited pixel.
  EXPECT_LT(packet.size(),src.size());
}

TEST(CutWire, FineTraces) {
  // Two thin sampled graph ribbons traversing the same four-pixel
  // strip. Per-pixel endpoint changes defeat long horizontal runs;
  // a single stock ALPHA column represents all four rows at once.
  curve::Path path;
  for (int r:{0,2}) {
    auto point=[&](int j,int side) {
      return curve::Point{2.f*j+.5f,float(r+side)+(j%2 ? .75f : .25f)};
    };
    path.move_to(point(-1,0));
    for (int j=0;j<=int(width/2);++j) path.line_to(point(j,0));
    for (int j=int(width/2);j>=-1;--j) path.line_to(point(j,1));
    path.close();
  }
  render::tier0::DisplayList input{int(width),int(height),{}};
  input.draws.push_back({&path,{},{.25f,0,0,1},render::tier0::FillRule::NonZero,77});
  render::tier0::ThreadPool pool(1);
  Encoder tx;
  size_t stock=0,active=0;
  const auto c=scan(input,pool,[&](const Row& row) {
    const auto packet=tx.encode(row.y,row.edges);
    verify(Bytes(packet.begin(),packet.end()),row.y,row.edges);
    const auto& b=row.stock;
    const size_t local=4*(b.commands.size()+b.data.size()+b.tiles.size());
    stock+=local;
    if (!row.y) {
      active=packet.size();
      std::cout<<"cut_wire fine_traces strip_wire_B="<<active<<" strip_stock_B="<<local
               <<" eligible="<<row.edges.size()<<std::endl;
      EXPECT_GT(row.edges.size(),width);
      EXPECT_GT(active,local);
    }
  });
  ASSERT_TRUE(c.accepted);
  EXPECT_GT(active,0u);
  EXPECT_EQ(c.eligible,tx.cost().edges);
  tx.report(-1,0,stock);
}
} // namespace
} // namespace palladion::pq::motion::cut::wire
