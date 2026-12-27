// Shot 5's painter as materials of the engine. Every surface works out its own painted colour: five colours a kind of thing, picked by the amount of light, whose steps are torn by a grain that keeps its
// size on the screen; the dawn as an edge that travels over the bay; the air by distance and direction; nine sheets of mist and the sun's shafts between the eye and the place; and, below z = 0, the water:
// a thing under it is the turned-over copy of one above, seen through a mirror. It gives light alone (no lamp of the scene plays a part), with the look "vivid" undone, so that colours arrive as chosen.
// Ported from shot5_paint.cpp, formula by formula. Colours here are sRGB codes, as a painter picks them, until `shown`.
import palladion.shader;

float3 hex(uint h) { return float3(float(h >> 16 & 255u), float(h >> 8 & 255u), float(h & 255u)) / 255.0; }
float ss(float a, float b, float x) { const float t = saturate((x - a) / (b - a)); return t * t * (3.0 - 2.0 * t); }
uint hash(int3 p, int s) { uint h = uint(p.x) * 374761393u + uint(p.y) * 668265263u + uint(p.z) * 2147483647u + uint(s) * 1274126177u; h = (h ^ (h >> 13)) * 1274126177u; return h ^ (h >> 16); }
float rnd(int3 p, int s) { return float(hash(p, s) & 0xffffffu) / 16777216.0; }
float noise(float3 p, int s) {
    const float3 fl = floor(p); const int3 i = int3(fl); float3 f = p - fl; f = f * f * (3.0 - 2.0 * f);
    const float a = lerp(lerp(rnd(i, s), rnd(i + int3(1, 0, 0), s), f.x), lerp(rnd(i + int3(0, 1, 0), s), rnd(i + int3(1, 1, 0), s), f.x), f.y);
    const float b = lerp(lerp(rnd(i + int3(0, 0, 1), s), rnd(i + int3(1, 0, 1), s), f.x), lerp(rnd(i + int3(0, 1, 1), s), rnd(i + int3(1, 1, 1), s), f.x), f.y);
    return lerp(a, b, f.z) * 2.0 - 1.0;
}
float fbm(float3 p, int s) { float r = 0.0, a = 1.0; for (int i = 0; i < 4; ++i) { r += a * noise(p, s + i); a *= 0.5; p *= 2.03; } return r / 1.875; }
// noise whose bumps keep about the same size on the screen: two octaves of the surface's own metres, mixed by distance
float sticky(float3 p, float metres, int s) {
    const float l = log2(max(metres, 1e-4)), f = floor(l), t = l - f, a = exp2(f);
    return (noise(p / a, s + (int(f) & 7)) * (1.0 - t) + noise(p / (2.0 * a), s + ((int(f) + 1) & 7)) * t) * 1.15;
}

static const float kFocal = 35.0 / 36.0, kPixel = 1.0 / (35.0 / 36.0 * 1920.0);
static const int GROUND = 1, BUSH = 2, FROND = 3, TRUNK = 4, WALL = 5, ROOF = 6, WINDOW = 7, WOOD = 8, HULL = 9, SPAR = 10, SAIL = 11, PENNANT = 12, BOAT = 13, LEAF = 14, BARK = 15, FLOWER = 16, ROCK = 17, FAR = 18, CREW = 19;

// The moment: who looks, and how far the morning has come.
struct Eye {
    float3 at, ahead, right, up;
    float t, tw, sunaz, sunel, drift, force;     // force: the bay as if the dawn were nowhere (0) or everywhere (1), without air, for the pictures the water reads; -1 else
    __init(float3 at, float3 ahead, float t, float force = -1.0) {
        this.at = at; this.ahead = ahead; this.t = t; this.force = force;
        right = normalize(cross(ahead, float3(0, 0, 1))), up = cross(right, ahead);
        tw = ss(0.3, 5.6, t), sunaz = -0.118 + 0.0035 * t, sunel = 0.148 + 0.064 * ss(-1.0, 6.0, t), drift = 0.0016 * t;
    }
    Eye under() { return Eye(at * float3(1, 1, -1), ahead * float3(1, 1, -1), t, force); }   // its image in the water
}

