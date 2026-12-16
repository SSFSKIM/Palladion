// The plan is computed without access to any current hit. Host-side model.
struct Routes {
    struct Box {
        V3 lo{1e30,1e30,1e30},hi{-1e30,-1e30,-1e30};
        void add(V3 p){
            lo={min(lo.x,p.x),min(lo.y,p.y),min(lo.z,p.z)};
            hi={max(hi.x,p.x),max(hi.y,p.y),max(hi.z,p.z)};
        }
    };
    const Scene& sc;
    vector<int> diff;
    vector<bool> tiles;
    I fits=0,groups=0,corners=0,rangeAdds=0,tickets=0,slots=0,stored=0;
    Costs work;
    Routes(const Scene& s,int frame,bool frozen,int size):sc(s),
        diff((s.cols+1)*s.rows),tiles(s.cols*s.rows){
        if(frozen) return;
        V3 eye=camera_eye(frame/60.);
        double scale=s.height*.5/tan(float(40*kPi/180)/2.);
        int draw=0;
        auto add=[&](const Mesh& m,bool,array<float,4>,array<float,3>,float,
                     Motion kind=Motion::Static,V3 anchor={}){
            ++draw;
            if(kind==Motion::Static) return;
            int w=draw==5?96:draw==7?384:draw==8?256:draw==10?512:0;
            assert(w);
            int h=int(m.positions.size()/3)/(w+1)-1;
            assert(3*(w+1)*(h+1)==int(m.positions.size()));
            array<M4,K> poses;
            for(int k=0;k<K;k++){
                M4 rel=translate(eye*(-1))*motion(kind,anchor,(frame+.5*k/K)/60.);
                for(double& a:rel.m) a=float(a);
                poses[k]=sc.view*rel;
            }
            for(int y=0;y<h;y+=size) for(int x=0;x<w;x+=size){
                Box local;
                for(int j=y;j<=min(h,y+size);j++) for(int i=x;i<=min(w,x+size);i++){
                    auto p=&m.positions[3*(j*(w+1)+i)];
                    local.add({float(p[0]),float(p[1]),float(p[2])});
                    ++fits;
                }
                ++groups;
                Box screen;
                bool global=false;
                for(auto& mat:poses) for(int v=0;v<8;v++){
                    ++corners;
                    auto a=local.lo,b=local.hi;
                    V3 p{v&1?b.x:a.x,v&2?b.y:a.y,v&4?b.z:a.z};
                    auto coord=[&](int r){
                        return mat.at(r,3)+mat.at(r,0)*p.x+mat.at(r,1)*p.y+mat.at(r,2)*p.z;
                    };
                    if(coord(2)>=-.100001){global=true;continue;}
                    screen.add({sc.width*.5-scale*coord(0)/coord(2),
                                sc.height*.5+scale*coord(1)/coord(2),0});
                }
                // Outward one subpixel each side. A near-plane risk selects all.
                int l=global?0:max(0,int(floor((screen.lo.x-1./256)/8)));
                int r=global?sc.cols:min(sc.cols,int(floor((screen.hi.x+1./256)/8))+1);
                int top=global?0:max(0,int(floor((screen.lo.y-1./256)/8)));
                int bot=global?sc.rows:min(sc.rows,int(floor((screen.hi.y+1./256)/8))+1);
                if(l>=r) continue;
                for(int row=top;row<bot;row++){
                    diff[row*(sc.cols+1)+l]++;
                    diff[row*(sc.cols+1)+r]--;
                    ++rangeAdds;
                }
            }
        };
        #include "draws.inc"
        assert(draw==13);
        for(int y=0;y<s.rows;y++){
            int sum=0;
            for(int x=0;x<s.cols;x++){
                sum+=diff[y*(s.cols+1)+x];
                tiles[y*s.cols+x]=sum!=0;
                tickets+=sum!=0;
            }
            assert(sum+diff[y*(s.cols+1)+s.cols]==0);
        }
    }
    void show(const char* name) const {
        cout<<name<<" groups "<<groups<<" vertexVisits "<<fits<<" corners "<<corners
            <<" rowAdds "<<rangeAdds<<" activeTiles "<<tickets<<" fixedInActive "<<slots
            <<" activePixels "<<stored<<endl;
        work.show(name);
    }
};
