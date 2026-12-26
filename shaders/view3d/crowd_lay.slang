// Lays what crowd_cards.slang has drawn behind the copies that let light through, into engine.crowd's targets, whose blending
// takes no more of it than comes through those: they are hidden where it is nearer.
struct Push {
    uint flags, pad;  // 1: `shown` is there
    DescriptorHandle<Texture2D<float4>> light, shown, under, underShown;
};
[[vk::push_constant]] ConstantBuffer<Push> gPush;
struct Full { float4 at : SV_Position; };
[shader("vertex")]
Full vsLay(uint vertex : SV_VertexID) {
    Full o;
    o.at = float4(vertex == 1 ? 3 : -1, vertex == 2 ? 3 : -1, 0, 1);
    return o;
}
float4 laid(float4 c) { return float4(c.rgb, c.a - 1.0); }  // crowd_draw.slang's: a target holds in a what comes through
float4 of(DescriptorHandle<Texture2D<float4>> slab, float4 at) { return laid(slab.Load(int3(int2(at.xy), 0))); }
float4 second(float4 light, DescriptorHandle<Texture2D<float4>> shown, float4 at) { return (gPush.flags & 1u) != 0u ? of(shown, at) : light; }
struct One { float4 light : SV_Target0; };
struct Two { float4 light : SV_Target0; float4 more : SV_Target1; };
struct Four { float4 light : SV_Target0; float4 second : SV_Target1; float4 under : SV_Target2; float4 underSecond : SV_Target3; };
[shader("fragment")]
One fsLay(Full i) { return { of(gPush.light, i.at) }; }
[shader("fragment")]
Two fsLayMore(Full i) {
    Two o;
    o.light = of(gPush.light, i.at), o.more = second(o.light, gPush.shown, i.at);
    return o;
}
[shader("fragment")]
Two fsLayParted(Full i) { return { of(gPush.light, i.at), of(gPush.under, i.at) }; }
[shader("fragment")]
Four fsLayMoreParted(Full i) {
    Four o;
    o.light = of(gPush.light, i.at), o.second = second(o.light, gPush.shown, i.at);
    o.under = of(gPush.under, i.at), o.underSecond = second(o.under, gPush.underShown, i.at);
    return o;
}
