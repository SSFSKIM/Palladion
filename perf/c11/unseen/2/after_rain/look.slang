import palladion.shader;

// ---------------------------------------------------------------------------
// Procedural noise, Voronoi dry-stone masonry & atmospheric helpers
// ---------------------------------------------------------------------------

float hash21(float2 p) {
    float3 p3 = frac(float3(p.xyx) * 0.1031);
    p3 += dot(p3, p3.yzx + 33.33);
    return frac((p3.x + p3.y) * p3.z);
}

float2 hash22(float2 p) {
    float3 p3 = frac(float3(p.xyx) * float3(0.1031, 0.1030, 0.0973));
    p3 += dot(p3, p3.yzx + 33.33);
    return frac((p3.xx + p3.yz) * p3.zy);
}

float vnoise2(float2 p) {
    float2 i = floor(p);
    float2 f = frac(p);
    float2 u = f * f * (3.0 - 2.0 * f);
    float a = hash21(i);
    float b = hash21(i + float2(1.0, 0.0));
    float c = hash21(i + float2(0.0, 1.0));
    float d = hash21(i + float2(1.0, 1.0));
    return lerp(lerp(a, b, u.x), lerp(c, d, u.x), u.y);
}

float fbm2(float2 p) {
    float sum = 0.0;
    float amp = 0.54;
    float2x2 rot = float2x2(0.8, 0.6, -0.6, 0.8);
    for (int i = 0; i < 3; ++i) {
        sum += amp * vnoise2(p);
        p = mul(rot, p) * 2.04 + float2(17.1, 31.7);
        amp *= 0.48;
    }
    return sum;
}

float fbmFast(float2 p) {
    float2x2 rot = float2x2(0.8, 0.6, -0.6, 0.8);
    return 0.66 * vnoise2(p) + 0.34 * vnoise2(mul(rot, p) * 2.05 + float2(13.7, 29.3));
}

float3 safeNorm(float3 v, float3 fb) {
    float len = length(v);
    return len > 1e-5 ? v / len : fb;
}

// Hand-fitted coursed fieldstone masonry: float4(edgeDist, cellHash, bevelDirX, bevelDirY)
float4 fieldstone(float2 p) {
    float2 n = floor(p);
    float2 f = frac(p);

    float d1 = 8.0;
    float d2 = 8.0;
    float2 bestVec = float2(0.0, 0.0);
    float2 secondVec = float2(0.0, 0.0);
    float2 bestCell = float2(0.0, 0.0);

    for (int j = -1; j <= 1; ++j) {
        for (int i = -1; i <= 1; ++i) {
            float2 g = float2(float(i), float(j));
            float2 cell = n + g;
            float2 rnd = hash22(cell);
            // Coursed horizontal dry-stone bias: wider jitter along X, tighter along Y
            float2 o = float2(0.14 + 0.72 * rnd.x, 0.28 + 0.44 * rnd.y);
            float2 r = g + o - f;
            float d = dot(r, r);
            if (d < d1) {
                d2 = d1;
                secondVec = bestVec;
                d1 = d;
                bestVec = r;
                bestCell = cell;
            } else if (d < d2) {
                d2 = d;
                secondVec = r;
            }
        }
    }
    float2 mid = 0.5 * (bestVec + secondVec);
    float2 diff = secondVec - bestVec;
    float diffLen = length(diff);
    float edgeDist = diffLen > 1e-4 ? dot(mid, diff / diffLen) : 0.0;
    float2 bevelDir = diffLen > 1e-4 ? (diff / diffLen) : float2(0.0, 0.0);
    return float4(edgeDist, hash21(bestCell), bevelDir.x, bevelDir.y);
}

