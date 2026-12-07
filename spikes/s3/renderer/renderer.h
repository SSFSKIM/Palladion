// Palladion S3 spike — the Tier-1 prototype renderer, written once against rhi.h.
// Replays a W3D1 display list: 4x multisampled forward shading, exact transparency by one of five techniques,
// the correlated resolve of root I4 with a compact store of unresolved samples, the per-sample Screen composite,
// shutter accumulation, an EntityID buffer, Slug text in the world and on the screen.
#pragma once
#include "rhi/rhi.h"
#include "w3d_format.h"

#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace app { class ShaderLib; }

namespace s3 {

struct S1Capture;
class S1Resolve;
class TileStep;

enum class Technique {
    Peel,        // plain depth peeling, one geometry pass per layer, sample-rate shading
    PeelKey,     // depth peeling with a key pre-pass (sample-rate, unshaded) and a pixel-rate shading pass
    Dual,        // dual depth peeling (native only: needs RG32Float MAX blending at 4x and 40 bytes per sample)
    ABufSample,  // A-buffer, per-sample linked lists, sample-rate shading
    ABufPixel,   // A-buffer, per-pixel linked lists with coverage mask and depth plane, pixel-rate shading
    // Apple tile memory (renderer/tile_step.h; Metal 4 backend only):
    Tile,           // fragment lists in tile memory with an overflow list; writes the same multisampled targets
    TileResolve,    // + opaque pass and 3D resolve in the same pass, multisampled targets memoryless
    TileComposite,  // + Screen composite and shutter accumulation in the same pass
};
inline bool isTileTechnique(Technique t) { return t == Technique::Tile || t == Technique::TileResolve || t == Technique::TileComposite; }
const char* techniqueName(Technique t);
bool parseTechnique(const std::string& s, Technique& out);

// Native variants of the transparency techniques (follow-up round, spikes/s3/notes/gen-transp.md), written as modifiers
// after the technique name: "abufpix+ef+fr". The defaults are the first-round techniques, unchanged.
struct TranspVariant {
    enum class Early : uint8_t { Off, Conservative, Raster };
    // A-buffer build: early depth test against the opaque depth.
    //  ef  conservative: the test is biased towards the camera so it never rejects a sample the shader's own plane-depth
    //      test accepts; the shader test stays, so the occlusion rule is plain peeling's (plane depth against the
    //      opaque depth buffer). Per-pixel nodes take post-depth coverage where the device has it.
    //  rz  raster: the early test is the occlusion test (rasteriser depth against rasteriser depth), no shader test;
    //      per-pixel nodes need post-depth coverage. "peel+rz" is plain peeling with the same rule (Vulkan only).
    Early early = Early::Off;
    bool fused = false;      // fr  A-buffer resolve and the per-step 3D resolve in one single-sample pass
    bool noCount = false;    // nc  no layer-count pass: the fused resolve reports the depth complexity (needs fr)
    bool subgroup = false;   // sg  subgroup sort in the fused resolve (needs fr)
    bool regSort = false;    // rs  the resolve's sort in registers (constant-indexed array) instead of local memory
    uint32_t slots = 0;      // psK per-pixel nodes in K fixed slots per pixel + exact overflow list ("ps" = 4); abufpix only
    bool interlock = false;  // il  slots taken inside an ordered pixel interlock instead of with an atomic (Vulkan; needs ps)
    bool unordered = false;  // ilu the same with an unordered pixel interlock
    bool gate = false;       // g   Metal: one build invocation per fragment (the per-pixel build is otherwise re-run per sample)
    bool vecLoads = false;   // v   the resolve reads a per-pixel node with two 16-byte loads
    bool sortOnce = false;   // so  fused resolve: one walk and one sort per pixel, per-sample order check (abufpix, needs fr)
    bool compute = false;    // cs  the fused resolve as a compute pass, 4 lanes (samples) per pixel; +sg: quad rank sort
    bool any() const { return early != Early::Off || fused || noCount || subgroup || regSort || slots || interlock || gate || vecLoads || sortOnce || compute; }
};
// "abufpix+ef+fr" -> technique and variant. False on an unknown name or modifier.
bool parseTechniqueSpec(const std::string& s, Technique& t, TranspVariant& v);
std::string techniqueSpec(Technique t, const TranspVariant& v);

struct RenderOptions {
    uint32_t width = 1920, height = 1080;
    Technique technique = Technique::Peel;
    TranspVariant variant;
    uint32_t steps = 1;            // shutter steps rendered per frame (<= the list's stepsPerFrame, evenly spaced)
    uint32_t layerCap = 0;         // peeling: 0 = exact (count the layers first), N = preview cap
    bool overlay = true;
    float background[3] = {0.02f, 0.025f, 0.035f};
    uint64_t abufNodeBytes = 0;    // 0 = as much as one storage binding allows (capped at 2 GiB)
    uint32_t abufBands = 1;        // initial horizontal bands for the A-buffer build (doubles on overflow)
    // Tile techniques. Their overflow pool and bands use abufNodeBytes (0 = 256 MiB or 128 bytes per pixel, whichever
    // is more) and abufBands.
    uint32_t tileK = 0;            // fragments per sample kept in tile memory; 0 = the mode's default (tile: 2, tiler/tilec: 1)
    uint32_t tileBlock = 1;        // fragments per overflow block (1..8)
    uint32_t tileStripes = 64;     // allocation stripes of the overflow pool (1..256); 1 = one counter for the whole pool
    bool tileNearest = false;      // eviction policy: the nearest K stay in the tile instead of the first K to arrive
    bool tileStored = false;       // TileComposite: also write the stored representation (static-view reuse)
    float edgeFraction = 1.0f;     // unresolved-sample store capacity as a fraction of the pixel count
    bool keepFloat = false;        // read back the resolved (O3,W3), S3 and the unresolved-pixel index of the last step
    const S1Capture* s1Overlay = nullptr;   // Screen overlay = S1's Tier-0 resolve of this capture instead of the list's overlay items
    // Video encode hand-off (spikes/s3/encode): when set, the final target is sampleable, and renderFrame records this
    // into the final submission after the final pass in place of every readback; FrameOutput stays empty and
    // FrameStats::finalSerial names the submission that wrote the final target.
    std::function<void(rhi::CommandEncoder*, rhi::Texture* finalTarget)> encodeHook;
    // rhi-caps: GPU timing and frames in flight.
    bool gpuTiming = true;         // timestamps (renderFrame then waits for every submission to read them)
    bool coarseTiming = false;     // one timestamp pair per submission instead of one per phase (phase "frame")
    uint32_t framesInFlight = 1;   // slots for submitFrame/finishFrame (renderer/inflight.cpp)
    bool copyQueue = false;        // submitFrame: the readback copies run on the device's copy queue (per-slot final targets)
    bool asyncCompute = false;     // submitFrame: the Screen composite runs on the compute queue, overlapping the next step
    uint32_t samples = 4;          // MSAA count of the 3D targets: 4, or 8 where caps().sampleCounts has it (needs shaders built with -DS3_SAMPLES=8)
    bool halfShading = false;      // A-buffer build: forward shading in half precision (shaders/abuffer_half.slang)
};

struct FrameStats {
    std::map<std::string, double> gpuMs;   // GPU time per phase, summed over the frame's steps
    double gpuMsTotal = 0;
    double wallMs = 0;                     // CPU wall-clock for the frame including waits and readback
    uint32_t layersRendered = 0;           // peel layers (or dual passes) summed over steps
    uint32_t maxDepthComplexity = 0;       // max translucent fragments on one sample, over the frame's steps
    bool peelCapExceeded = false;          // PEEL_CAP_EXCEEDED
    uint32_t edgePixels = 0;               // max over steps of pixels whose 3D samples differ
    bool edgeOverflow = false;
    uint64_t abufNodes = 0;                // max over steps of nodes used (sum over bands); tile techniques: overflow nodes
    uint32_t abufBands = 0;                // bands the A-buffer build (or the tile pass) ended up using
    uint32_t abufRetries = 0;
    uint32_t submits = 0;
    rhi::SubmitSerial finalSerial = 0;
};

struct FrameOutput {
    std::vector<uint8_t> rgba8;            // width*height*4, sRGB-encoded, top row first
    std::vector<uint32_t> entity;          // width*height entity ids (from the last step rendered)
    std::vector<float> ow, s;              // keepFloat: width*height*4 each
    std::vector<uint32_t> edge;            // keepFloat: per pixel 0 = samples equal, else 1 + index in the unresolved store
    std::vector<uint32_t> s1;              // keepFloat with an S1 overlay: S1's resolve output, 3 words per pixel
    std::vector<uint32_t> edgeSamples;     // keepFloat: the unresolved store of the last step, 16 words per stored pixel (first 400,000 pixels)
};

class Renderer {
public:
    Renderer(rhi::Device* dev, app::ShaderLib* shaders, const w3d::DisplayList* list, const RenderOptions& opt);
    ~Renderer();   // releases its textures, buffers and bind groups (pipelines and layouts stay with the device)
    Renderer(const Renderer&) = delete;
    bool ok() const { return ok_; }
    // Renders one frame of the list. Returns false on a backend error.
    bool renderFrame(uint32_t frame, FrameOutput& out, FrameStats& stats);
    // Zero-copy encode (enc-mac): renders the frame's shutter steps and records the final pass into `target`, a
    // single-sample RGBA8Unorm, BGRA8Unorm or RGBA16Float texture of the frame size (an encoder surface or the input of a
    // conversion pass), followed by whatever `after` records, in one submission. Nothing is read back. Waits for that
    // submission only when GPU timing is on. Returns its serial, 0 on a backend error.
    rhi::SubmitSerial renderFrameInto(uint32_t frame, rhi::Texture* target, const std::function<void(rhi::CommandEncoder*)>& after, FrameStats& stats);
    // Several frames in flight on one queue (rhi-caps, renderer/inflight.cpp). submitFrame records and submits a frame
    // into the next of RenderOptions::framesInFlight slots without waiting for it, except where the technique must read
    // a GPU result mid-frame (the layer count of exact peeling); the A-buffer's node budget is checked when the frame
    // finishes and an overflowed frame is rendered again by renderFrame. finishFrame completes the oldest submitted
    // frame. Plain peeling (exact or capped) and the two A-buffers.
    bool submitFrame(uint32_t frame);
    bool finishFrame(FrameOutput& out, FrameStats& stats);
    uint32_t framesPending() const { return uint32_t(pending_.size()); }
    // integ: with RenderOptions::encodeHook, submitFrame records the hook after the final pass in place of the readback
    // and finishFrame reads no pixels; this is the serial of the last submitted frame's final submission.
    rhi::SubmitSerial lastSubmitted() const { return pending_.empty() ? 0 : pending_.back().serial; }
    const RenderOptions& options() const { return opt_; }

private:
    struct StepSlot {
        rhi::Buffer* ubo = nullptr;
        rhi::Buffer* draws = nullptr;
        rhi::Buffer* overlayItems = nullptr;
        rhi::BindGroup* scene = nullptr;
        rhi::BindGroup* overlay = nullptr;
    };
    struct Phase { std::string name; uint32_t begin, end; };

