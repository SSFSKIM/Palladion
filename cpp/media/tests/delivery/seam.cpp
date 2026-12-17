// Closed-file test of localized code differences, not a renderer or player.
#include <algorithm>
#include <array>
#include <bit>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <unistd.h>
#include <vector>
#include "palladion/media/video.h"
extern "C" {
#include <libavformat/avformat.h>
#include <libavcodec/avcodec.h>
}

using Bytes=std::vector<uint8_t>;
using Frames=std::vector<Bytes>;
using RGB=std::array<int,3>;
struct Pair {const char* name; RGB joined,split;};
// FD10 AgX L=0/12, advisor's 355f466a8 CPU witness. Placement is synthetic.
constexpr Pair agx{"agx",{113,105,105},{84,78,78}};
constexpr Pair green{"green",{105,105,105},{105,78,105}};
constexpr Pair gray{"gray",{105,105,105},{78,78,78}};
constexpr int W=128,H=72,N=W*H;
constexpr int phases=8;
enum Test {Point,Edge,Wide,Patch,Flash,Steady,Cancel,Count};
constexpr int length=Count*phases;
const char* label[]={"point","edge1","edge2","patch","flash","steady","cancel"};
struct Mark {
  Test test;
  int t,x,y;
  explicit Mark(int i):test(Test(i/phases)),t(i%phases),x(60+t),y(28+(t/4)) {}
};

static Bytes pattern(int i,bool split,Pair levels) {
  Mark m(i);
  Bytes out(4*N);
  for (int y=0;y<H;y++) for (int x=0;x<W;x++) {
    int dx=x-m.x,dy=y-m.y;
    int a=105;
    bool change=false;
    switch (m.test) {
      case Point: change=dx==0 && dy==0; break;
      case Edge: case Wide: {
        int w=m.test==Wide?2:1;
        if (dx>=w) a=40; // moving vertical edge
        change=dx>=0 && dx<w && dy>=0 && dy<16;
        break;
      }
      case Patch: change=dx>=0 && dx<2 && dy>=0 && dy<2; break;
      case Flash: change=m.t==3 && x==63 && y==31; break;
      case Steady: break; // same resolved target in both sequences
      case Cancel: case Count: break;
    }
    RGB rgb=a==105 && m.test!=Cancel?levels.joined:RGB{a,a,a};
    if (split && change) rgb=levels.split;
    // Counterexample: opposite nearly constant-luma shifts, either
    // sharing a chroma sample or straddling the alignment boundary.
    if (split && m.test==Cancel && !dy) {
      if (dx==0) rgb={196,78,105};
      if (dx==1) rgb={14,132,105};
    }
    int p=4*(y*W+x);
    for (int c=0;c<3;c++) out[p+c]=rgb[c];
    out[p+3]=255;
  }
  return out;
}

// Slang adapter. Source Load is modeled as UNORM8 → float, not sRGB decode.
namespace stock {
using namespace palladion::media;
using std::clamp;
using std::floor;
using uint=uint32_t;
struct uint2 { uint x,y; };
struct uint3 { uint x,y,z; };
struct float3 {
  float x,y,z;
  float3 operator+(float3 b) const { return {x+b.x,y+b.y,z+b.z}; }
  float3 operator*(float s) const { return {x*s,y*s,z*s}; }
  void operator+=(float3 b) { *this=*this+b; }
};
static float dot(float3 v,const float* row) { return v.x*row[0]+v.y*row[1]+v.z*row[2]; }
#include "rows.inc"
struct { Rows u; const uint8_t* src; } gSource;
struct { uint nv12[N*3/8]; } gBuffer;
static float3 texel(uint x,uint y) {
  auto p=gSource.src+4*(y*W+x);
  return {p[0]/255.f,p[1]/255.f,p[2]/255.f};
}
#include "buffer.inc"
static Bytes convert(const Bytes& rgba) {
  static_assert(std::endian::native==std::endian::little);
  gSource={rows(VideoFormat{W,H,{30,1}},W),rgba.data()};
  std::memset(&gBuffer,0xa5,sizeof gBuffer);
  for (uint y=0;y<H/2;y++) for (uint x=0;x<W/4;x++) csBuffer({x,y,0});
  Bytes out(N*3/2);
  std::memcpy(out.data(),gBuffer.nv12,out.size());
  return out;
}
}