// Clearing post-rain sky radiance in world direction `dir` (z up)
float3 evalSky(float3 dir, float3 sunDir, float sunBreak, float cloudDrift) {
    float3 d = safeNorm(dir, float3(0.0, 1.0, 0.2));
    float3 sDir = safeNorm(sunDir, float3(0.86, -0.34, 0.37));
    float elev = saturate(d.z);
    // Crisp post-rain cerulean blue reaches close to the mountain horizon!
    float horiz = pow(max(1.0 - elev, 1e-4), 6.2);

    float3 zenithOvercast = float3(0.07, 0.13, 0.24);
    float3 zenithClear    = float3(0.04, 0.21, 0.62);
    float3 horizOvercast  = float3(0.36, 0.45, 0.54);
    float3 horizClear     = float3(0.78, 0.78, 0.68);

    float3 zenith = lerp(zenithOvercast, zenithClear, sunBreak);
    float3 horizon = lerp(horizOvercast, horizClear, sunBreak);
    float3 sky = lerp(zenith, horizon, horiz);

    // Warm sun-break scattering glow on the right horizon
    float sunCos = max(dot(d, sDir), 0.0);
    float haloWide = pow(max(sunCos, 1e-4), 3.6);
    float haloMid  = pow(max(sunCos, 1e-4), 16.0);
    float haloTight = pow(max(sunCos, 1e-4), 72.0);
    float3 warmGlow = float3(1.18, 0.78, 0.40);
    sky += warmGlow * (0.28 * haloWide * (0.18 + 0.85 * sunBreak)
                     + 0.65 * haloMid * sunBreak
                     + 1.40 * haloTight * sunBreak);

    // Dramatic retreating post-rain cloud banks visible right above the ridgeline
    float2 skyUV = d.xy / (max(d.z, 0.04) + 0.24);
    float c1 = fbm2(skyUV * 1.15 + float2(cloudDrift * 0.16, -cloudDrift * 0.07));
    float c2 = fbmFast(skyUV * 2.65 + float2(-cloudDrift * 0.10, cloudDrift * 0.08) + float2(4.2, 1.7));
    float cloudRaw = c1 * 0.60 + c2 * 0.40;

    float clearOpening = smoothstep(0.15, 0.88, sunCos) * sunBreak * 0.22;
    float cover = smoothstep(0.42 + 0.12 * sunBreak + clearOpening, 0.70 + 0.08 * sunBreak, cloudRaw);
    cover *= smoothstep(0.015, 0.08, d.z);

    float3 cloudDark = lerp(float3(0.12, 0.17, 0.25), float3(0.20, 0.27, 0.40), sunBreak);
    float3 cloudBright = lerp(float3(0.54, 0.62, 0.70), float3(1.22, 0.98, 0.72), sunBreak);
    float edgeHighlight = smoothstep(0.66, 0.36, cloudRaw);
    float rim = pow(max(sunCos, 1e-4), 2.2) * (0.28 + 0.82 * sunBreak) + 0.48 * edgeHighlight;
    float3 cloudCol = lerp(cloudDark, cloudBright, saturate(rim));
    sky = lerp(sky, cloudCol, cover * 0.88);

    // Thin bright mist band hugging only the lowest horizon (d.z < 0.05)
    float mistBand = smoothstep(0.05, -0.015, d.z);
    float3 mistCol = lerp(float3(0.38, 0.47, 0.55), float3(0.74, 0.75, 0.68), sunBreak);
    sky = lerp(sky, mistCol, mistBand * 0.55);
    return sky;
}

float2 valleyMist(float3 pos, float3 camPos, float sunBreak) {
    float dist = length(pos - camPos);
    float heightFactor = exp(-max(pos.z + 2.5, 0.0) * 0.16);
    // Keep foreground/midground terraces crisp and deep; mist builds gracefully beyond 28 m!
    float distFog = 1.0 - exp(-max(dist - 28.0, 0.0) * (0.0085 - 0.0020 * sunBreak));
    float lowFog = (1.0 - exp(-max(dist - 12.0, 0.0) * 0.014)) * heightFactor * (0.46 - 0.14 * sunBreak);
    return float2(saturate(max(distFog, lowFog)), heightFactor);
}

// ---------------------------------------------------------------------------
// 1. ClearingSky: emissive clearing post-rain sky dome
// ---------------------------------------------------------------------------
struct ClearingSky : ISurfaceMaterial {
    struct Params {
        float3 sunDir;
        [Range(0, 1)] float sunBreak;
        float drift;
    };
    static const uint reads = 0;
    static Material eval(Params p, MaterialPoint at) {
        float3 dir = safeNorm(at.position, float3(0.0, 1.0, 0.2));
        float3 sky = evalSky(dir, p.sunDir, p.sunBreak, p.drift);
        return metalRough(float3(0.0, 0.0, 0.0), 0.0, 1.0).emitting(sky);
    }
};

// ---------------------------------------------------------------------------
// 2. TerraceWater: mirror-like flooded terrace basins reflecting rich sky,
//    drifting clouds, dark retaining-wall silhouettes & synchronized ripples
// ---------------------------------------------------------------------------
struct TerraceWater : ISurfaceMaterial {
    struct Params {
        float time;
        [Range(0, 1)] float sunBreak;
        float3 sunDir;
        float3 camPos;
        float3 drip0;
        float3 drip1;
        float3 drip2;
        float3 drip3;
        float3 drip4;
        float3 drip5;
    };
    static const uint reads = kReadsUv;