    rhi::Texture* newTexture(const rhi::TextureDesc&);
    rhi::Buffer* newBuffer(const rhi::BufferDesc&);
    rhi::BindGroup* newBindGroup(const rhi::BindGroupDesc&);
    std::vector<rhi::Texture*> ownedTextures_;
    std::vector<rhi::Buffer*> ownedBuffers_;
    std::vector<rhi::BindGroup*> ownedGroups_;
    void createStatic();
    void createTargets();
    void createPipelines();
    void writeStep(uint32_t frame, uint32_t slot, uint32_t listStep);
    void drawList(rhi::RenderPass* p, bool translucent);
    void mark(rhi::CommandEncoder* e, const char* phase);
    // Timestamps inside a phase: reported as "<phase>.<name>" in FrameStats::gpuMs, not added to gpuMsTotal.
    // null closes the open sub-phase (call before the next mark()).
    void subMark(rhi::CommandEncoder* e, const char* name);
    void collectTimes(FrameStats& stats);
    void encodeOpaqueAndCount(rhi::CommandEncoder* e, StepSlot& s);
    void encodePeel(rhi::CommandEncoder* e, StepSlot& s, uint32_t layers, bool keyPrepass);
    void encodeDual(rhi::CommandEncoder* e, StepSlot& s, uint32_t passes);
    void encodeABuffer(rhi::CommandEncoder* e, StepSlot& s, uint32_t bands, bool perPixel);
    void encodeResolveAndComposite(rhi::CommandEncoder* e, StepSlot& s);
    // Follow-up variants (renderer/transp_native.cpp).
    void createNativePipelines();
    void diagLists();
    void diagEdge(uint32_t pixels);   // S3_DIAG_EDGE=<file>: raw unresolved-sample store after the frame
    rhi::RenderPipeline* pAFused_ = nullptr;
    rhi::BindGroup* gResFused_ = nullptr;
    rhi::ComputePipeline* pACs_ = nullptr;
    rhi::BindGroupLayout *lAResC_ = nullptr, *lCs_ = nullptr, *lCsBand_ = nullptr;
    rhi::BindGroup *gAResC_ = nullptr, *gCs_ = nullptr;
    std::vector<rhi::BindGroup*> gCsBand_;   // per band slot: its first row
    std::vector<rhi::Buffer*> csBandRows_;
    std::vector<uint32_t> csBandRowValue_;   // what each band slot's buffer holds
    rhi::BindGroup* csBandGroup(uint32_t slot, uint32_t firstRow);
    rhi::BindGroup* csTargetsGroup(rhi::Texture* entity);
    void encodeResolve3D(rhi::CommandEncoder* e, StepSlot& s);
    void encodeOverlay(rhi::CommandEncoder* e, StepSlot& s);
    void encodeScreen(rhi::CommandEncoder* e, StepSlot& s);
    void encodeTile(rhi::CommandEncoder* e, StepSlot& s, uint32_t bands);
    bool readTileCounts(uint32_t bands, uint64_t& total);
    bool renderTileOnePass(uint32_t frame, FrameStats& stats, const std::function<rhi::SubmitSerial(rhi::CommandEncoder*, bool)>& submitAndTime);
    uint32_t readU32(rhi::Buffer* readback, uint32_t index);
    rhi::RenderPipeline* finalPipeline(rhi::Format f);
    rhi::Texture* intoTarget_ = nullptr;
    const std::function<void(rhi::CommandEncoder*)>* intoAfter_ = nullptr;
    rhi::SubmitSerial intoSerial_ = 0;
    std::map<rhi::Format, rhi::RenderPipeline*> finalPipes_;

