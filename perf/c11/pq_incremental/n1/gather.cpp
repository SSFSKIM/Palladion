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

bool Gather::build(const scene::FrameDescription& f,bool external) {
  const bool consecutive=last_pose.has_value();
  last_pose.reset();
  full=true;
  work={};
  std::vector<Masks>().swap(lanes);
  std::vector<Paint>().swap(staged);
  if (external || !same_program(f)) return false;
  const bool compiled=probe.anchor && probe.anchor->compiled;
  if (!probe.build(f,0)) {
    probe.ordinary.reset(); // do not retain a bypass program
    return false;
  }
  auto& a=*probe.anchor;
  const auto& w=probe.last();
  const size_t n=a.paints.size();
  work.program_bytes=probe.program_cost().retained_bytes;
  work.anchor_bytes=w.bytes;
  work.retained_bytes=work.program_bytes+work.anchor_bytes;
  bool proof_built=!compiled && a.compiled;
  std::array<bool,7> guarded{};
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
    if (k==1) {
      // Compile only under the OPENING's opaque classes; a later pose
      // may differ, in which case it must read every raw span instead.
      if (!a.compiled && std::ranges::all_of(a.paints,[](const Paint& p) {
            return prior::compatible(p,p);
          })) {
        auto base=v;
        base.paints=a.paints;
        a.compile(base);
        proof_built=true;
      }
      staged.reserve(6*n);
    }
    guarded[k-1]=a.compiled && std::ranges::equal(a.paints,v.paints,prior::compatible);
    if (k<7) staged.insert(staged.end(),v.paints.begin(),v.paints.end());
    else {
      lanes.resize(w.pages);
      last_pose.emplace(v);
    }
  }

  // One CSR walk per changed rank, not per pose. The words after each
  // header advance by the RAW span width even for zero guarded masks.
  std::array<std::span<const Paint>,7> palette;
  for (unsigned s=0;s<7;++s) palette[s]=view(s+1).paints;
  for (size_t i=0;i<n;++i) {
    U diff=0;
    for (unsigned s=0;s<7;++s)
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
  for (const auto& page:lanes) {
    U any=0;
    for (U mask:page) {
      any|=mask;
      work.nominations+=std::popcount(mask);
    }
    work.nominated_union+=std::popcount(any);
  }
  full=!consecutive || w.seed;
  if (full) std::ranges::fill(probe.different,0);

  // Capacities live during grouped replay, separate from the independent
  // oracle. k0 paints live in anchor, k7 in program; neither counted twice.
  work.palette_bytes=sizeof(Paint)*staged.capacity();
  work.mask_bytes=sizeof(Masks)*lanes.capacity();
  work.staged_bytes=sizeof(Paint)*staged.size()+sizeof(Masks)*lanes.size();
  const auto directory=probe.different.capacity()+sizeof(U)*probe.selected.capacity();
  work.temporary_bytes=directory+work.palette_bytes+work.mask_bytes;

  // Separate setup estimate: stock miss construction is out of scope.
  // Account for k0 Overlay (all page slots, even with selective lanes),
  // cursor/tags/selected OR mask/touched/lanes. Seed selection grows by
  // doubling on the test STL. Proof + max(cells,cursor) precedes staging.
  const size_t q=w.candidates;
  const size_t image=q ? q*32*36+sizeof(uint64_t)*probe.pool.size() : 0;
  const size_t cursor=sizeof(U)*(n+1);
  const size_t extra=w.seed ? cursor+n*sizeof(Paint)+sizeof(U)*(q ? std::bit_ceil(q) : 0)
                            : headers+sizeof(U)*(w.pages+q);
  const size_t proof=proof_built ? sizeof(prior::Proof)*(last_pose->commands.size()/2)
                                   +std::max(cursor,256*sizeof(prior::Cell)) : 0;
  work.setup_bytes=directory+std::max(image+extra,proof);
  return true;
}
}  // namespace palladion::pq::opening
