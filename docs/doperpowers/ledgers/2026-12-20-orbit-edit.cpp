// Private falsifier for orbit-edit.md, not renderer code. Use the archived
// raw scan converter. The generated motion lambda reads this one override.
static double editZ = 0;
#define LINK_STUDY
#define RELIGHT_ORDER
#define ADDRESS_STUDY
#include "2026-12-17-shallow/shallow.cpp"
#ifdef NDEBUG
#error The fixture requires assertions
#endif

namespace links {
constexpr int W = 1920, H = 1080, X0 = 1296, X1 = 1504, Y0 = 704, Y1 = 928;
constexpr int A = (X1-X0)*(Y1-Y0);
U firstGrid;
bool opening;
I cursor, baseLinks, revisedLinks, rawPatch, reopened, lost, late, changedEnds, changedPicks;
I worstPatch = 0, byPose = 0;
bool inside(int x, int y, int pad) {
    return x >= X0-pad && x < X1+pad && y >= Y0-pad && y < Y1+pad;
}
// The raw path packs original face ordinal above the seven diagnostic
// blue bits. Ground near clipping can shift firstGrid, not the grid order.
U face(const Node& n) { return n.ba >> 7; }
bool retained(const Node& n) {
    switch (n.id) {
    case 1: case 5: case 9: case 11: return true;
    case 6: {
        U local = face(n)-firstGrid;
        assert(local < 2*512*512);
        U cell = local/2;
        return cell/512 >= 256 && cell%512 < 128;
    }
    default: return false;
    }
}
struct Transparent {
    U which, accepted;
};
struct Seed {
    vector<Transparent> raw;
    array<End,4> end;
    U pick;
};
vector<Seed> old(A);

void consume(const vector<Pixel>& stripe) {
    const bool edit = editZ != 0;
    for (const auto& p : stripe) {
        const int x = cursor % W, y = cursor / W;
        ++cursor;
        const bool local = inside(x,y,0), guard = inside(x,y,4);
        Seed* seed = local ? &old[(y-Y0)*(X1-X0)+x-X0] : nullptr;
        if (seed && !edit) seed->raw.clear();
        array<End,4> back{};
        for (const auto& n : p.list) {
            // Check raw candidates, not merely winners, in BOTH versions.
            assert(n.id != 5 || local);
            assert(!guard || retained(n));
            if (n.id > 5) continue;
            for (int s = 0; s < 4; ++s) if (n.mask & (1u<<s)) {
                float z = n.at(s);
                if (z >= back[s].z) back[s] = {z,n.id,face(n)};
            }
        }
        // With strictly positive alphas and no card, a same-key winner
        // change cannot change its draw. This is NOT the colour resolver.
        float depth = back[0].z;
        U pick = back[0].draw;
        size_t i = 0;
        unsigned admitted = 0;
        for (const auto& n : p.list) {
            if (n.id <= 5) continue;
            U mask = n.mask;
            for (int s = 0; s < 4; ++s) if (mask & (1u<<s)) {
                const auto& o = back[s];
                float z = n.at(s);
                if (o.draw && (z < o.z || (z == o.z && n.id <= o.draw))) mask &= ~(1u<<s);
                else if (!s && (z > depth || (z == depth && n.id > pick))) {
                    pick = n.id;
                    depth = z;
                }
            }
            admitted += mask != 0;
            if (!seed) continue;
            // Compare the four admission bits of this unchanged raw hit.
            U which = (face(n)<<4) | n.mask;
            if (!edit) {
                seed->raw.push_back({which,mask});
                ++rawPatch;
                ++byPose;
            } else {
                assert(i < seed->raw.size() && seed->raw[i].which == which);
                U was = seed->raw[i++].accepted;
                reopened += popcount(mask & ~was);
                lost += popcount(was & ~mask);
                late += !was && mask;
            }
        }
        assert(admitted <= 4096);
        (edit ? revisedLinks : baseLinks) += admitted;
        if (!seed) continue;
        if (!edit) {
            seed->end = back;
            seed->pick = pick;
        } else {
            assert(i == seed->raw.size());
            for (int s = 0; s < 4; ++s) changedEnds += seed->end[s] != back[s];
            if (opening) changedPicks += seed->pick != pick;
        }
    }
}
void checkPose(int k) {
    double f = 51 + k/16.;
    editZ = 0;
    {
        Scene sc(W,f,true);
        auto start = find_if(sc.faces.begin(),sc.faces.end(),[](Face t){return t.draw == 5;});
        assert(start != sc.faces.end());
        firstGrid = U(start-sc.faces.begin());
    }
    opening = k == 0;
    byPose = 0;
    for (double delta : {0.,-.125}) {
        editZ = delta;
        cursor = 0;
        Counts counts;
        Waves waves(counts);
        Routes routes;
        pose(W,f,counts,waves,routes);
        assert(cursor == W*H);
    }
    worstPatch = max(worstPatch,byPose);
}
} // namespace links

int main() {
    using namespace links;
    for (int k = 0; k < 8; ++k) checkPose(k);
    cout << "accepted " << baseLinks << " revised " << revisedLinks
         << " rawPatch " << rawPatch << " peak " << worstPatch
         << " keepB " << 32*rawPatch + 8*8*A
         << " reopenedLanes " << reopened << " lostLanes " << lost
         << " newLinks " << late << " changedEnds " << changedEnds
         << " openingDrawChanges " << changedPicks << endl;
    assert(baseLinks == 30022994 && changedEnds > 0 && rawPatch > 0);
    cout << "OK" << endl;
}
