// Follow-up round (gen-transp): addressing shared by the per-pixel slot A-buffer's build and resolve (abuffer_slots.slang).
#pragma once
#include "scene.slang"

uint slotK() { return gScene.step.limits.z; }
uint pixelOf(int2 p) { return uint(p.y) * gScene.step.size.x + uint(p.x); }
uint slotNode(uint pix, uint slot) { return pix * slotK() + slot + 1; }
