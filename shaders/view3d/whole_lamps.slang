// A Mac's surfaces under lamps that addLight (tier1_geometry.slang) does not know: a rectangle, a ball, a sun of a stated width. Each
// lamp of such a view by its own function, as engine.lit3d has it, with all of its light arriving; what comes from all round
// as sceneRadiance has it.
#pragma once
#include "light/lamps.slang"
#include "light/reach.slang"
#include "around_light.slang"

#ifdef VIEW_RESOLVE
float3 wholeRadiance<let NL : int>(Look d, float3 world, float3 nIn, bool front, uint sThing, PixelOn pixel) {
#else
static uint sThing = 0u;  // whose fragment it is: a draw's or a card's number
void shadingThing(uint thing) { sThing = thing; }

PER_PIXEL float3 wholeRadiance<let NL : int>(Look d, float3 world, float3 nIn, bool front) {
#endif
    __target_switch {
    case metal:
        if (gScene.step.whole != 0u) {
#ifdef VIEW_PLAIN
            litAt = world;
#endif
            float3 n = normalize(nIn);
            if (front == mirrors(d)) n = -n;
            const float3 toEye = gScene.step.camPos.w > 0.5 ? normalize(gScene.step.camPos.xyz - world) : gScene.step.camBack.xyz;
            const Scattering s = metalRough(d.base.rgb, d.params.x, d.emission.w, d.emission.rgb, world, n, toEye, specularOf(d));
            Lobe lobe = lobeOf(s);
            if (gScene.step.lobes != 0u) {
                const LobeTableAt table = { (uint4*)(uint64_t(gScene.draws) + uint64_t(gScene.step.lobes)) };
                shapeLobe(lobe, s, table);
            }
            float3 light = s.emitted;
            if ((gScene.step.whole & 1u) == 0u) {
                light += evenLight(s, lobe, openLight(n) * (1.0 - d.params.z)).total();
            } else {  // what is mirrored of it is another light, which lies after the table
                GlintLight glints = *(GlintLight*)(uint64_t(gScene.draws) + uint64_t(gScene.step.lobes + 16384u));
                float3 mirrored = 0.0;
                if (glints.picture.color.w > 0.0) mirrored = pictureAlong(glints.picture, alongLobe(n, toEye, s.width)), glints.overhead = glints.horizon = glints.ground = 0.0;
                light += (lobe.matte * openLight(n) + withBounces(lobe.reflected, lobe.bounces) * (mirrored + openAround(glints, n))) * (1.0 - d.params.z);
            }
            Lamp* lamps = (Lamp*)(uint64_t(gScene.draws) + uint64_t(gScene.step.whole & ~1u));
#ifndef VIEW_RESOLVE
            const PixelOn pixel = { ddx(world), ddy(world) };  // for the rim of a ball's cone
#endif
            uint2 mine = ~0u;
            if (gScene.step.reach != 0u) mine = lampsThatLight((uint*)(uint64_t(gScene.draws) + uint64_t(gScene.step.reach)), sThing);
            for (uint k = 0; k < gScene.step.band.y; ++k) {
                if (!hasLamp(mine, k)) continue;
                const LampLight one = lampLight<1u << kLampDirectional | 1u << kLampSun | 1u << kLampRectangle | 1u << kLampSphere>(s, lobe, lamps[k], pixel);
#ifdef VIEW_PLAIN
                if (one.cosine > 0.0) light += one.total() * lampArrives(k, n);
#else
                if (one.cosine > 0.0) light += one.total();
#endif
            }
            return light;
        }
        return sceneRadiance<NL>(d, world, nIn, front);
    default: return sceneRadiance<NL>(d, world, nIn, front);
    }
}
#ifndef VIEW_RESOLVE
#define sceneRadiance wholeRadiance
#endif
