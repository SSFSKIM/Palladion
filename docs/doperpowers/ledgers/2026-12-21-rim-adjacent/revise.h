#pragma once
namespace residual {
constexpr int width=320,height=180,siteCount=width*height;
using Picture=vector<FilmRun>;
inline int site(Pixel p){return p.first+width*p.second;}
inline bool same(V a,V b){return a.x==b.x&&a.y==b.y&&a.z==b.z;}
inline bool same(const FilmRun& a,const FilmRun& b){
    return a.opening==b.opening&&a.shades==b.shades&&a.exposure.w==b.exposure.w&&
           same(a.exposure.L,b.exposure.L);
}
inline Picture reference(const World& world,int frame){
    Picture out(siteCount);
    vector<Face> faces;
    for(int j=0;j<8;++j){
        Camera c(world,width,frame+j/15.);
        for(int y=0;y<height;++y)for(int x=0;x<width;++x){
            c.collect(x,y,faces);
            out[site({x,y})].add(c,{x,y},j,faces);
        }
    }
    return out;
}
inline void revise(World& world,int frame){
    Picture film(siteCount);
    Tile cold;
    for(int j=0;j<8;++j){
        Camera c(world,width,frame+j/15.);
        cold.fixed(c,[&](Pixel p,auto& row){film[site(p)].consume(c,j,row);});
    }
    auto baseline=reference(world,frame);
    for(int i=0;i<siteCount;++i)curved::insist(same(film[i],baseline[i]),"base drift");
    // Local emission change on moving opaque sphere. No indirect
    // lighting or shadows in this shader. Only the material changes.
    auto& m=world.draws.at(4).m;
    curved::insist(world.draws.at(4).id==5&&m.opacity==1,"missing light");
    m.emission={.25,1.75,6};
    vector<bool> redo(siteCount);
    long selected=0,changes=0,missed=0;
    for(int i=0;i<siteCount;++i){
        redo[i]=film[i].opening==5;
        selected+=redo[i];
    }
    auto edited=reference(world,frame);
    for(int i=0;i<siteCount;++i){
        if(!same(baseline[i],edited[i])){++changes;missed+=!redo[i];}
    }
    cout<<"relight frame="<<frame<<" selected="<<selected<<" changed="<<changes
        <<" missed="<<missed<<'\n';
    curved::insist(changes&&!missed,"opening-only material map lost shading");
}
} // namespace residual