    static float2 ringGrad(float2 pos, float2 center, float t, float period, float phaseOff, float amp) {
        float2 d = pos - center;
        float r = length(d);
        float per = max(period, 0.25);
        float age = frac((t + phaseOff) / per) * per;
        float front = age * 0.96;
        float dr = r - front;
        float env = exp(-dr * dr * 10.5) * exp(-age * 0.95) * smoothstep(0.02, 0.08, r) * smoothstep(3.2, 0.25, r);
        float slope = -amp * env * sin(34.0 * dr);
        float2 dir = d / max(r, 1e-4);
        return dir * slope;
    }

    static Material eval(Params p, MaterialPoint at) {
        float2 xy = at.position.xy;
        float pxSize = max(length(at.positionX), length(at.positionY));
        float detailFade = resolved(0.05, pxSize);

        // Synchronized expanding concentric ripples from the 6 bamboo spouts
        float2 grad = float2(0.0, 0.0);
        grad += ringGrad(xy, p.drip0.xy, p.time, p.drip0.z, 0.00, 0.19);
        grad += ringGrad(xy, p.drip1.xy, p.time, p.drip1.z, 0.37, 0.19);
        grad += ringGrad(xy, p.drip2.xy, p.time, p.drip2.z, 0.71, 0.18);
        grad += ringGrad(xy, p.drip3.xy, p.time, p.drip3.z, 0.19, 0.16);
        grad += ringGrad(xy, p.drip4.xy, p.time, p.drip4.z, 0.53, 0.16);
        grad += ringGrad(xy, p.drip5.xy, p.time, p.drip5.z, 0.88, 0.16);

        // Sporadic post-rain drips across nearby/midground terraces
        if (detailFade > 0.05) {
            for (int layer = 0; layer < 2; ++layer) {
                float scale = (layer == 0) ? 0.52 : 0.36;
                float2 cell = floor(xy * scale + float2(layer * 13.7, layer * 7.3));
                float h1 = hash21(cell + float2(layer * 31.0, 1.0));
                float h2 = hash21(cell + float2(layer * 19.0, 5.0));
                float h3 = hash21(cell + float2(layer * 11.0, 9.0));
                float2 center = (cell + 0.22 + 0.56 * float2(h1, h2)) / scale;
                float per = 2.4 + 2.5 * h3;
                float active = step(0.46 + 0.14 * p.sunBreak, h1);
                grad += active * ringGrad(xy, center, p.time, per, h2 * per, 0.085);
            }
        }

        // Delicate breeze ripples
        float w1 = cos(xy.x * 4.2 + xy.y * 2.9 - p.time * 1.40);
        float w2 = cos(xy.x * 7.8 - xy.y * 5.2 + p.time * 1.08);
        float nWind = fbmFast(xy * 0.75 + float2(p.time * 0.10, -p.time * 0.06));
        grad += float2(w1 * 0.010 + w2 * 0.005, w1 * 0.006 - w2 * 0.005) * (0.4 + 0.85 * nWind);
        grad *= (0.28 + 0.72 * detailFade);

        float3 N = safeNorm(float3(-grad.x, -grad.y, 1.0), float3(0.0, 0.0, 1.0));
        float3 V = safeNorm(p.camPos - at.position, float3(0.0, -1.0, 0.4));
        float NoV = saturate(dot(N, V));
        float fresnel = 0.22 + 0.76 * pow(max(1.0 - NoV, 1e-4), 2.4);

        // Reflect rich higher sky & cloud bands into the glassy pools
        float3 R = reflect(-V, N);
        R = safeNorm(float3(R.x, R.y, max(R.z, 0.04) + 0.14), float3(0.0, 0.6, 0.8));
        float3 skyRefl = evalSky(R, p.sunDir, p.sunBreak, p.time * 0.06);
        // Enhance reflected cloud/sky contrast slightly so pools read as crisp liquid glass
        skyRefl = pow(max(skyRefl, float3(1e-4, 1e-4, 1e-4)), float3(1.12, 1.08, 1.02)) * 1.10;

        // Dark mirrored reflection of the mossy stone wall behind each pool (uv.y -> 1) and thin outer rim reflection (uv.y -> 0)
        float wallReflNoise = fbmFast(float2(at.uv.x * 1.4, at.uv.y * 3.2));
        float backWallRefl = smoothstep(0.54, 0.96, at.uv.y + 0.09 * (wallReflNoise - 0.5));
        float frontLipRefl = smoothstep(0.11, 0.0, at.uv.y);
        float3 darkWallRefl = lerp(float3(0.018, 0.032, 0.028), float3(0.048, 0.068, 0.036), p.sunBreak);
        float3 refl = lerp(skyRefl, darkWallRefl, saturate(backWallRefl * 0.82 + frontLipRefl * 0.55));

        // Crisp golden sun sparkles dancing along ripple crests
        float3 sDir = safeNorm(p.sunDir, float3(0.86, -0.34, 0.37));
        float3 H = safeNorm(V + sDir, float3(0.0, 0.0, 1.0));
        float specTight = pow(max(saturate(dot(N, H)), 1e-4), 160.0) * (0.25 + 3.2 * p.sunBreak);
        float specBroad = pow(max(saturate(dot(N, H)), 1e-4), 26.0) * (0.08 + 0.35 * p.sunBreak);
        refl += float3(1.25, 0.92, 0.55) * (specTight + specBroad);

        // Highlight ripple crests gently so waves read crisply even in cool Act 1 light
        float rippleEnergy = saturate(length(grad) * 5.0);
        refl *= (1.0 + 0.34 * rippleEnergy);

        float edge = max(smoothstep(0.12, 0.0, at.uv.y), smoothstep(0.88, 1.0, at.uv.y));
        float siltNoise = fbmFast(xy * 2.1);
        float3 deepCol = float3(0.008, 0.020, 0.022);
        float3 edgeCol = float3(0.038, 0.042, 0.026) * (0.7 + 0.5 * siltNoise);
        float3 baseCol = lerp(deepCol, edgeCol, edge * 0.72);

        float3 emitted = refl * (fresnel * 0.84);

        float2 mist = valleyMist(at.position, p.camPos, p.sunBreak);
        float3 mistCol = lerp(float3(0.36, 0.43, 0.48), float3(0.68, 0.70, 0.65), p.sunBreak);
        emitted = lerp(emitted, mistCol * 0.62, mist.x * 0.55);

        float rough = lerp(0.025, 0.11, edge * 0.42 + mist.x * 0.35);
        return metalRough(baseCol, 0.0, rough).withNormal(N).emitting(emitted);
    }
};

