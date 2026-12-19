// One private TU. Import the archived tracks and ordered oracle unchanged.
#define main archived_aperture_entry
#include "../aperture/main.cpp"
#undef main
#include <map>
#include "local.h"

void compare(int track) {
    Bill old;
    Charge work;
    long double peak = 0, mutant = 0, mass = 0, reference = 0;
    int wrong = 0, n = 0, first = 0, firstX = 0;
    for (int f = 0; f < 96; ++f) {
        View view = shot(track, f);
        for (int x = -4; x <= 4; ++x) {
            double target = joint(view, x, old);
            auto [answer, ungated] = integrate(view, x, work);
            require(isfinite(target) && isfinite(answer) && isfinite(ungated), "nonfinite integral");
            long double miss = abs(ungated - target);
            if (miss > 1e-9L) {
                if (!wrong) {
                    first = f;
                    firstX = x;
                }
                ++wrong;
            }
            mutant = max(mutant, miss);
            peak = max(peak, abs(answer - target));
            mass += answer;
            reference += target;
            ++n;
        }
    }
    cout << (track == 1 ? "cross" : "wide") << " sites=" << n
         << " ungatedWrong=" << wrong << " first=" << first << "," << firstX
         << " ungatedPeak=" << mutant << " peak=" << peak
         << " mass=" << mass << " orderedMass=" << reference << endl;
    cout << "ordered pairs=" << old.pairs << " arcs=" << old.arcs << " slices=" << old.slices
         << " timeIntervals=" << old.intervals << endl;
    cout << "local lines=" << work.lines << " endpointRoots=" << work.endTests
         << " triples=" << work.triples << " activeLines=" << work.active
         << " endpointArcs=" << work.arcs << " jumpPieces=" << work.pieces
         << " momentArgs=" << work.args << " maxArgs=" << work.worstArgs
         << " maxArcs=" << work.worstArcs << " maxPieces=" << work.worstPieces << endl;
    require(wrong && mutant > .01L, "archive did not catch missing membership");
    require(peak < 1e-9L, "local jumps disagree with ordered oracle");
}
int main() try {
    cout << setprecision(14);
    compare(1);
    compare(2);
} catch (const exception& e) {
    cerr << e.what() << endl;
    return 1;
}
