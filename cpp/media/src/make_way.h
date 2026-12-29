// One group of sounds makes way for another (C7): how far down the one goes, and when, so that it stays as much quieter than
// the other as is asked while that is heard. It knows neither speech nor music, only how loud the two groups are over time. It
// has all of both before it, so it is down before the other begins, and nothing in it follows a beat or a syllable.
#pragma once

#include <cstddef>
#include <span>
#include <vector>

namespace palladion::media {

// Tenths of a second, as the energies' are.
struct MakingWay {
    std::vector<float> decibels;  // <= 0: at the start of each tenth of the track and at the last one's end, straight between. None: stays as it is
    struct Passage {              // of the group in front, with no pause in it long enough to come back in
        size_t first = 0, end = 0;
        double front = 0, behind = 0;  // LUFS over it, the group behind as it was
        double lowered = 0;            // the most that takes, >= 0
    };
    std::vector<Passage> passages;  // where it is lowered, in order
};

// `front` and `behind`: loudness.h's energies of each group, as many. `under`: LU between the two over a passage, at least.
//
// In front is what is less than 20 LU under that group's own programme loudness, so the noise of a quiet room is not. Over each
// passage the two are measured as BS.1770 does, and the group behind goes down by what is missing. Within the passage both keep
// their louder and quieter moments, but where the two are more than 3 LU closer than that over three seconds, a swell behind or a
// soft voice in front, the group behind goes down further there.
// Under half a decibel nothing is done: a level set by hand that is right already is left alone.
MakingWay makeWay(std::span<const double> front, std::span<const double> behind, double under);

}  // namespace palladion::media
