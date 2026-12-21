#pragma once
// Private opt-in successor to pan_source.h. One object belongs to
// one identified batch (eight display poses OR the true opening).
// No source snapshot, recipe pointers or previous package survive.
#include <bit>
#include <functional>
#include <memory>
#include <zstd.h>

namespace palladion::pq::roam {
class PagedGate final : private Gate {
  static constexpr U width=64;
  // Columns: local path ID, flags, label, placement[6], RGBA[4],
  // and, for strokes, scene map[6], width and miter limit. No object
  // addresses or padding on tape. Keep signed zero and every input bit.
  using Page=std::array<std::array<U,width>,21>;
  using AffineBits=std::array<U,6>;
  static_assert(sizeof(Page)==width*84 && sizeof(curve::Affine)==sizeof(AffineBits));
  struct Range { U base,count,page; };
  struct Hot { U index; Draw draw; };
  std::vector<Range> poses;
  std::vector<U> reach,offset;
  std::vector<uint8_t> tape;
  std::vector<Hot> live;
  size_t rawPages=0,reads=0,readBytes=0,restored=0,hits=0,comparisons=0;
  size_t coldDesc=0,coldPaths=0,setup=0,encPeak=0,decPeak=0;

  // The mask from Gate::measure is contiguous. Empty does not mean
  // unknown. The tight flag includes an unsupported, full-screen
  // fallback; it is NOT evidence that the recipe is already live.
  static U pack(Reach b) {
    const U l=b.mask ? U(std::countr_zero(b.mask)) : 0;
    const U r=std::bit_width(b.mask);
    demand(r<=30 && (1u<<r)-(1u<<l)==b.mask && 0<=b.top && b.top<=b.end && b.end<=270);
    return l|(r<<5)|(U(b.top)<<10)|(U(b.end)<<19)|(U(b.tight)<<28);
  }
  static Reach unpack(U v) {
    return {int((v>>10)&511),int((v>>19)&511),
            (1u<<((v>>5)&31))-(1u<<(v&31)),bool(v&(1u<<28))};
  }
  static void storeAffine(Page& page,U j,U first,const curve::Affine& a) {
    const auto bits=std::bit_cast<AffineBits>(a);
    for (U k=0;k<6;++k) page[first+k][j]=bits[k];
  }
  static curve::Affine readAffine(const Page& page,U j,U first) {
    AffineBits bits;
    for (U k=0;k<6;++k) bits[k]=page[first+k][j];
    return std::bit_cast<curve::Affine>(bits);
  }
  void store(Page& p,U j,U path,const Draw& d,const Recipe& r) {
    demand(!r.ready);
    p[0][j]=path;
    p[1][j]=U(d.rule);
    p[2][j]=d.entity;
    storeAffine(p,j,3,d.transform);
    for (U k=0;k<4;++k) p[9+k][j]=std::bit_cast<U>(d.color[k]);
    if (r.pen>=0) {
      const auto& pen=pens.at(r.pen);
      p[1][j]|=2u|(U(pen.style.cap)<<8)|(U(pen.style.join)<<16);
      storeAffine(p,j,13,pen.scene);
      p[19][j]=std::bit_cast<U>(pen.style.width);
      p[20][j]=std::bit_cast<U>(pen.style.miter_limit);
    }
  }
  Draw restore(const Page& p,U j,Recipe& r) {
    ++restored;
    const U flags=p[1][j];
    Draw d;
    d.path=&lists.paths.at(p[0][j]);
    d.rule=FillRule(flags&1);
    d.entity=p[2][j];
    d.transform=readAffine(p,j,3);
    for (U k=0;k<4;++k) d.color[k]=std::bit_cast<float>(p[9+k][j]);
    if (flags&2) {
      // Gate::measure and Gate::expand need only this one pen. Its
      // slot can be overwritten as soon as the outline is produced.
      r.pen=0;
      pens.resize(1);
      pens[0]={readAffine(p,j,13),{std::bit_cast<float>(p[19][j]),
               curve::Cap((flags>>8)&255),curve::Join((flags>>16)&255),
               std::bit_cast<float>(p[20][j])}};
    }
    return d;
  }

