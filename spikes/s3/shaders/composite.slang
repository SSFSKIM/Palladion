// Composites one peeled layer under the accumulated front layers, per sample.
// Blend state on both targets: colour and alpha = src * (1 - dst.alpha) + dst ("under").
#include "scene.slang"

struct LayerParams {
    Texture2DMS<float4> layerScene;
    Texture2DMS<float4> layerDisplay;
};
ParameterBlock<LayerParams> gLayer;

struct UnderOut {
    float4 scene : SV_Target0;
    float4 display : SV_Target1;
};
[shader("fragment")]
UnderOut fsCompositeUnder(FSQOut i, uint s : SV_SampleIndex) {
    int2 p = int2(i.pos.xy);
    UnderOut o;
    o.scene = loadMS(gLayer.layerScene, p, int(s));
    o.display = loadMS(gLayer.layerDisplay, p, int(s));
    return o;
}
