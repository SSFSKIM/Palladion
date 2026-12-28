// Tier 1's shared declarations (gate K6.a): the step uniforms, the draw records and the scene's
// parameter block, group 0 of every Tier-1 module. Each pass is a module of its own (tier1_opaque,
// tier1_build, tier1_resolve) holding only the parameter blocks its entry points use: Slang's Metal
// output hands every block of a module to every entry point, and Metal's validation requires each
// one an entry point may reach to be bound.
#pragma once
#include "palladion/msaa.slang"
#include "half16.slang"

static const uint kFlagTranslucent = 1u;
static const uint kFlagGlass = 256u;    // Translucent, and never opaque in the whole scene
static const uint kFlagDisplay = 2u;    // DisplayReferred: base colour as display-linear, unlit
// Both, of an opaque draw: its base colour is radiance that no lamp adds to (a sky's picture).
[ForceInline] bool ownLight(uint flags) { return (flags & (kFlagDisplay | kFlagGlass)) == (kFlagDisplay | kFlagGlass); }
static const uint kNoDraw = 0xFFFFFFFFu;
static const float kPi = 3.14159265358979;
static const uint kMaxLights = 8u;

// One step of the 3D pass (and one band of its resolve); 512 bytes apart in the slot's uniforms.
// Matches tier1.cpp's StepUniforms.
struct StepUniforms {
    float4 camPos;               // xyz: the camera position (view-relative world); w: 1 perspective, 0 orthographic
    float4 camBack;              // xyz: unit vector from the scene towards an orthographic camera
    float4 env;                  // rgb: the level of the light from all round, pre-exposed (ir::OpenLight); w: the last of its slopes
    float4 lightDir[kMaxLights]; // xyz: unit vector towards the light; w: that light's slopes, along x, y and z
    float4 lightE[kMaxLights];   // rgb: colour x illuminance (lux), pre-exposed
    float4 background;           // rgb: the background, display-linear, half-representable
    uint4 size;                  // x width, y height, z node capacity, w unresolved-store capacity (pixels)
    uint4 band;                  // x: first row of the band; y: lights
};

// What a draw looks like; 64 bytes.
struct Look {
    float4 base;        // straight base colour: scene-linear (lit) or display-linear (DisplayReferred); alpha
    float4 emission;    // rgb: emitted radiance, pre-exposed; w: roughness
    float4 params;      // x: metalness; y: with base.rgb, a surface coloured by value (meta.w): its value's place, linear in the position before the model; of a thin clear sheet its index;
                        // z: the share of the light from all sides that does not arrive; w: what its Specular is over 1
    uint4 meta;         // x: flags, and what view3d/images.slang says; y: bit 0 when the model mirrors (its front faces wind clockwise on screen); bit 1, kCasts; bit 2, kSheet;
                        // z: the draw's first slot in the entity table (a card's sub-element k at z + k);
                        // w: a card's, the record of its depth plane (tier1_card.slang's cardDepth); a surface's
                        // coloured by value, the first record of its colours (tier1_geometry.slang's surfaceColour)
};
static const uint kCasts = 2u;  // of meta.y: the surface is in light's way
static const uint kSheet = 4u;  // and light goes on through it
[ForceInline] bool mirrors(Look d) { return (d.meta.y & 1u) != 0u; }
[ForceInline] float specularOf(Look d) { return 1.0 + d.params.w; }
// One draw at one step; 240 bytes (tier1.cpp's DrawRecord). Matrices as columns: M v = sum c_i v_i.
struct DrawRec {
    float4 mvp[4];      // object -> clip
    float4 model[4];    // object -> view-relative world
    float4 normal[3];   // the inverse transpose of model's upper 3x3
    Look look;
};

struct SceneParams {
    ConstantBuffer<StepUniforms> step;
    StructuredBuffer<DrawRec> draws;
};
ParameterBlock<SceneParams> gScene;

// Inlined, since Apple's tile passes lose their full rate to a call (tile_pixel_rate.py).
[ForceInline] Look lookOf(uint draw) { return gScene.draws[draw].look; }
bool displayReferred(uint draw) { return (gScene.draws[draw].look.meta.x & kFlagDisplay) != 0; }
[ForceInline] DrawRec cardOf(uint draw) { return gScene.draws[draw]; }
// The entity-table slot of a fragment key (draw << 16 | sub-element).
uint entitySlot(uint key) { return gScene.draws[key >> 16].look.meta.z + (key & 0xFFFFu); }
