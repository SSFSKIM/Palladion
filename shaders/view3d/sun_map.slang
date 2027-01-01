// A lamp's map: how near its light comes on each line that leaves it, over what casts and is in sight (sun_fit.slang says where
// it lies). What is drawn into it is drawn as a view from the lamp: `view` is the frame's own step but for the matrix.
#pragma once
struct SunMap {
    StepUniforms view;
    float2 size;   // texels
    float texel;   // how wide one is, in the scene's units
    float slack;   // how much farther than the map says, in its depths, still counts as lit
    uint lamp;     // one more than its number; 0: nothing in sight is in any shadow
    uint pad[3];
};
