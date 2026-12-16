#pragma once
// Sparse, exact-position topology and winding, CPU double only.
struct Work {
    long weld=0,sorted=0,check=0,faces=0,edges=0,tested=0,signs=0;
    long proj=0,inside=0,pairs=0,anchor=0,sort=0,visits=0,slabs=0,scratch=0;
    bool overflow=false;
};
// Any fixed-order triangle stream. Only equal positions may share an index;
// validate each reuse even if vertex seams changed. A topology miss rebuilds.
struct Topology {
    struct Join {int a,b,face;};
    vector<int> leader;
    vector<Join> edges;
    void build(const vector<Tri>& soup,Work& w) {
        leader.clear();edges.clear();
        auto cmp=[&](V a,V b){++w.weld;return tie(a.x,a.y,a.z)<tie(b.x,b.y,b.z);};
        map<V,int,decltype(cmp)> ids(cmp);
        for(auto& t:soup)for(auto v:t)leader.push_back(ids.emplace(v,int(leader.size())).first->second);
        for(int i=0;i<int(soup.size());i++)for(int j=0;j<3;j++) {
            int a=leader[3*i+j],b=leader[3*i+(j+1)%3];
            if(a==b)continue;
            edges.push_back({min(a,b),max(a,b),a<b?i+1:-i-1});
        }
        sort(edges.begin(),edges.end(),[&](auto a,auto b){
            ++w.sorted;
            return tie(a.a,a.b,a.face)<tie(b.a,b.b,b.face);
        });
    }
    bool accepts(const vector<Tri>& soup,Work& w)const {
        if(soup.size()*3!=leader.size())return false;
        for(int i=0;i<int(leader.size());i++)if(i!=leader[i]) {
            ++w.check;
            int j=leader[i];
            V a=soup[i/3][i%3],b=soup[j/3][j%3];
            if(a.x!=b.x||a.y!=b.y||a.z!=b.z)return false;
        }
        return true;
    }
};
struct Packet {
    struct E {V a,b;int fixed,start,end;};
    vector<E> edges;
    vector<int> incident;
    vector<FaceSign> changing;
    Packet(const Topology& links,const vector<Tri>& soup,V lo,V hi,Work& w) {
        struct Sign {int fixed,variable;};
        vector<Sign> signs;
        for(auto& t:soup) {
            ++w.faces;
            V n=cross(t[1]-t[0],t[2]-t[0]);
            V a{n.x<0?hi.x:lo.x,n.y<0?hi.y:lo.y,0};
            FaceSign test{n,dot(n,t[0])};
            int x=test.at(a),y=test.at(hi+lo-a);
            if(x==y)signs.push_back({x,0});
            else {changing.push_back(test);signs.push_back({0,int(changing.size())});}
        }
        for(size_t i=0;i<links.edges.size();) {
            auto first=links.edges[i];
            ++w.edges;
            int start=incident.size(),fixed=0;
            while(i<links.edges.size()&&links.edges[i].a==first.a&&links.edges[i].b==first.b) {
                int f=links.edges[i++].face,d=f>0?1:-1;
                auto s=signs[abs(f)-1];
                fixed+=d*s.fixed;
                if(s.variable)incident.push_back(d*s.variable);
            }
            if(!fixed&&int(incident.size())==start)continue;
            V a=soup[first.a/3][first.a%3],b=soup[first.b/3][first.b%3];
            V x=project(a,hi),y=project(b,hi);
            if(min(x.x,y.x)>R||min(x.y,y.y)>R||max(project(a,lo).x,project(b,lo).x)<-R) {
                incident.resize(start);continue;
            }
            edges.push_back({a,b,fixed,start,int(incident.size())});
        }
    }
    long bytes()const {
        return edges.size()*sizeof(E)+incident.size()*sizeof(int)+changing.size()*sizeof(FaceSign);
    }
};
// Aggregate winding below the emitter in a 1-D difference list. Only
// pieces crossing the emitter can ever need pair or active-order work.
vector<Trap> sparse(const Packet& packet,V p,Work& w,int limit,bool broken=false) {
    vector<int> sign;
    for(auto f:packet.changing){++w.signs;sign.push_back(f.at(p));}
    vector<Line> lines{{-R,R,-R,0,0},{-R,R,R,0,0}};
    vector<pair<double,int>> events{{-R,0},{R,0}};
    vector<pair<double,int>> floor;
    for(auto& e:packet.edges) {
        ++w.tested;
        int d=e.fixed;
        for(int i=e.start;i<e.end;i++){
            int f=packet.incident[i];
            d+=(f>0?1:-1)*sign[abs(f)-1];
        }
        if(!d)continue;
        ++w.proj;
        V a=project(e.a,p),b=project(e.b,p);
        if(a.x>b.x){swap(a,b);d=-d;}
        double l=max(-R,a.x),r=min(R,b.x);
        if(l>=r||min(a.y,b.y)>R)continue;
        double k=(b.y-a.y)/(b.x-a.x);
        Line line{l,r,a.y+(l-a.x)*k,k,d};
        auto xAt=[&](double y){return clamp(line.a+(y-line.y)/k,line.a,line.b);};
        auto below=[&](double x,double y){
            if(x<y&&!broken) {floor.emplace_back(x,d);floor.emplace_back(y,-d);}
        };
        if(k>0) {
            double u=xAt(-R);
            below(l,u);l=u;r=xAt(R);
        } else if(k<0) {
            double u=xAt(-R);
            below(u,r);r=u;l=xAt(R);
        } else if(line.y<-R){below(l,r);continue;}
        if(l>=r)continue;
        if(++w.inside>limit){
            w.scratch=sign.capacity()*sizeof(int)+lines.capacity()*sizeof(Line)+
                (floor.capacity()+events.capacity())*sizeof(events[0]);
            w.anchor+=floor.size();w.overflow=true;return {};
        }
        line.y=line.at(l);line.a=l;line.b=r;
        lines.push_back(line);
        events.emplace_back(l,0);events.emplace_back(r,0);
    }
    auto cmp=[&](auto a,auto b){++w.sort;return a<b;};
    w.anchor+=floor.size();
    sort(floor.begin(),floor.end(),cmp);
    for(size_t i=0;i<floor.size();) {
        auto [x,d]=floor[i++];
        while(i<floor.size()&&floor[i].first==x)d+=floor[i++].second;
        if(d)events.emplace_back(x,d);
    }
    for(int i=2;i<int(lines.size());i++)for(int j=2;j<i;j++){
        ++w.pairs;
        auto a=lines[i],b=lines[j];
        double x=max(a.a,b.a),y=min(a.b,b.b);
        if(x>=y||a.slope==b.slope)continue;
        double t=x+(b.at(x)-a.at(x))/(a.slope-b.slope);
        if(t>x&&t<y)events.emplace_back(t,0);
    }
    sort(events.begin(),events.end(),cmp);
    vector<pair<double,int>> active;
    vector<pair<int,int>> last(lines.size(),{-1,-1});
    vector<Trap> out;
    int base=0;
    for(size_t k=1;k<events.size();k++) {
        auto [a,delta]=events[k-1];
        base+=delta;
        double b=events[k].first,x=(a+b)*.5;
        if(x<=a||x>=b)continue;
        ++w.slabs;
        active.clear();
        for(int i=0;i<int(lines.size());i++) {
            ++w.visits;
            auto& e=lines[i];
            if(x>=e.a&&x<e.b)active.emplace_back(clamp(e.at(x),-R,R),i);
        }
        sort(active.begin(),active.end(),cmp);
        int count=base;
        for(size_t j=1;j<active.size();j++) {
            auto [y,i]=active[j-1];auto [z,h]=active[j];
            count+=lines[i].jump;
            if(count||z<=y)continue;
            auto& [other,id]=last[i];
            if(other==h&&out[id].b==a) {
                auto& r=out[id];r.b=b;r.lb=lines[i].at(b);r.hb=lines[h].at(b);
            } else {
                other=h;id=out.size();
                out.push_back({a,b,lines[i].at(a),lines[i].at(b),lines[h].at(a),lines[h].at(b)});
            }
        }
    }
    w.scratch=sign.capacity()*sizeof(int)+lines.capacity()*sizeof(Line)+
        (floor.capacity()+events.capacity()+active.capacity())*sizeof(active[0])+
        last.capacity()*sizeof(last[0])+out.capacity()*sizeof(Trap);
    return out;
}
