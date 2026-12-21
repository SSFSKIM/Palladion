#pragma once
#include "retime.h"
#include "envelope.h"
#include "repost.h"
#include "delta.h"
namespace residual {
using Dirty=vector<Tile::Region>;
inline Camera moved(const World& world,int frame,int variant,int j){
    Camera c(world,width,frame+j/15.);
    retime(c,variant,j);
    return c;
}
inline Picture snapshot(const World& world,int frame,int variant){
    Picture film(siteCount);
    vector<Face> faces;
    for(int j=0;j<8;++j){
        Camera c=moved(world,frame,variant,j);
        for(int y=0;y<height;++y)for(int x=0;x<width;++x){
            c.collect(x,y,faces);
            film[site({x,y})].add(c,{x,y},j,faces);
        }
    }
    return film;
}
inline void ties(){
    // Watch the representative retained for one duplicated static
    // hit under a change to a completely hidden draw. This is an
    // observation of the host sort, not a portable threshold.
    Stack a{{0,1,1,{1,0,0}},{1,1,1,{0,1,0}}};
    for(int i=2;i<=15;++i)a.push_back({i,1,double(i),{0,0,1}});
    Stack b=a;
    b.push_back({16,5,16,{0,0,1}});
    orderHits(a);orderHits(b);
    cout<<"tie static="<<a.front().at<<" withHidden="<<b.front().at<<'\n';
}
} // namespace residual
#include "plate.h"
namespace residual {
inline void moveStudy(const World& world,int frame){
    ties();
    repostControls();
    envelopeControls(Camera(world,width,frame));
    const Picture original=snapshot(world,frame,0);
    Picture film=original;
    Plate plate;
    Picture replay(siteCount);
    Plate sparse(true);
    plate.cold(world,frame,replay,sparse);
    for(int i=0;i<siteCount;++i)curved::insist(same(replay[i],original[i]),"cold plate mismatch");
    Picture local=replay;
    EditIndex index(replay);
    Picture absent;
    int prior=0;
    for(int next:{1,2,3,3,0,3}){
        // Only draw 5's translation can change. Filter by the
        // actual pose, not variant identity or playing time.
        Envelope cover;
        for(int j=0;j<8;++j){
            auto a=moved(world,frame,prior,j),b=moved(world,frame,next,j);
            if(same(a.poses[4].origin,b.poses[4].origin))continue;
            cover.add(a,5);cover.add(b,5);
        }
        const Dirty request=cover.requests();
        cover.print();
        const Picture before=film; // audit and separate viewer initialization
        Tile patch;
        long entries=0;
        if(!request.empty())for(int j=0;j<8;++j){
            const auto c=moved(world,frame,next,j);
            patch.fixed(c,[&](Pixel p,auto& row){
                auto& out=film.at(site(p));
                if(!j)out={};
                out.consume(c,j,row);
                entries+=row.candidates;
            },&request);
        }
        const Dirty active=plate.patch(world,frame,prior,next,replay);
        const auto resident=sparse.end[0].size();
        const Dirty lazy=sparse.patch(world,frame,prior,next,local);
        curved::insist(lazy.size()==active.size(),"mover-only request count");
        for(size_t i=0;i<lazy.size();++i)
            curved::insist(lazy[i].tile==active[i].tile&&lazy[i].bits==active[i].bits,
                           "mover-only request mask");
        repost(index,replay,active);
        // The no-op and return have existing whole-frame witnesses.
        const auto fresh=next==0?original:next==3&&!absent.empty()?absent:snapshot(world,frame,next);
        if(next==3&&absent.empty())absent=fresh;
        // All affected sites were seen on the way back on screen.
        if(prior==0&&next==3)
            curved::insist(sparse.end[0].size()==resident,"warm withdrawal retraced the scene");
        int changed=0,picks=0,missed=0,lost=0,arrived=0,selected=0;
        vector<bool> marked(siteCount);
        for(auto item:request)for(auto bits=item.bits;bits;bits&=bits-1){
            int b=std::countr_zero(bits),i=item.tile+b%8+width*(b/8);
            curved::insist(!marked.at(i),"duplicate motion site");
            marked[i]=true;++selected;
        }
        for(int i=0;i<siteCount;++i){
            const auto& a=before[i];const auto& b=fresh[i];
            if(!same(a,b)){
                ++changed;missed+=!marked[i];
                picks+=a.opening!=b.opening;
                lost+=(a.layers&32)&&!(b.layers&32);
                arrived+=!(a.layers&32)&&(b.layers&32);
            }
        }
        cout<<"move frame="<<frame<<" from="<<prior<<" to="<<next<<" selected="<<selected
            <<" changed="<<changed<<" missed="<<missed<<" picks="<<picks
            <<" lost="<<lost<<" arrived="<<arrived<<endl;
        curved::insist(!missed,"motion outside repair");
        curved::insist(prior==next?(!changed&&!selected):(changed&&selected<siteCount),
                       "motion control inert or dense");
        if(prior==0&&next==1)curved::insist(!picks&&arrived,"shutter-only change missing");
        if(prior==1&&next==2)curved::insist(picks,"opening change missing");
        if(selected)patch.print(selected*8,entries,4*entries);
        for(int i=0;i<siteCount;++i){
            curved::insist(same(film[i],fresh[i])&&same(film[i].exposure.code(),fresh[i].exposure.code()),
                           "motion film mismatch");
            curved::insist(same(replay[i],fresh[i])&&same(replay[i].exposure.code(),fresh[i].exposure.code()),
                           "plate film mismatch");
            curved::insist(same(local[i],fresh[i])&&same(local[i].exposure.code(),fresh[i].exposure.code()),
                           "lazy plate film mismatch");
        }
        const EditIndex expected(fresh);
        curved::insist(index.posted==expected.posted,"motion census mismatch");
        for(int id=1;id<=13;++id){
            const auto& a=index.list[id];const auto& b=expected.list[id];
            curved::insist(a.size()==b.size(),"motion index size");
            for(size_t i=0;i<a.size();++i)
                curved::insist(a[i].tile==b[i].tile&&a[i].bits==b[i].bits,"motion index mismatch");
        }
        if(next==3)curved::insist(index.list[5].empty(),"sphere still visible");
        delta(before,replay,active);
        prior=next;
    }
    cout<<"movePASS frame="<<frame<<'\n';
}
} // namespace residual
