#include <memory>
// CPU, view-independent inputs. All geometry is polygonal and in device
// units. No claim for a changing projection or for translated Bézier solves.
#include "rows.h"
#include <iostream>
#include <numeric>
#include <string_view>
namespace palladion::pq::pan {
using P=curve::Point;
using Path=curve::Path;
using N=uint64_t;
using U=uint32_t;
struct Planes {
  N pixels=0,rgb=0,alpha=0,id=0;
  void compare(const Overlay& old,const Overlay& now,int dx,int dy=0) {
    for (int y=0;y<old.height;++y) for (int x=0;x<old.width;++x) {
      if (x+dx<0 || x+dx>=now.width || y+dy<0 || y+dy>=now.height) continue;
      int i=y*old.width+x,j=(y+dy)*now.width+x+dx;
      pixels+=std::memcmp(&old.rgba[4*i],&now.rgba[4*j],16)!=0;
      alpha+=std::memcmp(&old.alpha_at[4*i],&now.alpha_at[4*j],16)!=0;
      id+=old.entity[i]!=now.entity[j];
      bool changed=false;
      for (int k=0;k<3;++k)
        changed|=int(old.rgba[4*i+k]*255+.5f)!=int(now.rgba[4*j+k]*255+.5f);
      rgb+=changed;
    }
  }
};
Overlay render(StripBuilder& b,ThreadPool& pool,const DisplayList& list) {
  StripBuffer buf;
  Overlay out;
  b.build(list,{},buf);
  resolve(buf,pool,out);
  return out;
}
void add(DisplayList& list,const Path& p,int x,int y,U id,bool second=false) {
  list.draws.push_back({&p,Affine::translate(float(x),float(y)),
                        second?std::array<float,4>{0,.25f,0,.25f}:std::array<float,4>{1,1,1,1},
                        FillRule::NonZero,id});
}
// Include the same XY vertices translated *exactly* across a power
// of two. Slopes are small. Only the 8192 case changes precision branch.
void challenge(ThreadPool& pool,StripBuilder& builder) {
  for (int boundary:{256,8192}) for (int twice=0;twice<=1;++twice) {
    bool found=false;
    for (int i=0;i<4096 && !found;++i) {
      int den=boundary==256?4096:1024;
      float a=(i*131%den)/float(den), b=(i*4253%den)/float(den);
      Path p;
      p.move_to({253+a,1}).line_to({254+b,11}).line_to({248,12}).line_to({248,1}).close();
      DisplayList left{boundary+64,16,{}},right{boundary+64,16,{}};
      for (int j=0;j<=twice;++j) {
        add(left,p,boundary-256,0,j+1,j!=0); add(right,p,boundary-252,0,j+1,j!=0);
      }
      for (auto point:p.points()) {
        auto l=left.draws.front().transform.apply(point);
        auto r=right.draws.front().transform.apply(point);
        require(double(r.x)-l.x==4. && r.y==l.y,"vertex placement");
      }
      auto x=render(builder,pool,left), y=render(builder,pool,right);
      Planes diff;
      diff.compare(x,y,4);
      if (diff.rgb || diff.alpha || diff.id) {
        found=true;
        std::cout<<"cross "<<boundary<<' '<<twice+1<<' '<<i<<' '<<diff.pixels<<' '<<diff.rgb
                 <<' '<<diff.alpha<<' '<<diff.id<<std::endl;
      }
    }
    require(found,"missing binade witness");
  }
}
constexpr int C=32;
// If x is unchanged every x operation is identical. Otherwise
// require the whole path plus rounding margin in one positive
// power-of-two band for both placements.
bool matches(int a,int b,int x,int y) {
  if ((x-a)%4 || (y-b)%4) return false;
  if (x==a) return true;
  unsigned l=unsigned(std::min(a,x)+2);
  unsigned r=unsigned(std::max(a,x)+C-2);
  return std::bit_width(l)==std::bit_width(r) && r<8192;
}
// Guarded islands: the support of any draw is at least three pixels
// inside its own slot. All edges have working interior margins to
// exclude shared 4x4 tiles across slots.
constexpr int W=1920,H=192,R=24,cols=48,rows=6,count=cols*rows;
struct Pixel {
  float color[4],alpha[4];
  U id;
  void get(const Overlay& o,int i) {
    std::memcpy(color,&o.rgba[4*i],16);
    std::memcpy(alpha,&o.alpha_at[4*i],16);
    id=o.entity[i];
  }
  bool same(const Overlay& o,int i) const {
    return !std::memcmp(color,&o.rgba[4*i],16) &&
           !std::memcmp(alpha,&o.alpha_at[4*i],16) && id==o.entity[i];
  }
};
static_assert(sizeof(Pixel)==36);
// Fixed-size palette compression for storage only. Admission does not
// compare any pixels. A full payload still reaches the output before
// declining to cache it.
struct Encoded {
  int x=0,y=0;
  bool valid=false;
  std::array<uint8_t,C*R> index;
  std::array<Pixel,176> dictionary;
};
struct Slot {
  int x=0,y=0;
  bool valid=false;
  std::array<Pixel,C*R> image;
};
using Cache=std::array<Slot,count>;
static_assert(sizeof(Cache)<(8u<<20));

struct Icon {
  std::array<Path,3> shapes;
  static bool safe(const Path& p) {
    auto& pts=p.points();
    if (pts.size()<3 || p.verbs().size()!=pts.size()+1 || p.verbs().back()!=curve::Verb::Close) return false;
    for (size_t i=0;i<pts.size();++i) {
      if (p.verbs()[i]!=(i?curve::Verb::Line:curve::Verb::Move)) return false;
      auto [x,y]=pts[i]; auto v=pts[(i+1)%pts.size()];
      if (!(x>=4 && x<=C-4 && y>=4 && y<=R-4 &&
            x*1024==std::floor(x*1024) && y*1024==std::floor(y*1024))) return false;
      float dy=std::fabs(y-v.y);
      if (dy && std::fabs(x-v.x)>32*dy) return false;
    }
    return true;
  }
  void create(int i) {
    float a=float((i*137+87)%1024)/1024, b=float((i*379+129)%1024)/1024;
    shapes[0].move_to({4+a,5}).line_to({18+b,6}).line_to({15+a,17}).line_to({6+b,20}).close();
    shapes[1].move_to({9+b,4}).line_to({26+a,12}).line_to({10+a,18}).close();
    shapes[2].move_to({23+a,5}).line_to({27+b,7}).line_to({24+a,19}).line_to({22+b,15}).close();
    for (auto& p:shapes) require(safe(p),"domain");
  }
  void place(DisplayList& list,int x,int y,int i) const {
    for (int j=0;j<3;++j) add(list,shapes[j],x,y,3*i+j+1,j==1);
  }
};
struct Request { int x,y; };
struct Counts {
  N unique=0,writes=0,hashes=0,probes=0,rejected=0,reads=0;
  N admitted{},checks{},programs{},dirty{},commands{},fresh{},dense{},segments{},ref_edges{};
  N naive_pix{},naive_rgb{},new_bytes{},workspace{},temp{};
};
constexpr int ways=4;
using Multi=std::array<Encoded,count*ways>;
static_assert(sizeof(Multi)<(8u<<20));
void save(Encoded& e,const Slot& s,Counts& n) {
  std::array<uint8_t,512> table{};
  size_t used=0;
  for (U k=0;k<s.image.size();++k) {
    ++n.hashes;
    auto& p=s.image[k];
    U h=0;
    for (auto word:std::bit_cast<std::array<U,9>>(p)) h=(h^word)*0x9e3779b1u;
    h=(h>>23)&511;
    for (;;h=(h+1)&511) {
      ++n.probes;
      if (!table[h]) {
        if (used==e.dictionary.size()) {
          e.valid=false; ++n.rejected;
          return;
        }
        e.dictionary[used]=p;
        table[h]=uint8_t(++used);
        n.writes+=sizeof(Pixel);
      } else if (std::memcmp(&p,&e.dictionary[table[h]-1],sizeof p)) continue;
      e.index[k]=table[h]-1;
      ++n.writes;
      break;
    }
  }
}
void playback(const char* name,ThreadPool& pool,StripBuilder& builder,
              const std::array<Icon,count>& icons,const std::vector<Request>& scene,bool compressed=false) {
  std::unique_ptr<Cache> cache;
  std::unique_ptr<Multi> bank;
  if (compressed) bank=std::make_unique<Multi>(); else cache=std::make_unique<Cache>();
  std::array<std::vector<Request>,count> history; // unlimited oracle only
  Counts n;
  LocalRows local(pool);
  std::vector<Pixel> output(W*H);
  Overlay previous;
  Request old{};
  for (auto [dx,dy]:scene) {
    require(dx>=0 && dx+C*cols<=W && dy>=0 && dy+R*rows<=H,"outside certified stage");
    DisplayList list{W,H,{}},changed{W,H,{}};
    std::array<bool,W/64*H/4> want{};
    std::array<bool,count> update{};
    for (int i=0;i<count;++i) {

      int x=i%cols*C+dx,y=i/cols*R+dy;
      icons[i].place(list,x,y,i);
      ++n.checks;
      auto& seen=history[i];
      if (!std::ranges::any_of(seen,[&](auto v){return matches(v.x,v.y,x,y);})) {
        seen.push_back({x,y});
        ++n.unique;
      }
      auto hit=[&](auto& slot){
        if (slot.valid && matches(slot.x,slot.y,x,y)) return true;
        slot.x=x; slot.y=y; slot.valid=true;
        return false;
      };
      if (compressed?hit((*bank)[i*ways+x%ways]):hit((*cache)[i])) {
        ++n.admitted;
        continue;
      }
      icons[i].place(changed,x,y,i);
      update[i]=true;
      for (int r=y/4;r<=(y+R-1)/4;++r) for (int k=x/64;k<=(x+C-1)/64;++k)
        want[r*(W/64)+k]=true;
    }
    Overlay subset;
    std::vector<U> cells;
    for (U k=0;k<want.size();++k) if (want[k]) cells.push_back(k);
    if (!cells.empty()) {
      Rows stats;
      auto sparse=local.assemble(changed,cells,stats);
      resolve(sparse,pool,subset);
      ++n.programs;
      n.commands+=sparse.commands.size()/2;
      n.segments+=sparse.stats.segments;
      n.dirty+=cells.size();
      n.workspace=std::max(n.workspace,N(local.workspace()));
      n.temp=std::max(n.temp,N(cells.size()*64*4*sizeof(Pixel)));
    }
    Rank rank(want.size(),cells);
    std::fill(output.begin(),output.end(),Pixel{});
    for (int i=0;i<count;++i) {
      int x=i%cols*C+dx,y=i/cols*R+dy;
      Slot scratch;
      auto& slot=compressed?scratch:(*cache)[i];
      if (update[i]) {
        for (int j=0;j<R;++j) for (int k=0;k<C;++k) {
          int u=x+k,v=y+j;
          int loc=rank.find(v/4*(W/64)+u/64);
          if (loc<0) throw std::runtime_error("slot not refreshed");
          slot.image[j*C+k].get(subset,loc*256+(v%4)*64+u%64);
        }
        n.new_bytes+=sizeof(slot.image);
        if (compressed) save((*bank)[i*ways+x%ways],slot,n);
        else n.writes+=sizeof(slot.image);
      } else if (compressed) {
        auto& e=(*bank)[i*ways+x%ways];
        for (size_t k=0;k<e.index.size();++k) slot.image[k]=e.dictionary.at(e.index[k]);
        n.reads+=e.index.size();
      }
      for (int j=0;j<R;++j)
        std::memcpy(&output[(y+j)*W+x],&slot.image[j*C],C*sizeof(Pixel));
    }
    // Reference and naive translation diagnostics, after all decisions.
    StripBuffer truth;
    builder.build(list,{},truth);
    n.fresh+=truth.stats.commands; n.dense+=truth.tiles.size()/4; n.ref_edges+=truth.stats.segments;
    Overlay expected;
    resolve(truth,pool,expected);
    for (int i=0;i<W*H;++i) if (!output[i].same(expected,i))
      throw std::runtime_error(std::string(name)+" stale pixel "+std::to_string(i));
    if (!previous.rgba.empty()) {
      Planes bad;
      bad.compare(previous,expected,dx-old.x,dy-old.y);
      n.naive_pix+=bad.pixels;
      n.naive_rgb+=bad.rgb;
    }
    previous=std::move(expected);
    old={dx,dy};
  }
  std::cout<<name<<'\t'<<scene.size()<<'\t'<<n.checks<<'\t'<<n.admitted<<'\t'<<n.programs
           <<'\t'<<n.dirty<<'\t'<<n.dense<<'\t'<<n.commands<<'\t'<<n.fresh<<'\t'<<n.segments
           <<'\t'<<n.ref_edges<<'\t'<<n.naive_pix<<'\t'<<n.naive_rgb<<'\t'<<(compressed?sizeof(Multi):sizeof(Cache))
           <<'\t'<<n.new_bytes<<'\t'<<n.workspace<<'\t'<<n.temp<<'\t'<<n.unique<<'\t'<<n.writes<<'\t'<<n.hashes
           <<'\t'<<n.probes<<'\t'<<n.rejected<<'\t'<<n.reads<<'\n';
  if (compressed && scene.size()==96 && scene[1].x==1)
    require(n.segments< n.ref_edges/4,"ordered phase bank did not amortize");
}
void controls(ThreadPool& pool,StripBuilder& builder) {
  require(!matches(224,0,228,0) && matches(264,0,268,0) &&
          !matches(264,0,265,0) && matches(0,0,0,4) && !matches(264,0,264,2),
          "misclassified schedule");
  Encoded budget;
  Slot noisy;
  Counts pressure;
  for (U i=0;i<noisy.image.size();++i) noisy.image[i].id=i+1;
  budget.valid=true;
  save(budget,noisy,pressure);
  require(!budget.valid && pressure.rejected==1,"dictionary overflow");
  Path bend;
  bend.move_to({4,4}).quad_to({8,10},{10,5}).close();
  require(!Icon::safe(bend),"unsupported curve");
  std::array<Icon,count> icons;
  for (int i=0;i<count;++i) icons[i].create(i);
  std::cout<<"case\tpositions\tchecks\tadmitted\tbuilds\tcells\tdense\tcommands\tfresh"
             "\tsegments\tstock_edges\tnaive_pixels\tnaive_rgb\tcache\tupdated_bytes\tworkspace\tpacked_output\tunique\twrites\thashes\tprobes\tbypass\tdecodes\n";
  std::vector<Request> aligned,random,unit,phases,vertical;
  for (int i=0;i<96;++i) {
    aligned.push_back({4*i,0});
    random.push_back({4*((i*37)%96),0});
    unit.push_back({i,0});
    phases.push_back({4*(i%24)+i/24,0});
    if (i<=12) vertical.push_back({0,4*i});
  }
  playback("aligned",pool,builder,icons,aligned);
  playback("shuffled",pool,builder,icons,random);
  playback("unit",pool,builder,icons,unit);
  playback("phase_order",pool,builder,icons,phases);
  playback("ordered_bank",pool,builder,icons,unit,true);
  playback("vertical",pool,builder,icons,vertical);
}
}
int main() try {
  using namespace palladion::pq::pan;
  palladion::render::tier0::ThreadPool pool(1);
  palladion::render::tier0::StripBuilder builder(pool);
  challenge(pool,builder);
  controls(pool,builder);
} catch(const std::exception& e) { std::cerr<<e.what()<<'\n'; return 1; }
