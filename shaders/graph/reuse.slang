// graph-check's temporal test kind, g.window (cpp/graph/check/reuse_kinds.cpp): the host frame's picture and the same
// place at the frames two before to two after it, each with a weight of its own, so a neighbour read in another's place
// changes the sum. A frame outside the scene is absent and adds nothing. A library of its own, outside the class
// graph-cost salts. Straight-line arithmetic over at most five loads.
import palladion.graph.forms;

struct WindowPush {
    uint2 extent;
    uint present;  // bits 0 to 3: the frame at -2, -1, +1, +2 is there
    uint pad;
    DescriptorHandle<Texture2D<float4>> input;
    DescriptorHandle<Texture2D<float4>> before2;
    DescriptorHandle<Texture2D<float4>> before1;
    DescriptorHandle<Texture2D<float4>> after1;
    DescriptorHandle<Texture2D<float4>> after2;
    DescriptorHandle<RWTexture2D<float4>> output;
};
[[vk::push_constant]] ConstantBuffer<WindowPush> gWindow;

[shader("compute")]
[numthreads(8, 8, 1)]
void csWindow(uint3 t : SV_DispatchThreadID) {
    if (any(t.xy >= gWindow.extent)) return;
    const int3 at = int3(int2(t.xy), 0);
    float4 v = gWindow.input.Load(at) * 0.375;
    if ((gWindow.present & 1u) != 0) v = v + gWindow.before2.Load(at) * 0.0625;
    if ((gWindow.present & 2u) != 0) v = v + gWindow.before1.Load(at) * 0.1875;
    if ((gWindow.present & 4u) != 0) v = v + gWindow.after1.Load(at) * 0.25;
    if ((gWindow.present & 8u) != 0) v = v + gWindow.after2.Load(at) * 0.125;
    gWindow.output[t.xy] = roundExact4(v);
}
