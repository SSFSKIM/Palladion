#pragma once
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
    float4 toClip[4];            // from the step's origin to clip
    float3 originHigh;           // that origin in the scene, as a place has its translation
    float exposure;              // of what a surface gives off
    float3 originLow;
    uint mirrored;               // 1: the view turns front faces round
    uint surfaces;               // how many draws are surfaces: a card's numbers follow them
    uint records;                // of `draws`; after them a bit for each draw: whether it is display-referred
    uint chunks;                 // how many the surfaces' triangles have; the numbers after them are cards', of the pictures
    uint more;                   // whose chunks are so many words after `draws`
    uint copied;                 // the first chunk of a copy's
    uint whole, lobes;           // bytes from `draws` to the view's lamps and to the table of lobes (whole_lamps.slang); 0: none
    uint reach;                  // the same of the table of which lamps light what (light/reach.slang); 0: every one all
};

// What a draw looks like; 64 bytes.
struct Look {
    float4 base;        // straight base colour: scene-linear (lit) or display-linear (DisplayReferred); alpha
    float4 emission;    // rgb: emitted radiance, pre-exposed; w: roughness
    float4 params;      // x: metalness; y: with base.rgb, a surface coloured by value (meta.w): its value's place, linear in the position before the model;
                        // z: the share of the light from all sides that does not arrive; w: what its Specular is over 1
    uint4 meta;         // x: flags, and what view3d/images.slang says; y: bit 0 when the model mirrors (its front faces wind clockwise on screen); bit 1, kCasts;
                        // z: the draw's first slot in the entity table (a card's sub-element k at z + k);
                        // w: a card's, the record of its depth plane (tier1_card.slang's cardDepth); a surface's
                        // coloured by value, the first record of its colours (tier1_geometry.slang's surfaceColour)
};
static const uint kCasts = 2u;  // of meta.y: the surface is in light's way
[ForceInline] bool mirrors(Look d) { return (d.meta.y & 1u) != 0u; }
[ForceInline] float specularOf(Look d) { return 1.0 + d.params.w; }
// One draw at one step; 240 bytes (tier1.cpp's DrawRecord). Matrices as columns: M v = sum c_i v_i.
struct DrawRec {
    float4 mvp[4];      // object -> clip
    float4 model[4];    // object -> view-relative world
    float4 normal[3];   // the inverse transpose of model's upper 3x3
    Look look;
};