  void freeze() {
    demand((slots.size()==1 || slots.size()==8) && reach.empty() && !work.expanded);
    Gate::storage(coldPaths,coldDesc);
    // Index the original path deque before any deferred stroke appends.
    // Deque end insertion preserves all original references.
    using Path=const curve::Path*;
    std::vector<std::pair<Path,U>> ids;
    ids.reserve(lists.paths.size());
    for (const auto& p:lists.paths) ids.emplace_back(&p,U(ids.size()));
    const std::less<Path> less;
    std::sort(ids.begin(),ids.end(),[&](auto a,auto b){return less(a.first,b.first);});
    const auto id=[&](Path p) {
      auto i=std::lower_bound(ids.begin(),ids.end(),p,[&](auto entry,Path q){
        return less(entry.first,q);
      });
      demand(i!=ids.end() && i->first==p);
      return i->second;
    };
    std::unique_ptr<ZSTD_CCtx,decltype(&ZSTD_freeCCtx)> enc(ZSTD_createCCtx(),ZSTD_freeCCtx);
    demand(bool(enc));
    std::vector<uint8_t> tmp(ZSTD_compressBound(sizeof(Page)));
    size_t pages=0;
    for (const auto& group:slots) pages+=(group.size()+width-1)/width;
    poses.reserve(slots.size());
    reach.reserve(work.inputs);
    offset.reserve(pages+1);
    offset.push_back(0);
    for (size_t k=0;k<slots.size();++k) {
      const auto& draws=lists.steps.at(k).draws;
      poses.push_back({U(reach.size()),U(draws.size()),U(offset.size()-1)});
      for (U start=0;start<draws.size();start+=width) {
        Page page{};
        for (U j=0;j<width && start+j<draws.size();++j) {
          const auto& d=draws[start+j];
          const auto& r=slots[k][start+j];
          reach.push_back(pack(r.reach));
          store(page,j,id(d.path),d,r);
        }
        size_t len=ZSTD_compressCCtx(enc.get(),tmp.data(),tmp.size(),&page,sizeof(page),1);
        demand(!ZSTD_isError(len));
        encPeak=std::max(encPeak,ZSTD_sizeof_CCtx(enc.get()));
        if (len>=sizeof(page)) {
          len=sizeof(page);
          std::memcpy(tmp.data(),&page,len);
          ++rawPages;
        }
        tape.insert(tape.end(),tmp.begin(),tmp.begin()+len);
        demand(tape.size()<=UINT32_MAX);
        offset.push_back(U(tape.size()));
      }
    }
    demand(reach.size()==work.inputs && offset.size()==pages+1);
    // Deliberately charge eager bridge construction even though no
    // full descriptor array is resident during a subsequent pan.
    setup=bytes(ids)+bytes(poses)+bytes(reach)+bytes(offset)+bytes(tmp)+sizeof(Page)
          +encPeak+bytes(tape)+tape.size();
    decltype(tape)(tape.begin(),tape.end()).swap(tape);
    decltype(lists.steps){}.swap(lists.steps);
    decltype(slots){}.swap(slots);
    decltype(pens){}.swap(pens);
  }

  PagedGate()=default;
 public:
  using Gate::work;
  PagedGate(const schema::FrameSnapshot& snap,const PathResource& lookup):Gate(snap,lookup) {
    freeze();
  }
  std::vector<pqbeam::pan::Post> select(size_t k,std::span<const U> ids) {
    std::vector<pqbeam::pan::Post> out;
    if (ids.empty()) return out;
    const Area area(ids);
    const auto [base,n,pageBase]=poses.at(k);
    std::unique_ptr<ZSTD_DCtx,decltype(&ZSTD_freeDCtx)> dec(nullptr,ZSTD_freeDCtx);
    Page page;
    U loaded=UINT32_MAX;
    for (U i=0;i<n;++i) {
      ++work.scans;
      const U index=base+i;
      auto& code=reach[index];
      const Reach box=unpack(code);
      if (!area.hits(box)) continue;
      auto hot=std::lower_bound(live.begin(),live.end(),index,[&](const Hot& a,U x) {
        ++comparisons;
        return a.index<x;
      });
      if (hot!=live.end() && hot->index==index) ++hits;
      else {
        const U which=pageBase+i/width;
        if (loaded!=which) {
          const auto len=offset[which+1]-offset[which];
          const auto* data=tape.data()+offset[which];
          if (len==sizeof(Page)) std::memcpy(&page,data,len);
          else {
            if (!dec) dec.reset(ZSTD_createDCtx());
            demand(bool(dec));
            demand(ZSTD_decompressDCtx(dec.get(),&page,sizeof(page),data,len)==sizeof(page));
            decPeak=std::max(decPeak,ZSTD_sizeof_DCtx(dec.get()));
          }
          ++reads;
          readBytes+=len;
          loaded=which;
        }
        Recipe r;
        Draw draw=restore(page,i%width,r);
        if (!box.tight) {
          const auto tight=measure(draw,r,nullptr);
          code=pack(tight);
          if (!area.hits(tight)) continue;
        }
        if (r.pen>=0) expand(draw,r);
        hot=live.insert(hot,Hot{index,draw});
      }
      out.push_back({i,hot->draw});
      ++work.posts;
    }
    return out;
  }
  size_t storage(size_t& paths,size_t& desc) const {
    Gate::storage(paths,desc);
    desc+=bytes(poses)+bytes(reach)+bytes(offset)+bytes(tape)+bytes(live);
    return sizeof(*this)+paths+desc;
  }
  size_t report(const char* role) const {
    size_t paths,desc;
    const auto total=storage(paths,desc);
    const auto& c=work;
    std::cout<<"panRecipes role="<<role<<" input="<<c.inputs<<" strokes="<<c.pens
             <<" expanded="<<c.expanded<<" device_points="<<c.device_points
             <<" outline_points="<<c.points<<" controls="<<c.controls<<" corners="<<c.corners
             <<" refined="<<c.refined<<" fallback="<<c.fallback<<" scans="<<c.scans
             <<" posts="<<c.posts<<" resource_B="<<c.fetch<<" descriptor_B="<<desc
             <<" paths_B="<<paths<<" retained_B="<<total<<'\n';
    std::cout<<"panPages role="<<role<<" pages="<<offset.size()-1<<" raw_pages="<<rawPages
             <<" backing_B="<<bytes(tape)<<" reaches_B="<<bytes(reach)
             <<" directory_B="<<bytes(offset)+bytes(poses)<<" live="<<live.size()
             <<" live_B="<<bytes(live)<<" hits="<<hits<<" comparisons="<<comparisons
             <<" loads="<<reads<<" read_B="<<readBytes<<" decoded_B="<<reads*sizeof(Page)
             <<" restored="<<restored<<" cold_descriptors_B="<<coldDesc
             <<" cold_paths_B="<<coldPaths<<" freeze_extra_B="<<setup
             <<" encoder_B="<<encPeak<<" decode_scratch_B="<<sizeof(Page)+decPeak<<std::endl;
    return total;
  }
  static void checkPages();
};
} // namespace palladion::pq::roam
#include "beam_pages_test.h"
