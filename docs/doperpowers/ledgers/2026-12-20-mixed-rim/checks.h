#pragma once
namespace mixed {
using curved::insist;
constexpr Pixel focus{190,122};

// Projective depths exchange order at x=.3 even though the two
// projected domains coincide. Two partial triangles additionally
// distinguish overlap from independent marginal weights.
template<class Partition> void controls(Partition solve){
    auto near=[](double a,double b){return abs(a-b)<1e-10;};
    auto m=solve();
    insist(near(m[0],.3)&&near(m[1],.7),"reference ignored a depth reversal");
    insist(near(m[2],.125)&&near(m[3],.375)&&near(m[4],.375)&&near(m[5],.125),
           "reference lost correlated triangle occupancy");
}

inline void checkFocus(double lane,double area,double goal){
    // Independent original owner oracle, prior sphere-only exposure
    // and 13ff03c36 foreground negative, not isolated colour targets.
    insist(abs(lane-.5)<1e-10&&abs(area-.3161982547)<1e-8&&
           abs(goal-.3166119131)<1e-8,"lost the f31 wave/ball control");
}
} // namespace mixed
