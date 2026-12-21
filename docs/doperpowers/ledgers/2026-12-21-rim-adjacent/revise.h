#pragma once
namespace residual {
constexpr int width=320,height=180,siteCount=width*height;
using Picture=vector<FilmRun>;
inline int site(Pixel p){return p.first+width*p.second;}
inline bool same(V a,V b){return a.x==b.x&&a.y==b.y&&a.z==b.z;}
inline bool same(const FilmRun& a,const FilmRun& b){
    return a.opening==b.opening&&a.layers==b.layers&&a.lit==b.lit&&a.shades==b.shades&&a.exposure.w==b.exposure.w&&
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
// Only material edits, same poses, culling convention, opaque stops
// and local shading. A changed transparency class requires a rebuild.
struct EditIndex {
    struct Item {uint16_t tile;uint64_t bits;};
    array<vector<Item>,14> list;
    long scans=0,posted=0;
    explicit EditIndex(const Picture& film){
        for(int y=0;y<height;y+=8)for(int x=0;x<width;x+=8){
            array<uint64_t,14> bits{};
            for(int j=0;j<64;++j){
                Pixel p{x+j%8,y+j/8};
                if(p.second>=height)continue;
                ++scans;
                for(unsigned m=film[site(p)].layers;m;m&=m-1){
                    bits.at(std::countr_zero(m))|=uint64_t{1}<<j;
                    ++posted;
                }
            }
            for(int i=1;i<=13;++i)if(bits[i])
                list[i].push_back({uint16_t(site({x,y})),bits[i]});
        }
    }
    void print()const{
        size_t storage=sizeof(*this),count=0;
        for(const auto& v:list){
            storage+=v.capacity()*sizeof(Item);
            count+=v.size();
        }
        cout<<"relightIndex scans="<<scans<<" posted="<<posted<<" items="<<count
            <<" retained_B="<<storage<<" maskPayload_B="<<siteCount*sizeof(uint16_t)
            <<" filmStride_B="<<sizeof(FilmRun)<<'\n';
    }
};
inline bool eligible(Material a,Material b){
    return a.opacity>0&&a.opacity<=1&&b.opacity>0&&b.opacity<=1&&
           (a.opacity==1)==(b.opacity==1);
}
} // namespace residual
#include "brush.h"
namespace residual {
inline void revise(World& world,int frame){
    Brush::controls();
    Picture film(siteCount);
    Tile cold;
    for(int j=0;j<8;++j){
        Camera c(world,width,frame+j/15.);
        cold.fixed(c,[&](Pixel p,auto& row){film[site(p)].consume(c,j,row);});
    }
    const EditIndex index(film);
    index.print();
    auto baseline=reference(world,frame);
    for(int i=0;i<siteCount;++i)curved::insist(same(film[i],baseline[i]),"base drift");
    // Two sequential revisions. Draw 12 shares its plane with 13,
    // so a first-hit tag is especially poor evidence of its colour.
    for(int id:{5,12}){
        auto& d=world.draws.at(id-1);
        auto m=d.m;
        curved::insist(d.id==id,"draw identity changed");
        if(id==5)m.emission={.25,1.75,6};
        else{m.opacity=.8;m.base={.2,.7,.3};}
        auto unsafe=m;
        unsafe.opacity=m.opacity==1?.5:1;
        curved::insist(!eligible(d.m,unsafe)&&eligible(d.m,m),"material admission");
        d.m=m;
        // Reset only the affected output words; re-evaluate each in
        // order from all eight poses, without a previous-pose cache.
        long selected=0,shades=0,entries=0,priorShades=0,priorLit=0;
        const auto& requests=index.list.at(id);
        for(auto item:requests)for(auto bits=item.bits;bits;bits&=bits-1){
            const int j=std::countr_zero(bits);
            auto& prior=film.at(item.tile+j%8+width*(j/8));
            priorShades+=prior.shades;priorLit+=prior.lit;
            prior={};
            ++selected;
        }
        Tile patch;
        Brush brush(id,m,selected,priorShades,priorLit,true);
        for(int j=0;j<8;++j){
            Camera c(world,width,frame+j/15.);
            patch.fixed(c,[&](Pixel p,auto& row){
                brush.begin(p);
                film[site(p)].consume(c,j,row,[&](int k,int draw,Material m,V n,V view){
                    return brush.capture(k,draw,m,n,view);
                });
                brush.end();
                entries+=row.candidates;
            },&requests);
        }
        brush.seal();
        // Post-seal fresh evaluation over the entire picture, including
        // every skipped site and all eight contributions per pixel.
        auto edited=reference(world,frame);
        long changes=0,missed=0,codeChanges=0,codeMissed=0;
        auto rgb=[](V c){
            return array<int,3>{int(floor(c.x+.5)),int(floor(c.y+.5)),int(floor(c.z+.5))};
        };
        for(int i=0;i<siteCount;++i){
            const auto& a=film[i];const auto& b=edited[i];
            const V x=a.exposure.code(),y=b.exposure.code();
            curved::insist(same(a,b)&&same(x,y)&&isfinite(dot2(x))&&a.layers==baseline[i].layers,
                           "material replay changed film or dependencies");
            const bool first=baseline[i].opening==id;
            if(a.layers&(1u<<id))shades+=a.shades;
            if(!same(baseline[i],b)){++changes;missed+=!first;}
            if(rgb(x)!=rgb(baseline[i].exposure.code())){++codeChanges;codeMissed+=!first;}
        }
        cout<<"relight frame="<<frame<<" id="<<id<<" tiles="<<requests.size()
            <<" selected="<<selected<<" changed="<<changes<<" missedByOpening="<<missed
            <<" codes="<<codeChanges<<" codeMissed="<<codeMissed<<" shades="<<shades
            <<" rays="<<selected*32<<" faceTests="<<4*entries<<'\n';
        curved::insist(changes&&codeMissed&&changes<=selected&&selected<siteCount,"inert material control");
        patch.print(selected*8,entries,4*entries);
        baseline=std::move(edited);
        // Subsequent edit changes both paint and transmission for
        // the pane. The world is fixed except the same material.
        auto next=d.m;
        if(id==5)next.emission={2,.125,3.5};
        else{next.base={.8,.35,.02};next.opacity=.125;}
        auto rough=next;rough.rough+=.125;
        curved::insist(brush.accepts(id,rough)&&!brush.accepts(id,unsafe)&&brush.accepts(id,next),
                       "brush admitted stale lighting");
        d.m=next;
        brush.run(film,world,m);
        auto fresh=reference(world,frame);
        long affected=0;
        for(int i=0;i<siteCount;++i){
            affected+=!same(baseline[i],fresh[i]);
            curved::insist(same(film[i],fresh[i])&&
                           same(film[i].exposure.code(),fresh[i].exposure.code()),"brush replay drift");
        }
        curved::insist(affected>0&&priorShades==shades,"inert brush edit or changed layer count");
        brush.report(affected);
        baseline=std::move(fresh);
        // Roughness alone: distinguish replaying old factors from
        // recomputing the nonlinear highlight on the same geometry.
        d.m.rough=id==5?.08:.12;
        brush.run(film,world,next);
        fresh=reference(world,frame);
        int linear=0,visible=0,peak=0;
        for(int i=0;i<siteCount;++i){
            const auto a=baseline[i].exposure.code(),b=fresh[i].exposure.code();
            const auto ca=rgb(a),cb=rgb(b);
            linear+=!same(baseline[i],fresh[i]);visible+=ca!=cb;
            for(int ch=0;ch<3;++ch)peak=max(peak,abs(ca[ch]-cb[ch]));
            curved::insist(same(film[i],fresh[i])&&same(film[i].exposure.code(),b),
                           "roughness-only replay drift");
        }
        cout<<"brushPolish id="<<id<<" linear="<<linear<<" rgb="<<visible<<" peak="<<peak<<'\n';
        if(id==5)curved::insist(visible,"inert sphere polish");
        baseline=std::move(fresh);
    }
    cout<<"relightPASS frame="<<frame<<'\n';
}
} // namespace residual
