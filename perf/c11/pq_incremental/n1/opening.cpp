#include "opening.h"
#include "prior.h"

#include <algorithm>
#include <bit>
#include <cstring>
#include <stdexcept>
#include <utility>

namespace palladion::pq::opening {
using namespace render::tier0;
namespace {
using U=uint32_t;
constexpr size_t headers=30*270;
constexpr U absent=UINT32_MAX;
static_assert(sizeof(Record)==16 && sizeof(Page)==512);

void resolve_pages(retained::View v,std::span<const U> pages,ThreadPool& pool,Overlay& image) {
  if (pages.empty()) return; // an empty span means unrestricted in the mirror
  v.pages=pages;
  v.width=v.wide_w=8;
  v.tiles_x=1;
  v.tiles_y=int(pages.size());
  v.height=kTileRows*v.tiles_y;
  retained::resolve(v,pool,image);
}

U tile(unsigned x,unsigned y) { return y/4*30+x/64; }
U lane(unsigned x,unsigned y) { return y%4*8+x%8; }
U bit(unsigned x) { return 1u<<((x%64)/8); }

U index(U start,U mask,U b) {
  return (mask&b) ? start+std::popcount(mask&(b-1)) : absent;
}

Page pack_page(const Overlay& image,size_t j) {
  Page page;
  for (size_t p=0;p<32;++p) {
    const size_t off=(32*j+p)*4;
    for (size_t c=0;c<4;++c) {
      page[p][c]=std::bit_cast<uint16_t>(_Float16(image.rgba[off+c]));
      page[p][4+c]=std::bit_cast<uint16_t>(_Float16(image.alpha_at[off+c]));
    }
  }
  return page;
}

// Page addresses are (original 64x4 header number * 8 + local group).
// Scan the 8,100-byte directory, never a dense image.
std::vector<U> select_pages(std::span<const uint8_t> mask) {
  std::vector<U> pages;
  for (U t=0;t<mask.size();++t)
    for (U m=mask[t];m;m&=m-1) pages.push_back(t*8+std::countr_zero(m));
  return pages;
}

template<class F>
void spans(const retained::View& s,F visit) {
  for (U t=0;t<s.columns.size();++t) {
    const auto* h=s.tiles.data()+4*t;
    for (U j=0;j<h[1];++j) {
      const U word=s.commands.at(2*(size_t(h[0])+j));
      const U first=(word>>7)&7, last=(word>>13)&7;
      visit(word>>16,(t<<8)|((255u<<first)&(255u>>(7-last))),size_t(h[0])+j);
    }
  }
}
}  // namespace

struct Probe::Anchor : Surface {
  static_assert(headers<=65536);
  std::vector<U> starts, posts; // guarded mask : header (16 bits) : ordinary mask
  bool compiled=false;

  void compile(const retained::View& s) {
    auto proof=prior::compile(s);
    auto cursor=starts;
    spans(s,[&](U rank,U post,size_t ci) {
      posts.at(cursor[rank]++)=post|(U(proof.at(ci).white)<<24);
    });
    compiled=true;
  }

  size_t bytes() const {
    return sizeof(Anchor)+sizeof(U)*(starts.capacity()+posts.capacity()+address.capacity()+owners.capacity())
        +sizeof(Paint)*paints.capacity()+sizeof(Page)*raw.capacity();
  }
  U page(U t,U b) const { return index(address[t]>>8,address[t]&255,b); }

