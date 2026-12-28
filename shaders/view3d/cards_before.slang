// How much of the cards that are read as pictures (moment_cards.slang), which no view has, comes before something of a frame's lines. After half16.slang.
#pragma once
#include "lines.h.slang"
#include "moment_cards.slang"
static const float kUnseen = 1.0 / 1024.0;
// What the cards before something so far away let through of it, at a pixel and a time of the shutter.
float cardsLeave(LinesHead* h, uint margin, Cards* cards, uint2 pixel, float time, float away, bool parallel_) {
    const uint view = time < 0.5 ? 0u : 1u;  // where each of the shutter's halves has its cards
    const float2 depth = lineCameras(h)[givenAt(h, view == 0u ? 0.25 : 0.75)].depth;
    const float z = depth.x + (parallel_ ? depth.y * away : depth.y / away);
    const uint until = cardRank(cards, view, z), behind = cardsBehind(cards, view, float2(pixel + margin), z);
    CardBits bits = CardBits(cards, pixel);
    float left = 1.0;
    [loop] while (left > kUnseen && bits.more()) {
        const uint k = bits.next(), leans = cards->of[k].leans;
        if (leans != 0u ? (behind >> (leans - 1u) & 1u) != 0u : k >= until) continue;
        CardReader card = CardReader(cards, k);
        left *= 1.0 - card.time(cards, pixel, time, false).hides();
    }
    return left;
}
