#pragma once
// A trial's bounds of what storing takes (the front passes of a step alone): 1, into an area of 4 MB, which stays in the card's
// cache; 2, never, though the compiler cannot know it.
#ifndef TRIAL_STORE
#define TRIAL_STORE 0
#endif
uint trialPlace(uint first) { return TRIAL_STORE == 1 ? first & 0x3FFFFu : first; }
bool trialStores(uint4 y5) { return TRIAL_STORE != 2 || (y5.x == 0xFFFE1234u && y5.y == 0x4321FFFEu); }
