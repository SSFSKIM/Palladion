#pragma once
// Candidate admission must not depend on these checks. Only the auditor
// sees the generating plane and the projected z envelope.
namespace room::joint {
namespace md=room::motion_detail;
using std::array;
using std::cout;
using std::vector;

struct Truth {
    ink::State screen;
    Light high,low,independent;
    bool edge,overlap,hidden,sliver;
    double z;
};
inline Truth truth(const ink::Split& ref,md::Line edge,ink::Ink paint){
    Truth t{};
    t.screen=paint.record(edge);
    const float p=float(paint.opacity);
    const double a=paint.fraction(edge);
    t.z=1-paint.opacity*a;
    auto rgb=ink::pigment;
    auto rgba=ink::packedColour({p*float(rgb.x),p*float(rgb.y),p*float(rgb.z),p},a);
    t.screen.o={rgba[0],rgba[1],rgba[2]};t.screen.a=rgba[3];
    auto& in=paint.reverse?ref.out:ref.in;
    auto& out=paint.reverse?ref.in:ref.out;
    auto reference=[&](const Light& open,const Light& covered){
        // Reference denominator from the closed-form uniform-sum CDF.
        Light v;
        if(t.z>0){v.add(open,1/t.z);v.add(covered,(1-paint.opacity)/t.z);}
        return v;
    };
    t.high=reference(out.high,in.high);
    t.low=reference(out.low,in.low);
    t.independent.add(in.high,1);t.independent.add(out.high,1);
    t.edge=a>0&&a<1;
    t.overlap=t.edge&&t.independent.target>md::eps;
    t.hidden=t.edge&&p==1&&in.high.target>md::eps&&out.high.target<=md::eps;
    t.sliver=t.screen.a<1&&paint.mask(edge)==15&&p==1;
    return t;
}
inline ink::Moments whole(const ink::Split& ref){
    auto all=ref.in.faces;
    for(auto& [face,r]:ref.out.faces){
        auto& m=all[face];
        m.mass+=r.mass;m.first=m.first+r.first;
    }
    return all;
}

// Distinguish a missing correlation from a moving shading point.
// A single visible triangle has no ownership edge. Lighting can still
// vary within it. L(x)=x, opaque ink x<=1/4: E[x|open]=5/8.
inline void rampControl(){
    ink::Cut cut;
    cut.whole={{7,1,{.5,.5}}};
    cut.in={{7,.25,{.125,.5}}};
    cut.out={{7,.75,{.625,.5}}};
    auto ramp=[](int face,md::P at){
        check(face==7,"wrong ramp owner");
        Light l;l.alpha=1;l.base={at.x,at.x,at.x};return l;
    };
    auto close=[](double x,double y){check(std::abs(x-y)<1e-13,"wrong transmitted moment");};
    long inputs=0;
    double z=0;
    auto open=transmit(cut,1.,ramp,inputs,z);
    close(z,.75);
    auto translucent=transmit(cut,.5,ramp,inputs,z);
    close(z,.875);
    close(open.base.x,.625);close(translucent.base.x,31./56);
    close(open.alpha,1);close(translucent.alpha,1);
    // Same geometric transmission but a sky strip in place of the
    // covered surface. Sky contributes to the denominator only.
    cut.in[0].face=-1;
    auto sky=transmit(cut,.5,[&](int face,md::P at){
        return face<0?Light{}:ramp(face,at);
    },inputs,z);
    close(sky.alpha,6./7);close(sky.base.x,15./28);
    cout<<"jointRamp whole=.5 open="<<open.base.x<<" translucent="<<translucent.base.x
        <<" skySceneWeight="<<sky.alpha<<'\n';
}
} // namespace room::joint
