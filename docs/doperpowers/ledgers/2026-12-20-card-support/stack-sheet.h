#pragma once
// Pixel-scale CPU witness after stack-study.h and stack-rings.h.
// The paints, depths and blocker are fixed across a pose. Restrict this
// shortcut to these conditions, not general moving depth orders.
namespace stack::trial {
struct Cards {
    static constexpr int width=48,height=32,frames=16;
    static Scene pose(bool coincident,double t) {
        auto s=halves(false);
        const double angle=.27+.31*t;
        const Matrix rot{{cos(angle),sin(angle)},{-sin(angle),cos(angle)}};
        const P origin{width*.5-2+4*t,height*.5};
        for(int i=0;i<2;++i){
            auto& ink=s.ink[i];
            ink.map=rot;
            ink.centre=origin+rot.x*((coincident||i==1)?8.:-8.);
            ink.radius={8,10};
        }
        // A black foreground corner cuts across the lower left.
        s.normal={1,-.75};s.limit=-14+8*t;
        return s;
    }
    static Scene local(Scene s,P centre){
        for(auto& ink:s.ink)ink.centre=ink.centre-centre;
        s.limit-=dot(s.normal,centre);
        return s;
    }
};

// If at most one mask varies, all products in the pointwise stack
// have a constant factor. Their integrals need only that one area.
// A partial occluder with visible ink still takes the joint path.
class Select {
    enum State {Empty,Full,Partial};
    Rings<double> joint;
    long black=0,constant=0,one=0,pair=0,occlusion=0,axes=0;
    static double range(P n){return .5*(abs(n.x)+abs(n.y));}
    State classify(const Ink& a){
        bool inside=true;
        for(int k=0;k<2;++k){
            ++axes;
            const auto n=k?a.map.y:a.map.x;
            const double r=k?a.radius.y:a.radius.x,d=abs(dot(n,a.centre));
            const double reach=range(n);
            if(d>=r+reach)return Empty;
            if(d+reach>r)inside=false;
        }
        return inside?Full:Partial;
    }
public:
    Colour solve(const Scene& s){
        const double reach=range(s.normal);
        if(s.limit>=reach){++black;return {};}
        const auto a=classify(s.ink[0]),b=classify(s.ink[1]);
        if(a==Empty&&b==Empty){++black;return {};}
        if(s.limit>-reach){++occlusion;return joint.solve(s);}
        if(b==Full){++constant;return {0,1};}
        if(a==Partial&&b==Partial){++pair;return joint.solve(s);}
        if(a==Partial||b==Partial)++one;
        else ++constant;
        auto area=[&](int i,State state){
            const Ink& v=s.ink[i];
            if(state!=Partial)return state==Full?1.:0.;
            return fraction({v.map,v.centre,{}},{},v.radius);
        };
        const double green=area(1,b);
        return {area(0,a)*(1-green),green};
    }
    void print()const{
        std::cout<<"sceneRoute black="<<black<<" constant="<<constant<<" single="<<one
                 <<" pair="<<pair<<" blocker="<<occlusion<<" joint="<<pair+occlusion
                 <<" axes="<<axes<<'\n';
    }
};

inline void sheet(){
    constexpr int width=Cards::width,height=Cards::height;
    for(bool same:{false,true}){
        Samples samples;
        Select select;
        Reference ref;
        long changed=0,redOnBlack=0,poses=0,shown=0,blocked=0;
        int peak=0;
        double gap=0;
        for(int f=0;f<Cards::frames;++f){
            Scene poses8[8];
            for(int k=0;k<8;++k)poses8[k]=Cards::pose(same,(8*f+k+.5)/(8*Cards::frames));
            for(int y=0;y<height;++y){
                std::string line;
                for(int x=0;x<width;++x){
                    Colour ordinary{},area{},expected{};
                    for(auto& world:poses8){
                        const auto v=Cards::local(world,{x+.5,y+.5});
                        const auto a=samples.solve(v),b=select.solve(v),c=ref.solve(v);
                        ++poses;
                        auto exposed=v;
                        exposed.limit=-2; // strictly outside for both fixture normals
                        const auto clear=ref.solve(exposed);
                        blocked+=clear.red-c.red>1e-9||clear.green-c.green>1e-9;
                        close(b,c);
                        gap=max(gap,max(abs(b.red-c.red),abs(b.green-c.green)));
                        ordinary.red+=a.red/8;ordinary.green+=a.green/8;
                        area.red+=b.red/8;area.green+=b.green/8;
                        expected.red+=c.red/8;expected.green+=c.green/8;
                    }
                    int r=slab::grey(ordinary.red),g=slab::grey(ordinary.green);
                    int u=slab::grey(area.red),v=slab::grey(area.green);
                    if(u!=slab::grey(expected.red)||v!=slab::grey(expected.green))
                        throw std::runtime_error("selected scene code");
                    if(same&&u)throw std::runtime_error("coincident red escaped green");
                    const auto delta=max(abs(r-u),abs(g-v));
                    peak=max(peak,delta);
                    changed+=delta>0;redOnBlack+=r&&!u;
                    if(f==8){
                        shown+=delta>0;
                        constexpr char digits[]="0123456789abcdef";
                        for(int value:{r,g,u,v}){
                            line.push_back(digits[value>>4]);
                            line.push_back(digits[value&15]);
                        }
                    }
                }
                if(f==8)std::cout<<"sceneRow same="<<same<<" y="<<y<<" rg="<<line<<'\n';
            }
        }
        if(!blocked)throw std::runtime_error("blocker never occluded ink");
        if(!changed||!peak||!shown)throw std::runtime_error("missing edge control");
        std::cout<<"sceneCase same="<<same<<" width="<<width<<" height="<<height
                 <<" frames="<<Cards::frames<<" poses="<<poses<<" maxGap="<<gap
                 <<" blockedPoses="<<blocked<<" changed="<<changed<<" spuriousRed="<<redOnBlack
                 <<" maxCode="<<peak<<" changedAt8="<<shown<<'\n';
        select.print();
    }
    std::cout<<"scenePASS frame=8\n";
}
} // namespace stack::trial
