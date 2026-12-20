#include "gather-probe.inc" // pinned opening.cpp, including Probe::Anchor
#include "gather.h"
#include "binding.h"
#include <ranges>

namespace palladion::pq::opening {
namespace {
using resource::Binding;

// Check all seven before touching the previous opening. Active ordering
// includes empty resources even though they do not own paint ranks.
bool same_program(const scene::FrameDescription& f,unsigned first_step) {
  if (!f.view || f.overlay.size()!=8) return false;
  for (const auto& s:f.overlay)
    if (!s || s->header) return false;
  auto keys=[](const auto& s) {
    return s->draws | std::views::filter(Binding::active)
                    | std::views::transform([](const auto* d){return Binding::key(*d);});
  };
  try {
    for (unsigned k=first_step+1;k<=7;++k)
      if (!std::ranges::equal(keys(f.overlay[first_step]),keys(f.overlay[k]))) return false;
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

// Two poses remain equivalent iff no observed rank separates them.
// Refine the seven-bit set on each observation; omit empty support.
struct RoleSets {
  std::array<uint8_t,7> sets{127};
  unsigned count=1;
  U live=0;
  void split(U bits) {
    if (!bits || bits==127) return;
    const auto before=count;
    for (unsigned j=0;j<before;++j) {
      const auto part=uint8_t(sets[j]&bits);
      if (part && part!=sets[j]) {
        sets[j]^=part;
        sets[count++]=part;
      }
    }
  }
  void observe(U bits) { live|=bits; split(bits); }
  // Turn membership into a pose -> row map; return one pose per row.
  U finish(std::array<uint8_t,7>& row) {
    row.fill(7);
    U reps=0;
    unsigned n=0;
    for (unsigned j=0;j<count;++j) {
      const U mask=sets[j]&live;
      if (!mask) continue;
      reps|=mask&-mask;
      sets[n]=uint8_t(mask);
      for (U m=mask;m;m&=m-1) row[std::countr_zero(m)]=uint8_t(n);
      ++n;
    }
    count=n;
    return reps;
  }
};

// One walk per changed rank, shared by opening refresh (K=1) and later
// poses (K=7). Advance over all raw groups including zero proof masks.
template<size_t K>
void scatter(const auto& a,const std::array<bool,K>& guarded,auto add,auto difference) {
  for (U i=0;i<a.paints.size();++i) {
    const U diff=difference(i);
    if (!diff) continue;
    for (U j=a.starts[i];j<a.starts[i+1];) {
      const U post=a.posts[j++];
      for (U m=post&255;m;m&=m-1,++j) {
        const auto page=a.page(post>>8,m&-m);
        for (U steps=diff;steps;steps&=steps-1) {
          const auto s=std::countr_zero(steps);
          add(page,s,guarded[s] ? a.posts[j] : UINT32_MAX);
        }
      }
    }
  }
}

template<size_t K>
void nominate(const auto& a,const std::array<retained::View,K>& palette,
              const std::array<bool,K>& guarded,std::vector<std::array<U,K>>& lanes,
              size_t* updates=nullptr) {
  scatter(a,guarded,[&](U page,unsigned s,U mask) {
    lanes.at(page)[s]|=mask;
    if (updates) ++*updates;
  },[&](U i) {
    U diff=0;
    for (size_t s=0;s<K;++s)
      if (std::memcmp(a.paints[i].color,palette[s].paint(i).color,sizeof(Paint::color)))
        diff|=1u<<s;
    return diff;
  });
}

namespace opening_pixel {
using namespace render::tier0;
#include "gather-state.inc"
constexpr size_t reset_bytes=sizeof(Pixel::fm)+sizeof(Pixel::fc)+sizeof(Pixel::sc);

// Only admitted dense k0 bindings reach this path. Tag the private
// opening palette at seed, not the producer's live binding. On hot hits
// finish checking the entire guard before rebinding any rank.
size_t direct(auto& a,const retained::View& current,bool seed,std::vector<uint8_t>& changed,
              std::vector<U>& edits,Gather::Cost& cost) {
  auto fb=current;
  if (seed) {
    for (U i=0;i<a.paints.size();++i) a.paints[i].entity=i+1;
    fb.paints=a.paints;
  } else {
    a.compiled=a.compiled && std::ranges::equal(a.paints,current.paints,prior::compatible);
    edits.assign(a.raw.size(),0);
    scatter<1>(a,{a.compiled},[&](U page,unsigned,U mask){ edits.at(page)|=mask; },[&](U i) {
      auto& old=a.paints[i];
      const auto& next=current.paints[i];
      if (std::memcmp(old.color,next.color,sizeof(Paint::color))) {
        old=next; // also replace fixed colour, opaque flag and label
        cost.opening_paint_writes+=sizeof(Paint);
        return 1u;
      }
      if (old.entity!=next.entity) {
        old.entity=next.entity;
        cost.opening_paint_writes+=sizeof(U);
      }
      return 0u;
    });
  }

  int sb[4];
  for (int k=0;k<4;++k) sb[k]=int((fb.sample_bits>>(8*k))&255);
  for (U t=0;t<fb.columns.size();++t) {
    if (!fb.columns[t]) continue;
    const U* h=fb.tiles.data()+4*t;
    const U first=h[0],count=h[1],dbase=h[2],complex4=h[3];
    for (U m=fb.columns[t];m;m&=m-1) {
      const U d=a.page(t,m&-m);
      // Each page has a unique ordinal. Once gathered in a register,
      // its candidate word can be replaced by the exact difference.
      const U candidates=seed ? UINT32_MAX : edits[d];
      if (!candidates) continue;
      ++cost.opening_pages;
      cost.opening_sites+=std::popcount(candidates);
      U exact=0;
      for (U bits_left=candidates;bits_left;bits_left&=bits_left-1) {
        const U i=std::countr_zero(bits_left);
        const int lx=8*std::countr_zero(m)+int(i%8), ly=int(i/8);
        Pixel s;
#include "gather-pixel.inc"
        Record value;
        for (U channel=0;channel<4;++channel) {
          value[channel]=std::bit_cast<uint16_t>(_Float16(acc[channel]));
          value[4+channel]=std::bit_cast<uint16_t>(_Float16(1.f-s.t[channel]));
        }
        if (seed) a.owners[32*d+i]=s.entity;
        else {
          if (value==a.raw[d][i]) continue;
          exact|=1u<<i;
        }
        a.raw[d][i]=value;
      }
      if (!seed) {
        edits[d]=exact;
        if (exact) changed[t]|=uint8_t(m&-m);
      }
    }
  }
  if (seed) {
    for (size_t i=0;i<a.paints.size();++i) a.paints[i].entity=current.paints[i].entity;
    cost.opening_paint_writes=2*sizeof(U)*a.paints.size(); // tag + restore
  }
  // Named scratch, not a stack-frame estimate. Stock per-command
  // arithmetic and allocator metadata excluded on both paths.
  return sizeof(fb)+sizeof(sb)+sizeof(Pixel)+4*sizeof(float)+sizeof(Record);
}
}  // namespace opening_pixel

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
               std::vector<uint8_t>& changed,std::vector<U>& edits,Gather::Cost& cost) {
  std::vector<std::array<U,1>> touched;
  if (seed) {
    for (U i=0;i<a.paints.size();++i) a.paints[i].entity=i+1;
    v.paints=a.paints;
  } else {
    edits.assign(a.raw.size(),0);
    touched.resize(a.raw.size());
    const bool guarded=a.compiled && std::ranges::equal(a.paints,v.paints,prior::compatible);
    nominate<1>(a,{v},{guarded},touched);
  }
  Batch b;
  auto flush=[&] {
    ++cost.opening_calls;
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
      ++cost.opening_pages;
      cost.opening_sites+=std::popcount(mask);
      b.pages[b.size]=8*t+std::countr_zero(m);
      b.ordinals[b.size]=d;
      b.masks[b.size++]=mask;
      if (b.size==b.pages.size()) flush();
    }
  if (b.size) flush();
  cost.opening_clear=cost.opening_pages*32*36;
  cost.opening_planes=cost.opening_sites*36;
  cost.opening_read=cost.opening_sites*(seed ? 36 : 32);
  cost.opening_paint_writes=a.paints.size()*(sizeof(Paint)+(seed ? sizeof(U) : 0));
  return b.bytes(pool)+touched.capacity()*sizeof(touched.front());
}
}  // namespace

Gather::Gather(ThreadPool& pool,PathResource paths,Lookup mode,Refresh opening_mode)
    : probe(pool,std::move(paths)),lookup(mode),refresh_mode(opening_mode) {}

const Surface& Gather::opening() const {
  if (!last_pose) throw std::logic_error("unpaired exposure");
  return *probe.anchor;
}

retained::View Gather::view(unsigned k) const {
  if (!last_pose) throw std::logic_error("unpaired exposure");
  if (!k || k>7) throw std::out_of_range("later pose");
  auto v=*last_pose;
  const auto n=v.paints.size();
  if (work.dense) {
    if (k<7) v.paints=std::span<const Paint>(staged).subspan((k-1)*n,n);
  } else if (work.rows) {
    const auto row=paint_row[k-1];
    if (row==7) return v;
    v.offsets=std::span<const uint16_t>(offsets).subspan(row*n,n);
    // Rebase once per view, not per lookup. One pose may cross from
    // producer slots into the overflow vector in the middle of a row.
    const auto skip=first[k-1];
    const auto front=std::min<size_t>(skip,v.recycled.size());
    v.recycled=v.recycled.subspan(front);
    v.spill=v.spill.subspan(skip-front);
  } else if (!directory.empty()) {
    const auto stride=(n+31)/32;
    v.blocks=std::span<const retained::View::Block>(directory).subspan((k-1)*stride,stride);
  }
  return v;
}

std::span<const uint8_t> Gather::changed() const {
  return last_pose ? probe.changed() : std::span<const uint8_t>{};
}

// The independent Probe oracle still uses its original init and build.
// Move the donor out until refresh finishes: a throw cannot leave a
// partly rewritten opening eligible for another hot hit.
bool Gather::advance(const scene::FrameDescription& f,unsigned first_step) {
  if (probe.anchor.use_count()>1) throw std::logic_error("opening still in use");
  auto a=std::move(probe.anchor);
  const auto v=probe.producer.build(f,first_step);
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
  if (refresh_mode==Refresh::Inline) {
    work.setup_bytes=std::max(work.setup_bytes,
        opening_pixel::direct(*a,v,seed,probe.different,probe.edits,work));
  } else {
    work.setup_bytes=std::max(work.setup_bytes,
        refresh(*a,v,seed,probe.pool,probe.different,probe.edits,work));
    if (!std::ranges::equal(a->paints,v.paints,prior::compatible)) a->compiled=false;
    std::ranges::copy(v.paints,a->paints.begin());
  }
  work.opening_resets=work.opening_sites*opening_pixel::reset_bytes;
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
  stage(f,v);
  return true;
}

// Same_program authenticated the complete order, including empty resources.
// Reuse the producer's exact positive-occurrence -> paint projection; a
// transparent occurrence, by contrast, is not in that order at all.
void Gather::stage(const scene::FrameDescription& f,retained::View v) {
  using Block=retained::View::Block;
  const auto& a=*probe.anchor;
  v.paints=a.paints;
  const auto [sources,slots]=probe.producer.recycle();
  const size_t n=slots.size(), stride=(n+31)/32;
  auto visit=[&](auto emit) {
    for (U s=0;s<7;++s) {
      size_t i=0, rank=0;
      for (const auto* d:f.overlay[s+1]->draws) {
        if (!Binding::active(d)) continue;
        if (rank<n && sources[rank]==i) emit(s,rank++,*d);
        ++i;
      }
      if (rank!=n) throw std::logic_error("incomplete pose binding");
    }
  };

  // A full 65,536-rank row might not fit alongside the inherit sentinel.
  // Keep the independent block path at that boundary and as a paired arm.
  const bool direct=lookup==Lookup::Direct16 && n && n<=UINT16_MAX;
  struct Role { uint8_t edited, colour; };
  std::vector<Role> roles(direct ? n : 0);
  if (!direct) directory.resize(7*stride);
  size_t colours=0;
  std::array<bool,7> guarded;
  guarded.fill(a.compiled);
  visit([&](U s,size_t i,const auto& draw) {
    if (direct) {
      if (!i) first[s]=U(work.edits);
    } else if (!(i%32)) directory[s*stride+i/32].first=U(work.edits);
    const auto p=Binding::paint(draw);
    if (p==a.paints[i]) return;
    if (!prior::compatible(a.paints[i],p)) guarded[s]=false;
    if (direct) {
      roles[i].edited|=uint8_t(1u<<s);
      // Save a second seven-palette scan. Labels affect the view but
      // cannot cause either a colour or a point-alpha nomination.
      if (std::memcmp(a.paints[i].color,p.color,sizeof(Paint::color))) {
        roles[i].colour|=uint8_t(1u<<s);
        ++colours;
      }
    } else directory[s*stride+i/32].bits|=1u<<(i%32);
    if (work.edits<n) slots[work.edits]=p;
    ++work.edits;
  });

  // Share ordinal addresses, never values. For nominations neither
  // labels nor equal edit counts prove equality; also match the guard.
  RoleSets edits, colours_used;
  std::array<uint8_t,7> mask_row;
  U representatives=0;
  if (direct) {
    U guard=0;
    for (unsigned s=0;s<7;++s) guard|=U(guarded[s])<<s;
    colours_used.split(guard);
    for (const auto& r:roles) {
      edits.observe(r.edited);
      colours_used.observe(r.colour);
    }
    edits.finish(paint_row);
    work.rows=edits.count;
    representatives=colours_used.finish(mask_row);
    members=colours_used.sets;
    work.mask_rows=colours_used.count;
    // Zero roles, edit/colour RMW, support scans and small directories.
    work.schedule_bytes=2*sizeof(Role)*n+2*(work.edits+colours)+sizeof(first)
                        +sizeof(paint_row)+sizeof(members);
    work.nomination_bytes=2*sizeof(Paint::color)*work.edits+n;
  } else {
    // Zero blocks, overwrite prefixes, RMW edit bits.
    work.schedule_bytes=directory.size()*(sizeof(Block)+sizeof(U))+2*sizeof(U)*work.edits;
  }
  const size_t overflow=work.edits>n ? work.edits-n : 0;
  const size_t index=direct ? work.rows*n*sizeof(uint16_t)+sizeof(first)+sizeof(paint_row)
                            : directory.size()*sizeof(Block);
  work.dense=index+overflow*sizeof(Paint)>6*n*sizeof(Paint);
  if (work.dense) {
    work.rows=0;
    std::vector<Block>().swap(directory);
    staged.reserve(6*n);
    visit([&](U s,size_t i,const auto& draw) {
      if (s==6) slots[i]=Binding::paint(draw);
      else staged.push_back(Binding::paint(draw));
    });
    v.paints=slots;
  } else {
    if (work.rows) {
      offsets.reserve(work.rows*n);
      for (size_t s=0;s<work.rows;++s) {
        U ordinal=0;
        for (const auto& r:roles)
          offsets.push_back((r.edited&edits.sets[s]) ? uint16_t(++ordinal) : uint16_t{0});
      }
      work.schedule_bytes+=offsets.size()*(1+sizeof(uint16_t));
      work.base_bytes=sizeof(U)+sizeof(uint8_t);
    }
    if (overflow) {
      staged.reserve(overflow);
      size_t seen=0;
      visit([&](U s,size_t i,const auto& draw) {
        const bool edited=direct ? (roles[i].edited&(1u<<s))!=0
                                 : (directory[s*stride+i/32].bits&(1u<<(i%32)))!=0;
        if (edited && seen++>=n) staged.push_back(Binding::paint(draw));
      });
      work.schedule_bytes+=7*n*(direct ? 1 : sizeof(U));
    }
    v.recycled=slots.first(std::min(work.edits,n));
    v.spill=staged;
    work.lookup_bytes=direct ? (work.rows ? sizeof(uint16_t) : 0) : sizeof(Block);
  }
  work.index_bytes=directory.size()*sizeof(Block)+offsets.size()*sizeof(uint16_t);
  work.recycled_bytes=(work.dense ? n : v.recycled.size())*sizeof(Paint);
  work.spill_bytes=staged.size()*sizeof(Paint);
  work.palette_bytes=directory.capacity()*sizeof(Block)+staged.capacity()*sizeof(Paint)
                    +offsets.capacity()*sizeof(uint16_t)+(work.rows ? sizeof(first)+sizeof(paint_row) : 0);
  work.local_bytes=sizeof(guarded)+sizeof(Paint)+roles.capacity()*sizeof(Role)
                   +sizeof(edits)+sizeof(colours_used)+sizeof(mask_row);
  if (direct) {
    packed.resize(a.raw.size()*work.mask_rows);
    scatter(a,guarded,[&](U page,unsigned s,U mask) {
      packed.at(page*work.mask_rows+mask_row[s])|=mask;
      ++work.mask_updates;
    },[&](U i){ return roles[i].colour&representatives; });
    last_pose.emplace(v);
  } else {
    lanes.resize(a.raw.size());
    last_pose.emplace(v);
    work.mask_rows=7;
    work.local_bytes+=sizeof(std::array<retained::View,7>);
    work.nomination_bytes=7*n*(2*sizeof(Paint::color)+work.lookup_bytes);
    nominate<7>(a,{view(1),view(2),view(3),view(4),view(5),view(6),view(7)},guarded,lanes,
                &work.mask_updates);
  }
}

bool Gather::build(const scene::FrameDescription& f,bool external) {
  return bind(f,external,0);
}

bool Gather::bind(const scene::FrameDescription& f,bool external,unsigned first_step) {
  const bool consecutive=last_pose.has_value() && !tail && first_step==0;
  tail=first_step!=0;
  last_pose.reset();
  full=true;
  work={};
  std::vector<Masks>().swap(lanes);
  std::vector<U>().swap(packed);
  std::vector<retained::View::Block>().swap(directory);
  std::vector<Paint>().swap(staged);
  std::vector<uint16_t>().swap(offsets);
  // Release the fallback cursor before a new exposure. A mixed
  // opening may have left an ordinary view borrowing the producer.
  probe.ordinary.reset();
  probe.patch.reset();
  probe.skip_opening();
  std::vector<U>().swap(probe.selected);
  std::vector<U>().swap(probe.edits);
  if (external || !same_program(f,first_step)) return false;
  if (!advance(f,first_step)) return false;
  if (!consecutive) {
    full=true;
    std::ranges::fill(probe.different,0);
  }
  for (size_t j=0;j<opening().raw.size();++j) {
    U any=0;
    for (size_t row=0;row<work.mask_rows;++row) {
      const auto mask=lanes.empty() ? packed[j*work.mask_rows+row] : lanes[j][row];
      any|=mask;
      work.nominations+=std::popcount(mask)*(lanes.empty() ? std::popcount(members[row]) : 1);
    }
    work.nominated_union+=std::popcount(any);
  }
  work.mask_bytes=sizeof(Masks)*lanes.capacity()+sizeof(U)*packed.capacity();
  work.mask_expand_bytes=sizeof(Masks)*opening().raw.size(); // one local result per group, not retained
  const size_t metadata=(work.rows ? sizeof(first)+sizeof(paint_row) : 0)
                        +(lanes.empty() ? sizeof(members) : 0);
  work.staged_bytes=work.index_bytes+metadata+work.recycled_bytes+work.spill_bytes+
                    sizeof(Masks)*lanes.size()+sizeof(U)*packed.size();
  work.temporary_bytes=probe.different.capacity()+probe.edits.capacity()*sizeof(U)+work.palette_bytes+work.mask_bytes;
  // The expanded 28-byte page is owned by the consumer's scratch.
  if (lanes.empty()) work.temporary_bytes+=sizeof(members);
  work.stage_peak_bytes=work.temporary_bytes+work.local_bytes;
  return true;
}
}  // namespace palladion::pq::opening