// ---------------------------------------------------------------------------
// 3. WetStoneWall: coursed hand-laid fieldstone with wet dark slate/ochre
//    stones, selective velvety moss & glistening rainwater seepage streaks
// ---------------------------------------------------------------------------
struct WetStoneWall : ISurfaceMaterial {
    struct Params {
        [Range(0, 1)] float sunBreak;
        float3 camPos;
    };
    static const uint reads = kReadsUv;

    static Material eval(Params p, MaterialPoint at) {
        float pxSize = max(length(at.positionX), length(at.positionY));
        float detail = resolved(0.014, pxSize);
        float masonryVis = max(detail, 0.44);

        // Wider horizontal coursed fieldstones (authentic dry-stone terrace walls!)
        float2 warp = float2(
            fbmFast(float2(at.uv.x * 1.4, at.uv.y * 2.0)) - 0.5,
            fbmFast(float2(at.uv.x * 1.4 + 7.3, at.uv.y * 2.0 + 3.1)) - 0.5
        ) * 0.15;
        float2 stoneUV = float2(at.uv.x * 1.38, at.uv.y * 4.35) + warp;
        float4 st = fieldstone(stoneUV);
        float edgeDist = st.x;
        float stoneId = st.y;
        float2 bevelDir = st.zw;

        float stoneMask = smoothstep(0.022, 0.095, edgeDist);
        float bevel = smoothstep(0.22, 0.025, edgeDist) * stoneMask;
        float grain = fbmFast(at.position.xy * 6.8 + at.position.z * 8.2);
        float macro = fbmFast(at.position.xy * 0.72 + float2(at.position.z * 0.6, 2.3));

        // Contrasting wet rural stone tones: charcoal-slate, weathered ochre-brown, cool granite
        float3 slate   = float3(0.044, 0.052, 0.064);
        float3 ochre   = float3(0.112, 0.086, 0.060);
        float3 granite = float3(0.118, 0.114, 0.106);
        float3 stoneCol = lerp(slate, ochre, stoneId);
        stoneCol = lerp(stoneCol, granite, smoothstep(0.64, 0.94, hash21(float2(stoneId * 91.7, 3.1))) * 0.58);
        stoneCol *= (0.72 + 0.52 * grain) * (0.78 + 0.42 * macro);

        // Keep horizontal masonry banding readable even on distant upper terraces!
        float distBand = 0.64 + 0.36 * sin(at.uv.y * 26.0 + macro * 3.0);
        float3 farStone = lerp(slate * 0.78, ochre * 0.72, macro) * distBand;

        float3 creviceCol = float3(0.010, 0.016, 0.010);
        float3 nearCol = lerp(creviceCol, stoneCol, stoneMask);
        float3 col = lerp(farStone, nearCol, masonryVis);

        // Selective lush moss: hanging over the top lip, nestled in damp joints & waterline pockets
        float mossNoise = fbmFast(at.position.xy * 1.55 + float2(at.position.z * 1.3, 4.1));
        float drapeNoise = vnoise2(float2(at.uv.x * 2.2, at.uv.y * 0.7));
        float topDrape = smoothstep(0.95 - 0.34 * drapeNoise, 1.18, at.uv.y);
        float baseMoss = smoothstep(0.22, 0.0, at.uv.y) * smoothstep(0.42, 0.74, mossNoise);
        float jointMoss = (1.0 - stoneMask) * detail * smoothstep(0.42, 0.72, mossNoise);
        float patchMoss = smoothstep(0.66, 0.86, mossNoise) * 0.65;
        float mossAmt = saturate(max(max(topDrape * 0.88, baseMoss * 0.82), max(jointMoss * 0.88, patchMoss)));

        float3 mossDeep  = float3(0.032, 0.095, 0.022);
        float3 mossFresh = float3(0.098, 0.195, 0.038);
        float3 mossCol = lerp(mossDeep, mossFresh, grain * 0.65 + topDrape * 0.35);
        col = lerp(col, mossCol, mossAmt * 0.88);

        // Dark glistening vertical rainwater seepage streaks
        float streak = fbmFast(float2(at.uv.x * 2.8, at.uv.y * 0.30));
        float wetStreak = smoothstep(0.42, 0.68, streak);
        float baseWet = smoothstep(0.36, 0.0, at.uv.y);
        float wetness = saturate(0.34 + 0.58 * wetStreak + 0.60 * baseWet);

        col *= lerp(1.0, 0.48, wetness * (1.0 - mossAmt * 0.55));
        float rough = lerp(0.64, 0.14, wetness);
        rough = lerp(rough, 0.66, mossAmt * 0.75);
        // Prevent distant specular blowout on far upper retaining walls
        rough = lerp(0.44, rough, detail);

        float3 baseN = safeNorm(at.normal, float3(0.0, -1.0, 0.0));
        float3 upVec = abs(baseN.z) < 0.95 ? float3(0.0, 0.0, 1.0) : float3(1.0, 0.0, 0.0);
        float3 tanX = safeNorm(cross(upVec, baseN), float3(1.0, 0.0, 0.0));
        float3 tanY = safeNorm(cross(baseN, tanX), float3(0.0, 0.0, 1.0));
        // Gentle sculpted stone bevel (no grazing-angle white slivers!)
        float2 tilt = bevelDir * (bevel * 0.36) + float2(grain - 0.5, macro - 0.5) * 0.16;
        float3 perturbed = safeNorm(baseN + (tanX * tilt.x + tanY * tilt.y) * detail, baseN);

        float ao = lerp(0.28, 1.0, lerp(0.65, stoneMask, detail)) * lerp(0.70, 1.0, smoothstep(0.0, 0.20, at.uv.y));

        float2 mist = valleyMist(at.position, p.camPos, p.sunBreak);
        float3 mistCol = lerp(float3(0.36, 0.43, 0.48), float3(0.68, 0.70, 0.65), p.sunBreak);
        return metalRough(lerp(col, mistCol * 0.42, mist.x * 0.25), 0.0, rough).withNormal(perturbed).occluded(ao).emitting(mistCol * mist.x * 0.12);
    }
};

