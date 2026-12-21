#pragma once
namespace residual {
// Private fixed-roughness split of film.h::shade. Preserve intermediate
// rounding, including the order of multiplying base, E and diffuse.
struct Terms {
    double diffuse=-1,specular=0;
    static Terms build(double rough,V n,V view){
        const double nl=dot(n,sun);
        if(nl<=0)return {};
        const double nv=max(dot(n,view),1e-4);
        const V h=normalize(sun+view);
        const double nh=clamp(dot(n,h),0.,1.),vh=clamp(dot(view,h),0.,1.);
        const double a2=sq(max(.002,sq(rough)));
        const double D=a2/(kPi*sq(1+nh*nh*(a2-1)));
        const double g=nl*sqrt(nv*nv*(1-a2)+a2)+nv*sqrt(nl*nl*(1-a2)+a2);
        const double F=.04+.96*pow(1-vh,5);
        return {nl*(1-F)/kPi,nl*F*D*.5/max(1e-7,g)};
    }
    V apply(Material m)const{
        V other=m.emission+V{.08,.09,.11}*(m.base*.96+V{.04,.04,.04});
        if(diffuse<0)return other;
        return other+m.base*E*diffuse+E*specular;
    }
};
struct Brush {
    vector<Terms> terms;
    vector<uint8_t> ops;
    vector<uint16_t> slots;
    const int target;
    const Material initial;
    const size_t count;
    size_t poses=0,unlit=0,reused=0,peak=0;
    // Two spare bits above the lane and draw code. The previous
    // literal crosses delimiters: storage order, not geometric identity.
    static constexpr int ambient=64,repeat=128;
    static bool equal(double a,double b){return bit_cast<uint64_t>(a)==bit_cast<uint64_t>(b);}
    void seal(){
        peak=terms.capacity()*sizeof(Terms);
        if(terms.size()<terms.capacity()){
            vector<Terms> compact(terms);
            peak+=compact.capacity()*sizeof(Terms);
            terms.swap(compact);
        }
    }
    Brush(int id,Material m,size_t pixels,size_t shades):target(id),initial(m),count(pixels){
        curved::insist(count&&siteCount<=65536,"brush site domain");
        slots.reserve(count);
        ops.reserve(8*count+shades);
        terms.reserve(shades);
    }
    void begin(Pixel p){
        if(poses<count)slots.push_back(uint16_t(site(p)));
        else curved::insist(slots[poses%count]==site(p),"changed brush visit order");
        ++poses;
    }
    V capture(int lane,int id,Material m,V n,V view){
        curved::insist(id>0&&id<=13&&lane>=0&&lane<4,"brush opcode");
        const auto t=Terms::build(m.rough,n,view);
        unsigned code=16*lane+id;
        if(t.diffuse<0){++unlit;code|=ambient;}
        else if(!terms.empty()&&equal(terms.back().diffuse,t.diffuse)&&
                equal(terms.back().specular,t.specular)){++reused;code|=repeat;}
        else terms.push_back(t);
        ops.push_back(uint8_t(code));
        return t.apply(m);
    }
    void end(){ops.push_back(0);}
    bool accepts(int id,Material m)const{
        return id==target&&m.rough==initial.rough&&eligible(initial,m);
    }
    static void controls(){
        Material m{{1,.5,.25},{.1,0,0},.5,.35};
        Brush test(12,m,1,3);
        constexpr V view{0,0,1};
        test.begin({0,0});
        test.capture(0,13,m,view,view);
        test.capture(0,12,m,view,view);
        test.capture(0,1,m,view*(-1),view);
        test.end();
        test.seal();
        curved::insist(test.unlit==1&&test.ops.size()==4,"lost unlit operation");
        curved::insist(test.peak<=test.terms.capacity()*sizeof(Terms),"sealing duplicated live terms");
    }
    void report(long changed)const{
        cout<<"brush id="<<target<<" selected="<<count<<" changed="<<changed
            <<" terms="<<terms.size()<<" opBytes="<<ops.size()
            <<" slots_B="<<slots.capacity()*sizeof(uint16_t)
            <<" retained_B="<<sizeof(*this)+terms.capacity()*sizeof(Terms)+ops.capacity()
                                      +slots.capacity()*sizeof(uint16_t)
            <<" unlit="<<unlit<<" repeats="<<reused<<" termSealPeak_B="<<peak
            <<" poseAdds="<<poses<<" layerAdds="<<terms.size()+unlit+reused<<'\n';
    }
    void run(Picture& film,const World& world)const{
        curved::insist(poses==8*count&&slots.size()==count&&ops.size()==terms.size()+poses+unlit+reused&&
                       accepts(target,world.draws.at(target-1).m),"brush invalid");
        size_t op=0,term=0;
        for(size_t i=0;i<poses;++i){
            const int j=int(i/count);
            auto& out=film.at(slots[i%count]);
            if(!j){out={};out.opening=0;}
            Film pose;
            int lane=-1;
            double through=1;
            for(int code=ops.at(op++);code;code=ops.at(op++)){
                const int k=(code>>4)&3,id=code&15;
                if(lane!=k){through=1;lane=k;}
                if(!j&&!k&&!out.opening)out.opening=id;
                const auto& m=world.draws.at(id-1).m;
                const Terms t=code&ambient?Terms{}:
                              code&repeat?terms.at(term-1):terms.at(term++);
                const auto value=t.apply(m);
                out.layers|=uint16_t(1u<<id);
                ++out.shades;
                pose.add({value,1},.25*through*m.opacity);
                through*=1-m.opacity;
            }
            out.exposure.add(pose,(j?2.:1.)/15);
        }
        curved::insist(op==ops.size()&&term==terms.size(),"brush unconsumed operations");
    }
};
} // namespace residual
