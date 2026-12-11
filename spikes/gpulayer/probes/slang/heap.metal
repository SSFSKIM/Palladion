#include <metal_stdlib>
#include <metal_math>
#include <metal_texture>
using namespace metal;

template<typename T>
void _slang_textureFence(T textureAsNonConst)
{
    textureAsNonConst.fence();
}


#line 29821 "hlsl.meta.slang"
struct Root_natural_0
{
    packed_float4 device* data_0;
    texture2d<float, access::read_write> target_0;
    texture2d<float, access::sample> src_0;
    sampler samp_0;
    packed_uint2 size_0;
};


#line 9 "heap.slang"
struct Push_0
{
    Root_natural_0 device* root_0;
};

[[kernel]] void cs(uint3 t_0 [[thread_position_in_grid]], Push_0 constant* gPush_0 [[buffer(0)]])
{

#line 15
    Root_natural_0 device* r_0 = gPush_0->root_0;
    uint2 _S1 = t_0.xy;

#line 16
    Root_natural_0 device* _S2 = gPush_0->root_0;

#line 16
    if(any(_S1 >= (uint2(_S2->size_0) )))
    {

#line 16
        return;
    }
    texture2d<float, access::read_write> _S3 = r_0->target_0;

#line 18
    float4 _S4 = ((r_0->src_0).sample((r_0->samp_0), (float2(_S1) / float2(uint2(_S2->size_0) )), level((0.0f)))) + float4(*(r_0->data_0 + t_0.x)) ;

#line 18
    _slang_textureFence(_S3);

#line 18
    _S3.write(_S4,_S1);

#line 18
    _slang_textureFence(_S3);
    return;
}