// ---------------------------------------------------------------------------
// 4. WetBund: velvety mossy earthen berms, damp dark mud & lush hillside turf
// ---------------------------------------------------------------------------
struct WetBund : ISurfaceMaterial {
    struct Params {
        [Range(0, 1)] float sunBreak;
        float3 camPos;
    };
    static const uint reads = kReadsUv;

    static Material eval(Params p, MaterialPoint at) {
        float n1 = fbmFast(at.position.xy * 1.15);
        float n2 = fbmFast(at.position.xy * 4.8 + float2(11.3, 4.7));
        float n3 = vnoise2(at.position.xy * 14.0 + float2(3.1, 8.2));
        float pxSize = max(length(at.positionX), length(at.positionY));
        float detail = resolved(0.04, pxSize);

        float3 deepMoss  = float3(0.035, 0.098, 0.022);
        float3 richGrass = float3(0.082, 0.172, 0.034);
        float3 warmTurf  = float3(0.140, 0.215, 0.042);
        float3 turf = lerp(deepMoss, richGrass, n1);
        turf = lerp(turf, warmTurf, smoothstep(0.55, 0.85, n2) * 0.55);
        turf *= (0.74 + 0.46 * n3);

        float mudBand = smoothstep(0.55, 0.94, at.uv.y);
        float earthPatch = smoothstep(0.54, 0.80, fbmFast(at.position.xy * 0.85 + float2(2.4, 9.1))) * 0.52;
        float3 wetSoil = float3(0.048, 0.035, 0.022);
        float3 darkMud = float3(0.020, 0.017, 0.013);
        float3 col = lerp(turf, lerp(wetSoil, darkMud, mudBand), saturate(max(mudBand, earthPatch)));

        // Richer shaded forest-floor undergrowth above the top terrace
        float upperForest = smoothstep(10.0, 11.1, at.position.z);
        float forestVar = fbmFast(at.position.xy * 0.38 + float2(7.2, 1.9));
        float3 forestFloor = lerp(float3(0.012, 0.038, 0.016), float3(0.036, 0.080, 0.022), forestVar);
        col = lerp(col, forestFloor, upperForest * 0.90);

        float rough = lerp(0.58, 0.12, mudBand);
        rough = lerp(rough, 0.30, smoothstep(0.5, 0.85, n2) * 0.35);
        rough = lerp(rough, 0.78, upperForest);

        float3 bump = float3((n3 - 0.5) * 0.28, (n2 - 0.5) * 0.28, 0.0) * detail;
        float3 N = safeNorm(at.normal + bump, float3(0.0, 0.0, 1.0));

        float2 mist = valleyMist(at.position, p.camPos, p.sunBreak);
        float3 mistCol = lerp(float3(0.36, 0.43, 0.48), float3(0.68, 0.70, 0.65), p.sunBreak);
        return metalRough(lerp(col, mistCol * 0.42, mist.x * 0.25), 0.0, rough).withNormal(N).emitting(mistCol * mist.x * 0.12);
    }
};

