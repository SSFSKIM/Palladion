// Of many small copies from afar, how many are drawn, each the larger for it (copies.slang, drawnFor).
#pragma once
static const float kLeast = 0.7;  // pixels, of the second longest side
static const float kFew = 64.0;   // so many are always left, of a table that has them
static const float kShrinks = 0.1;
// Of rows that are `wide` pixels across, less than kLeast, and `high` pixels long, the share that is drawn.
float shareOf(float wide, float high, uint rows) {
    const float slim = high / wide, wider = kLeast / wide;
    return max(wider <= slim ? 1.0 / wider : wide * high / (kLeast * kLeast), min(1.0, kFew / float(rows)));
}
// How much a share takes off its last, for them to shrink; and how much each of the others covers.
float lastOf(float share) { return kShrinks * share * (1.0 - share); }
float grownOf(float share) { return 1.0 / (share - 2.0 / 3.0 * lastOf(share)); }  // the last cover a third of what they would
