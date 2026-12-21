// Included inside the private driver, with the same clocks, SDK-facing
// helper, sparse walk and post-publication dense comparator as pq-skip.
struct Published {
    std::array<Output,2> frames;
    bool alias=false;
    const Output& operator[](int f)const{return frames[alias?0:f];}
};

Published publish(const ir::Container& package,int first,int fps,int duration){
    ir::Diagnostics diag;
    auto e=eval::SceneEvaluator::create(package,diag);
    need(e&&!diag.has_errors()&&e->duration()==duration&&e->grid().num()==fps*e->grid().den(),
         "wrong grid");
    for(int f=first;f<=first+2;++f)
        need(e->grid().frame_start(f)==Tick(f)*(eval::kFlicksPerSecond/fps),"frame bounds");

    // Keep the source buffers alive while the selected bridge borrows
    // their steps. A run crosses groups, but never changes the sampling
    // weight of an endpoint. Slot zero of each row is the opening.
    std::array<std::vector<uint8_t>,4> sources;
    std::array<std::array<size_t,17>,2> id{};
    std::array<size_t,2> stored{};
    std::vector<const schema::OverlayStep*> events;
    events.reserve(34);
    const schema::FrameSnapshot* anchor=nullptr;
    pqevent::Proof proof;
    Published out;
    size_t sourceBytes=0,accepted=0;
    Background bg{};
    for(int f=0;f<2;++f)for(int role=0;role<2;++role){
        auto& bytesIn=sources[2*f+role];
        bytesIn=realization(*e,first+f,!role);
        sourceBytes+=bytesIn.capacity();
        const auto* s=flatbuffers::GetRoot<schema::FrameSnapshot>(bytesIn.data());
        auto any=[](auto v){return v&&v->size();};
        need(!any(s->tier1()->draws())&&!any(s->tier1()->cards()),"unexpected Tier 1");
        auto& record=out.frames[f];
        const auto view=ir::canonical_hash(*s->view()),tier=ir::canonical_hash(*s->tier1());
        if(!anchor){
            anchor=s;
            record.view=view;record.tier=tier;
            const auto& c=*s->view()->background();
            bg={c.x(),c.y(),c.z()};
        }
        need(out.frames[0].view==view&&out.frames[0].tier==tier&&
             proof.fixed(anchor->view()->frame_size(),s->view()->frame_size())&&
             proof.fixed(anchor->view()->background(),s->view()->background()),"event binding changed");
        record.view=view;record.tier=tier;
        (role?record.display:record.opening)=ir::blake3(bytesIn);
        const auto* steps=s->overlay()->steps();
        need(steps->size()==1||(role&&steps->size()==16),"invalid event extent");
        if(role)stored[f]=steps->size();
        for(U j=0;j<steps->size();++j){
            auto step=steps->Get(j);
            if(events.empty()||!proof.same(*events.back(),*step))events.push_back(step);
            else ++accepted;
            id[f][role+j]=events.size()-1;
        }
        if(role&&steps->size()==1)std::fill(id[f].begin()+2,id[f].end(),id[f][1]);
    }
    need(events.size()+accepted==2+stored[0]+stored[1],"event count");
    out.alias=events.size()==1&&sources[0]==sources[2]&&sources[1]==sources[3];
    std::cout<<"eventPlan logical=34 sdk_collapsed="<<32-stored[0]-stored[1]
             <<" pairs="<<proof.pairs<<" repeated="<<accepted<<" unique_runs="<<events.size()
             <<" ordinal_tests="<<proof.ordinals<<" field_B="<<proof.fields
             <<" vector_B="<<proof.vectors<<" source_B="<<sourceBytes<<" alias="<<out.alias
             <<" alias_test_B="<<(events.size()==1?sourceBytes:0)
             <<" index_B="<<bytes(events)+sizeof(id)+sizeof(stored)<<'\n';

    size_t fetch=0,expanded=0,draws=0;
    t::OverlayLists lists;
    t::event_lists(events,*anchor,W,H,[&](const schema::Hash256& h){
        ir::Hash key;
        std::memcpy(key.bytes.data(),h.bytes()->data(),32);
        auto value=e->resource(key).value();
        fetch+=value.size();
        return value;
    },t::kFlattenTolerance,lists);
    need(lists.steps.size()==events.size(),"missing representative list");
    for(const auto& list:lists.steps)draws+=list.draws.size();
    expanded+=draws*sizeof(t::Draw);
    for(const auto& path:lists.paths)
        expanded+=path.points().size()*sizeof(curve::Point)+path.verbs().size()*sizeof(curve::Verb);

    t::ThreadPool pool{1};
    t::StripBuilder builder(pool);
    std::array<t::StripBuffer,2> pages;
    size_t builds=0,segments=0,commands=0,peakPair=0;
    auto program=[&](size_t event)->const t::StripBuffer&{
        need(event==builds||event+1==builds,"lost or reordered event");
        auto& page=pages[event%2];
        if(event==builds){
            builder.build(lists.steps.at(event),{},page);
            ++builds;segments+=page.stats.segments;commands+=page.commands.size()/2;
            peakPair=std::max(peakPair,footprint(pages[0])+footprint(pages[1]));
        }
        return page;
    };

    pqskip::HalfLight table;
    for(int f=0;f<(out.alias?1:2);++f){
        auto& result=out.frames[f];
        Opening opening;
        opening.gather(program(id[f][0]));
        result.owners=std::move(opening.owners);
        need(result.owners.size()==P,"wrong opening extent");
        // A shared boundary strip does not carry shutter state. Seed a
        // fresh stream at j=0, including after the previous frame's hold.
        Walk walk(bg,W,H,table);
        const t::StripBuffer* prior=nullptr;
        for(int j=0;j<16;++j){
            if(j&&id[f][1+j]==id[f][j])continue;
            const auto& current=program(id[f][1+j]);
            walk.step(prior,current,j);
            prior=&current;
        }
        result.codes.resize(P);
        walk.stream.finish(result.codes);
        std::cout<<"eventFrame frame="<<first+f<<" opening_run="<<id[f][0]
                 <<" opening_commands="<<opening.commands<<" visited="<<opening.visited
                 <<" claimed="<<opening.wins<<" claimedZero="<<opening.nil
                 <<" displayStart="<<id[f][1]<<" displayEnd="<<id[f][16]<<'\n';
        walk.report(first+f,stored[f]);
    }
    need(builds==events.size(),"unbuilt run");
    for(int f=0;f<2;++f)
        std::cout<<"eventPublish frame="<<first+f<<" opening="<<out[f].opening.hex()
                 <<" display="<<out[f].display.hex()<<" RGB="<<hash(out[f].codes).hex()
                 <<" owners="<<hash(out[f].owners).hex()<<" alias="<<(f&&out.alias)<<'\n';
    table.report();
    std::cout<<"eventSource builds="<<builds<<" draws="<<draws<<" fetched_B="<<fetch
             <<" expanded_B="<<expanded<<" segments="<<segments<<" commands="<<commands
             <<" peak_pair_B="<<peakPair<<" shared_light_B="<<table.bytes()<<std::endl;
    return out;
}
