#pragma once
// Fixed shutter schedule, static camera trajectory and lighting.
// Only draw 5 translates. Discard the entire plate on other changes.
// Face ordinals refer to the frozen BVH order, not candidate-list ranks.
namespace residual {
struct Plate {
    using Word=uint32_t;
    const bool lazy;
    explicit Plate(bool lazy=false):lazy(lazy){}
    static constexpr int columns=width/8,tiles=columns*((height+7)/8);
    static_assert(width%8==0&&siteCount<=65536);
    array<vector<Word>,8> still,end,moving;
    // Tile::fixed traverses tiles and their active bits in raster order.
    // A four-row tail has only half the usual sites per tile.
    static int rank(Pixel p){
        const int x=p.first,y=p.second,top=y-y%8;
        return top*width+(x-x%8)*min(8,height-top)+8*(y%8)+x%8;
    }
    static Word ball(int r,int lane,const Hit& h){
        curved::insist(h.draw==5&&h.at>=0&&h.at<16384,"sphere reference domain");
        return (Word(r)<<16)|(Word(lane)<<14)|Word(h.at);
    }
    size_t bytes()const{
        size_t n=sizeof(*this);
        for(auto group:{&still,&end,&moving})
            for(const auto& v:*group)n+=v.capacity()*sizeof(Word);
        return n;
    }
    void cold(const World& world,int frame,Picture& film){
        Tile tile;
        long refs=0,balls=0;
        for(int j=0;j<8;++j){
            const Camera c=moved(world,frame,0,j);
            auto& list=still[j];
            auto& stops=end[j];
            stops.reserve(siteCount+1);
            stops.push_back(0);
            // Capacity hint only. Charge the actual retained allocation.
            list.reserve(6*siteCount);
            tile.fixed<true>(c,[&](Pixel p,auto& row){
                const int r=rank(p);
                curved::insist(r==int(stops.size())-1,"plate site order");
                for(int k=0;k<4;++k)for(const auto& h:row.hits[k]){
                    if(h.draw==5){moving[j].push_back(ball(r,k,h));continue;}
                    curved::insist(h.draw>=1&&h.draw<=13&&h.at>=0&&h.at<(1<<24),
                                   "static reference domain");
                    list.push_back((Word(k)<<28)|(Word(h.draw)<<24)|Word(h.at));
                }
                curved::insist(list.size()<=UINT32_MAX,"plate index overflow");
                stops.push_back(Word(list.size()));
                film[site(p)].consume(c,j,row);
            });
            curved::insist(stops.size()==siteCount+1,"plate coverage");
            refs+=list.size();balls+=moving[j].size();
        }
        curved::insist(!lazy||!refs,"cached static faces outside edit demand");
        cout<<"plateCold tests="<<tile.traceCount()<<" static="<<refs<<" sphere="<<balls
            <<" payload_B="<<(refs+balls+8*(siteCount+1))*sizeof(Word)
            <<" retained_B="<<bytes()<<'\n';
    }
    // Store the complete raw intersection stream, including hidden and
    // repeated hits. Sorting or truncating each half before insertion
    // can change the representative retained by orderHits.
    static void replay(const Camera& c,Pixel p,int j,const vector<Word>& list,
                       const vector<Word>& stops,const vector<Word>& balls,
                       size_t& cursor,Tile::Bundle& row,TraceBill& bill,FilmRun& out){
        const int r=rank(p);
        while(cursor<balls.size()&&int(balls[cursor]>>16)<r)++cursor;
        Word pos=stops.at(r),limit=stops.at(r+1);
        for(int k=0;k<4;++k){
            const auto xy=ballLight::lanes[k];
            const V ray=c.ray(p.first+xy[0],p.second+xy[1]);
            row.ray[k]=ray;
            auto& lane=row.hits[k];lane.clear();
            auto append=[&](int id,int ordinal){
                const auto& pose=c.poses.at(id-1);
                const Record face(pose,pose.d->faces.at(ordinal),ordinal);
                V n;
                const double z=face.intersect(ray,n,bill);
                curved::insist(z>=.1&&z<=100,"stale plate face");
                lane.push_back({ordinal,id,z,n});
            };
            auto read=[&](int stop){
                while(pos<limit&&int(list[pos]>>28)==k){
                    int id=(list[pos]>>24)&15;
                    if(id>=stop)break;
                    append(id,int(list[pos++]&0xffffff));
                }
            };
            read(5);
            while(cursor<balls.size()&&int(balls[cursor]>>14)==4*r+k)
                append(5,int(balls[cursor++]&16383));
            read(14);
        }
        curved::insist(pos==limit,"plate lane mismatch");
        if(!j)out={};
        out.consume(c,j,row);
    }
    Dirty patch(const World& world,int frame,int prior,int next,Picture& film){
        array<uint64_t,tiles> dirty{};
        long visits=0,changes=0,roots=0,selected=0,scanned=0;
        Tile sphere;
        for(int j=0;j<8;++j){
            const Camera a=moved(world,frame,prior,j);
            Camera b=moved(world,frame,next,j);
            if(same(a.poses[4].origin,b.poses[4].origin))continue;
            ++changes;
            const Pose pose=b.poses.at(4);
            b.poses.assign(1,pose);
            Envelope envelope;
            envelope.add(b,5);
            const Dirty support=envelope.requests();
            roots+=support.size();
            auto& hits=moving[j];
            auto mark=[&](int r){
                const int band=r/(8*width),offset=r%(8*width);
                const int size=8*min(height-8*band,8);
                dirty.at(band*columns+offset/size)|=uint64_t{1}<<(offset%size);
                ++visits;
            };
            for(auto h:hits)mark(h>>16);
            hits.clear();
            if(!support.empty())sphere.fixed<true>(b,[&](Pixel p,auto& row){
                const int r=rank(p);
                for(int k=0;k<4;++k)for(const auto& h:row.hits[k]){
                    hits.push_back(ball(r,k,h));
                    mark(r);
                }
            },&support);
        }
        Dirty requests;
        for(int i=0;i<tiles;++i)if(dirty[i]){
            requests.push_back({8*(i%columns+width*(i/columns)),dirty[i]});
            selected+=std::popcount(dirty[i]);
        }
        TraceBill bill;
        Tile::Bundle row{};
        if(selected)for(int j=0;j<8;++j){
            const auto c=moved(world,frame,next,j);
            size_t cursor=0;
            for(auto item:requests)for(auto bits=item.bits;bits;bits&=bits-1){
                const int k=std::countr_zero(bits);
                Pixel p{item.tile%width+k%8,item.tile/width+k/8};
                replay(c,p,j,still[j],end[j],moving[j],cursor,row,bill,film.at(site(p)));
            }
            scanned+=long(cursor);
        }
        cout<<"plate poses="<<changes<<" rootTiles="<<roots<<" visits="<<visits
            <<" selected="<<selected<<" moverTests="<<sphere.traceCount()
            <<" acceptedRetests="<<bill.tests<<" sphereScan="<<scanned
            <<" totalTests="<<bill.tests+sphere.traceCount()<<" retained_B="<<bytes()<<'\n';
        curved::insist(next!=3||!sphere.traceCount(),"offscreen removal retraced the scene");
        return requests;
    }
};
} // namespace residual