    rhi::Device* dev_;
    app::ShaderLib* lib_;
    const w3d::DisplayList* list_;
    RenderOptions opt_;
    bool ok_ = true;

    // static
    rhi::Buffer *vbuf_ = nullptr, *ibuf_ = nullptr, *glyphs_ = nullptr;
    rhi::Texture *slugCurves_ = nullptr, *slugBands_ = nullptr;
    std::vector<StepSlot> slots_;
    // multisampled targets
    rhi::Texture *opL_ = nullptr, *opEntity_ = nullptr, *opDepth_ = nullptr, *accL_ = nullptr, *accD_ = nullptr;
    rhi::Texture *layerL_ = nullptr, *layerD_ = nullptr, *peelDepth_[2] = {}, *key_[3] = {}, *count_ = nullptr, *ovSamples_ = nullptr;
    rhi::Texture *dualDepth_[2] = {}, *backL_ = nullptr, *backD_ = nullptr;
    // single-sample targets
    rhi::Texture *resOW_ = nullptr, *resS_ = nullptr, *resEdge_ = nullptr, *resEntity_ = nullptr, *resDepth_ = nullptr, *ovColor_ = nullptr, *final_ = nullptr;
    // buffers
    rhi::Buffer *edgeCounter_ = nullptr, *edgeSamples_ = nullptr, *accumOW_ = nullptr, *accumS_ = nullptr;
    rhi::Buffer *countResult_ = nullptr, *smallRead_ = nullptr, *finalRead_ = nullptr, *entityRead_ = nullptr, *floatRead_[2] = {};
    rhi::Buffer *abufHeads_ = nullptr, *abufCounter_ = nullptr, *abufNodes_ = nullptr;
    uint32_t edgeCapacity_ = 0, abufCapacity_ = 0, finalRowBytes_ = 0, entityRowBytes_ = 0, floatRowBytes_ = 0;
    uint64_t abufSlotNodes_ = 0;   // +psK: slot nodes at the front of the node pool (W*H*K)
    // layouts, groups, pipelines
    rhi::BindGroupLayout *lScene_ = nullptr, *lPeel_ = nullptr, *lLayer_ = nullptr, *lCount_ = nullptr, *lRes_ = nullptr, *lScreen_ = nullptr, *lFinal_ = nullptr,
        *lOverlay_ = nullptr, *lABuf_ = nullptr, *lARes_ = nullptr, *lDual_ = nullptr, *lCountPass_ = nullptr;
    rhi::BindGroup *gPeelPrev_[3] = {}, *gPeelCur_[3] = {}, *gLayer_ = nullptr, *gCount_ = nullptr, *gRes_ = nullptr, *gScreen_ = nullptr, *gFinal_ = nullptr,
        *gABuf_ = nullptr, *gARes_ = nullptr, *gDual_[2] = {}, *gDualBack_ = nullptr, *gCountPass_ = nullptr;
    rhi::RenderPipeline *pOpaque_ = nullptr, *pCount_ = nullptr, *pPeelFull_ = nullptr, *pPeelKey_ = nullptr, *pPeelShade_ = nullptr, *pUnder_ = nullptr,
        *pResolve_ = nullptr, *pFinal_ = nullptr, *pOvColor_ = nullptr, *pOvSample_ = nullptr, *pABuild_ = nullptr, *pAResolve_ = nullptr,
        *pDualInit_ = nullptr, *pDualPeel_ = nullptr;
    rhi::ComputePipeline *pMaxCount_ = nullptr, *pScreen_ = nullptr;

