// Private producer-only mask test. No codec work.
#define STACK_AREA
#include "../2026-12-17-stack-classes/cube.cpp"
#include <bitset>

namespace proof {
using Mask=bitset<225>;
constexpr int W=1920,Y=1080;
struct Work {
    I books=0,labels=0,marks=0,comparisons=0,unions=0,pairs=0,pairSlots=0,different=0;
    I expanded=0,payload=0,peakLive=0;
    void show(const char* label)const{
        cout<<label<<" books "<<books<<" labels "<<labels<<" marks "<<marks<<" comparisons "<<comparisons
            <<" unions "<<unions<<" pairIntersections "<<pairs<<" differentPairs "<<pairSlots
            <<" oracleChanged "<<different<<" oraclePositions "<<expanded<<" bookTotal "<<payload
            <<" rollingPeak "<<peakLive<<endl;
    }
};
void mark(Mask& mask,int y,int from,int end){
    assert(from<end && from>=0 && end<=W);
    for(int i=from/128;i<=(end-1)/128;i++)mask.set(15*(y/72)+i);
}
struct Map {
    Book book;
    vector<Mask> support;
    I bytes()const{return book.bytes()+I(support.size())*32;}
    explicit Map(const Shot& s,Work& cost){
        Stats w;
        compile(book,s,boxes(s),w);
        support.resize(book.pixel.keys.size());
        for(int y=0;y<Y;y++){
            int x=0;
            for(U i=book.ends[y];i<book.ends[y+1];i++){
                auto r=book.runs[i];mark(support.at(r.laneSet),y,x,r.x);
                x=r.x;++cost.marks;
            }
            assert(x==W);
        }
        ++cost.books;cost.labels+=support.size();cost.payload+=bytes();
    }
};
struct Output {
    shared_ptr<Map> view;
    vector<U> colors;
    vector<U> oracle;
    void render(shared_ptr<Map> m,const Shot& s,Sun light){
        view=move(m);
        auto& book=view->book;
        colors=Painted(book,s,light).codes;
        oracle.resize(W*Y);
        for(int y=0;y<Y;y++){
            int x=0;
            for(U i=book.ends[y];i<book.ends[y+1];i++){
                auto t=book.runs[i];
                fill(oracle.begin()+y*W+x,oracle.begin()+y*W+t.x,colors[t.laneSet]|0xff000000u);
                x=t.x;
            }
        }
    }
};
Mask changes(const Output& a,const Output& b,Work& c){
    Mask mask;
    if(a.view==b.view){
        for(U i=0;i<a.colors.size();i++){
            ++c.comparisons;
            if(a.colors[i]!=b.colors[i]){mask|=a.view->support[i];++c.unions;}
        }
    }else{
        // Local class ordinals are not stable across changing geometry.
        auto& l=a.view->book;auto& r=b.view->book;
        for(int y=0;y<Y;y++){
            U i=l.ends[y],j=r.ends[y];int x=0;
            while(x<W){
                auto left=l.runs[i],right=r.runs[j];
                int end=min(left.x,right.x);
                ++c.pairs;
                if(a.colors[left.laneSet]!=b.colors[right.laneSet]){mark(mask,y,x,end);++c.pairSlots;}
                i+=left.x==end;j+=right.x==end;x=end;
            }
            assert(i==l.ends[y+1] && j==r.ends[y+1]);
        }
    }
    Mask truth;
    for(int y=0;y<Y;y++)for(int x=0;x<W;x++){
        int p=y*W+x;
        if(a.oracle[p]!=b.oracle[p]){
            ++c.different;truth.set((y/72)*15+x/128);
        }
    }
    ++c.expanded;
    assert(mask==truth);return mask;
}
struct Account {
    I calls=0,full=0,sparse=0,clean=0,recovery=0,input=0,staged=0;
    Mask prev{};
    void add(Mask m,int cap,int base){
        if(m.count()>U(cap))m.set();
        int n=m.count();
        if(n==225)full+=6;else if(n)sparse+=6;else clean+=6;
        for(int f=base;f<base+6;f++){
            bool held=(f>=1&&f<=30)||f>150;
            calls+=n==225?1:n/16+n%16/4+n%4;
            input+=36*n;
            if(!held||prev!=m){
                staged+=36*n;
                recovery+=held && n;
            }
            prev=m;
        }
    }
    void show(string label,int cap)const{
        cout<<label<<" cap "<<cap<<" full "<<full<<" sparse "<<sparse<<" clean "<<clean<<" calls "<<calls
            <<" codecCells "<<input<<" stagedCells "<<staged<<" recovery "<<recovery<<endl;
    }
};
void test(){
    constexpr int caps[]={46,79,113,225};
    Account cost[3][4];
    Work captures,lag,edit;
    array<Output,6> prior;
    shared_ptr<Map> held;
    int last=-1;
    for(int base=0;base<180;base+=6){
        Mask cold,revision,cheap;
        I phaseLag=0,phaseEdit=0;
        for(int f=base;f<base+6;f++){
            Shot s(W,f);int pose=clamp(f,90,150);
            if(pose!=last){held=make_shared<Map>(s,captures);last=pose;}
            Output a,b;
            a.render(held,s,Sun(f,false));
            b.render(held,s,Sun(f,true));
            auto e=changes(a,b,edit);
            revision|=e;phaseEdit+=e.count();
            auto& from=prior[f%6];
            if(!base){cold.set();cheap.set();}
            else{
                auto dirty=changes(a,from,lag);
                cold|=dirty;phaseLag+=dirty.count();
                if(a.view!=from.view)cheap.set();else cheap|=dirty;
            }
            vector<const Map*> seen{held.get()};
            I bytes=held->bytes()+4*(a.colors.size()+b.colors.size());
            for(auto& x:prior)if(x.view){
                bytes+=4*x.colors.size();
                if(find(seen.begin(),seen.end(),x.view.get())==seen.end()){
                    bytes+=x.view->bytes();seen.push_back(x.view.get());
                }
            }
            captures.peakLive=max(captures.peakLive,bytes);
            from=move(a);
        }
        assert((cold&~cheap).none());
        cout<<"cut "<<base<<" lag6 "<<cold.count()<<" revision "<<revision.count()
            <<" phaseLag "<<phaseLag<<" phaseEdit "<<phaseEdit<<endl;
        for(int i=0;i<4;i++){
            cost[0][i].add(cold,caps[i],base);
            cost[1][i].add(revision,caps[i],base);
            cost[2][i].add(cheap,caps[i],base);
        }
    }
    captures.show("construction");lag.show("lag6");edit.show("revision");
    for(int i=0;i<4;i++){
        cost[0][i].show("lag6",caps[i]);cost[1][i].show("revision",caps[i]);cost[2][i].show("noMerge",caps[i]);
    }
    assert(captures.books==61 && lag.expanded==174 && edit.expanded==180 && lag.pairs && edit.unions);
}
}
int main(){proof::test();cout<<"OK"<<endl;}
