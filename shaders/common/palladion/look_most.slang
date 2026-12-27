// How bright a look can show light (look_light.slang), for whoever asks no look.
// Include as "palladion/look_most.slang". It has no push block and no module state.
#pragma once
// No light x gives a channel above this times x's largest, which are over other primaries (film the most, 2.63): what is dimmer than a level by it need not be asked.
static const float LOOK_MOST = 2.7;

static const float LOOK_DIM = 0.51;  // how much more than itself the dimmest grey can come to
// The same for one light, as tightly as a few steps can: no look shows a channel of it above this. What is over a level is mostly a
// grey, which no look raises much; a full blue it raises the most. Of a million lights of 0.02 to 60, saturated and not, the three looks
// come to at most 1.002 of this, which brightOf's hundredth covers (tile_light.slang).
float lookMost(float3 x) {
    const float m = max(x.x + 0.8 * (x.x - 0.8 * x.y - 0.2 * x.z), max(x.y + 0.4 * (x.y - 0.5 * x.x - 0.5 * x.z), x.z + 0.8 * (x.z - 0.5 * x.x - 0.5 * x.y)));
    return m * (1.0 + LOOK_DIM / (1.0 + 2.6 * m * m));
}