// ---- The colour script: the depth of the shadow, shadow, half light, light, the hot edge ----
struct Pal {
    float3 c[5];
    __init(uint a, uint b, uint c_, uint d, uint e) { c[0] = hex(a), c[1] = hex(b), c[2] = hex(c_), c[3] = hex(d), c[4] = hex(e); }
    Pal to(Pal o, float t) { Pal p = this; for (int i = 0; i < 5; ++i) p.c[i] = lerp(c[i], o.c[i], t); return p; }
}
Pal palette(int k, float lot) {
    switch (k) {
    case GROUND: return Pal(0x1b3850, 0x27595f, 0x4f8263, 0xb9a552, 0xf4c566);
    case BUSH: return Pal(0x16344c, 0x1f5560, 0x3a7a68, 0x97a04f, 0xefc163).to(Pal(0x1d3a50, 0x2f6560, 0x5a8c5c, 0xc0ac4e, 0xffce6e), lot);
    case FROND: return Pal(0x17405a, 0x2a6e70, 0x4d9474, 0xb7b755, 0xffd982).to(Pal(0x24485a, 0x3b7a66, 0x79a05c, 0xd9b854, 0xffdf8c), lot);
    case TRUNK: return Pal(0x33304e, 0x5a4660, 0x8f6262, 0xd9925f, 0xffcb82);
    case WALL: return Pal(0x6a5c90, 0x8f7cab, 0xc79db4, 0xffd9a6, 0xffeec4);
    case ROOF: return Pal(0x5a3358, 0x8a4560, 0xb95a5a, 0xf28e56, 0xffc27c);
    case WOOD: return Pal(0x2c2140, 0x4c3450, 0x7c4c50, 0xc27c4c, 0xffc070);
    case HULL: return Pal(0x33203e, 0x5c3448, 0x8c4f42, 0xd28444, 0xffc670);
    case SPAR: return Pal(0x2f2038, 0x553546, 0x84503f, 0xd08a4a, 0xffd080);
    case SAIL: return Pal(0x8a74aa, 0xb793b8, 0xe6b8a8, 0xffe2a6, 0xfff6d8);
    case PENNANT: return Pal(0x7a2a50, 0xa93a58, 0xd8505a, 0xff7f5c, 0xffb070);
    case BOAT: return Pal(0x2b2742, 0x4c3a58, 0x7e5358, 0xd0885a, 0xffc67c);
    case LEAF: return Pal(0x0c2a3e, 0x12505c, 0x2b8070, 0xa6b04e, 0xffd06a).to(Pal(0x10304a, 0x1d5f5c, 0x4d9462, 0xcdb44c, 0xffd772), lot);
    case BARK: return Pal(0x2a1a3a, 0x54304a, 0x8f4c48, 0xdd8850, 0xffc878);
    case FLOWER: return Pal(0x8a2a5c, 0xb93a62, 0xe8586a, 0xff8f72, 0xffc48a);
    case ROCK: return Pal(0x3a2c56, 0x5e4776, 0x93647c, 0xe09868, 0xffcb86);
    case FAR: return Pal(0x4a4a7e, 0x5f5f92, 0x86749c, 0xd89a92, 0xffc896);
    default: return Pal(0x241a34, 0x3e2a44, 0x6a4048, 0xc07a50, 0xffc070);
    }
}
float3 tone(Pal p, float s) {
    const float w = 0.035; float3 c = lerp(p.c[0], p.c[1], ss(0.10 - w, 0.10 + w, s)); c = lerp(c, p.c[2], ss(0.36 - w, 0.36 + w, s));
    c = lerp(c, p.c[3], ss(0.62 - w, 0.62 + w, s)); return lerp(c, p.c[4], ss(0.93 - w, 0.93 + w, s));
}

// First light: the shadow of the ridge leaves the bay, heights first, from the right to the left, up to the ship and along her.
float dawnAt(float3 P, Eye e) { if (e.force >= 0.0) return e.force; const float a = 3.05 + 0.036 * clamp(P.x + 28.0, 0.0, 95.0) - 0.020 * clamp(P.z, 0.0, 95.0) + 0.16 * noise(P / 13.0, 95); return ss(a, a + 0.55, e.t); }
float3 air(float3 d, Eye e) {
    const float az = atan2(d.x, d.y) - e.sunaz, el = d.z / length(d.xy), a = sqrt(az * az + (el - 0.05) * (el - 0.05) * 2.2);
    float3 c = lerp(hex(0xffc98a), hex(0xf5a596), ss(0.02, 0.20, a)); c = lerp(c, hex(0xc392b8), ss(0.16, 0.40, a)); c = lerp(c, hex(0x9a86bb), ss(0.36, 0.70, a));
    return lerp(lerp(hex(0xc9a0b8), hex(0x8f86b6), ss(0.05, 0.5, a)), c, e.tw);
}

// ---- One thing's colour ----
// What the painter's lamp does at a place. The coming engine gives a material exactly these three for a lamp that it names; today `arrives` is baked by the author, or 1.
struct LampAt { float arrives; float facing; float3 toLamp; }
static const float3 kSun = float3(75.0, 300.0, 140.0);      // inside the bay and not at infinity
LampAt painterSun(float3 P, float3 N, float arrives) { LampAt l; l.toLamp = normalize(kSun - P), l.facing = dot(N, l.toLamp), l.arrives = arrives; return l; }      // of the numbers baked before
LampAt lampOf(Arriving light) { const ArrivingLamp a = light.lamps[0]; return { a.arrives.value, a.facing.value, a.toLamp }; }      // the scene's own lamp, at a pixel or at a mark's place
struct Place { float3 P, N, dat; float group, lot, open, ink; LampAt sun; }
bool thin(int k) { return k == FROND || k == SAIL || k == PENNANT || k == LEAF || k == FLOWER; }

