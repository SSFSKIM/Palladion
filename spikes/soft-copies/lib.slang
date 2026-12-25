[[vk::binding(0, 0)]] Texture2D<float4> T2[];
[[vk::binding(0, 0)]] Texture2DArray<float4> TA[];
[[vk::binding(1, 0)]] [[vk::image_format("unknown")]] RWTexture2D<float4> O2[];
[[vk::binding(2, 0)]] SamplerState smp[4];     // linear, nearest, linear, anisotropic 16
