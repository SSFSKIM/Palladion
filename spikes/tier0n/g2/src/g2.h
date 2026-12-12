// G2 on the GPU: model.h's function as six compute passes (shaders/g2_geom.slang, g2_fine.slang), from resident
// paths to the final RGBA8 frame (and b_s as halves when asked). The kernels equal the CPU model byte for byte.
//
// A frame packs its visible draws (alpha != 0, a non-empty path) in paint order, with the constants, into its slot's
// upload buffers; record() appends the passes to an encoder; finish() reads its counters after it completed: an
// overflow grows the regions and asks for the frame (and every frame recorded after it) to run again.
#pragma once
#include <array>
#include <cstdint>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "palladion/curve/path.h"
#include "palladion/render/tier0/display_list.h"
#include "tier0n/gpu.h"

namespace tier0n::g2 {

namespace t0 = palladion::render::tier0;

struct GpuOptions {
  bool bs = false;       // write b_s (four halves a pixel)
  uint32_t slots = 2;    // frames in flight
  bool capture = false;  // copy each frame's output to its slot's readback buffer, for read()
  int debug_x = -1, debug_y = -1;  // a pixel whose entries the fine pass records (GpuCounts::debug)
  bool lite = false;     // the fine kernel in about half the threadgroup memory (128 entries a tile)
  bool fp = false;       // G2_FLOAT: the float32 measurement variant (shaders/g2_common.slang), NOT G2's function
  bool fastdiv = false;  // G2_FASTDIV: the same function without the software 64-bit division (exact.slang)
  bool profile = false;  // the fine kernel with cycle counters (Vulkan with a shader clock; the counts in debug)
  uint32_t knob = 0;     // timing probes (C_KNOB): parts of the fine pass left out; the output is then wrong
  bool reuse = true;     // keep a tile's pixels when its key equals the key of what OUT holds (the previous frame)
  bool keep = false;     // write the kept-coverage form (notes/g2.md "Kept coverage"): records, index, coverage keys
  uint32_t keep_mb = 128; // its budget region (two banks: the pinned reference's records, and this frame's)
  bool oracle = false;   // with a pinned reference: tiles it would serve are computed anyway and their records compared
  uint32_t compose = 0;  // the composite-only entry's form: 0 plain, 1 lanes, 2 threadgroup, 3 split (simple pixels,
                         // then complex ones compacted onto lanes); the same bytes
  bool denorm_rules = true;  // the two denormal rules (denorm.h): part of the function; off only in a test
  bool tile_list = false;    // probe: P6 over the tiles with entries (indirect), a light kernel for the empty ones
};

struct GpuCounts {
  uint32_t error = 0, verbs = 0, path_tiles = 0, rows = 0, seg_slots = 0, entries = 0;
  uint32_t culled = 0, complex = 0, max_entries = 0, frag_overflows = 0, kept_tiles = 0;
  uint64_t kc_words = 0;   // with keep: words allocated in the kept-coverage region (failed allocations included)
  uint32_t kc_fail = 0;    // with keep: allocations beyond the budget
  bool stale = false;      // the composite-only entry refused (error has E_STALE; the kept coverage stays)
  uint32_t kref = 0;       // with a pinned reference: tiles composited from its records (its coverage key held)
  uint32_t oracle_bad = 0; // with the oracle: such tiles whose own record differs from the reference's (must be 0)
  uint32_t debug[64] = {};  // with GpuOptions::debug_x: per sorted entry draw, kind | complex << 3 | bits << 4, cov, A
};

struct GpuFrame {
  uint32_t slot = 0;
  int width = 0, height = 0;
  uint32_t draws = 0;          // visible draws
  uint64_t upload_bytes = 0;   // written into GPU-visible memory for this frame
  double pack_ms = 0;          // the CPU's part: records and constants packed and written
};

class Gpu {
 public:
  Gpu(gpu::Device& dev, const std::vector<palladion::curve::Path>& paths, const GpuOptions& o = {});
  ~Gpu();
  // The slot's previous frame must have completed.
  GpuFrame set_frame(const t0::DisplayList& dl, const std::array<float, 4>& background);
  // `stamps` receives (pass, timestamp index) pairs: "begin", then each pass after it ends.
  void record(gpu::Encoder* e, const GpuFrame& f, std::vector<std::pair<std::string, uint32_t>>* stamps = nullptr);
  // The composite-only entry (keep): the frame's pixels from the kept coverage of the last frame that wrote it (R),
  // with this frame's paints; no front passes. Refused (GpuCounts::error has E_STALE, nothing written) unless R's
  // geometry key is this frame's and every record is valid for this frame's paints (notes/g2.md "Kept coverage").
  void record_compose(gpu::Encoder* e, const GpuFrame& f, std::vector<std::pair<std::string, uint32_t>>* stamps = nullptr);
  // Kept coverage by reference (keep): pin a completed frame's records as the reference R. Later frames write the
  // other bank; a tile whose coverage key equals R's at the same position composites R's record with the frame's own
  // draws at the same ranks (no coverage pass). The composite-only entry reads R. Unpinned: frames write bank 0 and
  // the composite-only entry reads it.
  void pin_reference(const GpuFrame& f);
  void clear_reference();
  // The mixed row: kept coverage another executor wrote (the CPU's), in G2's stored form as the model writes it
  // (model.h Output::kc and kc_off: kc[0] a pad word, offsets are indices into kc; per tile its record's offset, 0
  // when the tile has no entries). `f` is set_frame() of the display list the records describe: the bank header
  // takes its geometry key and draw count, which the composite-only entry checks against the frame it composites.
  // Recorded into `e` (staged through f's slot, so the host writes only after that slot's previous frame completed,
  // as set_frame() requires): the records go into the bank not pinned, which this pins for the composite-only entry
  // alone (record() of a later frame uses no reference until pin_reference(); the uploaded index carries no coverage
  // keys). Then record_compose(e, g) composites them with frame g's paints: g may be f itself, or a later frame
  // with the same geometry (paint only); otherwise refused (E_STALE). A later record() that overflows re-lays the
  // work buffer out and loses the upload (the composite-only entry then refuses or throws): upload again. Throws
  // std::invalid_argument when kc_off is not f's tile count or a record does not parse; std::length_error when kc
  // is beyond a bank (keep_mb / 2).
  void upload_records(gpu::Encoder* e, const GpuFrame& f, const std::vector<uint32_t>& kc,
                      const std::vector<uint32_t>& kc_off);
  // The same without the host's copy and parse: map_records gives `words` words of f's slot's staging (host-visible)
  // for the records in the stored form, written in place, and the bank word their offsets count from: write every
  // record and chunk offset as base + i, i the word's index in the writer's array (index 0 is the pad, as Output::kc's),
  // and pass upload_mapped kc_off the same way (0: no entries), with the snap grid the records were made on (their
  // complex masks and coverages are of that grid: a writer of another grid is refused, since nothing in the stored
  // form names its grid). The slot's previous frame must have completed (as for
  // set_frame); nothing may pin, clear or upload between the two calls. upload_mapped writes the header and the index,
  // records the device copy and pins the bank, as upload_records does; it checks kc_off on the host, and the kernels
  // check every chunk and payload offset they follow against the region (E_BOUNDS fails the frame).
  struct MappedRecords {
    uint32_t* words;  // the writer's array: words[0] is the pad
    uint32_t base;    // the bank word of words[0]
    int grid_bits;    // the kernels' snap grid, 2^-grid_bits px (G2_GRID_BITS, model.h kGridBits)
  };
  MappedRecords map_records(const GpuFrame& f, size_t words);
  void upload_mapped(gpu::Encoder* e, const GpuFrame& f, size_t words, const std::vector<uint32_t>& kc_off,
                     int grid_bits);
  // After the frame completed: its counts; true when it overflowed (regions grown: run it again).
  bool finish(const GpuFrame& f, GpuCounts& c);
  // The frame's output (capture), rows top to bottom: RGBA8 bytes and, with b_s, 4 halves a pixel.
  void read(const GpuFrame& f, std::vector<uint8_t>& rgba8, std::vector<uint16_t>* bs);
  // With keep and capture: the frame's kept-coverage region (offsets in it are word indices) and its index (5 words a
  // tile: record offset, coverage key). The visible draws are numbered in paint order (draws with alpha 0 or an
  // empty path skipped).
  void read_kept(const GpuFrame& f, std::vector<uint32_t>& kc, std::vector<uint32_t>& kci);
  uint32_t slots() const;
  uint64_t device_bytes() const;
  static std::string error_text(uint32_t e);

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

}  // namespace tier0n::g2