// `area`: metres round the place over which the torn tones are averaged, as a loaded brush takes them up; 0 for a pixel of the surface itself
float3 thing(int k, Place q, Eye e, float depth, float3 dir, float area = 0.0) {
    const float3 P = q.P, E = normalize(-dir); const float3 N = q.N;
    const LampAt sun = q.sun; const float nl = sun.facing, own = sun.arrives * (thin(k) ? 0.5 * abs(nl) : max(nl, 0.0)), vis = saturate(own / max(abs(nl), 0.12)), ao = q.open;
    const float m = depth * kPixel, D = dawnAt(P, e), rim = pow(1.0 - saturate(dot(N, E)), 2.5) * vis, up = saturate(N.z); const float3 dat = q.dat; float s = 0.0; Pal p = palette(k, q.lot);
    switch (k) {
    case GROUND: { const float st = 1.0 - ss(0.60, 0.78, N.z + 0.10 * sticky(P, 5.0, 21)); p = p.to(palette(ROCK, 0.0), st);
        s = lerp(0.10 + 0.85 * q.group + 0.12 * own + 0.06 * up, 0.06 + 1.02 * own + 0.12 * noise(P * float3(0.16, 0.16, 0.05), 77), st) - 0.25 * (1.0 - ao) * (1.0 - st); break; }
    case FAR: s = 0.10 + 0.95 * own + 0.10 * up; break;
    case BUSH: s = 0.02 + 0.72 * q.group + 0.36 * own * (0.75 + 0.7 * q.group) + 0.13 * up - 0.22 * (1.0 - ao); break;
    case FROND: if (depth < 60.0) { p = palette(LEAF, 0.5); s = 0.06 + 0.74 * sqrt(own) * (nl < 0.0 ? 1.1 : 0.8) + 0.16 * (dat.z - 0.5) + 0.10 * up; }
        else s = 0.10 + 0.50 * q.group + (nl < 0.0 ? 0.5575 : 0.42) * own + (nl > 0.0 ? 0.10 * up : 0.0) - 0.10 * (1.0 - saturate(dat.x * 2.2)) + 0.10 * (dat.z - 0.5); break;
    case TRUNK: s = 0.05 + 0.85 * own + 0.25 * rim; break;
    case WALL: s = 0.20 + 0.80 * own + 0.10 * up - 0.28 * (1.0 - ao); break;
    case ROOF: s = 0.16 + 0.82 * own + 0.16 * up - 0.2 * (1.0 - ao); break;
    case ROCK: s = 0.07 + 0.92 * own + 0.22 * saturate(dot(N, float3(-0.45, -0.30, 0.84))) * up - 0.30 * (1.0 - ao) + 0.06 * noise(P * 0.6, 78) - (P.z < 0.5 ? 0.22 * ss(0.5, 0.1, P.z) : 0.0); break;
    case WOOD: case BOAT: case CREW: s = 0.08 + 0.80 * own + 0.5 * rim; break;
    case SPAR: s = 0.10 + 0.70 * own + 0.45 * rim; break;
    case HULL: { for (int j = 0; j < 5; ++j) p.c[j] = lerp(p.c[j] * 0.90, p.c[j] * float3(1.22, 1.14, 1.02) + float3(0.03, 0.02, 0.0), q.ink);
        s = 0.16 + 0.85 * own + 0.60 * rim + 0.22 * up - 0.26 * (1.0 - ao) + 0.10 * noise(P * float3(0.35, 0.35, 0.9), 79); break; }
    case SAIL: { const float seam = abs(frac((dat.x * 0.5 + 0.5) * 5.0 + 10.0) - 0.5), fold = 0.07 * noise(float3(dat.x * 4.0, dat.y * 1.2, dat.z * 40.0), 51), edge = dat.x + 0.30 * (dat.y - 0.5) + 0.10 * noise(float3(dat.y * 3.0, dat.z * 40.0, 0.0), 55);
        s = nl < 0.0 ? 0.50 + 0.52 * vis * sqrt(abs(nl)) : 0.28 + 0.60 * own; s += 0.06 - 0.44 * ss(0.30, 0.46, edge) - (dat.x < 0.0 ? 0.16 * ss(-0.80, -0.96, dat.x) : 0.0);
        s += fold - 0.12 * ss(0.80, 0.90, dat.y) - (seam > 0.47 ? 0.06 : 0.0) - (dat.y < 0.06 ? 0.10 : 0.0) - 0.20 * (1.0 - vis) * (1.0 - dat.y * 0.5);
        const int id = int(dat.z * 6.0); float4 pt = float4(-0.45, 0.62, 0.20, 0.13); if (id == 1) pt = float4(0.35, 0.40, 0.16, 0.10); if (id == 2) pt = float4(0.30, 0.60, 0.20, 0.14); if (id == 3) pt = float4(-0.3, 0.5, 0.15, 0.1); if (id == 4) pt = float4(9.0, 9.0, 1.0, 1.0);
        const float h = max(abs(dat.x - pt.x + 0.08 * (dat.y - pt.y)) / pt.z, abs(dat.y - pt.y - 0.10 * (dat.x - pt.x)) / pt.w) + 0.06 * noise(float3(dat.x * 9.0, dat.y * 9.0, float(id)), 52);
        if (h < 1.0) { const float3 a = (id & 1) != 0 ? hex(0xb8606a) : hex(0xc9785c); for (int j = 0; j < 5; ++j) p.c[j] = lerp(p.c[j], p.c[j] * a * 1.25, 0.80); if (h > 0.86) s -= 0.12; } break; }
    case PENNANT: s = 0.30 + 0.62 * own + (dat.x < 0.4 ? 0.15 : 0.0); break;
    case LEAF: s = 0.05 + (nl < 0.0 ? 0.74 : 0.56) * sqrt(own) + 0.17 * up + 0.20 * (dat.z - 0.5) - (abs(dat.y) < 0.06 ? 0.10 : 0.0) - 0.20 * (1.0 - ao) + 0.05 * noise(float3(dat.x * 22.0, dat.y * 2.0, dat.z * 30.0), 53) + 0.10 * ss(0.55, 1.0, dat.x); break;
    case BARK: s = 0.13 + own + 0.25 * rim + 0.52 * D * ss(0.25, 0.85, dot(N, e.right)) + 0.08 * (dat.z - 0.5) - (N.z < -0.2 && area <= 0.0 ? 0.07 : 0.0) + 0.10 * saturate(-N.x) + (area > 0.0 ? 0.05 : 0.0); break;
    case FLOWER: { s = 0.40 + 0.40 * own + 0.22 * ss(0.35, 0.9, dat.x) - (dat.x < 0.30 ? 0.34 : 0.0) - (dat.y > 0.05 ? 0.16 : 0.0) - 0.2 * (1.0 - ao); const float heart = ss(0.42, 0.12, dat.x), side = ss(-0.05, 0.30, dat.y);
        for (int j = 0; j < 5; ++j) p.c[j] = lerp(lerp(p.c[j], p.c[j] * float3(0.80, 0.62, 0.92), 0.75 * side), hex(0x7c1c4c), heart); break; }
    case WINDOW: { float3 c = lerp(hex(0x5a4a86), lerp(hex(0xffd27a), hex(0xff9a4e), saturate(1.2 * dat.y + 0.25 * noise(float3(dat.x * 3.0, dat.y * 3.0, P.x), 54))), saturate(dat.z)); if (dat.z < 0.05) c = hex(0x5f4d84);
        return max(abs(dat.x - 0.5), abs(dat.y - 0.5)) > 0.44 || abs(dat.x - 0.5) < 0.035 ? lerp(c, hex(0x7a4a52), 0.7) : c; }
    }
    if (k != FAR) { s = 0.02 + (s - 0.02) * lerp(k == SAIL ? 0.66 : 0.56, 1.0, D); s = min(s, lerp(k == SAIL ? 0.56 : 0.60, 2.0, D)); }
    if (k == HULL) s -= 0.10 * (1.0 - D);
    float3 c = 0.0; const int turns = area > 0.0 ? 5 : 1;
    for (int j = 0; j < 5 && j < turns; ++j) { const float a = 1.2566 * float(j), r = area; const float3 G = P + e.right * (r * cos(a)) + e.up * (r * sin(a)); c += tone(p, s + 0.085 * sticky(G, m * 11.0, 5) + 0.05 * sticky(G, m * 4.0, 9)) / float(turns); }
    if (k != SAIL) c = lerp(c, hex(0x6f7fb8), 0.16 * up * (1.0 - saturate(s * 1.6))); if (s > 0.5) c = lerp(c, c * float3(1.04, 0.97, 0.90), D);
    if (k == HULL) c = lerp(c, hex(0xc27350), 0.42 * D * ss(0.35, -0.55, N.z + 0.15 * sticky(P, 1.2, 31)));
    if (depth > 90.0 && e.force < 0.0) { float a = 1.0 - exp(-(depth - 90.0) / 760.0); float3 h = air(dir, e); if (k == FAR) a = saturate(a + 0.05 - 0.10 * ss(20.0, 100.0, P.z)), h = lerp(h, hex(0x8a80b8), 0.25); c = lerp(c, h, a * (k == FAR ? 0.76 : 0.92)); }
    return c;
}

