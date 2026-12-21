#pragma once
// Fixed shutter schedule, static camera trajectory and lighting.
// Only draw 5 translates. Discard the entire plate on other changes.
// Face ordinals refer to the frozen BVH order, not candidate-list ranks.
#ifdef PLATE_ARCHIVE
#include "archive.h"
#endif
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
    vector<uint16_t> slot;
#ifdef PLATE_ARCHIVE
    HitArchive archive;
    static vector<Camera> cameras(const World& world,int frame,int variant){
        vector<Camera> out;
        for(int j=0;j<8;++j)out.push_back(moved(world,frame,variant,j));
        return out;
    }
#endif
    size_t bytes()const{
        size_t n=sizeof(*this)+slot.capacity()*sizeof(uint16_t);
        for(auto group:{&still,&end,&moving})
            for(const auto& v:*group)n+=v.capacity()*sizeof(Word);
#ifdef PLATE_ARCHIVE
        n+=archive.allocated();
#endif
        return n;
    }
    void record(int j,const Tile::Bundle& row){
        auto& list=still[j];
        for(int k=0;k<4;++k)for(const auto& h:row.hits[k]){
            if(h.draw==5)continue;
            curved::insist(h.draw>=1&&h.draw<=13&&h.at>=0&&h.at<(1<<24),
                           "static reference domain");
            list.push_back((Word(k)<<28)|(Word(h.draw)<<24)|Word(h.at));
        }
        curved::insist(list.size()<=UINT32_MAX,"plate index overflow");
        end[j].push_back(Word(list.size()));
    }
    void reportCold(long tests)const{
        long refs=0,balls=0,offsets=0;
        for(int j=0;j<8;++j){
            refs+=still[j].size();balls+=moving[j].size();offsets+=end[j].size();
        }
        curved::insist(!lazy||!refs,"cached static faces outside edit demand");
        cout<<"plateCold lazy="<<lazy<<" tests="<<tests<<" static="<<refs<<" sphere="<<balls
            <<" payload_B="<<(refs+balls+offsets)*sizeof(Word)
            <<" retained_B="<<bytes()<<'\n';
    }
    // Both alternatives consume the same unsorted stream, before shading.
    void cold(const World& world,int frame,Picture& film,Plate& other){
        curved::insist(!lazy&&other.lazy,"plate comparison arms");
        Tile tile;
#ifdef PLATE_ARCHIVE
        const auto views=cameras(world,frame,0);
        archive.blocks.reserve(tiles);
        size_t scratch=0;
        for(int t=0;t<tiles;++t){
            const Dirty request{{8*(t%columns+width*(t/columns)),~uint64_t{0}}};
            size_t allocated=0;
            for(int j=0;j<8;++j){
                const auto& c=views[j];
                still[j].clear();end[j].clear();
                end[j].push_back(0);
                tile.fixed<true>(c,[&](Pixel p,auto& row){
                    const int r=rank(p);
                    for(int k=0;k<4;++k)for(const auto& h:row.hits[k])if(h.draw==5){
                        moving[j].push_back(ball(r,k,h));
                        other.moving[j].push_back(ball(r,k,h));
                    }
                    record(j,row);
                    film[site(p)].consume(c,j,row);
                },&request);
                allocated+=(still[j].capacity()+end[j].capacity())*sizeof(Word);
            }
            scratch=max(scratch,allocated);
            archive.seal(still,end);
        }
        for(int j=0;j<8;++j){
            vector<Word>().swap(still[j]);vector<Word>().swap(end[j]);
        }
        cout<<"archiveCold tests="<<tile.traceCount()<<" blocks="<<archive.blocks.size()
            <<" version="<<ZSTD_versionString()<<" raw_B="<<archive.rawBytes
            <<" plainZstd_B="<<archive.vanilla<<" codedZstd_B="<<archive.compressed
            <<" lists_B="<<scratch<<" buffers_B="<<archive.peak
            <<" retained_B="<<bytes()<<'\n';
        other.reportCold(tile.traceCount());
#else
        for(int j=0;j<8;++j){
            const Camera c=moved(world,frame,0,j);
            end[j].reserve(siteCount+1);
            end[j].push_back(0);
            still[j].reserve(6*siteCount);
            tile.fixed<true>(c,[&](Pixel p,auto& row){
                const int r=rank(p);
                curved::insist(r==int(end[j].size())-1,"plate site order");
                for(int k=0;k<4;++k)for(const auto& h:row.hits[k])if(h.draw==5){
                    moving[j].push_back(ball(r,k,h));
                    other.moving[j].push_back(ball(r,k,h));
                }
                record(j,row);
                film[site(p)].consume(c,j,row);
            });
            curved::insist(end[j].size()==siteCount+1,"plate coverage");
        }
        reportCold(tile.traceCount());other.reportCold(tile.traceCount());
#endif
#ifdef PLATE_ARCHIVE
        for(int j=0;j<8;++j)
            curved::insist(!still[j].capacity()&&!end[j].capacity(),"eager plate still resident");
#endif
    }
    // Allocate a site number on first actual raw contact, not for
    // everything within the conservative old/new box. All poses use
    // the same append order. The remaining twelve draws do not move
    // between revisions but their shutter trajectories are distinct.
    long discover(const World& world,int frame,const Dirty& requests,long& count){
        if(!lazy||requests.empty())return 0;
        if(slot.empty())slot.resize(siteCount);
        Dirty needed;
        int n=int(end[0].size());
        if(!n)n=1;
        for(auto item:requests){
            uint64_t fresh=0;
            for(auto bits=item.bits;bits;bits&=bits-1){
                const int k=std::countr_zero(bits);
                auto& at=slot.at(item.tile+k%8+width*(k/8));
                if(at)continue;
                curved::insist(n<=65535,"plate slot domain");
                at=uint16_t(n++);++count;
                fresh|=uint64_t{1}<<k;
            }
            if(fresh)needed.push_back({item.tile,fresh});
        }
        if(needed.empty())return 0;
        Tile background;
        for(int j=0;j<8;++j){
            Camera c(world,width,frame+j/15.);
            c.poses.erase(c.poses.begin()+4);
            if(end[j].empty())end[j].push_back(0);
            background.fixed<true>(c,[&](Pixel p,auto& row){
                curved::insist(slot.at(site(p))==end[j].size(),"plate fill order");
                record(j,row);
            },&needed);
            curved::insist(end[j].size()==size_t(n),"plate fill count");
        }
        return background.traceCount();
    }
    // Store the complete raw intersection stream, including hidden and
    // repeated hits. Sorting or truncating each half before insertion
    // can change the representative retained by orderHits.
    void replay(const Camera& c,Pixel p,int j,const vector<Word>& list,
                       const auto& stops,const vector<Word>& balls,
                       size_t& cursor,Tile::Bundle& row,TraceBill& bill,FilmRun& out,int packed=-1){
        const int r=rank(p);
        while(cursor<balls.size()&&int(balls[cursor]>>16)<r)++cursor;
        const int i=packed>=0?packed:lazy?int(slot.at(site(p)))-1:r;
        Word pos=stops.at(i),limit=stops.at(i+1);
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
        long added=0;
        const long fill=discover(world,frame,requests,added);
        TraceBill bill;
        Tile::Bundle row{};
#ifdef PLATE_ARCHIVE
        if(!lazy){
            HitArchive::Scratch scratch;
            array<size_t,8> cursor{};
            size_t decoded=0,loaded=0;
            const auto views=cameras(world,frame,next);
            for(auto item:requests){
                const int x=item.tile%width,y=item.tile/width;
                const int t=y/8*columns+x/8;
                archive.read(t,scratch);
                loaded+=archive.blocks[t].size();
                decoded+=scratch.data.size();
                for(int j=0;j<8;++j)for(auto bits=item.bits;bits;bits&=bits-1){
                    const int k=std::countr_zero(bits);
                    Pixel p{x+k%8,y+k/8};
                    replay(views[j],p,j,scratch.hits,scratch.stop,moving[j],cursor[j],row,
                           bill,film.at(site(p)),64*j+k);
                }
            }
            for(auto n:cursor)scanned+=long(n);
            cout<<"archive blocks="<<requests.size()<<" loaded_B="<<loaded
                <<" decoded_B="<<decoded<<" scratch_B="<<scratch.bytes()<<'\n';
        }else
#endif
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
        cout<<"plate lazy="<<lazy<<" added="<<added<<" fillTests="<<fill<<" poses="<<changes<<" rootTiles="<<roots<<" visits="<<visits
            <<" selected="<<selected<<" moverTests="<<sphere.traceCount()
            <<" acceptedRetests="<<bill.tests<<" sphereScan="<<scanned
            <<" totalTests="<<fill+bill.tests+sphere.traceCount()<<" retained_B="<<bytes()<<'\n';
        // A first reveal may need static hits at a site previously
        // touched only by an unchanged shutter pose. Offscreen draws
        // require no mover traversal, even in that case.
        curved::insist(next!=3||!sphere.traceCount(),"offscreen sphere traversed");
        curved::insist(!fill||(lazy&&added),"retraced resident background");
        return requests;
    }
};
} // namespace residual
