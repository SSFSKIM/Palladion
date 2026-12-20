// Standalone C++20, no SDK, device, files or assets. CPU control, not shader evidence.
#include "rect.h"
#include <array>
#include <iostream>

using namespace orbit_patch;
void check(bool b) { if (!b) throw std::logic_error("orbit transfer control"); }

struct Result {
  std::vector<std::uint8_t> rgba8;
  std::vector<U> linear, entity;
  Image image() const { return {rgba8,linear,entity}; }
};

void exercise(Request r, Box expected) {
  check(r.box == expected);
  const U n = r.width*r.height;
  // The command-per-row control and optional dispatch have independent
  // address formulae. Give every byte plane and every pose distinct words.
  std::vector<U> donor(32*n), opening(n), copied(r.donor()/4);
  for (U i=0; i<donor.size(); ++i) donor[i]=i+1;
  for (U i=0; i<n; ++i) opening[i]=0x80000000u+i;
  rows(r,[&](Row row) {
    const auto& from=row.ids ? opening : donor;
    check((row.source|row.destination|row.bytes)%4==0);
    check(row.source+row.bytes<=4*from.size() && row.destination+row.bytes<=4*copied.size());
    std::memcpy(copied.data()+row.destination/4,from.data()+row.source/4,row.bytes);
  });
  for (U j=0; j<r.pixels(); ++j) {
    const U i=(expected.y+j/expected.w)*r.width+expected.x+j%expected.w;
    for (U k=0; k<8; ++k) for (U c=0; c<4; ++c)
      check(copied.at(4*(k*r.pixels()+j)+c)==donor.at(4*(k*n+i)+c));
    check(copied.at(32*r.pixels()+j)==opening.at(i));
  }
  Result full;
  std::vector<U> words, picks;
  std::vector<std::uint8_t> colors;
  for (U i=0; i<n; ++i) {
    U x=i%r.width, y=i/r.width;
    U overlay = i%7==0 ? 10000+i : 0, view = i%5==0 ? 0 : 100+i;
    full.entity.push_back(overlay ? overlay : view);
    for (U c=0; c<4; ++c) {
      full.rgba8.push_back(std::uint8_t((x+23*y)*7+c));
      full.linear.push_back(4*i+c+123);
    }
  }
  // Emulate independently cut, non-multiple-of-eight dispatches. No
  // reliance on allocation padding for threads beyond either bound.
  colors.resize(r.plane());
  words.resize(4*r.pixels());
  picks.resize(r.pixels());
  std::vector<U> writes(r.pixels());
  for (U start=0; start<expected.h; start+=3) {
    const U rowsHere=std::min(3u,expected.h-start);
    for (U v=0; v<8; ++v) for (U u=0; u<((expected.w+7)/8)*8; ++u) {
      if (v>=rowsHere || u>=expected.w) continue;
      U dst=(v+start)*expected.w+u, src=(expected.y+start+v)*r.width+expected.x+u;
      ++writes.at(dst);
      picks[dst]=src%7==0 ? 10000+src : src%5 ? 100+src : 0;
      for (U c=0; c<4; ++c) {
        colors[4*dst+c]=full.rgba8[4*src+c];
        words[4*dst+c]=full.linear[4*src+c];
      }
    }
  }
  check(std::ranges::all_of(writes, [](U i){ return i==1; }));
  std::vector<std::byte> packed(r.color());
  std::memcpy(packed.data(), colors.data(), colors.size());
  if (r.linear) std::memcpy(packed.data()+colors.size(), words.data(), words.size()*4);
  auto ids = std::as_bytes(std::span(picks));
  Result out;
  Intake sink{r};
  sink.begin(out,false);
  sink.take(true,ids,out);
  check(!sink.complete());
  sink.take(false,packed,out);
  check(sink.complete() && sink.copied==r.roots() && matches(r,full.image(),out.image()));
  sink.take(true,ids,out);
  check(!sink.complete());  // duplicate
  sink.begin(out,false);
  sink.take(false,std::span(packed).first(packed.size()-1),out);
  sink.take(true,ids,out);
  check(!sink.complete());  // truncated
  sink.begin(out,false);
  sink.take(true,ids,out);
  sink.begin(out,true);  // accepted opening only
  sink.take(false,packed,out);
  check(sink.complete());
  std::fill(packed.begin(),packed.end(),std::byte{0});
  std::fill(picks.begin(),picks.end(),0);
  check(matches(r,full.image(),out.image()));  // producer memory already gone
  out.entity.back() ^= 1;
  check(!matches(r,full.image(),out.image()));
  out.entity.back() ^= 1;
  if (r.linear) {
    out.linear.front() ^= 1;
    check(!matches(r,full.image(),out.image()));
    out.linear.front() ^= 1;
  }
  out.rgba8.back() ^= 1;
  check(!matches(r,full.image(),out.image()));
  sink.begin(out,false); // invalidated retry: cannot reuse either old component
  check(!sink.complete());
}

int main() {
  const auto f = *clip(1920,1080,1296,632,176,296);
  check(f.roots()==416768 && f.donor()==6876672);
  check(clip(1920,1080,1296,632,176,296,true)->roots()==1250304);
  U index=0;
  A end=0;
  rows(f,[&](Row s) {
    check(s.destination==end && s.ids==(index>=2368));
    if (!index) check(s.source==19435776 && s.bytes==2816);
    if (index==296) check(s.source==52613376);
    if (index==2368) check(s.destination==6668288 && s.bytes==704);
    if (index==2663) check(s.source==7124544);
    end+=s.bytes;
    ++index;
  });
  check(index==2664 && end==f.donor());
  check(!clip(19,11,-9,1,9,1) && !clip(19,11,19,0,1,1));
  check(!clip(19,11,0,0,0,9) && !clip(UINT32_MAX,2,1,1,3,3));
  check(!clip(19,11,INT32_MAX,0,UINT32_MAX,1));
  for (bool audit : {false,true}) {
    exercise(*clip(19,11,-6,-1,17,10,audit),{0,0,11,9});
    exercise(*clip(19,11,6,6,UINT32_MAX,17,audit),{6,6,13,5});
    exercise(*clip(19,11,18,10,1,1,audit),{18,10,1,1});
    exercise(*clip(19,11,0,0,19,11,audit),{0,0,19,11});
  }
  std::cout << "OK clip, strides, 2664 rows, chunk tails, IDs, audit, ownership, negatives\n";
}
