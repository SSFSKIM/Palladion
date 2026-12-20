#pragma once
// Only questionable packets visit this path. Keep one live bit per
// discovered square; a rejected leaf retires only those reaching it.
namespace refinement {
using Bits=std::uint64_t;
constexpr Bits column=0x0101010101010101ull;
constexpr Bits row=0xffull;
struct Work {
    long packets=0,sites=0,corners=0,draws=0,transforms=0,boxes=0,pairs=0,leaves=0,refused=0;
    long scalarBoxes=0;
    int depth=0;
};
struct Walls {
    using Plane=Frustum::Plane;
    struct Test {Plane a,z;};
    std::array<std::array<Test,8>,4> wall;
    static V normal(const Camera& c,int k,int x,int y){
        switch(k){
            case 0:return c.up+c.forward*((y+1-.5*c.height)/c.focal);
            case 1:return c.up*(-1)+c.forward*((.5*c.height-y)/c.focal);
            case 2:return c.right+c.forward*((.5*c.width-x)/c.focal);
            default:return c.right*(-1)+c.forward*((x+1-.5*c.width)/c.focal);
        }
    }
    // For each direction, order the 8 local coordinates by increasing
    // support at every corner, i.e. by decreasing restrictiveness.
    Walls(const sweep::Gate& gate,sweep::Envelope input,int x0,int y0){
        for(int k=0;k<4;++k)for(int i=0;i<8;++i){
            auto plane=[&](const Camera& c,const Pose& p){
                int s=k==1||k==2?7-i:i;
                V n=normal(c,k,x0+s,y0+s);
                return Plane{p.local(n),dot(n,p.origin)};
            };
            wall[k][i]={plane(gate.a,*input.a),plane(gate.z,*input.z)};
        }
    }
    Bits intersect(const Box& b,Bits mask,double excess,Work& cost)const{
        for(int k=0;k<4;++k){
            auto apart=[&](int i){
                ++cost.pairs;
                const auto& p=wall[k][i];
                return sweep::apart(b,p.a,p.z,excess);
            };
            if(apart(7))return 0;
            if(!apart(0))continue;
            int lo=0,hi=7;
            while(hi-lo>1){
                int mid=(lo+hi)/2;
                if(apart(mid))lo=mid;
                else hi=mid;
            }
            // hi is the first index still possible. At least one
            // column/row is retained; shifts are bounded by 56.
            switch(k){
                case 0:mask&=~Bits(0)<<(8*hi);break;
                case 1:mask&=~Bits(0)>>(8*hi);break;
                case 2:mask&=column*(row>>hi);break;
                case 3:mask&=column*((row<<hi)&row);break;
            }
            if(!mask)break;
        }
        return mask;
    }
};
inline Bits clear(const sweep::Gate& gate,int x0,int y0,Bits live,Work& cost){
    ++cost.packets;cost.sites+=popcount(live);
    // This fixed comparison uses only packets that already passed
    // the floor/domain check. Refuse other domains rather than infer
    // safety from a missing competitor.
    if(!gate.known)return 0;
    const auto& c=gate.a;
    for(Bits v=live;v;v&=v-1){
        int k=countr_zero(v),x=x0+k%8,y=y0+k/8;
        for(int i=0;i<4;++i){
            ++cost.corners;
            V ray=c.ray(x+(i&1),y+(i>>1));
            if(!(ray.z<-.1&&dot2(c.eye+ray*(-c.eye.z/ray.z))<sq(5.99))){
                live&=~(Bits(1)<<k);break;
            }
        }
    }
    for(auto input:gate.inputs){
        if(!live)break;
        ++cost.draws;
        const Walls walls(gate,input,x0,y0);
        cost.transforms+=64;
        auto visit=[&](auto&& self,int node,Bits candidates,int depth)->void{
            candidates&=live;
            if(!candidates)return;
            ++cost.boxes;
            cost.scalarBoxes+=popcount(candidates);
            cost.depth=max(cost.depth,depth);
            const auto& b=input.a->d->boxes[node];
            Bits touched=walls.intersect(b,candidates,input.excess,cost);
            if(!touched)return;
            if(!b.right){
                ++cost.leaves;cost.refused+=popcount(touched);
                live&=~touched;
                return;
            }
            self(self,node+1,touched,depth+1);
            self(self,b.right,touched,depth+1);
        };
        visit(visit,0,live,1);
    }
    return live;
}

inline joint::Set split(const sweep::Gate& gate,const axis::Frame& g,const joint::Set& accepted,
                        Work& w){
    const int cols=(gate.a.width+7)/8;
    std::map<int,Bits> failed;
    for(const auto& it:g.cells){
        auto [x,y]=it.first;
        if(accepted.count(it.first))continue;
        failed[y/8*cols+x/8]|=Bits(1)<<(8*(y%8)+x%8);
    }
    auto result=accepted;
    for(auto [tile,bits]:failed){
        int x=8*(tile%cols),y=8*(tile/cols);
        Bits ok=clear(gate,x,y,bits,w);
        for(;ok;ok&=ok-1){
            int k=countr_zero(ok);
            result.emplace(x+k%8,y+k/8);
        }
    }
    cout<<"maskRetry packets="<<w.packets<<" sites="<<w.sites<<" corners="<<w.corners
        <<" draws="<<w.draws<<" transformedPlanes="<<w.transforms<<" boxes="<<w.boxes
        <<" planePairs="<<w.pairs<<" liveBoxPairs="<<w.scalarBoxes<<" rejectLeaves="<<w.leaves
        <<" refused="<<w.refused<<" depth="<<w.depth<<" wallBytes="<<sizeof(Walls)
        <<" tileKeyMaskBytes="<<failed.size()*(sizeof(int)+sizeof(Bits))<<'\n';
    return result;
}
} // namespace refinement