// ---------------------------------------------------------------------------
// 5. WetStepStone: weathered carved stone steps with rain-pooled sheen
// ---------------------------------------------------------------------------
struct WetStepStone : ISurfaceMaterial {
    struct Params {
        [Range(0, 1)] float sunBreak;
        float3 camPos;
    };
    static const uint reads = kReadsUv;

    static Material eval(Params p, MaterialPoint at) {
        float n = fbm2(at.position.xy * 4.2 + at.position.z * 3.0);
        float fine = fbm2(at.position.xy * 14.0);
        float tread = smoothstep(0.62, 0.94, at.normal.z);
        float puddleNoise = fbm2(at.position.xy * 1.9 + float2(5.2, 8.1));
        float puddle = tread * smoothstep(0.40, 0.60, puddleNoise);

        float3 stone = lerp(float3(0.072, 0.078, 0.082), float3(0.135, 0.128, 0.115), n) * (0.82 + 0.36 * fine);
        float3 col = lerp(stone * 0.68, stone * 0.30, puddle);

        float moss = (1.0 - puddle) * smoothstep(0.54, 0.78, fbm2(at.position.xy * 3.2 + float2(17.0, 2.0)));
        col = lerp(col, float3(0.050, 0.128, 0.028), moss * 0.75);

        float rough = lerp(0.34, 0.028, puddle);
        rough = lerp(rough, 0.62, moss * 0.65);

        float2 mist = valleyMist(at.position, p.camPos, p.sunBreak);
        float3 mistCol = lerp(float3(0.36, 0.43, 0.48), float3(0.68, 0.70, 0.65), p.sunBreak);
        return metalRough(col, 0.0, rough).emitting(mistCol * mist.x * 0.26);
    }
};

// ---------------------------------------------------------------------------
// 6. WetSlate: overlapping dark-slate roof tiles with rain sheen & eave moss
// ---------------------------------------------------------------------------
struct WetSlate : ISurfaceMaterial {
    struct Params {
        [Range(0, 1)] float sunBreak;
        float3 camPos;
    };
    static const uint reads = kReadsUv;

