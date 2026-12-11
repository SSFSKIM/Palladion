#include <metal_stdlib>
#include <metal_math>
#include <metal_texture>
using namespace metal;

#line 3 "ptr.slang"
struct Root_0
{
    uint device* words_0;
    packed_float4 device* out_0;
    uint count_0;
    uint pad_0;
};


#line 9
struct Push_0
{
    Root_0 device* root_0;
    uint step_0;
    uint pad_1;
};


#line 14
struct KernelContext_0
{
    Push_0 constant* gPush_0;
};


#line 18
[[kernel]] void cs(uint3 t_0 [[thread_position_in_grid]], Push_0 constant* gPush_1 [[buffer(0)]])
{

#line 18
    thread KernelContext_0 kernelContext_0;

#line 18
    (&kernelContext_0)->gPush_0 = gPush_1;
    Root_0 device* r_0 = gPush_1->root_0;
    uint _S1 = t_0.x;

#line 20
    if(_S1 >= (gPush_1->root_0->count_0))
    {

#line 20
        return;
    }

#line 20
    *(r_0->out_0 + _S1) = packed_float4(float4(float(*(r_0->words_0 + _S1)), float((&kernelContext_0)->gPush_0->step_0), 0.0f, 1.0f)) ;


    return;
}

