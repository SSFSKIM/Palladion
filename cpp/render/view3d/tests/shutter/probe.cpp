#include "projection.h"

struct Interval { U id; uint16_t l,r; };
struct Bins {
    vector<vector<Interval>> strips;
    vector<int> fan;
    vector<vector<U>> stream;
    I spans=0, refs=0, scans=0, active=0, pixels=0;
    I sparse=0, kept=0, wide=0, packets=0, maxStrip=0, staticRefs=0;
    Bins(Scene& s,bool global):strips(s.rows),fan(s.cols*s.rows) {
        assert(s.cols<=512);
        stream.resize(s.rows);
        vector<int> delta(s.rows*(s.cols+1));
        for(U i=0;i<s.faces.size();i++) {
            Hull h=s.bounds(i);
            int y0=max(I(0),up(h.t-side,side)),y1=min(I(s.rows),down(h.b,side)+1);
            for(int y=y0;y<y1;y++) {
                scans++;
                auto [l,r]=h.row(y,s.cols);
                // Direct control: test all x in the box, including declined rows.
                for(int x=max(I(0),up(h.l-side,side));x<s.cols && x*side<=h.r;x++)
                    assert((l<=x && x<r)==h.test(x,y));
                if(l>=r) continue;
                spans++; refs+=r-l;
                strips[y].push_back({i,uint16_t(l),uint16_t(r)});
                if(s.materials[s.faces[i].draw].dynamic) {
                    delta[y*(s.cols+1)+l]++;
                    delta[y*(s.cols+1)+r]--;
                }
            }
        }
        for(int y=0;y<s.rows;y++) {
            int n=0;
            vector<int> prefix(s.cols+1);
            for(int x=0;x<s.cols;x++) {
                n+=delta[y*(s.cols+1)+x];
                bool live=global || n!=0;
                fan[y*s.cols+x]=live?0:-1;
                active+=live;
                prefix[x+1]=prefix[x]+live;
                if(live) pixels+=tile*min(tile,s.height-y*tile);
            }
            I count=0;
            for(auto [id,l,r]:strips[y]){
                int len=prefix[r]-prefix[l];
                if(!len) continue;
                sparse+=len; kept++; count++;
                wide+=r-l>8;
                for(int x=l;x<r;x+=8) {
                    int last=min(x+8,int(r));
                    if(prefix[last]==prefix[x]) continue;
                    U word=id|(U(x)<<20)|(U(last-x-1)<<29);
                    stream[y].push_back(word);
                    packets++;
                }
                if(!s.materials[s.faces[id].draw].dynamic) staticRefs+=len;
                for(int x=l;x<r;x++) {
                    int& f=fan[y*s.cols+x];
                    if(f>=0) f++;
                }
            }
            maxStrip=max(maxStrip,count);
            // Independent decode: the active (face, tile) sequence must
            // match expansion even across holes and split packets.
            size_t cursor=0;
            int x=0,end=0;
            U face=0;
            auto next=[&]() -> I {
                for(;;) {
                    if(x==end) {
                        if(cursor==stream[y].size()) return -1;
                        U v=stream[y][cursor++];
                        face=v&0xfffff;
                        x=(v>>20)&511; end=x+1+(v>>29);
                    }
                    int at=x++;
                    if(fan.at(y*s.cols+at)>=0) return I(face)*512+at;
                }
            };
            for(auto [id,l,r]:strips[y]) for(int k=l;k<r;k++)
                if(fan[y*s.cols+k]>=0) assert(next()==I(id)*512+k);
            assert(next()==-1);
        }
    }
    void report(const Scene& s,string name,int frame) const {
        vector<int> f;
        for(int v:fan) if(v>=0) f.push_back(v);
        sort(f.begin(),f.end());
        I p=I(s.width)*s.height;
        cout<<name<<" "<<frame<<" "<<s.width<<" V="<<s.vertices<<"/"<<s.dynamicVertices
            <<" F="<<s.faces.size()<<"/"<<s.moving<<" near="<<s.clipped<<" padUsed="<<s.worst
            <<" rows="<<scans<<" spans="<<spans<<" refs="<<refs
            <<" active="<<active<<"/"<<fan.size()<<" pixels="<<pixels<<"/"<<p
            <<" fan99/max="<<(f.empty()?0:f[(f.size()-1)*99/100])<<"/"<<(f.empty()?0:f.back())
            <<" maxRow="<<maxStrip<<" liveRefs="<<sparse<<" static="<<staticRefs
            <<" runs="<<kept<<" long="<<wide<<" packets="<<packets
            <<" listB="<<4*(sparse+fan.size()+1)
            <<" spanB="<<8*kept+4*(s.rows+1)<<" packedB="<<4*(packets+s.rows+1)
            <<" picturePickControlB="<<40*p<<" openingY10B="<<24*p<<" U8Y10B="<<192*p<<endl;
    }
};
#include "consumer.h"
int main(int argc,char** argv) {
    check();
    assert(argc==2);
    string task=argv[1];
    assert(task=="check" || task=="hd" || task=="uhd");
    int w=task=="check"?320:task=="hd"?1920:3840;
    for(int frame:{17,7,51}) {
        if(w>320 && frame!=17) continue;
        Scene s(w,frame);
        Bins b(s,false);
        b.report(s,"movers",frame);
        Consumer c(s,b,frame,w==320);
        if(w==320) compare(s,b,frame,c);
    }
    if(w==320) {
        Scene frozen(w,17,true);
        Bins no(frozen,false);
        no.report(frozen,"frozen",17);
        assert(!no.active && !no.packets);
        Bins all(frozen,true);
        all.report(frozen,"global",17);
        assert(all.active==I(all.fan.size()) && all.sparse==all.refs);
    }
}
