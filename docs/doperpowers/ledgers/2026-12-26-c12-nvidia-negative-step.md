# NVIDIA's driver and a pointer stepped back (2026-12-26)

A pointer to a buffer's memory stepped by a negative index reaches no part of that buffer on an L4 with driver 615.71.10. The
SPIR-V is valid: `OpPtrAccessChain` reads its Element as signed. Lavapipe (Mesa 25.3.6) reaches the right place.

## The smallest kernel

`p` lies in the middle of a buffer of 1 MB full of zeros, `by` is 1024 or -1024, and the whole buffer is read back.

```slang
struct Push { uint* p; uint by; };
[[vk::push_constant]] ConstantBuffer<Push> g;
[shader("compute")]
[numthreads(1, 1, 1)]
void csStep() { *((uint*)g.p + int(g.by)) = 0x47u; }
```

| The step | by 4,096 bytes on | by 4,096 bytes back |
| --- | --- | --- |
| `*(p + int(by))` | right | written nowhere in the buffer |
| `*(p + int64_t(int(by)))` | right | nowhere |
| `p[64 * int(by)]`, `*(p + 64 * int(by))`, `*(p + 64 * int64_t(int(by)))` | right | nowhere |
| `*(uint*)((float4*)p + 16 * int64_t(int(by)))` | right | nowhere |
| `*(uint*)((uint64_t*)p + 32 * int64_t(int(by)))` | right | nowhere |
| `*(uint*)(uint64_t(p) + uint64_t(int64_t(int(by)) * 256))` | right | right |

Reads go wrong as writes do. Neither the validation layers nor the driver say anything, and the card is not lost.

## What it did

The folds of a blurred frame found their second store by such a step, from the first. A frame lays the two in order, so the step
was positive. When slots came to share memory by their lifetimes the second store was laid first, and 16 of 56 shutter cases
were drawn wrong, always with the same bytes. It looked like a fault of the sharing: a missing dependency, or two lifetimes that
overlap. What told them apart was laying the two stores the other way round with nothing shared.

## What holds now

- `shaders/regions/beside.slang` counts such a place in whole numbers.
- `tools/shaders/pld_shaderc.py` refuses a step that is negative at build time, and one by a signed number widened to 64 bits.
- A signed index of 32 bits passes, since many kernels count up with one. In the 411 modules looked through on this day each of
  those is clamped, guarded or counted from 0.
