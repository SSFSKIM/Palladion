// Signed area of complete ordered stacks, not opacity or individual faces.
#define STACK_JUMPS
#include "../2026-12-17-stack-area/area.cpp"
namespace jumps {
using namespace measure;
struct Side {int rank,left=0,right=0;};
struct Site:Bin { vector<Side> owner; };
struct Charge {
    I segments=0,pairs=0,turns=0,border=0,parts=0,tests=0,peak=0,redos=0,redoTests=0;
    I agree=0,disagree=0,peakError=0,changed=0,bytes=0,headers=0,weights=0;
    double delta=0;
    Work ref{};
};
XY sub(XY a,XY b){return {a.x-b.x,a.y-b.y};}
double det(XY a,XY b){return a.x*b.y-a.y*b.x;}
struct Outline {
    vector<Edge> edge;
    vector<Side> label;
    Outline(const Shot& v,const Cube& b):edge(project(v,b)){
        V axes[]={{1,0,0},{0,-1,0},{0,0,1}};
        // Match project()'s vertex numbering. A toggled bit traces
        // an edge; each other set bit names a visible incident face.
        for(int i=1;i<8;i++)for(int bit:{1,2,4})if(!(i&bit)){
            auto& e=edge[label.size()];
            if(e.a.y>e.b.y)swap(e.a,e.b);
            Side s{b.rank};
            for(int j=0;j<3;j++)if(i&(1<<j)){
                V c=b.c+axes[j]*halfBox;
                XY center{v.width*.5+dot(c,v.right)*v.scale,v.height*.5-dot(c,v.up)*v.scale};
                double sign=det(sub(e.b,e.a),sub(center,e.a));
                assert(abs(sign)>1e-9);
                int& side=sign>0?s.left:s.right;
                assert(!side);side=1+b.material*3+j;
            }
            label.push_back(s);
        }
    }
    void bin(vector<Site>& row,int y)const{
        for(size_t i=0;i<edge.size();i++){
            auto e=edge[i];auto a=e.a,b=e.b;
            if(a.y>=y+1||b.y<=y)continue;
            double l=a.x,r=b.x;
            if(a.y<b.y){
                auto at=[&](double t){return a.x+(t-a.y)*(b.x-a.x)/(b.y-a.y);};
                l=at(max(a.y,double(y)));r=at(min(b.y,y+1.));
            }
            for(int x=max(0,int(floor(min(l,r))));x<min(int(row.size()),int(floor(max(l,r)))+1);x++){
                Edge q;
                if(!trim(e,x,y,q))continue;
                row[x].edges.push_back(q);row[x].owner.push_back(label[i]);
            }
        }
    }
};
struct Probe {
    const Shot& v;
    const vector<Cube>& scene;
    const Site& b;
    int x,y;
    // The two sides differ only in the known incident box. Other
    // candidates need one shared ray query apiece, not two.
    pair<Key,Key> sides(XY p,Side owner,I& cost,int* pick=nullptr)const{
        V o=v.offset(x+p.x,y+p.y);
        Key a=0,d=0;int na=0,nd=0;
        for(int r:b.candidates){
            int l=owner.left,h=owner.right;
            if(r!=owner.rank){
                Hit hit;++cost;
                if(!ray(scene[r],o,v.back,hit))continue;
                l=h=1+scene[r].material*3+hit.axis;
                if(pick && !na)*pick=scene[r].id;
            }
            if(l){assert(na<16);a|=Key(l)<<(4*na++);}
            if(h){assert(nd<16);d|=Key(h)<<(4*nd++);}
        }
        return {a,d};
    }
    Key point(double u,double w,I& cost,int* pick=nullptr)const{
        return sides({u,w},{-1},cost,pick).first;
    }
};
// Every line, including horizontal lines, can split another segment.
// Reject unresolved collinear overlap. A new attempt uses the complete
// arrangement; it never consumes a prefix of the signed ledger.
bool partition(const Site& b,vector<vector<double>>& knots,vector<double>& wall,Charge& c,int cap){
    int n=b.edges.size();
    if(n>cap)return false;
    c.segments+=n;
    for(int i=0;i<n;i++){
        auto e=b.edges[i];auto v=sub(e.b,e.a);
        for(auto p:{e.a,e.b})if(p.x>=1-1e-12)wall.push_back(p.y);
        for(int j=0;j<i;j++){
            ++c.pairs;
            if(b.owner[i].rank==b.owner[j].rank)continue;
            auto q=b.edges[j];auto w=sub(q.b,q.a),d=sub(q.a,e.a);
            double den=det(v,w);
            if(abs(den)<1e-13){
                if(abs(det(d,v))<1e-12)return false;
                continue;
            }
            double u=det(d,w)/den,t=det(d,v)/den;
            if(min(t,u)<-1e-12||max(t,u)>1+1e-12)continue;
            knots[i].push_back(clamp(u,0.,1.));knots[j].push_back(clamp(t,0.,1.));++c.turns;
        }
    }
    return true;
}
template<class F> void parts(vector<double>& cuts,F fn){
    sort(cuts.begin(),cuts.end());
    for(size_t j=1;j<cuts.size();j++){
        double a=cuts[j-1],b=cuts[j];
        if(b-a>1e-13)fn((a+b)*.5,b-a);
    }
}
bool jump(const Probe& p,Words& out,Charge& c,int cap=16){
    auto& b=p.b;
    vector<vector<double>> knots(b.edges.size(),{0.,1.});
    vector<double> wall{0,1};
    if(!partition(b,knots,wall,c,cap))return false;
    // For each stack integrate x dy on its boundary. At the right
    // border sample just inside the last interval, not on the line.
    I start=c.parts+c.border;
    parts(wall,[&](double y,double dy){
        double a=0;
        for(auto e:b.edges)if(e.a.y<y && e.b.y>y){
            double x=e.a.x+(e.b.x-e.a.x)*(y-e.a.y)/(e.b.y-e.a.y);
            if(x<1)a=max(a,x);
        }
        ++c.border;add(out,p.point((a+1)*.5,y,c.tests),dy);
    });
    for(size_t i=0;i<b.edges.size();i++){
        auto e=b.edges[i];auto v=sub(e.b,e.a);
        if(!v.y)continue;
        parts(knots[i],[&](double t,double dt){
            XY q{e.a.x+t*v.x,e.a.y+t*v.y};
            auto [left,right]=p.sides(q,b.owner[i],c.tests);
            double m=q.x*v.y*dt;
            ++c.parts;add(out,left,m);add(out,right,-m);
        });
    }
    c.peak=max(c.peak,c.parts+c.border-start);
    double sum=0;
    for(auto h:out){if(h.area< -1e-10)return false;sum+=h.area;}
    erase_if(out,[](auto h){return h.area<=1e-12;});
    return abs(sum-1)<1e-9 && !out.empty();
}
struct Span {H end,draw,one,count;};
struct Packed {
    vector<Span> spans;
    vector<H> ids;
    vector<double> weights;
    vector<array<U,2>> offsets{{0,0}};
    void push(int x,int draw,const Words& w,Palette& pal){
        assert(!w.empty() && w.size()<65536);
        if(w.size()==1){
            H id=pal.lookup(w[0].key);
            if(spans.size()>offsets.back()[0]){
                auto& last=spans.back();
                if(!last.count && last.one==id && last.draw==draw){last.end=H(x+1);return;}
            }
            spans.push_back({H(x+1),H(draw),id,0});return;
        }
        spans.push_back({H(x+1),H(draw),0,H(w.size())});
        for(auto a:w){ids.push_back(pal.lookup(a.key));weights.push_back(a.area);}
    }
    I bytes(const Palette& pal)const{
        return spans.size()*8+ids.size()*10+offsets.size()*8+8*pal.codes.keys.size();
    }
    void check(int y,const vector<U>& rgb,const vector<int>& picks,const Palette& pal,Charge& c){
        auto [s,k]=offsets.back();int x=0;
        for(;s<spans.size();s++){
            auto r=spans[s];
            Moments m{};
            if(!r.count)addSample(m,pal.result.at(r.one),1);
            else for(int i=0;i<r.count;i++,k++)addSample(m,pal.result.at(ids.at(k)),weights.at(k));
            U col=encode(m);
            for(;x<r.end;x++){
                assert(picks.at(x)==r.draw);
                c.changed+=rgb.at(x)!=col;
            }
        }
        assert(y+1==int(offsets.size()) && x==int(rgb.size()) && k==ids.size());
        offsets.push_back({s,k});
    }
};
Words reference(const Probe& p,I& tests,Work* w){
    return integrate(p.b.edges,[&](double u,double v){return p.point(u,v,tests);},w);
}
void delta(const Words& a,const Words& b,Charge& c){
    for(auto t:a)c.delta=max(c.delta,abs(t.area-membership(b,t.key)));
    for(auto t:b)c.delta=max(c.delta,abs(t.area-membership(a,t.key)));
    assert(c.delta<1e-8);
}
void run(int width,int begin,int n){
    Charge c;
    I support=0,base=0,pickTests=0,plain=0,edgePixels=0;
    for(int f=begin;f<begin+n;f++){
        Shot v(width,f);auto scene=boxes(v);auto rows=rowBoxes(v,scene);
        vector<Outline> visible;
        for(auto& b:scene)visible.emplace_back(v,b);
        Palette pal(v,Sun(f,false)),oracle(v,Sun(f,false));Packed book;
        for(int y=0;y<v.height;y++){
            vector<Site> row(width);
            for(int j:rows[y]){
                auto& b=scene[j];visible[j].bin(row,y);
                double x=v.width*.5+v.scale*dot(b.c,v.right),pad=halfBox*norm1(v.right)*v.scale+1;
                for(int i=max(0,int(floor(x-pad)));i<min(width,int(ceil(x+pad)));i++)
                    row[i].candidates.push_back(j);
            }
            vector<U> rgb(width);vector<int> pick(width);
            for(int x=0;x<width;x++){
                Probe p{v,scene,row[x],x,y};Words signedAreas;
                auto truth=reference(p,c.ref.probes,&c.ref);
                auto point=p.point(kSamplePos4[0].x,kSamplePos4[0].y,pickTests,&pick[x]);
                if(row[x].edges.empty()){
                    signedAreas={{point,1}};
                    plain+=row[x].candidates.size();
                }else{
                    ++edgePixels;
                    if(!jump(p,signedAreas,c)){
                        ++c.redos;
                        signedAreas=reference(p,c.redoTests,nullptr);
                    }
                }
                delta(signedAreas,truth,c);
                book.push(x,pick[x],signedAreas,pal);
                Moments ref{};
                for(auto h:truth){
                    auto j=oracle.lookup(h.key);addSample(ref,oracle.result[j],h.area);
                }
                rgb[x]=encode(ref);
                if(truth.size()>1){
                    bool agree=true;
                    for(int i=1;i<4;i++)agree&=point==p.point(kSamplePos4[i].x,kSamplePos4[i].y,support);
                    if(agree){
                        ++c.agree;
                        Moments m{};auto j=oracle.lookup(point);addSample(m,oracle.result[j],1);
                        U a=encode(m),b=rgb[x];int err=0;
                        for(int i=0;i<3;i++,a>>=8,b>>=8)err=max(err,abs(int(a&255)-int(b&255)));
                        c.disagree+=err>1;c.peakError=max(c.peakError,I(err));
                    }
                }
            }
            book.check(y,rgb,pick,pal,c);
        }
        c.bytes=max(c.bytes,book.bytes(pal));c.headers+=book.spans.size();c.weights+=book.ids.size();
        base+=width*v.height;
    }
    cout<<"width "<<width<<" first "<<begin<<" n "<<n<<" pixels "<<base<<" edgePixels "<<edgePixels
        <<" uniformMixed "<<c.agree<<" conditionalOver1 "<<c.disagree<<" conditionalPeak "<<c.peakError<<endl;
    cout<<"pieces "<<c.ref.pieces<<" refTests "<<c.ref.probes<<" interiorTests "<<plain
        <<" sampleZeroTests "<<pickTests<<" segments "<<c.segments<<" pairs "<<c.pairs
        <<" intersections "<<c.turns<<" border "<<c.border<<" parts "<<c.parts<<" maxParts "<<c.peak
        <<" jumpTests "<<c.tests<<" redos "<<c.redos<<" redoTests "<<c.redoTests<<endl;
    cout<<"headers "<<c.headers<<" weights "<<c.weights<<" peakBytes "<<c.bytes<<" massDelta "<<c.delta
        <<" rgbChanged "<<c.changed<<endl;
}
void stress(){
    Site b;
    b.edges={{{0,.5},{1,.5}},{{.5,0},{.5,1}}};
    b.owner={{0,0,1},{1,0,1}};
    Charge c;
    auto check=[&](int limit){
        vector<vector<double>> v(2,{0.,1.});vector<double> wall{0,1};
        if(!partition(b,v,wall,c,limit))return false;
        assert(v[1].size()==3 && v[1].back()==.5 && wall.back()==.5);
        return true;
    };
    assert(check(2) && !check(1));
    b.edges[0]=b.edges[1];assert(!check(2));
    cout<<"stress horizontalSplit 1 coincidentRefused 1 capRefused 1"<<endl;
}
}
int main(){
    jumps::stress();
    jumps::run(320,75,1);
    jumps::run(320,120,31);
    jumps::run(1920,0,1);
    cout<<"OK"<<endl;
}