    static Material eval(Params p, MaterialPoint at) {
        float row = floor(at.uv.y * 14.0);
        float rf = frac(at.uv.y * 14.0);
        float colIdx = floor(at.uv.x * 9.0 + frac(row * 0.5) * 0.5);
        float cf = frac(at.uv.x * 9.0 + frac(row * 0.5) * 0.5);

        float r1 = hash21(float2(colIdx, row));
        float grain = fbm2(at.position.xy * 6.5);
        float gap = smoothstep(0.0, 0.08, rf) * smoothstep(1.0, 0.94, rf) * smoothstep(0.0, 0.07, cf) * smoothstep(1.0, 0.93, cf);

        float3 base = lerp(float3(0.044, 0.054, 0.068), float3(0.088, 0.095, 0.105), r1) * (0.85 + 0.3 * grain);
        float moss = smoothstep(0.36, 0.0, at.uv.y) * smoothstep(0.42, 0.70, grain);
        base = lerp(base, float3(0.052, 0.125, 0.032), moss * 0.78);
        base *= lerp(0.38, 1.0, gap);

        float rough = lerp(0.09, 0.20, r1) + moss * 0.42;
        float2 mist = valleyMist(at.position, p.camPos, p.sunBreak);
        float3 mistCol = lerp(float3(0.36, 0.43, 0.48), float3(0.68, 0.70, 0.65), p.sunBreak);
        return metalRough(base, 0.0, saturate(rough)).occluded(lerp(0.58, 1.0, gap)).emitting(mistCol * mist.x * 0.22);
    }
};

// ---------------------------------------------------------------------------
// 7. WetFoliage: richly textured pine canopies with wet sheen & sunlit rims
// ---------------------------------------------------------------------------
struct WetFoliage : ISurfaceMaterial {
    struct Params {
        [Range(0, 1)] float sunBreak;
        float3 sunDir;
        float3 camPos;
    };
    static const uint reads = 0;

    static Material eval(Params p, MaterialPoint at) {
        float pxSize = max(length(at.positionX), length(at.positionY));
        float detail = resolved(0.025, pxSize);

        float nCluster = fbmFast(at.position.xy * 4.2 + float2(at.position.z * 3.6, 1.7));
        float nNeedle  = fbmFast(at.position.xy * 18.0 - float2(at.position.z * 16.0, 5.1));
        float nMicro   = vnoise2(at.position.xy * 42.0 + at.position.z * 36.0);
        float treeVar  = vnoise2(at.position.xy * 0.22 + float2(3.4, 7.1));

        float3 deepPine = lerp(float3(0.008, 0.028, 0.018), float3(0.015, 0.038, 0.015), treeVar);
        float3 richPine = lerp(float3(0.022, 0.068, 0.030), float3(0.042, 0.090, 0.024), treeVar);
        float3 freshTip = float3(0.072, 0.140, 0.030);
        float topSun = saturate(at.normal.z * 0.65 + 0.35);

        float3 col = lerp(deepPine, richPine, nCluster);
        col = lerp(col, freshTip, topSun * smoothstep(0.46, 0.82, nNeedle) * 0.68);
        col *= (0.68 + 0.58 * lerp(0.5, nMicro, detail));

        float3 baseN = safeNorm(at.normal, float3(0.0, 0.0, 1.0));
        float3 jitter = float3(nNeedle - 0.5, nMicro - 0.5, nCluster - 0.5) * (0.85 * detail);
        float3 N = safeNorm(baseN + jitter, baseN);

        float3 sDir = safeNorm(p.sunDir, float3(0.86, -0.34, 0.37));
        float3 V = safeNorm(p.camPos - at.position, float3(0.0, -1.0, 0.2));
        float rim = pow(max(1.0 - saturate(dot(baseN, V)), 1e-4), 2.4) * saturate(dot(baseN, sDir) * 0.5 + 0.5);
        float3 sss = float3(0.18, 0.28, 0.04) * rim * p.sunBreak * 0.60;

        // Damp velvety conifer needles (never shiny plastic spheres!)
        float rough = lerp(0.74, 0.44, smoothstep(0.45, 0.85, nNeedle));
        float ao = lerp(0.34, 1.0, saturate(topSun * 0.72 + nCluster * 0.45));

        float2 mist = valleyMist(at.position, p.camPos, p.sunBreak);
        float3 mistCol = lerp(float3(0.36, 0.43, 0.48), float3(0.68, 0.70, 0.65), p.sunBreak);
        return metalRough(col, 0.0, rough).withNormal(N).occluded(ao).emitting(sss + mistCol * mist.x * 0.10);
    }
};

