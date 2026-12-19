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
I outside = 0, badEnds = 0, badPicks = 0, badMasks = 0;
I localCandidates = 0, candidateLanes = 0, acceptedLanes = 0;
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
// The full seed is an exterior oracle, not storage proposed for delivery.
vector<Seed> old(W*H);

// Independent lane-first reference on the original ranges surviving
// the query. Compare before sorting: an omitted same-key loser counts.
void comparePatch(const Pixel& p, const array<End,4>& end, U pick, const vector<U>& masks) {
    for (int s=0; s<4; ++s) {
        End o{};
        for (const auto& n:p.list) if (retained(n) && n.id<=5 && (n.mask>>s & 1u)) {
            float z=n.at(s);
            if (z>=o.z) o={z,n.id,face(n)};
        }
        assert(o==end[s]);
        U front=o.draw;
        float depth=o.z;
        auto next=p.list.begin();
        for (const auto& n:p.list) if (retained(n) && n.id>5 && (n.mask>>s & 1u)) {
            while (next!=p.list.end() && (next->id<=5 || !(next->mask>>s & 1u))) ++next;
            assert(next!=p.list.end() && face(*next)==face(n));
            bool admitted=(masks[next-p.list.begin()]>>s & 1u)!=0;
            ++next;
            ++candidateLanes;
            float z=n.at(s);
            bool live=!o.draw || z>o.z || (z==o.z && n.id>o.draw);
            assert(live==admitted);
            if (!live) continue;
            ++acceptedLanes;
            if (z>depth || (z==depth && n.id>front)) { depth=z; front=n.id; }
        }
        while (next!=p.list.end() && (next->id<=5 || !(next->mask>>s & 1u))) ++next;
        assert(next==p.list.end());
        if (!s) assert(front==pick);
    }
}

void consume(const vector<Pixel>& stripe) {
    const bool edit = editZ != 0;
    vector<U> masks;
    for (const auto& p : stripe) {
        const int x = cursor % W, y = cursor / W;
        ++cursor;
        const bool local = inside(x,y,0), guard = inside(x,y,4);
        Seed* seed = &old[cursor-1];
        if (!edit) seed->raw.clear();
        // Negative control: leave the left half of the true patch stale.
        const bool wrong = local && x < (X0+X1)/2;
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
        if (edit && local) masks.resize(p.list.size());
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
            if (edit && local) masks[&n-p.list.data()]=mask;
            // Compare the four admission bits of this unchanged raw hit.
            U which = (face(n)<<4) | n.mask;
            if (!edit) {
                seed->raw.push_back({which,mask});
                if (local) { ++rawPatch; ++byPose; }
            } else {
                assert(i < seed->raw.size() && seed->raw[i].which == which);
                U was = seed->raw[i++].accepted;
                if (!local) assert(was==mask);
                if (wrong) badMasks += was!=mask;
                reopened += popcount(mask & ~was);
                lost += popcount(was & ~mask);
                late += !was && mask;
            }
        }
        assert(admitted <= 4096);
        (edit ? revisedLinks : baseLinks) += admitted;
        if (!edit) {
            seed->end = back;
            seed->pick = pick;
        } else {
            assert(i == seed->raw.size());
            if (!local) {
                assert(seed->end==back && seed->pick==pick);
                ++outside;
            } else {
                comparePatch(p,back,pick,masks);
                localCandidates += admitted;
            }
            for (int s = 0; s < 4; ++s) {
                changedEnds += seed->end[s] != back[s];
                badEnds += wrong && seed->end[s] != back[s];
            }
            if (opening) {
                changedPicks += seed->pick != pick;
                badPicks += wrong && seed->pick != pick;
            }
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
    cout << "outsideChecked " << outside << " patchCandidates " << candidateLanes
         << " patchAccepted " << acceptedLanes << " patchLinks " << localCandidates
         << " wrongExteriorEnds " << badEnds << " wrongMasks " << badMasks
         << " wrongOpening " << badPicks << endl;
    assert(baseLinks == 30022994 && changedEnds > 0 && rawPatch > 0);
    assert(outside==8*(W*H-A) && badEnds>0);
    cout << "OK" << endl;
}
