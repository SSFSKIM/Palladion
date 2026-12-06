// S1 minimal compositor filters over a resolved layer image (rgba8 premultiplied + b4, 2 words
// per pixel). Exact separable Gaussian per PDL-FORMAT.md (radius ceil(3 sigma), normalised,
// transparent outside the layer rect), and drop shadow composited under the content with a
// bilinear offset. Core WebGPU only.
struct FU {
  uint w, h, src_off, dst_off;
  uint radius, woff, mode, aux_off;   // mode: 0 rgba (blur), 1 alpha (shadow)
  float dx, dy, pad0, pad1;
  float4 shadow;                      // premultiplied shadow colour
};
[[vk::binding(0, 0)]] ConstantBuffer<FU> F;
[[vk::binding(1, 0)]] StructuredBuffer<uint> src;
[[vk::binding(2, 0)]] StructuredBuffer<float> weights;
[[vk::binding(3, 0)]] RWStructuredBuffer<uint> dst;

float4 unpack8(uint v) {
  return float4(float(v & 255u), float((v >> 8) & 255u), float((v >> 16) & 255u), float(v >> 24)) / 255.0;
}
uint pack8(float4 c) {
  uint4 q = uint4(round(saturate(c) * 255.0));
  return q.x | (q.y << 8) | (q.z << 16) | (q.w << 24);
}
float4 unpackh(uint a, uint b) { return float4(f16tof32(a & 0xFFFFu), f16tof32(a >> 16), f16tof32(b & 0xFFFFu), f16tof32(b >> 16)); }

// Horizontal pass: layer image -> temp (rgba: half4, 2 words; alpha: float, 1 word).
[shader("compute")]
[numthreads(64, 4, 1)]
void blur_h(uint3 id : SV_DispatchThreadID) {
  if (id.x >= F.w || id.y >= F.h) return;
  int r = int(F.radius);
  float4 acc = float4(0.0);
  for (int i = -r; i <= r; i++) {
    int x = int(id.x) + i;
    if (x < 0 || x >= int(F.w)) continue;
    float wgt = weights[F.woff + uint(i + r)];
    float4 c = unpack8(src[F.src_off + 2u * (id.y * F.w + uint(x))]);
    acc += wgt * (F.mode == 0u ? c : float4(c.w));
  }
  uint p = id.y * F.w + id.x;
  if (F.mode == 0u) {
    dst[F.dst_off + 2u * p] = f32tof16(acc.x) | (f32tof16(acc.y) << 16);
    dst[F.dst_off + 2u * p + 1u] = f32tof16(acc.z) | (f32tof16(acc.w) << 16);
  } else {
    dst[F.dst_off + p] = asuint(acc.w);
  }
}

// Vertical pass: temp -> temp2 (same encodings).
[shader("compute")]
[numthreads(64, 4, 1)]
void blur_v(uint3 id : SV_DispatchThreadID) {
  if (id.x >= F.w || id.y >= F.h) return;
  int r = int(F.radius);
  float4 acc = float4(0.0);
  for (int i = -r; i <= r; i++) {
    int y = int(id.y) + i;
    if (y < 0 || y >= int(F.h)) continue;
    float wgt = weights[F.woff + uint(i + r)];
    uint q = uint(y) * F.w + id.x;
    float4 c = F.mode == 0u ? unpackh(src[F.src_off + 2u * q], src[F.src_off + 2u * q + 1u]) : float4(asfloat(src[F.src_off + q]));
    acc += wgt * c;
  }
  uint p = id.y * F.w + id.x;
  if (F.mode == 0u) {
    dst[F.dst_off + 2u * p] = f32tof16(acc.x) | (f32tof16(acc.y) << 16);
    dst[F.dst_off + 2u * p + 1u] = f32tof16(acc.z) | (f32tof16(acc.w) << 16);
  } else {
    dst[F.dst_off + p] = asuint(acc.w);
  }
}

// Finish: write the filtered layer back into the pool (rgba8 + b4 slot).
// mode 0: blurred rgba from src (half4). mode 1: content (dst itself, rgba8) over shadow from src (alpha float).
[shader("compute")]
[numthreads(64, 4, 1)]
void finish(uint3 id : SV_DispatchThreadID) {
  if (id.x >= F.w || id.y >= F.h) return;
  uint p = id.y * F.w + id.x;
  float4 o;
  if (F.mode == 0u) {
    o = unpackh(src[F.src_off + 2u * p], src[F.src_off + 2u * p + 1u]);
  } else {
    float sx = float(id.x) - F.dx, sy = float(id.y) - F.dy;
    int x0 = int(floor(sx)), y0 = int(floor(sy));
    float fx = sx - float(x0), fy = sy - float(y0), v = 0.0;
    for (int j = 0; j < 2; j++) {
      for (int i = 0; i < 2; i++) {
        int xx = x0 + i, yy = y0 + j;
        if (xx < 0 || yy < 0 || xx >= int(F.w) || yy >= int(F.h)) continue;
        v += (i == 1 ? fx : 1.0 - fx) * (j == 1 ? fy : 1.0 - fy) * asfloat(src[F.src_off + uint(yy) * F.w + uint(xx)]);
      }
    }
    float4 c = unpack8(dst[F.dst_off + 2u * p]);  // the layer content, read then overwritten by this thread
    o = c + (1.0 - c.w) * F.shadow * v;
  }
  dst[F.dst_off + 2u * p] = pack8(o);
  dst[F.dst_off + 2u * p + 1u] = pack8(float4(o.w));
}

// rgba8 (premultiplied over opaque background) -> NV12, BT.709 limited range, for the encoder.
// One thread per 4x2 pixel block; F.w, F.h = frame size (w multiple of 4); F.radius = source words
// per pixel (2 or 3); F.mode = source row width in pixels.
[shader("compute")]
[numthreads(64, 4, 1)]
void to_nv12(uint3 id : SV_DispatchThreadID) {
  uint bx = id.x, by = id.y;
  if (bx * 4u >= F.w || by * 2u >= F.h) return;
  uint stride = F.radius, lw = F.mode;
  float3 cs[2] = { float3(0.0), float3(0.0) };
  [ForceUnroll] for (int j = 0; j < 2; j++) {
    uint yw = 0u;
    [ForceUnroll] for (int i = 0; i < 4; i++) {
      uint x = bx * 4u + uint(i), y = by * 2u + uint(j);
      float3 c = unpack8(src[F.src_off + stride * (y * lw + x)]).xyz;
      cs[i >> 1] += c;
      float Y = 16.0 + 219.0 * (0.2126 * c.x + 0.7152 * c.y + 0.0722 * c.z);
      yw |= uint(round(Y)) << (8u * uint(i));
    }
    dst[F.dst_off + (((by * 2u + uint(j)) * F.w + bx * 4u) >> 2)] = yw;
  }
  uint uvw = 0u;
  [ForceUnroll] for (int k = 0; k < 2; k++) {
    float3 c = cs[k] * 0.25;
    float Yl = 0.2126 * c.x + 0.7152 * c.y + 0.0722 * c.z;
    float cb = 128.0 + 224.0 * (c.z - Yl) / 1.8556, cr = 128.0 + 224.0 * (c.x - Yl) / 1.5748;
    uvw |= (uint(round(cb)) | (uint(round(cr)) << 8)) << (16u * uint(k));
  }
  dst[F.dst_off + ((F.w * F.h + by * F.w + bx * 4u) >> 2)] = uvw;
}