// ---------------------------------------------------------------------------
// 8. DistantRidge: lush layered mountains receding into valley mist
// ---------------------------------------------------------------------------
struct DistantRidge : ISurfaceMaterial {
    struct Params {
        [Range(0, 1)] float sunBreak;
        float3 camPos;
    };
    static const uint reads = 0;

    static Material eval(Params p, MaterialPoint at) {
        float dist = length(at.position - p.camPos);
        float n1 = fbmFast(at.position.xy * 0.075);
        float n2 = vnoise2(at.position.xy * 0.28);

        // Layered misty indigo-pine distant mountains (crisp silhouettes with valley mist at feet!)
        float3 nearForest = float3(0.018, 0.052, 0.048);
        float3 farBlue    = float3(0.058, 0.118, 0.205);
        float depthShare = saturate((dist - 55.0) / 140.0);
        float slopeShade = 0.72 + 0.36 * saturate(at.normal.z);
        float3 col = lerp(nearForest, farBlue, depthShare) * (0.76 + 0.44 * (n1 * 0.7 + n2 * 0.3)) * slopeShade;

        float valleyPool = exp(-max(at.position.z - 6.0, 0.0) * 0.11) * (0.85 - 0.15 * p.sunBreak);
        float haze = saturate(0.18 + 0.48 * depthShare + valleyPool * 0.55);

        float3 fogCol = lerp(float3(0.28, 0.39, 0.52), float3(0.42, 0.56, 0.72), p.sunBreak);
        float3 albedo = lerp(col, fogCol * 0.36, haze * 0.55);
        float3 emit = fogCol * haze * (0.18 + 0.12 * p.sunBreak);
        return metalRough(albedo, 0.0, 0.94).emitting(emit);
    }
};

// ---------------------------------------------------------------------------
// 9. LanternPaper: warm soft-glowing rain shelter lantern
// ---------------------------------------------------------------------------
struct LanternPaper : ISurfaceMaterial {
    struct Params {
        float glow;
    };
    static const uint reads = 0;
    static Material eval(Params p, MaterialPoint at) {
        float v = 0.85 + 0.15 * sin(at.own.z * 8.0);
        float3 warm = float3(1.18, 0.70, 0.22) * p.glow * v;
        return metalRough(float3(0.96, 0.80, 0.48), 0.0, 0.75).emitting(warm);
    }
};

// ---------------------------------------------------------------------------
// 10. Post-processing: Tight thresholded bloom + subtle post-rain finish
// ---------------------------------------------------------------------------
struct SunBloom : IFramePasses, IPassSize {
    struct Params {
        [Range(0.0, 2.0)] float radius;
        [Range(0.0, 1.0)] float amount;
        float threshold;
        Sampler smooth;
    };
    static int passes(Params p, int2 extent, float step) {
        return 2 * clamp(int(ceil(log2(max(p.radius / step, 1.0)))), 1, 3) + 1;
    }
    static int2 size(Params p, Pass pass, int2 extent) {
        return max(extent >> min(pass.index + 1, pass.count - 1 - pass.index), 1);
    }
    static float4 eval(Params p, FramePoint at, Pass pass, Picture before, Picture frame, uint seed) {
        const float2 h = 0.5 / float2(before.extent);
        float4 mean = 0.0;
        for (int k = 0; k < 4; ++k) {
            float4 s = before.sample(p.smooth, at.uv + h * float2((k & 1) != 0 ? 1.0 : -1.0, (k & 2) != 0 ? 1.0 : -1.0));
            if (pass.first) {
                float lum = dot(s.rgb, float3(0.2126, 0.7152, 0.0722));
                float keep = smoothstep(p.threshold, p.threshold + 0.65, lum);
                s.rgb *= keep;
            }
            mean += 0.25 * s;
        }
        if (!pass.last) return mean;
        const float4 own = frame.load(at.pixel);
        return float4(own.rgb + p.amount * mean.rgb, own.a);
    }
};

struct PostGrade : IFrameEffect {
    struct Params {
        [Range(0.0, 1.0)] float sunBreak;
    };
    static float4 eval(Params p, FramePoint at, float4 colour, uint seed) {
        float2 q = at.uv - 0.5;
        float r2 = dot(q * float2(1.0, 0.85), q * float2(1.0, 0.85));
        float vig = 1.0 - 0.22 * smoothstep(0.14, 0.58, r2);
        float3 tint = lerp(float3(0.95, 0.99, 1.05), float3(1.04, 1.01, 0.95), p.sunBreak);
        return float4(colour.rgb * tint * vig, colour.a);
    }
};
