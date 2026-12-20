#pragma once
namespace rim {
using curved::insist;
struct Pins {
    int edges,pieces,cuts,unanimous,priorN;
    double laneRms,timeRms;
};
// 91ac35e04 boundary control and 3ad07d043 coverage study. The latter
// used a wider union of clocks; extra constant pixels add no squared
// error for the two clocks retained here. Check sums, not that divisor.
constexpr Pins pins[]{
    {1328,2224,896,409,205,.02444192731,.001246943079},
    {1312,2200,888,393,200,.02924561734,.001244657254},
    {1312,2196,884,388,191,.02820202778,.00122163429}
};
inline void checkSums(int f,double fixed,double spatial){
    const auto& pin=pins[f-30];
    insist(abs(sqrt(fixed/pin.priorN)-pin.laneRms)<1e-8&&
           abs(sqrt(spatial/pin.priorN)-pin.timeRms)<1e-8,"coverage oracle drift");
}
inline void checkTracks(int f,const map<Pixel,curved::Track>& tracks,const Set& accepted){
    if(f==31){
        Pixel p{190,122};
        insist(abs(tracks.at(p).mean-.3161982547)<1e-8&&!accepted.count(p),
               "wave crossing lost or admitted");
    }
    if(f==32){
        insist(abs(tracks.at({173,138}).mean-.1820269559)<1e-8&&
               abs(tracks.at({174,138}).mean-.8306131676)<1e-8&&
               abs(tracks.at({181,148}).mean-.6455469771)<1e-8,
               "missing prior lit or dark rim");
    }
}
} // namespace rim
