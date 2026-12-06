// W3D1 — replayable 3D display list for Palladion Phase 1 spike S3 (workload W-3d and the fixtures).
// A display list is everything a Tier-1 prototype needs to draw a fixed frame range: baked meshes,
// Slug glyph data, static per-draw material records, and per-frame, per-shutter-step transforms.
// No scene logic is needed to replay it; every executor (Metal 4, Vulkan, WebGPU) reads the same bytes.
//
// Conventions: little-endian; world space right-handed Z-up, metres; matrices are float[16] column-major
// acting on column vectors (clip = viewProj * model * vec4(pos,1)); clip space is the WebGPU/Metal one
// (x right, y up, z in [0,1]) with REVERSED Z (near plane -> 1, far -> 0); triangles are CCW front-facing.
//
// File = Header, then `sectionCount` sections, each: SectionHeader followed by `bytes` payload bytes
// (payload padded to 8 bytes). Unknown tags are skipped.
#pragma once
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace w3d {

constexpr uint32_t kMagic = 0x31443357; // "W3D1"

struct Header {
    uint32_t magic, version;      // kMagic, 1
    uint32_t sectionCount;
    uint32_t fps;                 // output frame rate of the frame range
    uint32_t frameCount;          // frames in the fixed range
    uint32_t stepsPerFrame;       // shutter steps stored per frame (step 0 = shutter open)
    uint32_t drawCount;           // draws; draw index == draw_id == submission order
    uint32_t overlayCount;        // Screen overlay items per (frame, step)
    float    shutterFraction;     // shutter-open fraction of the frame interval (0.5 = 180 degrees)
    uint32_t reserved[7];
};
static_assert(sizeof(Header) == 64);

struct SectionHeader { uint32_t tag; uint32_t pad; uint64_t bytes; };

constexpr uint32_t fourcc(const char* s) { return uint32_t(s[0]) | uint32_t(s[1]) << 8 | uint32_t(s[2]) << 16 | uint32_t(s[3]) << 24; }

// "VERT": Vertex[]. One vertex format for every draw.
struct Vertex {
    float pos[3];
    float nrm[3];     // unit normal (lit surfaces); unused for text
    float uv[2];      // surface parameter (u,v) for lit surfaces; em-space sample coordinates for Slug text
    uint32_t aux;     // low 16 bits: Slug glyph record index (text) or 0; high 16 bits: sub-id, the position of the
                      // vertex's primitive group within its draw (text: glyph position in the run, ascending in
                      // submission order). The transparency key is (depth, draw id, sub-id).
};
static_assert(sizeof(Vertex) == 36);

// "INDX": uint32_t[].
// "MESH": Mesh[].
struct Mesh { uint32_t firstIndex, indexCount; int32_t baseVertex; uint32_t vertexCount; };

// "DRAW": Draw[drawCount]. Static per-draw record, uploaded as-is into the shader-visible draw table.
enum DrawKind : uint32_t { kLitSurface = 0, kSlugText = 1 };
enum DrawFlags : uint32_t {
    kTranslucent      = 1u << 0,  // goes through the exact-transparency path; otherwise opaque pass
    kDisplayReferred  = 1u << 1,  // radiometric domain DisplayReferred (bypasses the view transform); else SceneReferred
    kUnlit            = 1u << 2,  // emit baseColor*alpha + emissive without lighting
};
struct Draw {
    uint32_t mesh;
    uint32_t kind;        // DrawKind
    uint32_t flags;       // DrawFlags
    uint32_t entityId;    // EntityID written to the entity-id buffer (nonzero)
    float baseColor[4];   // straight (non-premultiplied) linear RGB + alpha. Scene-referred: reflectance; display-referred: display-linear colour
    float emissive[3];    // scene-linear radiance added (premultiplied by alpha in the shader)
    float roughness;
};
static_assert(sizeof(Draw) == 48);

// "GLYF": Glyph[]. Slug glyph records, indexed by the low 16 bits of Vertex::aux.
struct Glyph {
    uint32_t bandLocX, bandLocY;   // location of the glyph's band headers in the band texture
    uint32_t bandMaxX, bandMaxY;   // (vertical band count - 1), (horizontal band count - 1)
    float bandScale[2];            // band index = clamp(int(emCoord * bandScale + bandOffset), 0, bandMax)
    float bandOffset[2];
};
static_assert(sizeof(Glyph) == 32);

// "CURV": TexInfo, then width*height RGBA16F texels (uint16_t[4] half floats): Slug control points (x1,y1,x2,y2).
// "BAND": TexInfo, then width*height RG16UI texels (uint16_t[2]): Slug band data. width is 4096 for both.
//         A glyph's band headers and each band's curve list lie within one texture row (the reference shader
//         wraps only the start of a list); a curve's two texels lie within one row of the curve texture.
struct TexInfo { uint32_t width, height; };

// "FRAM": for each frame f in [0,frameCount), for each step k in [0,stepsPerFrame):
//         StepHeader, then float model[drawCount][16], then Overlay[overlayCount].
struct StepHeader {
    float viewProj[16];
    float cameraPos[3];
    float timeSeconds;     // scene time of this step
    float lightDir[3];     // unit vector towards the directional light, world space
    float exposure;        // scene-linear multiplier applied before the view transform
};
static_assert(sizeof(StepHeader) == 96);

// A Screen overlay item (DisplayReferred, drawn over the 3D pass, outside the view transform): an axis-aligned
// rectangle in output-pixel units of a 1920x1080 reference raster (scaled by height/1080 at other sizes),
// filled with a straight display-linear colour. If `glyph` is not 0xFFFFFFFF the item is one Slug glyph: the
// rectangle is the glyph's padded em-space box mapped to pixels (uv = em coords at the rectangle corners).
// Overlay entity ids continue after the draws' (drawCount + 1 + item index).
struct Overlay {
    float x0, y0, x1, y1;       // pixel-space rectangle, y down, at the 1080p reference raster
    float color[4];             // straight display-linear RGB + opacity
    float uv0[2], uv1[2];       // em-space coords at (x0,y1) [bottom-left] and (x1,y0) [top-right]; ignored for plain rects
    uint32_t glyph;             // glyph record index, or 0xFFFFFFFF for a plain rectangle
    uint32_t entityId;
    uint32_t pad[2];
};
static_assert(sizeof(Overlay) == 64);

struct DisplayList {
    Header header{};
    std::vector<Vertex> vertices;
    std::vector<uint32_t> indices;
    std::vector<Mesh> meshes;
    std::vector<Draw> draws;
    std::vector<Glyph> glyphs;
    TexInfo curveInfo{4096, 0}, bandInfo{4096, 0};
    std::vector<uint16_t> curveTexels;  // 4 per texel
    std::vector<uint16_t> bandTexels;   // 2 per texel
    std::vector<uint8_t> frames;        // raw FRAM payload

    size_t stepStride() const { return sizeof(StepHeader) + size_t(header.drawCount) * 64 + size_t(header.overlayCount) * sizeof(Overlay); }
    const uint8_t* stepPtr(uint32_t frame, uint32_t step) const { return frames.data() + (size_t(frame) * header.stepsPerFrame + step) * stepStride(); }
    const StepHeader& step(uint32_t frame, uint32_t step) const { return *reinterpret_cast<const StepHeader*>(stepPtr(frame, step)); }
    const float* models(uint32_t frame, uint32_t step) const { return reinterpret_cast<const float*>(stepPtr(frame, step) + sizeof(StepHeader)); }
    const Overlay* overlays(uint32_t frame, uint32_t step) const { return reinterpret_cast<const Overlay*>(stepPtr(frame, step) + sizeof(StepHeader) + size_t(header.drawCount) * 64); }
};

inline bool save(const DisplayList& d, const std::string& path) {
    FILE* f = fopen(path.c_str(), "wb");
    if (!f) return false;
    Header h = d.header; h.magic = kMagic; h.version = 1; h.sectionCount = 8;
    fwrite(&h, sizeof h, 1, f);
    auto sec = [&](const char* tag, const void* a, size_t an, const void* b = nullptr, size_t bn = 0) {
        SectionHeader s{fourcc(tag), 0, an + bn};
        fwrite(&s, sizeof s, 1, f);
        if (an) fwrite(a, 1, an, f);
        if (bn) fwrite(b, 1, bn, f);
        static const char zero[8] = {};
        size_t padn = (8 - (an + bn) % 8) % 8;
        if (padn) fwrite(zero, 1, padn, f);
    };
    sec("VERT", d.vertices.data(), d.vertices.size() * sizeof(Vertex));
    sec("INDX", d.indices.data(), d.indices.size() * 4);
    sec("MESH", d.meshes.data(), d.meshes.size() * sizeof(Mesh));
    sec("DRAW", d.draws.data(), d.draws.size() * sizeof(Draw));
    sec("GLYF", d.glyphs.data(), d.glyphs.size() * sizeof(Glyph));
    sec("CURV", &d.curveInfo, sizeof(TexInfo), d.curveTexels.data(), d.curveTexels.size() * 2);
    sec("BAND", &d.bandInfo, sizeof(TexInfo), d.bandTexels.data(), d.bandTexels.size() * 2);
    sec("FRAM", d.frames.data(), d.frames.size());
    return fclose(f) == 0;
}

inline bool load(DisplayList& d, const std::string& path, std::string* err = nullptr) {
    FILE* f = fopen(path.c_str(), "rb");
    auto fail = [&](const char* m) { if (err) *err = m; if (f) fclose(f); return false; };
    if (!f) return fail("cannot open file");
    if (fread(&d.header, sizeof(Header), 1, f) != 1 || d.header.magic != kMagic || d.header.version != 1) return fail("bad header");
    for (uint32_t i = 0; i < d.header.sectionCount; ++i) {
        SectionHeader s;
        if (fread(&s, sizeof s, 1, f) != 1) return fail("truncated section header");
        std::vector<uint8_t> buf(s.bytes);
        if (s.bytes && fread(buf.data(), 1, s.bytes, f) != s.bytes) return fail("truncated section");
        size_t padn = (8 - s.bytes % 8) % 8;
        if (padn) fseek(f, long(padn), SEEK_CUR);
        auto as = [&](auto& vec, size_t skip = 0) {
            using T = typename std::remove_reference_t<decltype(vec)>::value_type;
            vec.resize((buf.size() - skip) / sizeof(T));
            if (!vec.empty()) memcpy(vec.data(), buf.data() + skip, vec.size() * sizeof(T));
        };
        if (s.tag == fourcc("VERT")) as(d.vertices);
        else if (s.tag == fourcc("INDX")) as(d.indices);
        else if (s.tag == fourcc("MESH")) as(d.meshes);
        else if (s.tag == fourcc("DRAW")) as(d.draws);
        else if (s.tag == fourcc("GLYF")) as(d.glyphs);
        else if (s.tag == fourcc("CURV")) { memcpy(&d.curveInfo, buf.data(), sizeof(TexInfo)); as(d.curveTexels, sizeof(TexInfo)); }
        else if (s.tag == fourcc("BAND")) { memcpy(&d.bandInfo, buf.data(), sizeof(TexInfo)); as(d.bandTexels, sizeof(TexInfo)); }
        else if (s.tag == fourcc("FRAM")) d.frames = std::move(buf);
    }
    fclose(f); f = nullptr;
    if (d.draws.size() != d.header.drawCount) return fail("draw count mismatch");
    if (d.frames.size() != size_t(d.header.frameCount) * d.header.stepsPerFrame * d.stepStride()) return fail("frame payload size mismatch");
    return true;
}

} // namespace w3d
