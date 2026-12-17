#pragma once
// REVIEW1: no modifications to the sheet algorithms. A y-invariant
// lighting fixture lets one complete box row stand in for all 270.
namespace review {
namespace render::frame {
struct CpuFrame {uint32_t width,height;vector<uint8_t> rgba8;};
}
#include "sheet.inc"
using Row=vector<V>;
struct Diff {
    long sites=0,different=0,over1=0,over8=0,frames=0,large=0;
    double energy=0,top=0;
    void add(const Diff& q){
        sites+=q.sites;different+=q.different;over1+=q.over1;over8+=q.over8;
        frames+=q.frames;large+=q.large;energy+=q.energy;top=max(top,q.top);
    }
    void print()const{
        cout<<" peak "<<top<<" rms "<<sqrt(energy/(3*sites))
            <<" changed "<<different<<" gt1 "<<over1<<" ge8 "<<over8<<"/"<<sites
            <<" frames8 "<<large<<"/"<<frames;
    }
};
Diff compare(const Row& a,const Row& b){
    assert(a.size()==b.size());
    Diff d;d.frames=1;
    for(size_t i=0;i<a.size();i++){
        auto err=a[i]-b[i];double m=peak(err);
        d.top=max(d.top,m);d.energy+=dot2(err);++d.sites;
        d.different+=m>0;d.over1+=m>1;d.over8+=m>=8;
    }
    d.large=d.top>=8;
    return d;
}
constexpr int cell=480;
Row box(const Row& row){
    uint32_t w=row.size(),h=w/cell;
    assert(h*cell==w);
    render::frame::CpuFrame f{w,h,{}};
    for(uint32_t y=0;y<h;y++)for(auto c:row){
        for(auto k:{c.x,c.y,c.z}){
            assert(k==round(k)&&k>=0&&k<=255);
            f.rgba8.push_back(uint8_t(k));
        }
        f.rgba8.push_back(255);
    }
    vector<uint8_t> out(3*cell);
    downscale(f,cell,1,out,cell,0,0);
    Row result;
    for(int x=0;x<cell;x++)result.push_back({double(out[3*x]),double(out[3*x+1]),double(out[3*x+2])});
    return result;
}
struct Frame {
    Diff source,reduced;
    void add(const Frame& q){source.add(q.source);reduced.add(q.reduced);}
    void print(string label)const{
        cout<<label<<" source";source.print();cout<<" reduced";reduced.print();cout<<"\n";
    }
};
Frame measure(const Row& a,const Row& b){return {compare(a,b),compare(box(a),box(b))};}
Row strip(glint::Rig state,int frame){
    Row row(1920);
    for(int x=0;x<640;x++)if(glint::interior(x,frame))
        row[x+640]=glint::bytes(glint::render(x,frame,frame?8:1,state).display);
    return row;
}
void sequence(const vector<Frame>& seq){
    Frame all,selected;
    for(auto& f:seq)all.add(f);
    cout<<"spread";
    for(auto i:spread(seq.size(),12)){cout<<" "<<i;selected.add(seq.at(i));}
    cout<<"\n";
    seq.front().print("open");all.print("all");selected.print("twelve");
}
void glints(bool edit){
    cout<<"glint edit "<<edit<<endl;
    glint::Rig goal{edit?glint::after:glint::before,1,2,12};
    glint::Rig wrong{edit?2:4,7,8,0};
    assert(glint::levels[wrong.r]==(edit?.20f:.28f));
    vector<Frame> seq;
    for(int i=0;i<=25;i++)seq.push_back(measure(strip(goal,i),strip(wrong,i)));
    sequence(seq);seq.at(20).print("f20");
    assert(seq.front().source.top<=1&&seq.at(20).reduced.top>=8);
    // Play 0...25...0 once in a 12 second clip. Count every possible
    // integer insertion; no assumption of a phase distribution.
    constexpr int length=720;
    auto times=spread(length,12);
    int count=0,holdOnly=0,fullMiss=0,cellMiss=0,samePeak=0;
    Frame least,best;
    for(int start=0;start+50<length;start++){
        Frame summary;int moving=0;
        for(auto i:times){
            int t=max(0,25-abs(int(i)-start-25));
            moving+=t!=0;summary.add(seq[t]);
        }
        if(!count||summary.reduced.top<least.reduced.top)least=summary;
        if(!count||summary.reduced.top>best.reduced.top)best=summary;
        ++count;holdOnly+=moving==0;fullMiss+=summary.source.top<8;
        cellMiss+=summary.reduced.top<8;samePeak+=summary.reduced.top<=seq.front().reduced.top;
    }
    cout<<"insertions "<<count<<" onlyHold "<<holdOnly<<" no8Source "<<fullMiss
        <<" no8Reduced "<<cellMiss<<" noPeakGrowth "<<samePeak<<"\n";
    least.print("least");best.print("best");
}
// A fully covered corrugated normal field, not displaced silhouettes.
// Half-period translation flips the normal x and switches lamp roles.
V ridge(int x,int frame,int scale,int period,int sign,int samples){
    V light=glint::direction(sign*.72),sum{};
    for(int j=0;j<8;j++){
        double t=frame+.5*((j+.5)/8-.5);
        for(int k=0;k<samples;k++){
            // period in quarter px at 1080p. 3/16 px travel each frame.
            double u=((x+(k+.5)/samples)/scale-t*3./16)*4/period;
            double theta=.36*sin(2*kPi*u);
            auto f=glint::site(theta,glint::after);
            auto rgb=fp(f.base+many::kernel(f,light)(scalar(3)));
            sum=sum+halfRGB(rgb);
        }
    }
    return glint::bytes(glint::code(sum/(8*samples)));
}
Row tiled(int frame,int scale,int period,int sign,int samples){
    // Integer translation repeat: P=4 has 4 pixels, P=4.25 has 17.
    int repeat=(period==16?4:17)*scale;
    Row p,out;
    for(int x=0;x<repeat;x++)p.push_back(ridge(x,frame,scale,period,sign,samples));
    for(int x=0;x<1920*scale;x++)out.push_back(p[x%repeat]);
    return out;
}
void ridges(int scale,int period,int samples){
    cout<<"ridge scale "<<scale<<" quarterPitch "<<period<<" space "<<samples<<endl;
    vector<Frame> seq;
    int parity=0;double rate=0;
    for(int i=0;i<48;i++){
        auto a=tiled(i,scale,period,1,samples),b=tiled(i,scale,period,-1,samples);
        if(period==16)for(int x=0;x<int(a.size());x++)parity+=peak(a[x]-b[(x+2*scale)%a.size()])!=0;
        seq.push_back(measure(a,b));
        if(period==16)assert(seq.back().reduced.top==0&&seq.back().source.top>8);
        if(samples>1)for(int sign:{-1,1})
            rate=max(rate,compare(sign==1?a:b,tiled(i,scale,period,sign,2*samples)).top);
    }
    if(period==16)assert(!parity);
    else assert(any_of(seq.begin(),seq.end(),[](const Frame& f){return f.reduced.top>0;}));
    if(period==16)cout<<"halfPeriodMismatches "<<parity<<"\n";
    if(samples>1)cout<<"rate "<<rate<<"\n";
    sequence(seq);
}
} // namespace review
int main(int argc,char** argv){
    if(argc!=2||string(argv[1])!="review")return 2;
    cout<<setprecision(7);
    review::glints(true);review::glints(false);
    review::ridges(1,16,1);review::ridges(1,16,32);
    review::ridges(2,16,32);review::ridges(1,17,32);
}
