#include "palladion/render/coverage2d/transfer.h"

#include <gtest/gtest.h>
#include <algorithm>
#include <bit>
#include <cmath>
#include <iostream>
#include <limits>

namespace palladion::render::coverage2d {
namespace {

double exact(double x, bool inverse) {
  double a = std::abs(x);
  if (inverse) return std::copysign(a <= .0031308 ? 12.92*a : 1.055*std::pow(a,1/2.4)-.055,x);
  return std::copysign(a <= .04045 ? a/12.92 : std::pow((a+.055)/1.055,2.4),x);
}

TEST(Transfer, HalfAndNeighbourTies) {
  EXPECT_EQ(half_bits(65536),0x7bff);
  EXPECT_EQ(half_bits(-0.f),0x8000);
  EXPECT_EQ(half_bits(0x1p-25f),0);
  EXPECT_EQ(half_bits(0x1.8p-24f),2);
  for (unsigned i=0; i<0x7c00; ++i) {
    auto h=uint16_t(i);
    ASSERT_EQ(half_bits(from_half(h)),h);
    ASSERT_EQ(half_bits(from_half(h|0x8000)),h|0x8000);
    if (i==0x7bff) break;
    float mid=(from_half(h)+from_half(h+1))*.5f;
    ASSERT_EQ(half_bits(mid),i+(i&1));
    ASSERT_EQ(half_bits(std::nextafter(mid,0.f)),i);
    ASSERT_EQ(half_bits(std::nextafter(mid,1e10f)),i+1);
  }
}

TEST(Transfer, EveryFiniteHalf) {
  for (bool inverse : {false,true}) {
    auto transfer = inverse ? encode : decode;
    double worst=0, relative=0, sdr=0;
    float prev=0;
    for (unsigned i=0;i<0x7c00;++i) {
      float a=from_half(uint16_t(i));
      float y=transfer(a);
      ASSERT_GE(y,prev) << a;
      prev=y;
      ASSERT_EQ(transfer(-a),-y);
      double ref=exact(a,inverse);
      double err=std::abs(y-ref);
      worst=std::max(worst,err);
      if (a<=1) sdr=std::max(sdr,err);
      if (a) relative=std::max(relative,err/ref);
    }
    int changed=0;
    for (int i=0;i<256;++i) {
      float x=i/255.f;
      changed+=inverse ? std::floor(encode(x)*255+.5f)!=std::floor(exact(x,true)*255+.5)
                       : srgb_code(decode(x))!=srgb_code(float(exact(x,false)));
    }
    std::cout<<(inverse?"encode":"decode")<<" abs="<<worst<<" rel="<<relative
             <<" sdr="<<sdr<<" changed="<<changed<<"/256\n";
    EXPECT_LT(sdr,1e-6);
    EXPECT_LT(relative,2e-6);
    EXPECT_EQ(changed,0);
  }
}

TEST(Transfer, BoundariesAndDenseSweep) {
  for (bool inverse : {false,true}) {
    auto fn = inverse ? encode : decode;
    auto boundary=[&](float x){
      float prev=0;
      uint32_t u=std::bit_cast<uint32_t>(x);
      for(uint32_t i=u-32;i<=u+32;++i){
        float v=std::bit_cast<float>(i);
        float y=fn(v);
        EXPECT_GE(y,prev) << inverse << " x=" << x << " input=" << i;
        prev=y;
      }
    };
    boundary(inverse?.0031308f:.04045f);
    boundary(1.f);
    for(int e=-9;e<=16;++e) for(int k=0;k<8;++k) {
      float x=std::ldexp(1.f+k/8.f,e)-(inverse?0.f:.055f);
      if (x>0) boundary(x);
    }
    double peak=0;
    float prev=0;
    for (unsigned i=0;i<=65536;++i) {
      float x=i/65536.f;
      const float y=fn(x);
      ASSERT_GE(y,prev);
      prev=y;
      peak=std::max(peak,std::abs(y-exact(x,inverse)));
    }
    EXPECT_LT(peak,1e-6);
    EXPECT_EQ(fn(1),1.f);
  }
}

TEST(Transfer, NonPowerOfTwoRuns) {
  for(uint32_t n : {1,2,3,5,6,7,8,15,29,120,255,65535,16777215,16777216}){
    for(unsigned i=0;i<0x7c00;++i) {
      float x=from_half(uint16_t(i));
      ASSERT_EQ(divide_count(x,n),x/float(n));
      ASSERT_EQ(divide_count(-x,n),-x/float(n));
    }
  }
  EXPECT_THROW(divide_count(1,0),std::invalid_argument);
}

TEST(Transfer, RepeatedAndNonconsecutiveRuns) {
  std::array<Y5,1> red{{{0x3800,0x38000000,0,0}}}, blank{}, opaque{{{0x3c00,0x3c000000,0,0}}};
  std::array<std::span<const Y5>,6> steps{red,red,red,blank,opaque,red};
  auto p=composite(1,1,steps,{0,0,0});
  EXPECT_EQ(p.pixels[0][0],(.5f*decode(.5f)+1.f/6)+(1.f/6)*decode(.5f));
  EXPECT_EQ(p.pixels[0][1],0);
  EXPECT_EQ(p.pixels[0][3],1);
  EXPECT_EQ(encode_rgba8(p)[0],srgb_code(p.pixels[0][0]));
  auto v=composite(1,1,std::span(steps).first(1),{0,0,1});
  EXPECT_EQ(encode_rgba8(v),(std::vector<uint8_t>{128,0,128,255}));
  EXPECT_THROW(composite(2,1,steps,{0,0,0}),std::invalid_argument);
}

}  // namespace
}  // namespace palladion::render::coverage2d