// ---- Between the eye and the thing ----
// a sheet of mist: y, x0, x1, how softly its ends go; top, softness, size of its billows, strength; warmth, bottom
struct Sheet { float4 a, b; float2 c; }
Sheet sheet(int k) {
    switch (k) {
    case 0: return { float4(1420, -900, 1400, 80), float4(100, 44, 420, 0.90), float2(0.35, 0) };
    case 1: return { float4(860, -500, 900, 60), float4(56, 24, 260, 0.92), float2(0.45, 0) };
    case 2: return { float4(540, -300, 420, 40), float4(19, 11, 170, 0.75), float2(0.85, 0) };
    case 3: return { float4(392, -330, -10, 26), float4(58, 18, 90, 0.80), float2(0.70, 0) };
    case 4: return { float4(262, -260, -52, 14), float4(62, 7, 80, 0.72), float2(0.45, 44) };
    case 5: return { float4(250, -230, -20, 16), float4(24, 10, 74, 0.85), float2(0.30, 0) };
    case 6: return { float4(236, 40, 260, 9), float4(24, 9, 60, 0.80), float2(0.30, 0) };
    case 7: return { float4(168, 78, 260, 8), float4(13, 4, 50, 0.62), float2(0.10, 3) };
    default: return { float4(214, -230, -50, 14), float4(21, 6, 56, 0.72), float2(0.10, 7) };
    }
}
float3 shafts(float3 o, float3 d, float yp, Eye e) {
    const float sw = ss(1.3, 4.2, e.t); if (yp <= 215.0 || sw <= 0.0) return o;
    const float3 sd = float3(sin(e.sunaz) * cos(e.sunel), cos(e.sunaz) * cos(e.sunel), sin(e.sunel)); const float f = dot(sd, e.ahead);
    const float2 a = kFocal * float2(dot(d, e.right) - dot(sd, e.right) / f, dot(sd, e.up) / f - dot(d, e.up)); const float r = length(a), th = atan2(a.y, a.x);
    static const float3 rays[7] = { float3(0.36, 0.040, 0.55), float3(0.58, 0.070, 1.0), float3(0.80, 0.030, 0.5), float3(0.96, 0.055, 0.85), float3(1.22, 0.05, 0.6), float3(1.48, 0.03, 0.3), float3(0.16, 0.03, 0.3) };
    float b = 0.0; for (int k = 0; k < 7; ++k) { const float w = rays[k].y * (1.0 + 0.12 * sin(e.t * 0.5 + rays[k].x * 9.0)); b = max(b, rays[k].z * ss(1.15, 0.72, abs(th - rays[k].x) / w + 0.10 * noise(float3(r * 30.0, rays[k].x * 50.0, 0.0), 91))); }
    o = lerp(o, hex(0xffcf86), b * ss(0.02, 0.06, r) * ss(0.42, 0.10, r) * 0.60 * sw * ss(215.0, 330.0, yp));
    return lerp(o, hex(0xffd890), exp(-r * r / 0.0049) * 0.45 * e.tw * ss(260.0, 420.0, yp));
}
// `d` is the way of the line of sight for each metre of depth, `z` the depth of what stands there
float3 glaze(float3 o, float3 d, float z, Eye e) {
    if (z < 100.0) return o;
    const float yp = z > 1e8 ? 1e9 : e.at.y + d.y * z; const float3 hz = air(d, e);
    for (int k = 0; k < 9; ++k) {
        if (k == 4) o = shafts(o, d, yp, e);
        const Sheet q = sheet(k); if (yp <= q.a.x) continue;
        const float3 P = e.at + d * ((q.a.x - e.at.y) / d.y); if (P.x < q.a.y - q.a.w || P.x > q.a.z + q.a.w) continue;
        const float h = max(P.z, 0.0), sc = q.b.z, n1 = fbm(float3(P.x / sc + e.t * 0.035 * (40.0 / sc) + q.a.x, h / (sc * 0.30) - e.t * 0.01, q.a.x), 83), n2 = noise(float3(P.x / (sc * 0.10), h / (sc * 0.022), q.a.x), 87);
        float v = (q.b.x - h) / q.b.y + n1 * 1.15 + n2 * 0.10; v = min(v, (h - q.c.y) / q.b.y + n1 * 1.15 + (q.c.y <= 0.0 ? 9.0 : 0.0));
        const float a = (0.50 * ss(-0.45, 0.75, v) + 0.30 * ss(0.10, 0.30, v) + 0.20 * ss(0.60, 0.72, v)) * ss(q.a.y - q.a.w, q.a.y + q.a.w, P.x) * ss(q.a.z + q.a.w, q.a.z - q.a.w, P.x) * q.b.w * ss(q.a.x, q.a.x + 26.0, yp);
        float3 mc = lerp(lerp(hz, hex(0xcdb4dc), 0.55), lerp(hz, hex(0xffdcb0), 0.5), q.c.x * e.tw); mc = lerp(mc, mc * float3(0.92, 0.92, 1.02), 1.0 - e.tw); o = lerp(o, mc, saturate(a));
    }
    return o;
}
// the mirror's own part: a colour of the water, more of the mirror the flatter one looks; gold where the light comes through
float3 water(float3 c, float3 W, float3 d, Eye e) {
    c = lerp(hex(0x3f5f86), c * float3(0.95, 0.95, 0.98), 0.74 + 0.24 * pow(1.0 - saturate(-d.z / length(d)), 6.0));
    const float m = 7.0 - 0.030 * (W.y - 75.0), w = 9.0 + 0.16 * W.y; return lerp(c, hex(0xffc890), 0.46 * dawnAt(W, e) * exp(-(W.x - m) * (W.x - m) / (w * w)) * ss(12.0, 90.0, W.y));
}
// these codes, as they are, whatever the look and the exposure
Answer painted(float3 c) { return shown(linear(saturate(c))); }