  bool init(const retained::View& s,ThreadPool& pool,size_t limit) {
    size_t pages=0;
    for (auto m:s.columns) pages+=std::popcount(m);
    const size_t n=s.paints.size(), commands=s.commands.size()/2;
    if (commands>UINT32_MAX ||
        sizeof(Anchor)+4*(n+1+commands+headers+32*pages)+sizeof(Paint)*n+sizeof(Page)*pages>limit)
      return false;
    starts.resize(n+1);
    posts.resize(commands);
    address.resize(headers);
    paints.assign(s.paints.begin(),s.paints.end());
    raw.resize(pages);
    owners.resize(32*pages);
    if (bytes()>limit) return false;

    spans(s,[&](U rank,U,size_t){ ++starts.at(rank+1); });
    for (size_t i=1;i<starts.size();++i) starts[i]+=starts[i-1];
    auto cursor=starts;
    spans(s,[&](U rank,U post,size_t){ posts.at(cursor[rank]++)=post; });
    U base=0;
    for (U t=0;t<headers;++t) {
      address[t]=(base<<8)|s.columns[t];
      base+=std::popcount(s.columns[t]);
    }

    // Stock point_update writes an entity on every positive bit-zero
    // contact. Tag the anchor once, preserving *all* paint arithmetic.
    auto tags=paints;
    for (U i=0;i<n;++i) tags[i].entity=i+1;
    auto tagged=s;
    tagged.paints=tags;
    const auto selected=select_pages(s.columns);
    Overlay image;
    resolve_pages(tagged,selected,pool,image);
    for (size_t j=0;j<pages;++j) raw[j]=pack_page(image,j);
    std::copy(image.entity.begin(),image.entity.end(),owners.begin());
    return true;
  }
};

Probe::Probe(ThreadPool& p, PathResource paths,size_t bound)
    : pool(p),producer(p,std::move(paths)),limit(bound),different(headers) {}
Probe::~Probe()=default;

std::shared_ptr<const Surface> Probe::pin() const {
  if (ordinary || !paired || !anchor) throw std::logic_error("no paired surface");
  if (patch) return patch;
  return anchor;
}

bool Probe::build(const scene::FrameDescription& f,size_t k) {
  ordinary.reset();
  work={};
  std::fill(different.begin(),different.end(),0);
  std::vector<U>().swap(selected);
  patch.reset();
  if (!k && anchor.use_count()>1) throw std::logic_error("opening still in use");
  if (!k) paired=false;
  const auto v=producer.build(f,k);
  const auto disposition=producer.last().result;
  if (disposition==retained::Result::Installed) {
    paired=false;
    anchor.reset(); // never use allocation addresses as a program epoch
  }
  if (anchor) work.bytes=anchor->bytes();
  auto fallback_here=[&] { ordinary.emplace(v); return false; };
  if (v.temporary || (k && !paired)) return fallback_here();
  if (!anchor) {
    auto fresh=std::make_shared<Anchor>();
    if (!fresh->init(v,pool,limit)) return fallback_here();
    anchor=std::move(fresh);
    work.seed=paired=true;
    work.bytes=anchor->bytes();
    work.pages=work.candidates=anchor->raw.size();
    return true;
  }

  auto& a=*anchor;
  if (k) {
    patch=std::make_shared<Surface>();
    patch->address.resize(headers);
  }
  work.pages=a.raw.size();
  // High posting bytes are valid only for this opening's opacity
  // classes and a wholly white stack at both ends. Keep the low byte
  // so a single incompatible pose needs no recompile or guess.
  const bool guarded=std::equal(a.paints.begin(),a.paints.end(),v.paints.begin(),v.paints.end(),
                                prior::compatible);
  if (guarded && !a.compiled) a.compile(v);
  std::vector<uint8_t> mask(headers);
  for (size_t i=0;i<v.paints.size();++i) {
    // At this producer, normalized premultiplied floats uniquely determine
    // fixed colour and the opaque flag. Labels never affect a Y5 record.
    if (!std::memcmp(a.paints[i].color,v.paints[i].color,sizeof(Paint::color))) continue;
    ++work.ranks;
    work.postings+=a.starts[i+1]-a.starts[i];
    for (U j=a.starts[i];j<a.starts[i+1];++j) {
      U post=a.posts[j];
      mask[(post>>8)&65535]|=guarded ? uint8_t(post>>24) : uint8_t(post);
    }
  }
  selected=select_pages(mask);
  work.candidates=selected.size();
  if (!selected.empty()) {
    Overlay image;
    resolve_pages(v,selected,pool,image);
    for (size_t j=0;j<selected.size();++j) {
      const U t=selected[j]/8,b=1u<<(selected[j]%8);
      auto& base=a.raw.at(a.page(t,b));
      auto page=pack_page(image,j);
      if (k) {
        const U first=U(patch->changes.size());
        U lanes=0;
        for (U i=0;i<32;++i) if (page[i]!=base[i]) {
          lanes|=1u<<i;
          patch->changes.push_back(page[i]);
        }
        if (!lanes) continue;
        auto& entry=patch->address[t];
        if (!entry) entry=U(patch->blocks.size())<<8;
        entry|=b;
        patch->blocks.push_back({first,lanes});
      } else {
        if (page==base) continue;
        base=page; // only opening advances the retained records
      }
      ++work.changed;
      different[t]|=uint8_t(b);
    }
  }
  if (!k) {
    if (!guarded) a.compiled=false;
    std::copy(v.paints.begin(),v.paints.end(),a.paints.begin());
    paired=true;
  }
  return true;
}

Record Probe::record(unsigned x,unsigned y) const {
  const U t=tile(x,y),b=bit(x);
  if (patch) {
    const auto entry=patch->address[t];
    const U d=index(entry>>8,entry&255,b);
    if (d!=absent) {
      if (auto* r=patch->override_at(32*d+lane(x,y))) return *r;
    }
  }
  const U p=anchor->page(t,b);
  return p==absent ? Record{} : anchor->raw[p][lane(x,y)];
}

U Probe::pick(unsigned x,unsigned y) const {
  const U p=anchor->page(tile(x,y),bit(x));
  if (p==absent) return 0;
  return anchor->pick(32*p+lane(x,y));
}
}  // namespace palladion::pq::opening