    std::unique_ptr<TileStep> tile_;
    rhi::Buffer *tileStats_ = nullptr, *tileCountRead_ = nullptr;
    bool tileOnePass_ = false, storedRep_ = true;

    S1Resolve* s1_ = nullptr;
    rhi::BindGroupLayout* lScreenS1_ = nullptr;
    rhi::BindGroup* gScreenS1_ = nullptr;
    rhi::ComputePipeline* pScreenS1_ = nullptr;
    rhi::Buffer *edgeRead_ = nullptr, *edgeStoreRead_ = nullptr, *s1Read_ = nullptr;

    // frames in flight (inflight.cpp)
    struct FlightSlot {
        rhi::Buffer *finalRead = nullptr, *entityRead = nullptr;
        rhi::Texture *final = nullptr, *entity = nullptr;   // copyQueue: this slot's final colour and entity targets
        rhi::BindGroup* cs = nullptr;                        // copyQueue with +cs: the compute resolve's targets with this slot's entity
        std::vector<rhi::Buffer*> stepRead;    // per step: the small readback words of that step
        std::vector<Phase> phases;
        uint32_t timestamps = 0;
    };
    struct Pending { uint32_t frame, slot, bands; rhi::SubmitSerial serial; FrameStats stats; double t0; };
    std::vector<FlightSlot> flight_;
    std::vector<Pending> pending_;
    uint32_t nextSlot_ = 0;
    bool skipComposite_ = false;            // asyncCompute: encodeResolveAndComposite leaves the composite to the compute queue
    rhi::SubmitSerial lastComposite_ = 0;   // asyncCompute: the last composite submitted (compute queue)

    std::vector<Phase> phases_, subPhases_;
    std::string openSub_;
    uint32_t openSubIndex_ = 0;
    uint32_t tsBase_ = 0;          // first timestamp index of the frame being recorded (frames in flight own ranges)
    uint32_t tsNext_ = 0;
    std::string openPhase_;
    uint32_t openIndex_ = 0;
};

// Fixtures: small display lists with closed-form expected results (renderer/fixtures.cpp).
struct FixtureResult { bool pass = true; std::string report; };
std::vector<std::string> fixtureNames();
// Builds, renders and checks one fixture with the given technique. `dump` receives (name, width, height, rgba8).
FixtureResult runFixture(const std::string& name, rhi::Device* dev, app::ShaderLib* shaders, Technique technique,
                         const std::function<void(const std::string&, uint32_t, uint32_t, const std::vector<uint8_t>&)>& dump, uint32_t samples = 4);
FixtureResult runFixture(const std::string& name, rhi::Device* dev, app::ShaderLib* shaders, Technique technique, const TranspVariant& variant,
                         const std::function<void(const std::string&, uint32_t, uint32_t, const std::vector<uint8_t>&)>& dump, uint32_t samples = 4);

} // namespace s3