// ---- The materials ----
Place placed(int k, float3 P, float3 N, float2 uv, float2 uv2, float) {
    Place q; q.P = P, q.N = N, q.dat = 0.0, q.group = 0.0, q.lot = 0.0, q.ink = 0.0, q.sun = painterSun(P, N, uv2.x), q.open = uv2.y; const uint c = uint(uv.x); const float g = float(c & 255u) / 255.0;
    if (k == GROUND || k == FAR) q.group = uv.y;
    else if (k == BUSH) q.group = g, q.lot = float(c >> 8 & 63u) / 63.0;
    else if (k == FROND) q.group = g, q.lot = float(c >> 8 & 63u) / 63.0, q.dat = float3(uv.y, 0.0, float(c >> 14 & 63u) / 63.0), q.open = 1.0;
    else if (k == WINDOW) q.dat = float3(uv2, uv.x), q.open = 1.0;
    else if (k == PENNANT || k == LEAF) q.dat = float3(uv.y, uv2.y, g), q.open = 0.85;
    else if (k == FLOWER) q.dat = float3(uv.y, uv2.y, 0.0), q.open = uv.x;
    else if (k == BARK) q.dat = float3(0.0, 0.0, uv.x);
    return q;
}
float3 seen(int k, Place q, Eye e, bool below) {
    if (e.force >= 0.0) { const float z = dot(q.P - e.at, e.ahead); return thing(k, q, e, z, (q.P - e.at) / z); }
    if (!below) { const float z = dot(q.P - e.at, e.ahead); const float3 d = (q.P - e.at) / z; return glaze(thing(k, q, e, z, d), d, z, e); }
    const Eye u = e.under(); const float z = dot(q.P - u.at, u.ahead); const float3 v = (q.P - u.at) / z, c = glaze(thing(k, q, u, z, v), v, z, u), d = v * float3(1, 1, -1); const float zw = -e.at.z / d.z;
    return glaze(water(c, e.at + d * zw, d, e), d, zw, e);
}
struct Thing : IPaintedSurface {                         // land, plants, village, boats, the ship's wood: one code, a value for the kind
    struct Params { float kind, t, baked, force; float3 eye, ahead; };
    static const uint lamps = 1, reads = kReadsUv | kReadsUv2;
    static Answer eval(Params p, MaterialPoint at, Arriving light) {
        const int k = int(p.kind + 0.5); const bool below = at.position.z < 0.0; const float3 turn = float3(1, 1, below ? -1 : 1);
        Place q = placed(k, at.position * turn, at.normal * turn, at.uv, at.uv2, p.baked); if (p.baked < 0.5) q.sun = lampOf(light); return painted(seen(k, q, Eye(p.eye, p.ahead, p.t, p.force), below));
    }
}
struct Hull : IPaintedSurface {                          // the photographed planks speak only as two colours: dark work and light work
    struct Params { float t, baked, force; float3 eye, ahead; Tex2D planks; Sampler wide; };
    static const uint lamps = 1, reads = kReadsUv | kReadsUv2;
    static Answer eval(Params p, MaterialPoint at, Arriving light) {
        const bool below = at.position.z < 0.0; const float3 turn = float3(1, 1, below ? -1 : 1); Place q = placed(HULL, at.position * turn, at.normal * turn, 0.0, at.uv2, 1.0); if (p.baked < 0.5) q.sun = lampOf(light);
        q.ink = ss(0.075, 0.12, dot(at.sample(p.planks, p.wide).xyz, float3(0.3, 0.6, 0.1)) / 4.0); return painted(seen(HULL, q, Eye(p.eye, p.ahead, p.t, p.force), below));
    }
}
struct Cloth : IPaintedSurface {                         // sails and pennants, surfaces by a formula: (u, v) is their own place, their light a small picture
    struct Params { float kind, which, t, baked, force; float3 eye, ahead; Tex2D arrives; Sampler wide; };
    static const uint lamps = 1, reads = kReadsUv;
    static Answer eval(Params p, MaterialPoint at, Arriving light) {
        const int k = int(p.kind + 0.5); const bool below = at.position.z < 0.0; const float3 turn = float3(1, 1, below ? -1 : 1); Place q = placed(k, at.position * turn, at.normal * turn, 0.0, 1.0, p.baked);
        q.dat = float3(k == SAIL ? at.uv.x * 2.0 - 1.0 : at.uv.x, k == SAIL ? at.uv.y : at.uv.y * 2.0 - 1.0, p.which), q.sun = p.baked < 0.5 ? lampOf(light) : painterSun(q.P, q.N, at.sample(p.arrives, p.wide).x); return painted(seen(k, q, Eye(p.eye, p.ahead, p.t, p.force), below));
    }
}

