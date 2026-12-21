#pragma once
namespace residual {
// Private split of film.h::shade. Preserve intermediate
// rounding, including the order of multiplying base, E and diffuse.
struct Gloss {
    double nl,nv,nh;
    double factor(double rough,double nlF)const{
        const double a2=sq(max(.002,sq(rough)));
        const double D=a2/(kPi*sq(1+nh*nh*(a2-1)));
        const double g=nl*sqrt(nv*nv*(1-a2)+a2)+nv*sqrt(nl*nl*(1-a2)+a2);
        return nlF*D*.5/max(1e-7,g);
    }
};
struct Terms {
    double diffuse=-1,specular=0;
    // For the active draw only, store nl*F instead of the final
    // specular factor when an adjustable roughness tape is requested.
    static Terms build(double rough,V n,V view,Gloss* extra){
        const double nl=dot(n,sun);
        if(nl<=0)return {};
        const double nv=max(dot(n,view),1e-4);
        const V h=normalize(sun+view);
        const double nh=clamp(dot(n,h),0.,1.),vh=clamp(dot(view,h),0.,1.);
        const double F=.04+.96*pow(1-vh,5);
        const Gloss g{nl,nv,nh};
        if(extra)*extra=g;
        return {nl*(1-F)/kPi,extra?nl*F:g.factor(rough,nl*F)};
    }
    V apply(Material m)const{
        V other=m.emission+V{.08,.09,.11}*(m.base*.96+V{.04,.04,.04});
        if(diffuse<0)return other;
        return other+m.base*E*diffuse+E*specular;
    }
};
struct Brush {
    vector<Terms> terms;
    vector<Gloss> gloss;
    const bool adjustable;
    vector<uint8_t> ops;
    vector<uint16_t> slots;
    vector<uint8_t> litTarget;
    const int target;
    const Material initial;
    const size_t count;
    size_t poses=0,unlit=0;
    const size_t expected;
    static constexpr int ambient=64;
    void seal()const{
        curved::insist(terms.size()==expected,"changed lit population");
    }
    Brush(int id,Material m,size_t pixels,size_t shades,size_t lit,bool vary=false):
        adjustable(vary),target(id),initial(m),count(pixels),expected(lit){
        curved::insist(count&&siteCount<=65536&&lit<=shades,"brush site domain");
        slots.reserve(count);
        if(adjustable)litTarget.resize(count);
        ops.reserve(8*count+shades);
        terms.reserve(expected);
    }
    void begin(Pixel p){
        if(poses<count)slots.push_back(uint16_t(site(p)));
        else curved::insist(slots[poses%count]==site(p),"changed brush visit order");
        ++poses;
    }
    V capture(int lane,int id,Material m,V n,V view){
        curved::insist(id>0&&id<=13&&lane>=0&&lane<4,"brush opcode");
        Gloss g{};
        const bool vary=adjustable&&id==target;
        auto t=Terms::build(m.rough,n,view,vary?&g:nullptr);
        unsigned code=16*lane+id;
        if(t.diffuse<0){++unlit;code|=ambient;}
        else{
            curved::insist(terms.size()<expected,"unexpected lit factor");
            terms.push_back(t);
            if(vary){
                litTarget.at((poses-1)%count)=1;
                gloss.push_back(g);
                t.specular=g.factor(m.rough,t.specular);
            }
        }
        ops.push_back(uint8_t(code));
        return t.apply(m);
    }
    void end(){ops.push_back(0);}
    bool accepts(int id,Material m)const{
        return id==target&&eligible(initial,m)&&m.rough>=0&&m.rough<=1&&
               (adjustable||m.rough==initial.rough);
    }
    static bool paintChanged(Material a,Material b){
        return !same(a.base,b.base)||!same(a.emission,b.emission)||a.opacity!=b.opacity;
    }
    bool changesLighting(Material a,Material b)const{
        return paintChanged(a,b)||(a.rough!=b.rough&&!gloss.empty());
    }
    static void controls(){
        Material m{{1,.5,.25},{.1,0,0},.5,.35};
        Brush test(12,m,1,3,2,true);
        constexpr V view{0,0,1};
        const auto* reserved=test.terms.data();
        test.begin({0,0});
        test.capture(0,13,m,view,view);
        test.capture(0,12,m,view,view);
        test.capture(0,1,m,view*(-1),view);
        test.end();
        test.seal();
        auto smooth=m;smooth.rough=.08;
        Brush fixed(12,m,1,3,2);
        curved::insist(!fixed.accepts(12,smooth),"fixed brush accepted roughness");
        curved::insist(test.accepts(12,smooth),"adjustable brush refused polish");
        curved::insist(test.unlit==1&&test.ops.size()==4,"lost unlit operation");
        curved::insist(reserved==test.terms.data(),"sealing duplicated live terms");
        Brush dark(12,m,1,1,0,true);
        dark.begin({0,0});
        dark.capture(0,12,m,view*(-1),view);
        dark.end();
        dark.seal();
        auto paint=smooth;paint.base.x=.25;
        curved::insist(!dark.changesLighting(m,smooth)&&dark.changesLighting(m,paint)&&
                       test.changesLighting(m,smooth),"roughness replay revisited a dark target");
    }
    void report(long changed)const{
        cout<<"brush id="<<target<<" selected="<<count<<" changed="<<changed
            <<" terms="<<terms.size()<<" opBytes="<<ops.size()
            <<" slots_B="<<slots.capacity()*sizeof(uint16_t)
            <<" gloss="<<gloss.size()<<" glossCapacity_B="<<gloss.capacity()*sizeof(Gloss)
            <<" retained_B="<<sizeof(*this)+terms.capacity()*sizeof(Terms)+ops.capacity()
                                      +gloss.capacity()*sizeof(Gloss)+litTarget.capacity()
                                      +slots.capacity()*sizeof(uint16_t)
            <<" unlit="<<unlit<<" termCapacity_B="<<terms.capacity()*sizeof(Terms)
            <<" poseAdds="<<poses<<" layerAdds="<<terms.size()+unlit<<'\n';
    }
    // In this paired study 'prior' is the actual current material
    // for the existing film, not necessarily the recording material.
    void run(Picture& film,const World& world,Material prior)const{
        const auto next=world.draws.at(target-1).m;
        curved::insist(poses==8*count&&slots.size()==count&&ops.size()==terms.size()+poses+unlit&&
                       accepts(target,next)&&accepts(target,prior),"brush invalid");
        if(!changesLighting(prior,next)){
            cout<<"brushSkip id="<<target<<" sites=0 ops=0 layers=0 litReads=0\n";
            return;
        }
        const bool all=paintChanged(prior,next);
        long touched=0,layers=0,literals=0;
        size_t op=0,term=0,extra=0;
        for(size_t i=0;i<poses;++i){
            const int j=int(i/count);
            if(!all&&!litTarget.at(i%count)){
                // Advance the response cursor but read no factors
                // or film values. There is no target gloss here.
                while(int code=ops.at(op++))term+=!(code&ambient);
                continue;
            }
            touched+=j==0;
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
                Terms t=code&ambient?Terms{}:terms.at(term++);
                if(adjustable&&id==target&&!(code&ambient))
                    t.specular=gloss.at(extra++).factor(m.rough,t.specular);
                ++layers;
                if(!(code&ambient)){++out.lit;++literals;}
                const auto value=t.apply(m);
                out.layers|=uint16_t(1u<<id);
                ++out.shades;
                pose.add({value,1},.25*through*m.opacity);
                through*=1-m.opacity;
            }
            out.exposure.add(pose,(j?2.:1.)/15);
        }
        cout<<"brushSkip id="<<target<<" sites="<<touched<<" ops="<<op<<" layers="<<layers
            <<" litReads="<<literals<<'\n';
        curved::insist(op==ops.size()&&term==terms.size()&&extra==gloss.size(),"brush unconsumed operations");
    }
};
} // namespace residual
