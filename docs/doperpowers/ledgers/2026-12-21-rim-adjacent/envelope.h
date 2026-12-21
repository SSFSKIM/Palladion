#pragma once
// Private W-3d mesh study after revise.h. The caller adds every old
// AND new pose of a moving draw. No hit, opacity or facing assumption.
namespace residual {
class Envelope {
    using Word=std::uint64_t;
    static constexpr int nx=(width+7)/8,ny=(height+7)/8;
    static_assert(nx<=64);
    using Bands=std::array<Word,nx>;
    std::array<Word,nx*ny> bits{};
    std::array<Word,ny> occupied{};
    long calls=0,lookups=0,nearMiss=0,xMiss=0,yMiss=0;
    long columns=0,lines=0,planes=0,products=0,proposals=0,selected=0,tiles=0;
    mutable long exports=0,returned=0;
    mutable size_t peak=0;

public:
    void add(const Camera& c,int drawId){
        curved::insist(c.width==width&&c.height==height,"envelope camera dimensions");
        ++calls;
        const auto it=std::find_if(c.poses.begin(),c.poses.end(),[&](const auto& p){
            ++lookups;
            return p.d->id==drawId;
        });
        curved::insist(it!=c.poses.end()&&!it->d->boxes.empty(),"envelope missing draw root");
        const auto& p=*it;
        const auto& box=p.d->boxes.front();
        // Camera::collect and Frustum::intersects, including the exact
        // support corner, association of h, and strict rejection. Don't
        // divide by a projected box depth, assume monotone rounded roots,
        // or require all planes to pass on the same corner.
        auto accepts=[&](V a,double delta=0){
            ++planes;
            const V n=p.local(a);
            const double h=dot(a,p.origin)+delta;
            const V v{n.x>0?box.hi.x:box.lo.x,n.y>0?box.hi.y:box.lo.y,
                      n.z>0?box.hi.z:box.lo.z};
            return !(dot(n,v)+h < -1e-8);
        };
        if(!accepts(c.forward,-.1)){++nearMiss;return;}

        // One byte of accepted columns broadcast to all eight rows.
        // Keep the product within a pose; only the final tiles union.
        Bands stripes{};
        Word active=0;
        for(int x=0;x<width;++x){
            ++columns;
            if(!accepts(c.right+c.forward*((c.width*.5-x)/c.focal))||
               !accepts(c.right*(-1)+c.forward*((x+1-c.width*.5)/c.focal)))continue;
            stripes[x/8]|=0x0101010101010101ULL<<(x%8);
            active|=Word{1}<<(x/8);
        }
        if(!active){++xMiss;return;}
        bool any=false;
        for(int j=0;j<ny;++j){
            Word rows=0;
            for(int y=8*j;y<std::min(height,8*j+8);++y){
                ++lines;
                if(accepts(c.up+c.forward*((y+1-c.height*.5)/c.focal))&&
                   accepts(c.up*(-1)+c.forward*((c.height*.5-y)/c.focal)))
                    rows|=Word{255}<<(8*(y%8));
            }
            if(!rows)continue;
            any=true;
            occupied[j]|=active;
            for(Word todo=active;todo;todo&=todo-1){
                const int i=std::countr_zero(todo);
                auto& tile=bits[j*nx+i];
                const Word mask=rows&stripes[i];
                ++products;
                proposals+=std::popcount(mask);
                selected+=std::popcount(mask&~tile);
                tiles+=tile==0;
                tile|=mask;
            }
        }
        yMiss+=!any;
    }

    std::vector<Tile::Region> requests()const{
        std::vector<Tile::Region> out;
        out.reserve(tiles);
        for(int j=0;j<ny;++j)for(Word todo=occupied[j];todo;todo&=todo-1){
            const int i=std::countr_zero(todo);
            out.push_back({site({8*i,8*j}),bits[j*nx+i]});
        }
        curved::insist(out.size()==size_t(tiles),"envelope tile count");
        ++exports;
        returned+=long(out.size());
        peak=std::max(peak,out.capacity()*sizeof(Tile::Region));
        return out;
    }
    void print()const{
        curved::insist(selected<=siteCount&&selected<=proposals&&tiles<=selected&&
                       columns==width*(calls-nearMiss)&&lines==height*(calls-nearMiss-xMiss),
                       "envelope accounting");
        cout<<"envelope poses="<<calls<<" drawChecks="<<lookups<<" nearMiss="<<nearMiss
            <<" xMiss="<<xMiss<<" yMiss="<<yMiss<<" columns="<<columns<<" rows="<<lines
            <<" planes="<<planes<<" divisions="<<planes-calls<<" tileProducts="<<products
            <<" popcounts="<<2*products<<" poseSites="<<proposals<<" unionSites="<<selected
            <<" unionTiles="<<tiles<<" exports="<<exports<<" rowScans="<<ny*exports
            <<" returnedTiles="<<returned<<" object_B="<<sizeof(*this)
            <<" masks_B="<<sizeof(bits)+sizeof(occupied)<<" scratch_B="<<sizeof(Bands)
            <<" peakRegion_B="<<peak<<'\n';
    }
};

// Optional post-seal controls on a private camera copy. A point on the
// tolerance boundary occupies two columns. Repeated poses must not
// double count or create products of axes taken from different poses.
inline void envelopeControls(const Camera& original){
    Camera c=original;
    c.eye={};c.forward={0,0,1};c.right={1,0,0};c.up={0,1,0};c.focal=1;
    Draw d{};
    d.id=1;
    d.boxes.resize(1);
    d.boxes[0].lo=d.boxes[0].hi={};
    c.poses={{&d,{0,0,0},{{1,0,0},{0,1,0},{0,0,1}}}};
    Envelope e;
    auto add=[&](V p){c.poses[0].origin=p;e.add(c,1);};
    add({0,0,.09});
    add({-161,.25,1});
    curved::insist(e.requests().empty(),"envelope near or lateral rejection");
    add({159.75,-89.75,1});
    add({-1.e-8,.25,1});
    add({-1.e-8,.25,1});
    const auto a=e.requests();
    curved::insist(a.size()==3&&
        a[0].tile==site({152,88})&&a[0].bits==(uint64_t{1}<<15)&&
        a[1].tile==site({160,88})&&a[1].bits==(uint64_t{1}<<8)&&
        a[2].tile==site({312,176})&&a[2].bits==(uint64_t{1}<<31),
        "envelope overlap, tolerance, tail or order");
    Envelope outside;
    c.poses[0].origin.x=std::nextafter(-1.e-8,-1.);
    outside.add(c,1);
    const auto b=outside.requests();
    curved::insist(b.size()==1&&b[0].tile==a[0].tile&&b[0].bits==a[0].bits,
                   "envelope rounded outward");
    // Nontrivial local transform: swap x,y. The box covers columns
    // 160 and 161 on rows 90 and 91; no single corner covers them all.
    c.poses[0].rot={{0,1,0},{1,0,0},{0,0,1}};
    c.poses[0].origin={0,0,1};
    d.boxes[0].lo={-1.75,.25,0};d.boxes[0].hi={-.25,1.75,0};
    Envelope area;
    area.add(c,1);
    const auto r=area.requests();
    curved::insist(r.size()==1&&r[0].tile==site({160,88})&&r[0].bits==0x03030000ULL,
                   "envelope transformed root or row spread");
    cout<<"envelopeControls near=1 tolerance=1 distinctPoses=1 tail=1 order=1 transform=1\n";
}
} // namespace residual