// the sky is not shown as it was painted: it is where the colour comes from
float3 skyAt(MaterialPoint at, Tex2D plate, Sampler wide, float2 a, Eye e, float blur) {
    const float az = a.x, el = a.y, S = 0.95, R = 1536.0 / 864.0; float u = abs(0.34 + 0.118 * S + (az - e.drift) * S); if (u > 1.0) u = 2.0 - u;
    MaterialPoint q = at; q.uv = float2(u, 1.0 - saturate(0.60 + 0.185 * S * R - el * S * R)), q.uvX = float2(blur * S * kPixel, 0.0), q.uvY = float2(0.0, -blur * S * R * kPixel); float3 c = q.sample(plate, wide).xyz;
    const float r = length(float2(az - e.sunaz, el - e.sunel)); const float3 g = lerp(hex(0xffe2a0), hex(0xffb98c), ss(0.0, 0.16, r)); c = lerp(c, g, saturate((0.75 * exp(-r * r / 0.007225) + 0.30 * exp(-r / 0.20)) * (0.30 + 0.70 * e.tw)));
    const float3 cool = lerp(float3(dot(c, float3(0.3, 0.59, 0.11))), c, 0.72) * float3(0.70, 0.80, 0.96); return lerp(cool, c, 0.12 + 0.88 * e.tw);
}
float3 disc(float3 c, float2 a, float3 d, Eye e) { const float r = length(a - float2(e.sunaz, e.sunel)) / 0.029 + noise(d * 45.0, 3) * 0.03; return r > 1.04 ? c : lerp(lerp(hex(0xfffbe2), hex(0xffe588), ss(0.45, 1.0, r)), c, ss(0.98, 1.03, r)); }
float2 angles(float3 d) { return float2(atan2(d.x, d.y), atan2(d.z, length(d.xy))); }
struct Sky : IPaintedSurface {                           // a ball round everything; its lower half is the sky in the water
    struct Params { float t; float3 eye, ahead; Tex2D plate; Sampler wide; };
    static const uint lamps = 0, reads = kReadsUv;
    static Answer eval(Params p, MaterialPoint at, Arriving light) {
        const Eye e = Eye(p.eye, p.ahead, p.t); float3 d = -at.toEye; const bool below = d.z < 0.0; if (below) d.z = -d.z; const float2 a = angles(d); Eye s = e; if (below) s = e.under();
        const float3 v = d / dot(d, s.ahead); float3 c = glaze(disc(skyAt(at, p.plate, p.wide, a, e, 1.0), a, d, e), v, 1e9, s); if (!below) return painted(c);
        const float3 w = v * float3(1, 1, -1); const float zw = -e.at.z / w.z; return painted(glaze(water(c, e.at + w * zw, w, e), w, zw, e));
    }
}

// ---- Marks: a stroke of the brush that has one colour, the one at its anchor ----
// uv and uv2.x hold the anchor, the tangent its normal, uv2.y what else it knows (24 bits)
struct Known { float arrives, open, group, lot, jitter, relief; }
Known known(float v) { const uint c = uint(v); return { float(c & 31u) / 31.0, float(c >> 5 & 15u) / 15.0, float(c >> 9 & 31u) / 31.0, float(c >> 14 & 15u) / 15.0, (float(c >> 18 & 15u) / 15.0 - 0.5) * 5.0, float(c >> 22 & 3u) / 3.0 - 0.5 }; }
struct Mark : IPaintedSurface {
    struct Params { float kind, t, jitter, relief, brush; float3 eye, ahead; float4 toScene[3]; };
    static const uint lamps = 1, reads = kReadsUv | kReadsUv2;
    static Answer eval(Params p, MaterialPoint at, Arriving light) {
        const int k = int(p.kind + 0.5); const Known w = known(at.uv2.y); const float4 a = float4(at.uv, at.uv2.x, 1.0); Place q; q.P = float3(dot(p.toScene[0], a), dot(p.toScene[1], a), dot(p.toScene[2], a)), q.N = at.tangent.xyz;
        q.group = w.group, q.lot = w.lot, q.open = w.open, q.sun = painterSun(q.P, q.N, w.arrives), q.ink = k == HULL ? step(0.5, w.lot) : 0.0, q.dat = float3(w.group, 0.3, w.lot);
        if (k == SAIL) q.dat = float3(w.group * 2.0 - 1.0, w.lot, w.open), q.open = 1.0; if (k == GROUND || k == FAR || k == BUSH) q.dat = 0.0; if (k == LEAF || k == FROND) q.open = 0.85; if (k == FLOWER) q.dat.y = w.lot * 2.0 - 1.0;
        const Eye e = Eye(p.eye, p.ahead, p.t); const float z = dot(q.P - e.at, e.ahead); const float3 d = (q.P - e.at) / z; float3 c = thing(k, q, e, z, d, p.brush * z * kPixel) + p.jitter * w.jitter; c *= 1.0 + p.relief * w.relief; const float3 o = at.position - e.at; return painted(glaze(c, o / dot(o, e.ahead), z, e));      // the air lies over the stroke, so it follows the pixel and not the anchor
    }
}
struct SkyMark : IPaintedSurface {
    struct Params { float t, jitter, relief; float3 eye, ahead; Tex2D plate; Sampler wide; };
    static const uint lamps = 0, reads = kReadsUv | kReadsUv2;
    static Answer eval(Params p, MaterialPoint at, Arriving light) {
        const Eye e = Eye(p.eye, p.ahead, p.t); const Known w = known(at.uv2.y); const float2 a = float2(at.uv.x + e.drift - 0.0056, at.uv.y); const float3 o = -at.toEye; float3 c = skyAt(at, p.plate, p.wide, a, e, 14.0) + p.jitter * w.jitter; c = lerp(skyAt(at, p.plate, p.wide, angles(o), e, 6.0), c * (1.0 + p.relief * w.relief), 0.85); return painted(glaze(disc(c, angles(o), o, e), o / dot(o, e.ahead), 1e9, e));
    }
}
struct Ink : IPaintedSurface {                           // a flat colour that a vertex brings: rigging, birds, glints, the wake
    struct Params { float t; float3 eye, ahead; };
    static const uint lamps = 0, reads = kReadsUv | kReadsUv2;
    static Answer eval(Params p, MaterialPoint at, Arriving light) {
        const Eye e = Eye(p.eye, p.ahead, p.t); const bool below = at.position.z < 0.0; const float3 P = at.position * float3(1, 1, below ? -1 : 1); float3 c = float3(at.uv, at.uv2.x); const Eye s = below ? e.under() : e; const float z = dot(P - s.at, s.ahead); const float3 v = (P - s.at) / z; c = glaze(c, v, z, s); if (!below) return painted(c);
        const float3 d = v * float3(1, 1, -1); const float zw = -e.at.z / d.z; return painted(glaze(water(c, e.at + d * zw, d, e), d, zw, e));
    }
}

