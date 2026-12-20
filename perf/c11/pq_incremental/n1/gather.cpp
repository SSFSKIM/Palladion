#include "gather-probe.inc" // pinned opening.cpp, including Probe::Anchor
#include "gather.h"
#include "binding.h"
#include <ranges>

namespace palladion::pq::opening {
namespace {
using resource::Binding;

// Check all seven before touching the previous opening. Active ordering
// includes empty resources even though they do not own paint ranks.
bool same_program(const scene::FrameDescription& f) {
  if (!f.view || f.overlay.size()!=8) return false;
  for (const auto& s:f.overlay)
    if (!s || s->header) return false;
  auto keys=[](const auto& s) {
    return s->draws | std::views::filter(Binding::active)
                    | std::views::transform([](const auto* d){return Binding::key(*d);});
  };
  try {
    for (unsigned k=1;k<=7;++k)
      if (!std::ranges::equal(keys(f.overlay[0]),keys(f.overlay[k]))) return false;
  } catch (const std::invalid_argument&) {
    return false; // outside the private Direct Resource domain
  }
  return true;
}

// The white proof needs only the all-opaque union and common refinement,
// not the diagnostic suffix. Emit its masks directly into each rank's CSR
// in header/command order. No eight-mask Proof array per program.
size_t compile_white(auto& a,const retained::View& v) {
  auto cursor=a.starts;
  struct Cell { prior::Partition parts; prior::Barrier anywhere; };
  for (U t=0;t<v.columns.size();++t) {
    const auto* h=v.tiles.data()+4*t;
    if (!h[1]) continue;
    std::array<Cell,256> cells{};
    const auto end=size_t(h[0])+h[1];
    for (size_t ci=h[0];ci<end;++ci)
      prior::visit(v,h,ci,[&](U lane,uint8_t,prior::Effect e,bool opaque) {
        cells[lane].parts.refine(e.ink);
        if (opaque) cells[lane].anywhere.add(e);
      });
    for (size_t ci=h[0];ci<end;++ci) {
      auto& pos=cursor.at(v.commands[2*ci]>>16);
      const U post=a.posts.at(pos++), span=post&255;
      const auto count=std::popcount(span);
      std::fill_n(a.posts.begin()+pos,count,0u); // a previous class may have differed
      prior::visit(v,h,ci,[&](U lane,uint8_t bit,prior::Effect e,bool) {
        const auto& c=cells[lane];
        if (!c.anywhere.needs(e,c.parts.n<=kFragments)) return;
        auto& mask=a.posts.at(pos+std::popcount(span&(bit-1u)));
        mask|=1u<<(8*(lane%4)+(lane/4)%8);
      });
      pos+=count;
    }
  }
  a.compiled=true;
  return cursor.capacity()*sizeof(U)+256*sizeof(Cell);
}

// One walk per changed rank, shared by opening refresh (K=1) and later
// poses (K=7). Advance over all raw groups including zero proof masks.
template<size_t K>
void nominate(const auto& a,const std::array<std::span<const Paint>,K>& palette,
              std::vector<std::array<U,K>>& lanes) {
  std::array<bool,K> guarded{};
  for (size_t s=0;s<K;++s)
    guarded[s]=a.compiled && std::ranges::equal(a.paints,palette[s],prior::compatible);
  for (size_t i=0;i<a.paints.size();++i) {
    U diff=0;
    for (size_t s=0;s<K;++s)
      if (std::memcmp(a.paints[i].color,palette[s][i].color,sizeof(Paint::color)))
        diff|=1u<<s;
    if (!diff) continue;
    for (U j=a.starts[i];j<a.starts[i+1];) {
      const U post=a.posts[j++];
      for (U m=post&255;m;m&=m-1,++j) {
        auto& out=lanes.at(a.page(post>>8,m&-m));
        for (U steps=diff;steps;steps&=steps-1) {
          const auto s=std::countr_zero(steps);
          out[s]|=guarded[s] ? a.posts[j] : UINT32_MAX;
        }
      }
    }
  }
}

struct Batch {
  std::array<U,32> pages, ordinals, masks;
  Overlay image;
  size_t size=0;
  size_t bytes(ThreadPool& pool) const {
    return sizeof(*this)+sizeof(float)*(image.rgba.capacity()+image.alpha_at.capacity())
           +sizeof(U)*image.entity.capacity()+(image.width ? sizeof(uint64_t)*pool.size() : 0);
  }
};

// A seed must tag every lane, not just proof survivors. No reader exists
// while the anchor is being written, so its own palette can hold the tags.
size_t refresh(auto& a,retained::View v,bool seed,ThreadPool& pool,
               std::vector<uint8_t>& changed,std::vector<U>& edits,size_t& sites) {
  std::vector<std::array<U,1>> touched;
  if (seed) {
    for (U i=0;i<a.paints.size();++i) a.paints[i].entity=i+1;
    v.paints=a.paints;
  } else {
    edits.assign(a.raw.size(),0);
    touched.resize(a.raw.size());
    nominate<1>(a,{v.paints},touched);
  }
  Batch b;
  auto flush=[&] {
    resolve_pages(v,std::span(b.pages).first(b.size),pool,b.image,std::span(b.masks).first(b.size));
    for (size_t j=0;j<b.size;++j) {
      const U d=b.ordinals[j], page=b.pages[j];
      for (U m=b.masks[j];m;m&=m-1) {
        const U i=std::countr_zero(m);
        const auto value=pack_record(b.image,32*j+i);
        if (seed) a.owners[32*d+i]=b.image.entity[32*j+i];
        else {
          if (value==a.raw[d][i]) continue;
          edits[d]|=1u<<i;
          changed[page/8]|=uint8_t(1u<<(page%8));
        }
        a.raw[d][i]=value;
      }
    }
    b.size=0;
  };
  for (U t=0;t<v.columns.size();++t)
    for (U m=v.columns[t];m;m&=m-1) {
      const U d=a.page(t,m&-m);
      const U mask=seed ? UINT32_MAX : touched.at(d)[0];
      if (!mask) continue;
      sites+=std::popcount(mask);
      b.pages[b.size]=8*t+std::countr_zero(m);
      b.ordinals[b.size]=d;
      b.masks[b.size++]=mask;
      if (b.size==b.pages.size()) flush();
    }
  if (b.size) flush();
  return b.bytes(pool)+touched.capacity()*sizeof(touched.front());
}
}  // namespace

Gather::Gather(ThreadPool& pool,PathResource paths) : probe(pool,std::move(paths)) {}

const Surface& Gather::opening() const {
  if (!last_pose) throw std::logic_error("unpaired exposure");
  return *probe.anchor;
}

retained::View Gather::view(unsigned k) const {
  if (!last_pose) throw std::logic_error("unpaired exposure");
  if (!k || k>7) throw std::out_of_range("later pose");
  auto v=*last_pose;
  const auto n=v.paints.size();
  if (k<7) v.paints=std::span<const Paint>(staged).subspan((k-1)*n,n);
  return v;
}

std::span<const uint8_t> Gather::changed() const {
  return last_pose ? probe.changed() : std::span<const uint8_t>{};
}

// The independent Probe oracle still uses its original init and build.
// Move the donor out until refresh finishes: a throw cannot leave a
// partly rewritten opening eligible for another hot hit.
bool Gather::advance(const scene::FrameDescription& f) {
  if (probe.anchor.use_count()>1) throw std::logic_error("opening still in use");
  auto a=std::move(probe.anchor);
  const auto v=probe.producer.build(f,0);
  const auto& cost=probe.program_cost();
  if (cost.result==retained::Result::Installed) a.reset();
  if (v.temporary) {
    probe.anchor=std::move(a);
    return false;
  }
  const bool seed=!a;
  if (seed) {
    a=std::make_shared<Probe::Anchor>();
    if (!a->layout(v,probe.limit)) return false;
    work.setup_bytes=a->starts.size()*sizeof(U); // layout cursor
  }
  std::ranges::fill(probe.different,0);
  work.setup_bytes=std::max(work.setup_bytes,
      refresh(*a,v,seed,probe.pool,probe.different,probe.edits,work.opening_sites));
  if (!std::ranges::equal(a->paints,v.paints,prior::compatible)) a->compiled=false;
  std::ranges::copy(v.paints,a->paints.begin()); // unconditionally rebind labels
  if (!a->compiled && std::ranges::all_of(v.paints,[](const Paint& p){return prior::compatible(p,p);}))
    work.setup_bytes=std::max(work.setup_bytes,compile_white(*a,v));
  work.fetches=cost.fetches;
  work.builds=cost.result!=retained::Result::Hit;
  work.setup_bytes+=probe.different.capacity()+probe.edits.capacity()*sizeof(U);
  work.program_bytes=cost.retained_bytes;
  work.anchor_bytes=a->bytes();
  work.retained_bytes=work.program_bytes+work.anchor_bytes;
  full=seed;
  probe.anchor=std::move(a);
  return true;
}

bool Gather::build(const scene::FrameDescription& f,bool external) {
  const bool consecutive=last_pose.has_value();
  last_pose.reset();
  full=true;
  work={};
  std::vector<Masks>().swap(lanes);
  std::vector<Paint>().swap(staged);
  // Release the fallback cursor before a new exposure. A mixed
  // opening may have left an ordinary view borrowing the producer.
  probe.ordinary.reset();
  probe.patch.reset();
  probe.skip_opening();
  std::vector<U>().swap(probe.selected);
  std::vector<U>().swap(probe.edits);
  if (external || !same_program(f)) return false;
  if (!advance(f)) return false;
  if (!consecutive) {
    full=true;
    std::ranges::fill(probe.different,0);
  }
  const auto& a=*probe.anchor;
  staged.reserve(6*a.paints.size());
  // Producer's previous View expires at each bind. Copy six palettes,
  // then leave its seventh live for the whole spatial traversal.
  for (unsigned k=1;k<=7;++k) {
    auto v=probe.producer.build(f,k);
    if (probe.program_cost().result!=retained::Result::Hit) {
      probe.anchor.reset();
      probe.skip_opening();
      std::vector<Paint>().swap(staged);
      return false;
    }
    if (k<7) staged.insert(staged.end(),v.paints.begin(),v.paints.end());
    else {
      lanes.resize(a.raw.size());
      last_pose.emplace(v);
    }
  }

  std::array<std::span<const Paint>,7> palette;
  for (unsigned s=0;s<7;++s) palette[s]=view(s+1).paints;
  nominate(a,palette,lanes);
  for (const auto& page:lanes) {
    U any=0;
    for (U mask:page) {
      any|=mask;
      work.nominations+=std::popcount(mask);
    }
    work.nominated_union+=std::popcount(any);
  }
  // Capacities live during grouped replay, separate from the independent
  // oracle. k0 paints live in anchor, k7 in program; neither counted twice.
  work.palette_bytes=sizeof(Paint)*staged.capacity();
  work.mask_bytes=sizeof(Masks)*lanes.capacity();
  work.staged_bytes=sizeof(Paint)*staged.size()+sizeof(Masks)*lanes.size();
  work.temporary_bytes=probe.different.capacity()+probe.edits.capacity()*sizeof(U)+work.palette_bytes+work.mask_bytes;
  return true;
}
}  // namespace palladion::pq::opening
