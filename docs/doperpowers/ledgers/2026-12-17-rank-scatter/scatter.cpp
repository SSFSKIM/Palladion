// Post-raster study: use the preceding step only to place fresh links.
#define LINK_STUDY
#include "../2026-12-17-shallow/shallow.cpp"

namespace links {
using Words = array<U,7>;
static_assert(sizeof(Node)==sizeof(Words));
struct Spill { U prev; Words data; };
constexpr U mask29=(1u<<29)-1;
struct Ticket {
    U pixel,head,direct;
    U take()const{return direct ? 1+(direct>>29) : 0;}
    U start()const{assert(take());return (direct&mask29)-1;}
};
struct Group {
    U base,widths; // eight lengths 0..8
    U width(U i)const{return widths>>(4*i)&15;}
    U at(U i)const{
        U x=widths&((1u<<(4*i))-1);
        x=(x&0x0f0f0f0fu)+((x>>4)&0x0f0f0f0fu);
        return base+((x*0x01010101u)>>24);
    }
};
struct Plan {
    vector<Group> groups;
    U slots=0,adds=0;
    U need()const{return U((7LL*slots+7)/8);}
    void append(const Pixel* row){
        U widths=0,n=0;
        for(U i=0;i<8;i++){
            U k=min(U(row[i].list.size()),8u);
            widths|=k<<(4*i);n+=k;
        }
        Group g{slots,widths};
        if(n)++adds;
        for(U i=0;i<8;i++){
            assert(g.at(i)==slots && g.width(i)==min(U(row[i].list.size()),8u));
            slots+=g.width(i);assert(slots<=mask29);
        }
        assert(slots==g.base+n);
        groups.push_back(g);
    }
};
struct Arena {
    vector<Words> direct;
    vector<Spill> chain;
    U limit,refused=0;
    Arena(U slots,U capacity):direct(slots),limit(capacity){}
    Ticket fill(U pixel,const List& a,Group g){
        U i=pixel&7,k=g.width(i),base=g.at(i),head=0,n=0;
        assert(k<=8 && base+k<=direct.size());
        for(const auto& p:a){
            U rank=n++; // old value from countRequest, prior to any clamp
            Words payload=bit_cast<Words>(p);
            if(rank<k)direct[base+rank]=payload;
            else if(chain.size()<limit){
                chain.push_back({head,payload});head=U(chain.size());
            }else ++refused;
        }
        U d=min(k,n);
        return {pixel,head,d?((d-1)<<29)|(base+1):0};
    }
    void verify(Ticket t,const List& a)const{
        // Direct lanes need no pointer walk. The order fed to the existing
        // per-sample total sort may be any permutation of the current records.
        U d=t.take();
        assert(d<=a.size() && a.size()<=4096);
        for(U j=0;j<d;j++)assert(direct.at(t.start()+j)==bit_cast<Words>(a[j]));
        U head=t.head;
        for(U j=U(a.size());j>d;j--){
            auto r=chain.at(head-1);head=r.prev;
            assert(r.data==bit_cast<Words>(a[j-1]));
        }
        assert(head==0);
    }
};
struct Price {
    I links=0,pixels=0,tail=0,slot=0,hit=0,occupied=0,groups=0,plannedGroups=0,planAdds=0;
    I tailLinks=0,tailHit=0,tailAll=0,shallowAll=0,peak=0,peakFresh=0,peakFixed=0;
    I livePlan=0,lookups=0,split=0;
    I retries[3]{},replayed[3]{},pad[3]{},blocked=0;
    I grants[3]{},requests[3]{},rawSums=0;
    void show()const{
        cout<<"links "<<links<<" occupied "<<occupied<<" pixels "<<pixels
            <<" groups "<<groups<<" plannedGroups "<<plannedGroups<<" adds "<<planAdds<<endl;
        cout<<"slots "<<slot<<" direct "<<hit<<" spilled "<<links-hit<<" vacant "<<slot-hit
            <<" noChainShallow "<<shallowAll<<" split32direct "<<split<<endl;
        cout<<"tail "<<tail<<" links "<<tailLinks<<" direct "<<tailHit<<" noChain "<<tailAll
            <<" extraTicketRW "<<8*tail<<endl;
        cout<<"peakBytes fresh "<<peakFresh<<" oneFixed "<<peakFixed<<" prior "<<peak
            <<" table "<<livePlan<<" tableReadWrite "<<lookups<<endl;
        for(int k=0;k<3;k++)
            cout<<"budget "<<k<<" retries "<<retries[k]<<" replayedLinks "<<replayed[k]
                <<" maxExtraBytes "<<pad[k]<<" bumpAttempts "<<requests[k]<<" exchanges "<<grants[k]
                <<" countAdds "<<links+replayed[k]<<endl;
        cout<<"priorBudgetDisabled "<<blocked<<endl;
        cout<<"plannedWithRetry failedCountGroups "<<rawSums<<endl;
    }
} sum;
Plan prevPlan,nextPlan;
Arena arena(0,0);
U counter;
I linksNow,tailNow,priorTotal;
bool opening,last;
void consume(const vector<Pixel>& stripe){
    assert(stripe.size()%8==0);
    for(U o=0;o<stripe.size();o+=8){
        Group old=opening?Group{}:prevPlan.groups.at(counter/8);
        bool active=false;
        for(U i=0;i<8;i++){
            auto& a=stripe[o+i].list;
            U n=U(a.size());
            auto ticket=arena.fill(counter++,a,old);
            arena.verify(ticket,a);
            U d=ticket.take();
            assert(d==min(n,old.width(i)));
            for(U j=0;j<d;j++)sum.split+=((ticket.start()+j)*7%8)>1;
            linksNow+=n;sum.hit+=d;sum.occupied+=n!=0;
            active|=n!=0;
            if(n>8){
                ++tailNow;sum.tailLinks+=n;sum.tailHit+=d;sum.tailAll+=d==n;
            }else sum.shallowAll+=d==n && n!=0;
        }
        if(!last)nextPlan.append(&stripe[o]);
        // Logical 8-byte per-fragment lookup plus one read by the
        // resolve group if active. No discount for cache reuse.
        if(!opening && active)sum.lookups+=8;
    }
}
void step(int width,double f,bool first,bool end){
    U pixels=U(width*(width*9/16));
    opening=first;last=end;counter=0;linksNow=tailNow=0;
    I occupiedBefore=sum.occupied;
    assert(opening||prevPlan.groups.size()==pixels/8);
    U slots=prevPlan.slots;
    arena=Arena(slots,mask29);
    Counts w;
    Waves waves(w);
    Routes routes;
    pose(width,f,w,waves,routes);
    assert(counter==pixels && !arena.refused);
    I hit=linksNow-I(arena.chain.size());
    I occupied=sum.occupied-occupiedBefore; // fixed k=1 hits exactly these
    I table=pixels; // 8 bytes per eight pixels
    I extra=table+4*tailNow;
    I demand[3]={32*linksNow,28*I(pixels)+32*(linksNow-occupied),
        32*(I(prevPlan.need())+linksNow-hit)+extra};
    // Equal bytes including extra tickets at their actual count. First step
    // gets one node per pixel, later steps previous raw demand + 1/32.
    I bytes=32*(first?I(pixels):priorTotal+(priorTotal+31)/32);
    // 32-byte units. Disable a prefix that cannot even fit empty.
    I reserve[3]={0,28*I(pixels)/32,prevPlan.need()};
    I available[3]={bytes/32,bytes/32,(bytes-extra)/32};
    I placed[3]={0,occupied,hit};
    assert(available[2]>=0);
    sum.blocked+=reserve[2]>available[2];
    for(int k=0;k<3;k++){
        if(reserve[k]>available[k])reserve[k]=placed[k]=0;
        I spill=linksNow-placed[k],room=available[k]-reserve[k];
        sum.requests[k]+=spill;sum.grants[k]+=min(spill,room);
        I gap=32*(spill-room);
        if(gap>0){
            ++sum.retries[k];sum.replayed[k]+=linksNow;
            sum.pad[k]=max(sum.pad[k],gap);
            // Retry freshly sized from raw counts, no predicted addresses.
            sum.requests[k]+=linksNow;sum.grants[k]+=linksNow;
            if(k==2)sum.rawSums+=pixels/8;
        }
    }
    cout<<"f "<<f<<" links "<<linksNow<<" slots "<<slots<<" direct "<<hit
        <<" freshBytes "<<demand[0]<<" plannedBytes "<<demand[2]<<" budget "<<bytes<<endl;
    sum.pixels+=pixels;sum.links+=linksNow;sum.tail+=tailNow;sum.slot+=slots;
    sum.groups+=pixels/8;sum.planAdds+=nextPlan.adds;sum.plannedGroups+=nextPlan.groups.size();
    sum.lookups+=(first?0:8*linksNow)+(end?0:table);
    sum.peak=max(sum.peak,demand[2]);sum.peakFresh=max(sum.peakFresh,demand[0]);
    sum.peakFixed=max(sum.peakFixed,demand[1]);sum.livePlan=table;
    prevPlan=move(nextPlan);nextPlan={};priorTotal=linksNow;
}
void stress(){
    // Partial grant followed by an all-fresh restart. Force a large change
    // in occupancy and the highest legal rank.
    vector<Pixel> a(8);
    for(U i=0;i<8;i++)a[i].list.resize(i==0?8:i);
    Plan plan;plan.append(a.data());
    for(auto& pixel:a)pixel.list.clear();
    for(U j=0;j<4096;j++)a[0].list.push_back({.5f,0,0,j%3,j,127u<<16,1+j%15});
    for(U j=0;j<9;j++)a[6].list.push_back({.5f,0,0,0xfffefffeu,j,128u<<16,15});
    Arena fail(plan.slots,7);
    U raw=0;
    for(U i=0;i<8;i++){
        auto& l=a[i].list;
        raw+=U(l.size());
        fail.fill(i,l,plan.groups[0]);
    }
    assert(raw==4105 && fail.refused==raw-8-6-7);
    for(bool withPlan:{false,true}){
        Arena retry(withPlan?plan.slots:0,raw);
        vector<Ticket> tickets;
        for(U i=0;i<8;i++){
            reverse(a[i].list.begin(),a[i].list.end());
            tickets.push_back(retry.fill(i,a[i].list,withPlan?plan.groups[0]:Group{}));
        }
        assert(!retry.refused);
        for(auto t:tickets)retry.verify(t,a[t.pixel].list);
    }
    cout<<"stress raw "<<raw<<" rejected "<<fail.refused<<endl;
}
}
int main(){
    using namespace links;
    stress();
    for(int width:{320,1920}){
        sum={};
        for(int j=0;j<8;j++)step(width,51.+j/16.,j==0,j==7);
        cout<<"orbit "<<width<<endl;sum.show();
    }
    sum={};
    step(320,51,true,false);step(320,7,false,true);
    cout<<"cut 320"<<endl;sum.show();
    cout<<"OK"<<endl;
}
