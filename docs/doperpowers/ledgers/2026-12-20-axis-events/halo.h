#pragma once
// Include at file scope after the refinement driver (without main).
namespace halo {
using axis::Pixel;
using joint::Set;
using refinement::Bits;
using barlight::check;
using Tiles=std::map<int,Bits>;

// Controls only: no reference value or scalar guard feeds discovery.
inline void verify(const axis::Frame& g,int width,const Set& result){
    Set expected;
    for(const auto& item:g.cells){
        auto [x,y]=item.first;
        for(int u=x-1;u<=x+1;++u)for(int v=y-1;v<=y+1;++v)
            if(u>=0&&u<width&&v>=0&&v<width*9/16&&!g.cells.count({u,v}))
                expected.emplace(u,v);
    }
    check(result==expected,"lost halo bit or row/tile wrap");
}

inline void verifyAdmission(const sweep::Gate& gate,int f,const axis::Frame& g,
                            const Set& events,const Set& inside,const Set& pass,const refinement::Work& w){
    sweep::Bill inherited,retry;
    for(auto p:events){
        auto [x,y]=p;
        bool nominated=false;
        for(int i=x-1;i<=x+1;++i)for(int j=y-1;j<=y+1;++j)
            if(g.cells.count({i,j}))nominated=true;
        check(nominated,"event outside halo");
        bool scalar=gate.clear(x,y,x+1,y+1,inside.count(p)?inherited:retry);
        check(scalar==bool(pass.count(p)),"new selection differs from scalar");
    }
    check(pass.size()+retry.ambiguous+retry.failedDomain==events.size()&&
          w.scalarBoxes==retry.nodes&&w.sites==retry.queries&&(retry.failedDomain||w.corners==retry.groundCorners)&&
          w.refused==retry.ambiguous,"halo retry accounting");
    cout<<"haloAuditInside";inherited.print();
    cout<<"haloAuditOutside";retry.print();
    if(gate.a.width==1920&&f==51){
        for(Pixel p:{Pixel{649,1049},Pixel{642,1053}}){
            check(events.count(p)&&pass.count(p),"lost f51 full transit or tail");
            cout<<"haloWitness "<<p.first<<","<<p.second<<" insidePassedHull="<<inside.count(p)<<'\n';
        }
        check(!events.count({641,1053}),"f51 all-floor control changed");
    }
}

// Only for this box/orbit. Frame::cells is the union of ALL directed cuts,
// including internal creases, before cancellation or visibility. At normalized
// shutter u the same point on any edge exists at a pose j*2/15 within 1/15
// (including the tail). In camera space its speed is <=3.001*pi/240, depth
// >=(7.5*(7.5-3.001)+2*3.16)/sqrt(60.25)>5.15, transverse components <3.001
// in magnitude. Each projection derivative is consequently bounded by
// 1484/5.15 * hypot(1,3.001/5.15) * 3.001*pi/240 <13.2 px/exposure.
// Displacement <.88 px per coordinate: a crossed pixel is in the cut union
// or its one-ring. This does not bound newly born or already culled edges.
inline Set nominate(const axis::Frame& g,int width){
    check((width==320||width==1920)&&g.sites+g.uncut==8*int(g.cells.size()),
          "halo requires original cut union");
    const int cols=width/8,height=width*9/16;
    Tiles cuts,horizontal,expanded;
    for(const auto& item:g.cells){
        auto [x,y]=item.first;
        cuts[(y/8)*cols+x/8]|=Bits(1)<<(y%8*8+x%8);
    }
    constexpr Bits left=refinement::column,right=left<<7;
    for(auto [t,v]:cuts){
        horizontal[t]|=v|((v&~left)>>1)|((v&~right)<<1);
        if(t%cols>0&&(v&left))horizontal[t-1]|=(v&left)<<7;
        if(t%cols+1<cols&&(v&right))horizontal[t+1]|=(v&right)>>7;
    }
    // Vertical carries after horizontal include the four diagonal carries.
    for(auto [t,v]:horizontal){
        expanded[t]|=v|(v>>8)|(v<<8);
        if(t>=cols&&(v&255))expanded[t-cols]|=v<<56;
        if((t/cols+1)*8<height&&(v>>56))expanded[t+cols]|=v>>56;
    }
    for(auto [t,v]:cuts)expanded.at(t)&=~v;
    Set result;
    for(auto [t,bits]:expanded){
        int x0=t%cols*8,y0=t/cols*8;
        if(y0+8>height)bits&=(Bits(1)<<((height-y0)*8))-1;
        for(;bits;bits&=bits-1){
            int i=std::countr_zero(bits);
            result.emplace(x0+i%8,y0+i/8);
        }
    }
    check(result.size()+g.cells.size()<=100*cuts.size(),"halo exceeds 10x10 per tile");
    cout<<"halo width="<<width<<" cuts="<<g.cells.size()<<" tiles="<<cuts.size()
        <<" horizontal="<<horizontal.size()<<" expanded="<<expanded.size()
        <<" newCandidates="<<result.size()<<" tilePayload="
        <<(cuts.size()+horizontal.size()+expanded.size())*(sizeof(int)+sizeof(Bits))
        <<" candidatePayload="<<result.size()*sizeof(Pixel)<<'\n';
    verify(g,width,result);
    return result;
}

// Rebuild the exact tight rectangles from the all-or-none packet pass.
// Never use the per-bit refinement survivors to infer a clear rectangle.
// Both exclusion by a separating plane and floor coverage are inherited
// by containment; not by membership in the same aligned tile.
struct Hull {
    int l=1920,t=1080,r=-1,b=-1;
    void add(int x,int y){
        l=std::min(l,x);r=std::max(r,x);
        t=std::min(t,y);b=std::max(b,y);
    }
    bool covers(int x,int y)const{return x>=l&&x<=r&&y>=t&&y<=b;}
};
inline Set admit(const World& world,int width,int f,const axis::Frame& g,
                 const Set& packet,const Set& events){
    check((width==320||width==1920)&&f>=50&&f<=52,"halo gate outside shot");
    const int cols=width/8;
    std::map<int,Hull> hulls;
    if(!events.empty())for(auto [x,y]:packet)hulls[y/8*cols+x/8].add(x,y);
    Set inside;
    Tiles unresolved;
    for(auto [x,y]:events){
        check(x>=0&&x<width&&y>=0&&y<width*9/16&&!g.cells.count({x,y}),
              "halo gate expects new on-screen bits only");
        int t=y/8*cols+x/8;
        auto it=hulls.find(t);
        if(it!=hulls.end()&&it->second.covers(x,y))inside.emplace(x,y);
        else unresolved[t]|=Bits(1)<<(y%8*8+x%8);
    }

    Camera a(world,width,f),z(world,width,f+.5);
    sweep::Gate gate(a,z);
    check(gate.known,"unknown halo sweep");
    refinement::Work w;
    Set pass=inside;
    for(auto [t,bits]:unresolved){
        int x0=t%cols*8,y0=t/cols*8;
        Bits ok=refinement::clear(gate,x0,y0,bits,w);
        check(!(ok&~bits),"halo retry invented sites");
        for(;ok;ok&=ok-1){
            int i=std::countr_zero(ok);
            pass.emplace(x0+i%8,y0+i/8);
        }
    }
    check(inside.size()+w.sites==events.size(),"lost halo event");
    cout<<"haloGate width="<<width<<" frame="<<f<<" events="<<events.size()
        <<" hullKeys="<<(events.empty()?0:packet.size())<<" hulls="<<hulls.size()<<" inside="<<inside.size()
        <<" retry="<<w.sites<<" packets="<<w.packets<<" admitted="<<pass.size()
        <<" denied="<<events.size()-pass.size()<<" corners="<<w.corners
        <<" draws="<<w.draws<<" transformedPlanes="<<w.transforms<<" boxes="<<w.boxes
        <<" planePairs="<<w.pairs<<" liveBoxPairs="<<w.scalarBoxes<<" rejectLeaves="<<w.leaves
        <<" refused="<<w.refused<<" depth="<<w.depth<<" tilePayload="
        <<hulls.size()*(sizeof(int)+sizeof(Hull))+unresolved.size()*(sizeof(int)+sizeof(Bits))
        <<" sitePayload="<<(inside.size()+pass.size())*sizeof(Pixel)<<'\n';
    verifyAdmission(gate,f,g,events,inside,pass,w);
    return pass;
}
} // namespace halo