// Algebraic reference in double, no shader word addressing. Track the
// closest half-code so an agreement at a rounding tie isn't generalized.
static double margin=1.;
static void reference(const Bytes& rgba,const Bytes& nv) {
  auto check=[](double v,int seen) {
    margin=std::min(margin,std::abs((v-std::floor(v))-0.5));
    assert(int(std::floor(v+.5))==seen);
  };
  for (int y=0;y<H;y+=2) for (int x=0;x<W;x+=2) {
    double cb=0,cr=0;
    for (int iy=0;iy<2;iy++) for (int ix=0;ix<2;ix++) {
      int j=(y+iy)*W+x+ix;
      auto p=rgba.data()+4*j;
      double l=.2126*p[0]+.7152*p[1]+.0722*p[2];
      check(16+219*l/255,nv[j]);
      cb+=p[2]-l;
      cr+=p[0]-l;
    }
    int pos=N+y/2*W+x;
    check(128+224*cb/(8*255*.9278),nv[pos]);
    check(128+224*cr/(8*255*.7874),nv[pos+1]);
  }
}

static int pts(int i) { return (1000*i+15)/30; }
static void encode(const char* path,bool rgb,const Frames& src) {
  auto codec=avcodec_find_encoder(AV_CODEC_ID_FFV1);
  auto c=avcodec_alloc_context3(codec);
  auto in=av_frame_alloc();
  auto pkt=av_packet_alloc();
  assert(c && in && pkt && codec);
  c->width=in->width=W;
  c->height=in->height=H;
  c->time_base={1,30};
  c->pix_fmt=rgb?AV_PIX_FMT_BGRA:AV_PIX_FMT_YUV420P;
  in->format=c->pix_fmt;
  c->thread_count=1;
  c->level=3;
  c->flags|=AV_CODEC_FLAG_GLOBAL_HEADER;
  c->color_primaries=AVCOL_PRI_BT709;
  c->color_trc=AVCOL_TRC_IEC61966_2_1;
  if (!rgb) {
    c->color_range=AVCOL_RANGE_MPEG;
    c->colorspace=AVCOL_SPC_BT709;
    c->chroma_sample_location=AVCHROMA_LOC_CENTER;
  }
  assert(avcodec_open2(c,codec,nullptr)==0 && av_frame_get_buffer(in,32)==0);
  AVFormatContext* mux=nullptr;
  assert(avformat_alloc_output_context2(&mux,nullptr,"matroska",path)==0);
  auto st=avformat_new_stream(mux,nullptr);
  assert(st && avcodec_parameters_from_context(st->codecpar,c)==0);
  st->time_base={1,1000};
  st->avg_frame_rate={30,1};
  assert(avio_open(&mux->pb,path,AVIO_FLAG_WRITE)==0 && avformat_write_header(mux,nullptr)==0);
  assert(st->time_base.num==1 && st->time_base.den==1000);
  for (int i=0;i<length;++i) {
    assert(av_frame_make_writable(in)==0);
    const auto& s=src.at(i);
    for (int y=0;y<H;y++) {
      auto line=in->data[0]+y*in->linesize[0];
      if (rgb) {
        std::memcpy(line,s.data()+4*W*y,4*W);
        for (int x=0;x<W;x++) std::swap(line[x*4],line[x*4+2]);
      } else std::memcpy(line,s.data()+W*y,W);
    }
    if (!rgb) for (int k=0;k<2;k++) for (int y=0;y<H/2;y++) for (int x=0;x<W/2;x++)
      in->data[k+1][y*in->linesize[k+1]+x]=s[N+y*W+2*x+k];
    in->pts=i;
    assert(avcodec_send_frame(c,in)==0 && avcodec_receive_packet(c,pkt)==0 && pkt->pts==i);
    pkt->dts=pkt->pts=pts(i);
    pkt->duration=pts(i+1)-pts(i);
    pkt->stream_index=st->index;
    assert(av_interleaved_write_frame(mux,pkt)==0);
    av_packet_unref(pkt);
  }
  assert(avcodec_send_frame(c,nullptr)==0 && avcodec_receive_packet(c,pkt)==AVERROR_EOF);
  assert(av_write_trailer(mux)==0 && avio_closep(&mux->pb)==0);
  avformat_free_context(mux);
  av_packet_free(&pkt);
  av_frame_free(&in);
  avcodec_free_context(&c);
}

