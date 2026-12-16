// Separate executable; build a private copy of all scene TUs against
// the same Encoder. No mixture of incompatible header definitions.
namespace palladion::pq { bool lazy=false; }
#define PQ_WIDE 1
#include "narrow.cpp"

namespace palladion::pq {
void boundaries() {
  // Use stock encoder with a distinct type for the independent taps.
  std::array<ir::Hash,512> data;
  for (size_t i=0;i<data.size();++i)
    for (size_t j=0;j<32;++j) data[i].bytes[j]=uint8_t(i+19*j);
  for (size_t n:{0,1,6,7,8,32,64,256,511,512}) {
    auto get=[&](size_t i)->const ir::Hash& { return data[i]; };
    Bytes a,b;
    OriginalEncoder ref(kLeafGroupDomain,&a);
    ref.u64(n);
    for (size_t j=0;j<n;++j) ref.hash(data[j]);
    auto want=ref.done();
    auto got=leaf_group_hash(0,n,get,&b);
    check(a==b && want==got,"leaf stream or tap");
    Traffic t;
    {
      Scope measure(&t);
      got=leaf_group_hash(0,n,get);
    }
    check(got==want && !t.calls,"leaf scratch");
  }
  std::array<uint8_t,70000> data2;
  for (size_t i=0;i<data2.size();++i) data2[i]=uint8_t(i*11+i/31);
  for (size_t n:{0,1,255,256,257,511,1023,1024,1025,16000,16383,16384,16385,65537}) {
    Bytes a{1,2},b{2};
    OriginalEncoder ref("medium",&a);
    Encoder test("medium",&b);
    ref.u64(n).raw(data2.data(),n).u32(42).raw(nullptr,0).raw(data2.data(),99);
    test.u64(n).raw(data2.data(),n).u32(42).raw(nullptr,0).raw(data2.data(),99);
    check(a==b && ref.done()==test.done() && ref.done()==test.done(),"part boundary");
  }
  std::cout<<"tap and whole-group controls passed\n";
}
}
int main(int argc,char** argv) try {
  using namespace palladion::pq;
  if (argc==2 && std::string_view(argv[1])=="--controls") { boundaries(); return 0; }
  check(argc==5,"expected package steps stock|direct eager|lazy");
  lazy=std::string_view(argv[4])=="lazy";
  check(lazy || std::string_view(argv[4])=="eager","bad fallback mode");
  check(std::string_view(argv[3])=="direct" || std::string_view(argv[3])=="stock","use real Encoder");
  policy=std::string_view(argv[3])=="direct"?DirectOnly:Baseline;
  trial(argv[1],std::stoul(argv[2]));
} catch (const std::exception& e) { std::cerr<<e.what()<<'\n'; return 1; }
