// One slot per directed index corner. Before pairing it links to another
// unmatched corner in the lower endpoint's bucket. After pairing the
// earlier corner holds the signed second incident face, the later one
// is skipped. Unmatched corners are boundaries. Handle equality of
// positions only on this much smaller boundary, never in the shader.
struct Indexed {
    struct Pair {int a,b;};
    const vector<uint32_t>& source;
    vector<int> mate;
    long steps=0,seamCmp=0,seamTests=0,peak=0,raw=0,merged=0;
    Pair edge(int id)const{
        return {int(source[id]),int(source[id%3==2?id-2:id+1])};
    }
    static constexpr int skip=numeric_limits<int>::min();
    Indexed(const model::Mesh& m,Work& w,bool stitch=true):source(m.indices),mate(source.size(),0){
        vector<int> first(m.positions.size()/3,-1);
        auto match=[&](int id,auto remap) {
            Pair e=edge(id);
            int a=remap(e.a),b=remap(e.b);
            int* ptr=&first[min(a,b)];
            long degree=0;
            while(*ptr!=-1) {
                int j=*ptr;
                auto f=edge(j);
                int x=remap(f.a),y=remap(f.b);
                peak=max(peak,++degree);
                ++steps;
                if(max(x,y)==max(a,b)) {
                    *ptr=mate[j];
                    mate[j]=(a==x?1:-1)*(id/3+1);mate[id]=skip;
                    return true;
                }
                ptr=&mate[j];
            }
            mate[id]=first[min(a,b)];first[min(a,b)]=id;
            return false;
        };
        for(int i=0;i<int(source.size());i++)match(i,[](int x){return x;});
        vector<int> boundary;
        auto endChains=[&](bool record){
            for(int& head:first)while(head!=-1){
                int j=head;head=mate[j];mate[j]=0;
                if(record)boundary.push_back(j);
            }
        };
        endChains(true);raw=boundary.size();
        if(stitch){
            // Rigid draws only. Different draw transforms never share. +0
            // and -0 represent the same input point. Source float coordinates
            // are the equivalence contract, not a tolerance in world space.
            using Key=array<float,3>;
            auto cmp=[&](Key a,Key b){++seamCmp;return a<b;};
            map<Key,int,decltype(cmp)> positions(cmp);
            vector<int> leader(first.size(),-1);
            for(int i:boundary) {
                auto e=edge(i);
                for(int j:{e.a,e.b})if(leader[j]<0){
                    Key p;
                    for(int k=0;k<3;k++)p[k]=float(m.positions[j*3+k]);
                    leader[j]=positions.emplace(p,j).first->second;
                }
            }
            auto start=steps;
            for(int i:boundary)merged+=match(i,[&](int j){return leader[j];});
            seamTests=steps-start;
            endChains(false);
        }
        w.topology+=mate.size()*sizeof(int);
        w.sorted+=seamCmp;
    }
};
