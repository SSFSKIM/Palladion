#pragma once
// Transfer the direct triangle path to WHOLE mesh-only pictures.
// No rim classifier, residual weighting, Screen, overlay or native claim.
namespace residual {
struct FilmRun {
    Film exposure;
    int opening=-1;
    uint16_t layers=0,lit=0;
    void countLight(V n){
        if(dot(n,sun)>0){curved::insist(lit<65535,"lighting census overflow");++lit;}
    }
    long shades=0;
    static V normalShade(int,int,Material m,V n,V view){return ::shade(m,n,view).total();}
    template<class Apply=decltype(&normalShade)>
    void consume(const Camera& c,int j,auto& row,Apply apply=normalShade){
        Film pose;
        for(int k=0;k<4;++k){
            auto& hits=row.hits[k];
            orderHits(hits);
            if(!k&&!j)opening=hits.empty()?0:hits.front().draw;
            const auto view=normalize(row.ray[k])*(-1);
            double through=1;
            for(const auto& h:hits){
                const auto& draw=*c.poses.at(h.draw-1).d;
                curved::insist(draw.id==h.draw,"material key changed");
                layers|=uint16_t(1u<<h.draw);
                countLight(h.normal);
                const auto& m=draw.m;
                pose.add({apply(k,h.draw,m,h.normal,view),1},.25*through*m.opacity);
                ++shades;
                through*=1-m.opacity;
                if(!through)break;
            }
        }
        exposure.add(pose,(j?2.:1.)/15);
    }
    void add(const Camera& c,Pixel pixel,int j,const auto& faces){
        Film pose;
        Stack hits;
        for(int k=0;k<4;++k){
            const auto off=ballLight::lanes[k];
            const auto ray=c.ray(pixel.first+off[0],pixel.second+off[1]);
            stackAt(faces,ray,true,hits);
            if(!k&&!j)opening=hits.empty()?0:hits.front().draw;
            const V view=normalize(ray)*(-1);
            double through=1;
            for(const auto& h:hits){
                layers|=uint16_t(1u<<h.draw);
                countLight(h.normal);
                const auto& m=faces[h.at].draw->m;
                pose.add({::shade(m,h.normal,view).total(),1},.25*through*m.opacity);
                ++shades;
                through*=1-m.opacity;
                if(!through)break;
            }
        }
        exposure.add(pose,(j?2.:1.)/15);
    }
};
inline void fullFrame(const World& world,int frame,bool stream){
    constexpr int width=320,height=180,n=width*height;
    vector<Pixel> sites;
    for(int y=0;y<height;++y)for(int x=0;x<width;++x)sites.emplace_back(x,y);
    vector<FilmRun> actual(n),control(n);
    Tile tile;
    long lookups=0,scalarEntries=0;
    for(int j=0;j<8;++j){
        Camera camera(world,width,frame+j/15.);
        if(stream)tile.fixed(camera,[&](Pixel p,auto& row){
            actual[p.second*width+p.first].consume(camera,j,row);
        });
        else tile.each(camera,sites,[&](Pixel p,const FaceList& faces){
            actual[p.second*width+p.first].add(camera,p,j,faces);
            lookups+=faces.loads;
        });
        // Do not feed scalar hits, exposures or tags back into the
        // candidate. Check the schedule and completeness separately.
        vector<Face> faces;
        for(auto p:sites){
            camera.collect(p.first,p.second,faces);
            scalarEntries+=long(faces.size());
            control[p.second*width+p.first].add(camera,p,j,faces);
        }
    }
    long shades=0,empty=0,partial=0;
    int mask=0;
    array<long,3> sums{};
    for(int i=0;i<n;++i){
        const auto& a=actual[i];const auto& b=control[i];
        const Film x=a.exposure,y=b.exposure;
        curved::insist(a.opening>=0&&a.opening<=13&&a.opening==b.opening&&
                       a.shades==b.shades&&x.w==y.w&&x.L.x==y.L.x&&x.L.y==y.L.y&&x.L.z==y.L.z,
                       "full exposure changed");
        mask|=1<<a.opening;
        shades+=a.shades;empty+=!x.w;partial+=x.w>0&&x.w<1-1e-10;
        const auto u=x.code(),v=y.code();
        curved::insist(u.x==v.x&&u.y==v.y&&u.z==v.z&&isfinite(dot2(u)),"full film changed");
        sums[0]+=long(floor(u.x+.5));sums[1]+=long(floor(u.y+.5));sums[2]+=long(floor(u.z+.5));
    }
    curved::insist(shades&&partial&&std::popcount(unsigned(mask))>=4,"unrepresentative frame");
    cout<<"mesh frame="<<frame<<" pixels="<<n<<" poses="<<8*n<<" rays="<<32*n
        <<" shades="<<shades<<" empty="<<empty<<" partial="<<partial<<" openingMask="<<mask
        <<" sums="<<sums[0]<<","<<sums[1]<<","<<sums[2]<<" lookups="<<lookups<<'\n';
    tile.print(8*n,scalarEntries,4*scalarEntries);
    cout<<"meshPASS frame="<<frame<<'\n';
}
} // namespace residual