static Frames decode(const char* path,bool rgb,const Frames& want) {
  AVFormatContext* file=nullptr;
  assert(avformat_open_input(&file,path,nullptr,nullptr)==0 && file->nb_streams==1);
  auto stream=file->streams[0];
  auto par=stream->codecpar;
  assert(stream->time_base.num==1 && stream->time_base.den==1000);
  assert(par->codec_id==AV_CODEC_ID_FFV1 && par->width==W && par->height==H);
  assert(par->color_primaries==AVCOL_PRI_BT709 && par->color_trc==AVCOL_TRC_IEC61966_2_1);
  assert(rgb || (par->color_space==AVCOL_SPC_BT709 && par->color_range==AVCOL_RANGE_MPEG &&
                 par->chroma_location==AVCHROMA_LOC_CENTER));
  auto codec=avcodec_find_decoder(par->codec_id);
  auto c=avcodec_alloc_context3(codec);
  auto out=av_frame_alloc();
  auto pkt=av_packet_alloc();
  assert(codec && c && out && pkt && avcodec_parameters_to_context(c,par)==0);
  c->thread_count=1;
  c->err_recognition=AV_EF_EXPLODE|AV_EF_CRCCHECK;
  assert(avcodec_open2(c,codec,nullptr)==0);
  Frames result;
  int rc;
  while ((rc=av_read_frame(file,pkt))==0) {
    int i=int(result.size());
    assert(i<length && pkt->pts==pts(i) && pkt->stream_index==0);
    assert(avcodec_send_packet(c,pkt)==0 && avcodec_receive_frame(c,out)==0);
    assert(out->pts==pts(i) && out->width==W && out->height==H);
    assert(out->format==(rgb?AV_PIX_FMT_BGRA:AV_PIX_FMT_YUV420P));
    Bytes got(rgb?4*N:N*3/2);
    for (int j=0;j<N;j++) {
      auto r=out->data[0]+(j/W)*out->linesize[0];
      if (rgb) for (int k=0;k<4;k++)
        got[j*4+k]=r[4*(j%W)+(k%2?k:2-k)];
      else got[j]=r[j%W];
    }
    if (!rgb) for (int j=0;j<N/2;j++)
      got[N+j]=out->data[1+j%2][(j/W)*out->linesize[1+j%2]+(j%W)/2];
    assert(got==want.at(i));
    result.push_back(std::move(got));
    av_frame_unref(out);
    av_packet_unref(pkt);
  }
  assert(rc==AVERROR_EOF && result.size()==length);
  assert(avcodec_send_packet(c,nullptr)==0 && avcodec_receive_frame(c,out)==AVERROR_EOF);
  av_packet_free(&pkt);
  av_frame_free(&out);
  avcodec_free_context(&c);
  avformat_close_input(&file);
  std::printf("verified %s positions=%d bytes/position=%zu\n",path,length,result[0].size());
  return result;
}

// Two explicit reconstruction diagnostics; neither is part of FFV1.
// Chroma samples sit at (.5,.5) relative to the first pixel centre.
static RGB display(const Bytes& a,int x,int y,bool linear) {
  auto chroma=[&](int k) {
    auto at=[&](int u,int v) {
      return a[N+std::clamp(v,0,H/2-1)*W+2*std::clamp(u,0,W/2-1)+k]-128.;
    };
    if (!linear) return at(x/2,y/2);
    double u=(x-.5)/2,v=(y-.5)/2;
    int i=int(std::floor(u)),j=int(std::floor(v));
    double s=u-i,t=v-j;
    return (1-t)*((1-s)*at(i,j)+s*at(i+1,j))+t*((1-s)*at(i,j+1)+s*at(i+1,j+1));
  };
  double l=(a[y*W+x]-16.)/219;
  double r=l+2*.7874*chroma(1)/224,b=l+2*.9278*chroma(0)/224;
  auto code=[](double v){return std::clamp(int(std::floor(255*v+.5)),0,255);};
  return {code(r),code((l-.2126*r-.0722*b)/.7152),code(b)};
}

struct Diagnostic {
  int lo=999,hi=-999,spill=0,peak=0,green=0,side=0;
  void add(bool active,int dg,RGB a,RGB b) {
    int r=std::abs(a[0]-b[0]),g=a[1]-b[1],blue=std::abs(a[2]-b[2]);
    int m=std::max({r,std::abs(g),blue});
    if (active) {
      int aligned=dg>0?g:-g;
      lo=std::min(lo,aligned);
      hi=std::max(hi,aligned);
      side=std::max({side,r,blue});
    } else if (m) {
      ++spill;
      peak=std::max(peak,m);
      green=std::max(green,std::abs(g));
    }
  }
  void print() const {
    std::printf(" %d:%d/%d+%d:%d:%d",lo==999?0:lo,hi==-999?0:hi,side,spill,peak,green);
  }
};

