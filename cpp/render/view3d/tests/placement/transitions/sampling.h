#pragma once
#include "study.h"
#include <bit>

// Frame alignment does not preclude continuous modulation inside a
// clip. No read of the package or claim about lowering an expression.
struct Tent {
    double base,height,centre,radius; // frame-relative time
    double at(double t) const {
        return base+height*max(0.,1-abs(t-centre)/radius);
    }
    Exposure support(double duration)const {
        assert(centre>radius && centre+radius<duration);
        return {{base,base,(centre-radius)/duration},
                {base,base+height,radius/duration},
                {base+height,base,radius/duration},
                {base,base,1-(centre+radius)/duration}};
    }
};
void upstream(){
    const auto scene=graphic(false);
    const Tent hold{29.1,0,.140625,1./128};
    constexpr I ticks=705600000/60;
    auto bits=[](double x){return bit_cast<uint64_t>(x);};
    for(int test=0;test<3;test++) {
        double duration=test==0?.5:1;
        Tent pulse=hold;
        pulse.height=7.375;
        if(test==2) {pulse.centre*=2;pulse.radius*=2;}
        auto path=pulse.support(duration);
        auto a=truth(scene,hold.support(duration)),b=truth(scene,path);
        int at=0;
        auto gap=[&](int i){return peak(display(b[i])-display(a[i]));};
        for(int i=1;i<width*height;i++) if(gap(i)>gap(at)) at=i;
        int x=at%width,y=at/width;
        auto corrected=take(scene,path,38,Factor);
        cout<<"duration="<<duration<<" centre="<<pulse.centre<<" radius="<<pulse.radius<<" xy="<<x<<","<<y
            <<" mass="<<2*pulse.radius/duration<<" gap="<<gap(at)<<" lowerBound="<<gap(at)/2
            <<" factorAbs="<<peak(display(corrected[at])-display(b[at]))<<endl;
        for(int n:{8,16,32,64,128}) {
            set<uint64_t> poses;
            int moved=0;
            V area{};
            for(int j=0;j<n;j++) {
                // At duration=1: start + floor(j*frame_length/n).
                double t=double(j*I(ticks*duration)/n)/ticks;
                double q=pulse.at(t);
                poses.insert(bits(q));
                moved+=bits(q)!=bits(hold.at(t));
                area=area+scene.integrated(x,y,{{q,q,1}})/n;
            }
            cout<<"left="<<n<<" distinct="<<poses.size()<<" changed="<<moved
                <<" denseSpaceError="<<peak(display(area)-display(b[at]))<<endl;
            if(n==8 && (moved || poses.size()!=1)) throw runtime_error("pulse visible in U8");
        }
        if(gap(at)<5) throw runtime_error("weak indistinguishability control");
    }
}