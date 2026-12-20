// Independent CPU witness: immutable 64-wide static strips, one mobile
// stream per pose. Valid DisplayLists, standard Hybrid64. Backdrop and
// receiver invalidation on settings changes belong to the caller.
#pragma once
#include "palladion/render/tier0/resolve.h"
#include <array>
#include <cstddef>
#include <cstdint>
#include <iosfwd>
#include <memory>
#include <span>

namespace palladion::pq::motion {
#ifdef PLD_MOTION_1080
inline constexpr uint32_t width=1920,height=1080;
#else
inline constexpr uint32_t width=256,height=144;
#endif
inline constexpr uint32_t steps=8,cols=width/4,rows=height/4;
static_assert(width%64==0 && height%4==0);
using Frame=std::array<render::tier0::DisplayList,steps>;
struct Stream {
  const render::tier0::StripBuffer* source;
  std::span<const uint32_t> ordinal; // paint rank -> original zero-based draw
};
struct Cell {
  bool complex,reclassified;
  std::array<Stream,2> streams; // static, mobile; merge by ordinal
};

struct State;
struct Exposure {
  std::span<const uint32_t> labels; // opening only; paint.entity is ordinal + 1
  std::span<const uint8_t> current,previous; // mobile pose bits, previous union
  bool cold;
  // Global complexity is authoritative, not the individual stream headers.
  // Each stream remains a full original header. Select this cell's columns.
  Cell cell(uint32_t k,uint32_t id) const;
  const State* state;
};

enum class Route { Accepted, Mismatch, Broad, Unsupported };
struct Price {
  Route route=Route::Unsupported;
  bool cold=false;
  size_t movers=0, tracked=0, discovery_pairs=0, aliases=0, discovery_bytes=0;
  size_t slots=0, key_bytes=0, path_bytes=0, sublist_bytes=0, partition_slots=0;
  size_t builds=0, flat=0, stationary=0, mobile=0, repairs=0, draw_rows=0;
  size_t segments=0, pieces=0, counts=0, span_headers=0, span_words=0, marks=0;
  size_t edge_visits=0, silent=0, flips=0, switched=0, union_tests=0;
  size_t old_cells=0, new_cells=0, restore=0, dirty=0;
  size_t headers=0, commands=0, coverage=0, palettes=0, relocation=0;
  size_t retained=0, exposure=0, workspace=0, standby=0, buckets=0;
  size_t owner_bytes=0, selected=0, owner_tests=0, select_cmds=0, mask_bytes=0;
  size_t extra_segments=0, extra_words=0;
};
std::ostream& operator<<(std::ostream&,const Price&);

class Producer {
 public:
  enum class Repair { ResidentRows, OnDemand };
  explicit Producer(render::tier0::ThreadPool&,Repair=Repair::ResidentRows);
  ~Producer();
  // False => ordinary full production; the next success must overwrite
  // the receiver. Moving slot membership is a proposal, not trusted data.
  bool build(const Frame&,std::span<const uint8_t> moving);
  // Discover motion inside this exposure only. Former mobile ranks
  // stay mobile on holds. A new motion regime revokes the old donor.
  bool build(const Frame&);
  void reset();
  // Synchronous. Consume before any subsequent build, including a refusal.
  Exposure exposure() const;
  const Price& cost() const { return work; }
 private:
  // Only the owner of the pre-expansion proof can supply tagged
  // subsets; never mix a donor from another projection generation.
  friend class Projector;
  void retire_current();
  bool selected(const render::tier0::DisplayList* fixed,std::span<const render::tier0::DisplayList>,
                std::span<const uint8_t> moving,std::vector<uint32_t> labels);
  template<class Build>
  bool assemble(std::unique_ptr<State>,std::vector<uint32_t> labels,Build);
  bool produce(const Frame&,std::span<const uint8_t>,bool discover);
  render::tier0::ThreadPool& pool;
  Repair policy;
  std::unique_ptr<State> state;
  Price work;
};
} // namespace palladion::pq::motion