static void compare(int i,Pair levels,const Bytes& a,const Bytes& b,const Bytes& y0,const Bytes& y1) {
  Mark m(i);
  int target=0,yl=0,yd=0,uv=0,du=0,dv=0;
  Diagnostic d[2];
  for (int j=0;j<N;j++) {
    int x=j%W,y=j/W;
    int dg=int(a[4*j+1])-b[4*j+1];
    bool active=dg!=0;
    target+=active;
    int dy=int(y0[j])-y1[j];
    yl+=dy!=0;
    yd=std::max(yd,std::abs(dy));
    if (!active || m.test==Cancel) assert(!dy);
    else {
      assert(dg==27 && a[4*j+1]==105 && b[4*j+1]==78);
      if (levels.split==green.split) assert(dy==16 || dy==17);
      else if (levels.split==gray.split) assert(dy==23 || dy==24);
      else assert(dy==24);
    }
    for (int k=0;k<2;k++) d[k].add(active,dg,display(y0,x,y,k),display(y1,x,y,k));
    if ((x|y)&1) continue;
    int p=N+y/2*W+x;
    int cb=std::abs(int(y0[p])-y1[p]),cr=std::abs(int(y0[p+1])-y1[p+1]);
    uv+=cb||cr;
    du=std::max(du,cb);
    dv=std::max(dv,cr);
    if (cb||cr) {
      bool inside=false;
      for (int off:{0,1,W,W+1}) inside|=a[4*(j+off)+1]!=b[4*(j+off)+1];
      assert(inside);
    }
  }
  if (m.test==Cancel) {
    assert(target==2 && !yl && (uv==(m.x%2?2:0)));
  } else {
    const int expected[]={1,16,32,4,m.t==3?1:0,0};
    assert(target==expected[m.test] && yl==target);
    if (!target) assert(a==b && y0==y1);
    if (target && levels.split==gray.split) assert(!uv && !d[0].spill && !d[1].spill);
    if (target) assert(d[0].lo>0 && d[1].lo>0);
    if (m.test==Point && levels.split==green.split) assert(uv==1 && d[0].spill==3);
  }
  std::printf("%s %s t=%d n=%d Y=%d:%d UV=%d:%d:%d",levels.name,label[m.test],m.t,target,yl,yd,uv,du,dv);
  d[0].print(); d[1].print();
  if (m.test==Edge || m.test==Wide) {
    // Signed joined minus split RGB at the unedited trailing neighbour.
    for (int k=0;k<2;k++) {
      RGB u=display(y0,m.x-1,m.y+5,k),v=display(y1,m.x-1,m.y+5,k);
      std::printf(" L%d=%d,%d,%d",k,u[0]-v[0],u[1]-v[1],u[2]-v[2]);
    }
  }
  std::puts("");
}

static void pair(Pair levels) {
  Frames rgba[2],nv[2];
  for (int s=0;s<2;s++) {
    for (int i=0;i<length;i++) {
      auto in=pattern(i,s,levels);
      auto video=stock::convert(in);
      reference(in,video);
      rgba[s].push_back(std::move(in));
      nv[s].push_back(std::move(video));
    }
    for (bool rgb:{true,false}) {
      char path[80];
      std::snprintf(path,sizeof path,"%s-%s-%s.mkv",levels.name,s?"split":"joined",rgb?"rgba":"nv12");
      auto& frames=rgb?rgba[s]:nv[s];
      encode(path,rgb,frames);
      frames=decode(path,rgb,frames);
    }
  }
  for (int i=0;i<length;i++) compare(i,levels,rgba[0][i],rgba[1][i],nv[0][i],nv[1][i]);
}

int main() {
  assert(std::getenv("PALLADION_RUNTIME_DIR") && chdir(std::getenv("PALLADION_RUNTIME_DIR"))==0);
  std::setvbuf(stdout,nullptr,_IOLBF,0);
  std::puts("Y=count:peak UV=pairs:peakCb:peakCr nearest,linear=alignedGmin:max/targetRBpeak+otherCount:RGBpeak:Gpeak");
  pair(agx);
  pair(green);
  pair(gray);
  std::printf("nearest analytic rounding boundary %.9f code\n",margin);
  std::puts("seam checks pass");
}
