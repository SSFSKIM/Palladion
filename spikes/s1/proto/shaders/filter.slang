// S1 minimal compositor filters over a resolved layer image (rgba8 premultiplied + b4, 2 words
// per pixel). Gaussian blur and drop shadow (composited under the content, bilinear offset) per
// PDL-FORMAT.md. Large sigmas run on a decimated image: box-downsample by F = 2^k, separable
// Gaussian at sigma_g = sqrt(sigma^2 - (F^2-1)/12 - F^2/6) / F (the box and the bilinear
// upsample supply the rest of the variance), bilinear upsample. F = 1 is the exact Gaussian.
// Core WebGPU only.
struct FU {
  uint w, h, src_off, dst_off;       // full-res layer size; buffer offsets (u32 words)
  uint radius, woff, mode, factor;   // mode: 0 rgba (blur), 1 alpha (shadow); factor F
  uint lw, lh, pad0, pad1;           // decimated size
  float dx, dy, pad2, pad3;          // shadow offset (full-res px)
  float4 shadow;                     // premultiplied shadow colour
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

// temp image encodings: rgba -> half4 (2 words), alpha -> f32 (1 word)
float4 tload(uint off, uint p) {
  if (F.mode == 0u) return unpackh(src[off + 2u * p], src[off + 2u * p + 1u]);
  return float4(asfloat(src[off + p]));
}
void tstore(uint off, uint p, float4 v) {
  if (F.mode == 0u) {
    dst[off + 2u * p] = f32tof16(v.x) | (f32tof16(v.y) << 16);
    dst[off + 2u * p + 1u] = f32tof16(v.z) | (f32tof16(v.w) << 16);
  } else {
    dst[off + p] = asuint(v.w);
  }
}

// Layer image (rgba8, stride 2) -> decimated temp: mean over each F x F block (pixels outside the
// layer count as transparent).
[shader("compute")]
[numthreads(64, 4, 1)]
void down(uint3 id : SV_DispatchThreadID) {
  if (id.x >= F.lw || id.y >= F.lh) return;
  float4 acc = float4(0.0);
  for (uint j = 0u; j < F.factor; j++) {
    uint y = id.y * F.factor + j;
    if (y >= F.h) break;
    for (uint i = 0u; i < F.factor; i++) {
      uint x = id.x * F.factor + i;
      if (x >= F.w) break;
      acc += unpack8(src[F.src_off + 2u * (y * F.w + x)]);
    }
  }
  acc /= float(F.factor * F.factor);
  tstore(F.dst_off, id.y * F.lw + id.x, F.mode == 0u ? acc : float4(acc.w));
}

[shader("compute")]
[numthreads(64, 4, 1)]
void blur_h(uint3 id : SV_DispatchThreadID) {
  if (id.x >= F.lw || id.y >= F.lh) return;
  int r = int(F.radius);
  float4 acc = float4(0.0);
  for (int i = -r; i <= r; i++) {
    int x = int(id.x) + i;
    if (x < 0 || x >= int(F.lw)) continue;
    acc += weights[F.woff + uint(i + r)] * tload(F.src_off, id.y * F.lw + uint(x));
  }
  tstore(F.dst_off, id.y * F.lw + id.x, acc);
}

[shader("compute")]
[numthreads(64, 4, 1)]
void blur_v(uint3 id : SV_DispatchThreadID) {
  if (id.x >= F.lw || id.y >= F.lh) return;
  int r = int(F.radius);
  float4 acc = float4(0.0);
  for (int i = -r; i <= r; i++) {
    int y = int(id.y) + i;
    if (y < 0 || y >= int(F.lh)) continue;
    acc += weights[F.woff + uint(i + r)] * tload(F.src_off, uint(y) * F.lw + id.x);
  }
  tstore(F.dst_off, id.y * F.lw + id.x, acc);
}

// Bilinear sample of the decimated temp at full-res pixel position (px, py) (pixel-centre
// coordinates), zero outside.
float4 sample_low(float px, float py) {
  float fx = (px + 0.5) / float(F.factor) - 0.5, fy = (py + 0.5) / float(F.factor) - 0.5;
  int x0 = int(floor(fx)), y0 = int(floor(fy));
  float ax = fx - float(x0), ay = fy - float(y0);
  float4 v = float4(0.0);
  for (int j = 0; j < 2; j++) {
    for (int i = 0; i < 2; i++) {
      int xx = x0 + i, yy = y0 + j;
      if (xx < 0 || yy < 0 || xx >= int(F.lw) || yy >= int(F.lh)) continue;
      v += (i == 1 ? ax : 1.0 - ax) * (j == 1 ? ay : 1.0 - ay) * tload(F.src_off, uint(yy) * F.lw + uint(xx));
    }
  }
  return v;
}

// Write the filtered layer back into the pool. mode 0: blurred rgba. mode 1: content (dst
// itself) over the shadow, sampled at p - (dx, dy).
[shader("compute")]
[numthreads(64, 4, 1)]
void finish(uint3 id : SV_DispatchThreadID) {
  if (id.x >= F.w || id.y >= F.h) return;
  uint p = id.y * F.w + id.x;
  float4 o;
  if (F.mode == 0u) {
    o = sample_low(float(id.x), float(id.y));
  } else {
    float v = sample_low(float(id.x) - F.dx, float(id.y) - F.dy).w;
    float4 c = unpack8(dst[F.dst_off + 2u * p]);  // the layer content, read then overwritten by this thread
    o = c + (1.0 - c.w) * F.shadow * v;
  }
  dst[F.dst_off + 2u * p] = pack8(o);
  dst[F.dst_off + 2u * p + 1u] = pack8(float4(o.w));
}

// rgba8 (premultiplied over opaque background) -> NV12, BT.709 limited range, for the encoder.
// One thread per 4x2 pixel block; F.w, F.h = frame size (w multiple of 4); F.radius = source words
// per pixel (2 or 3); F.lw = source row width in pixels.
[shader("compute")]
[numthreads(64, 4, 1)]
void to_nv12(uint3 id : SV_DispatchThreadID) {
  uint bx = id.x, by = id.y;
  if (bx * 4u >= F.w || by * 2u >= F.h) return;
  uint stride = F.radius, lw = F.lw;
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