// ---- The water, drawn as water: it reads pictures of the bay ----
// No material can read the scene at another place than its own. So the engine drew the bay once from under the water at 3.5 s, as before the dawn and as after it (`dark`, `lit`), and rays gave the depth
// (`deep`: 16 bits in red and green, blue where something stands). A line of sight walks through them: the camera moves 4 m, the bay is 100 m and more away. The ship has pictures of her own and is moved.
struct Bake { float3 at, ahead; float lens; }           // the eye of the pictures; lens: focal length over the picture's width
float depthOf(MaterialPoint q, Tex2D deep, Sampler near) { q.uvX = q.uvY = 0.0; const float4 d = q.sample(deep, near); return d.z < 0.5 ? -1.0 : exp2((round(d.x * 255.0) * 256.0 + round(d.y * 255.0)) / 65535.0 * 8.0 + 4.0); }
float2 onto(Bake b, float3 v) { const float3 r = normalize(cross(b.ahead, float3(0, 0, 1))), u = cross(r, b.ahead); const float z = dot(v, b.ahead); return float2(0.5 + b.lens * dot(v, r) / z, 0.5 - b.lens * dot(v, u) / z * 16.0 / 9.0); }
struct Met { bool hit; float z; float2 uv; }
// where the line from `o` along `d` (1 for a metre of depth) meets the bay of the pictures
Met walk(MaterialPoint q, Bake b, float3 o, float3 d, Tex2D deep, Sampler near, float guess) {
    Met m; m.hit = false; m.z = guess; m.uv = 0.0;
    for (int i = 0; i < 10; ++i) {                      // from the water outwards: where the picture is empty, go on; where it holds something, go to it
        const float3 v = o + d * m.z - b.at; m.uv = onto(b, v); q.uv = float2(m.uv.x, 1.0 - m.uv.y); if (any(m.uv != saturate(m.uv))) { m.hit = false; return m; } const float s = depthOf(q, deep, near), w = dot(v, b.ahead);
        if (s < 0.0) { m.hit = false; m.z *= 1.7; if (m.z > 6000.0) return m; continue; }
        m.hit = true; m.z *= s / w; if (abs(s / w - 1.0) < 0.002) return m;
    }
    return m;
}
float thick(float4 b, float relief) { return 1.0 + relief * (b.x - 0.5); }      // of a stroke's picture: where the paint lies thick it is a little lighter
#define POOL float t, slide, lens; float3 eye, ahead, bakeEye, bakeAhead; float4 toBake[3]; Tex2D dark, lit, deep, shipDark, shipLit, shipDeep, plate; Sampler wide, near;
struct Bay { Tex2D dark, lit, deep, shipDark, shipLit, shipDeep, plate; Sampler wide, near; float4 toBake[3]; }
// what the water at W shows, looked at a little beside the mirror's own direction (`off`), read as softly as `soft` says
float3 poolAt(MaterialPoint at, Eye e, float3 W, float2 off, float2 soft, Bake b, Bay p, float more) {
    const Eye u = e.under(); const float zw = dot(W - e.at, e.ahead); const float3 d = (W - e.at) / zw; float3 v = d * float3(1, 1, -1) + u.right * off.x - u.up * off.y;
    if (v.z < 0.0005) v.z = 0.0005; v /= dot(v, u.ahead); MaterialPoint q = at;
    Met m = walk(q, b, u.at, v, p.deep, p.near, zw + 1.0); float3 o; float z = 1e9;
    const float4 a = float4(u.at, 1.0); const float3 so = float3(dot(p.toBake[0], a), dot(p.toBake[1], a), dot(p.toBake[2], a)), sd = float3(dot(p.toBake[0].xyz, v), dot(p.toBake[1].xyz, v), dot(p.toBake[2].xyz, v));
    const Met s = walk(q, b, so, sd, p.shipDeep, p.near, max(zw + 1.0, 100.0)); const bool ship = s.hit && (!m.hit || s.z < m.z); if (ship) m = s;
    if (m.hit) { q.uv = float2(m.uv.x, 1.0 - m.uv.y); q.uvX = float2(soft.x, 0.0); q.uvY = float2(0.0, soft.y); const float D = dawnAt(u.at + v * m.z, e); z = m.z;
        const float3 l0 = ship ? q.sample(p.shipDark, p.wide).xyz : q.sample(p.dark, p.wide).xyz, l1 = ship ? q.sample(p.shipLit, p.wide).xyz : q.sample(p.lit, p.wide).xyz; o = lerp(l0, l1, D); if (z > 90.0) o = lerp(o, air(v, u), 0.92 * (1.0 - exp(-(z - 90.0) / 760.0))); }
    else { const float2 g = angles(v); o = disc(skyAt(at, p.plate, p.wide, g, e, 14.0), g, normalize(v), e); }
    return glaze(water(glaze(o, v, z, u), W, d, e) + more, d, zw, e);
}
struct Pool : IPaintedSurface {                           // the sheet under the strokes
    struct Params { POOL };
    static const uint lamps = 0, reads = 0;
    static Answer eval(Params p, MaterialPoint at, Arriving light) {
        const Bay a = { p.dark, p.lit, p.deep, p.shipDark, p.shipLit, p.shipDeep, p.plate, p.wide, p.near, p.toBake }; const Bake b = { p.bakeEye, p.bakeAhead, p.lens }; return painted(poolAt(at, Eye(p.eye, p.ahead, p.t), at.position, 0.0, float2(0.016, 0.024), b, a, 0.0));
    }
}
struct PoolStroke : IPaintedSurface {                     // a mark reads the mirror a little too high or too low and breathes on twos
    struct Params { POOL float2 where; float lot, l2, chance, jitter, relief, cover; Tex2D brush; };
    static const uint lamps = 0, reads = kReadsUv;
    static Answer eval(Params p, MaterialPoint at, Arriving light) {
        const float4 c = at.sample(p.brush, p.wide); const Eye e = Eye(p.eye, p.ahead, p.t); const float3 W = float3(p.where.x + p.slide, p.where.y, 0.0); const float zw = dot(W - e.at, e.ahead), tw = floor(p.t * 12.0 + 0.001) / 12.0, amp = 0.004 + 0.012 * ss(300.0, 60.0, zw), w = 0.75 + 0.7 * p.l2;
        const float2 off = float2(0.25 * amp * sin(tw * w * 0.7 + 9.0 * p.lot), amp * (0.62 * sin(tw * w + 6.283 * p.l2 + W.x * 0.05) + 0.75 * p.chance)) * (9.0 / 16.0 / kFocal);
        const Bay a = { p.dark, p.lit, p.deep, p.shipDark, p.shipLit, p.shipDeep, p.plate, p.wide, p.near, p.toBake }; const Bake b = { p.bakeEye, p.bakeAhead, p.lens }; return painted(poolAt(at, e, W, off, float2(0.002, 0.004), b, a, p.jitter * p.chance) * thick(c, p.relief)).withOpacity(p.cover * c.w);
    }
}

