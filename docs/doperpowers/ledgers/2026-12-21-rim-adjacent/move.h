#pragma once
#include "retime.h"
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
inline void moveStudy(const World& world,int frame){
    ties();
    Picture film=snapshot(world,frame,0);
    EditIndex index(film);
    int prior=0;
    for(int next:{1,2,3,3,0}){
        Dirty request;
        if(prior!=next)for(auto item:index.list.at(5))request.push_back({item.tile,item.bits});
        // Whole-frame scalar oracle, never input to selection.
        const auto fresh=snapshot(world,frame,next);
        int changed=0,picks=0,missed=0,lost=0,arrived=0,selected=0;
        vector<bool> marked(siteCount);
        for(auto item:request)for(auto bits=item.bits;bits;bits&=bits-1){
            int b=std::countr_zero(bits),i=item.tile+b%8+width*(b/8);
            curved::insist(!marked.at(i),"duplicate motion site");
            marked[i]=true;++selected;
        }
        for(int i=0;i<siteCount;++i){
            const auto& a=film[i];const auto& b=fresh[i];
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
        if(next==3)curved::insist(EditIndex(fresh).list[5].empty(),"sphere still visible");
        prior=next;
    }
}
} // namespace residual