// ---- Strokes that are copies of a card: a picture, a soft dry edge, and one light, asked where the stroke lies on the bay ----
// The card floats some metres before the bay, on the eye's line, so that nothing of the bay cuts it; `on` and `face` are the anchor and the bay's normal there as the card's own space has them, `P` and `N` as the scene has them.
struct Stroke : ILitAtPlace {
    struct Params { float kind, t, baked; float3 eye, ahead; float3 P, N, on, face, dat; float group, lot, open, arrives, ink, area, clear; float relief, cover; float3 jitter; float4 kept; Tex2D brush, cuts; Sampler near, wide; };
    static const uint lamps = 1, reads = kReadsUv;
    static LightPlace place(Params p, PlacePoint at) { return { p.on, p.face, p.clear }; }
    static Answer eval(Params p, MaterialPoint at, Arriving light) {
        const float4 b = at.sample(p.brush, p.wide); MaterialPoint m = at; m.uv = p.kept.xy + saturate(at.uv) * p.kept.zw, m.uvX = m.uvY = 0.0; const float mine = p.kept.z > 0.0 ? m.sample(p.cuts, p.wide).x : 1.0; const int k = int(p.kind + 0.5); Place q; q.P = p.P, q.N = p.N, q.dat = p.dat, q.group = p.group, q.lot = p.lot, q.open = p.open, q.ink = p.ink, q.sun = p.baked < 0.5 ? lampOf(light) : painterSun(q.P, q.N, p.arrives);
        const Eye e = Eye(p.eye, p.ahead, p.t); const float z = dot(q.P - e.at, e.ahead); const float3 c = (thing(k, q, e, z, (q.P - e.at) / z, p.area) + p.jitter) * thick(b, p.relief), o = at.position - e.at; return painted(glaze(c, o / dot(o, e.ahead), z, e)).withOpacity(p.cover * b.w * ss(0.3, 0.7, mine));
    }
}
struct SkyStroke : IPaintedSurface {
    struct Params { float t; float3 eye, ahead, jitter; float relief, cover; float2 where; Tex2D brush, plate; Sampler near, wide; };
    static const uint lamps = 0, reads = kReadsUv;
    static Answer eval(Params p, MaterialPoint at, Arriving light) {
        const float4 b = at.sample(p.brush, p.wide); const Eye e = Eye(p.eye, p.ahead, p.t); const float3 o = -at.toEye; float3 c = (skyAt(at, p.plate, p.wide, float2(p.where.x + e.drift - 0.0056, p.where.y), e, 14.0) + p.jitter) * thick(b, p.relief);
        return painted(glaze(disc(c, angles(o), o, e), o / dot(o, e.ahead), 1e9, e)).withOpacity(p.cover * b.w);
    }
}
