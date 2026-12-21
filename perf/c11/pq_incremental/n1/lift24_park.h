#pragma once
// Private one-viewer-at-a-time trial. Park a completed publication only.
// The empty Viewer retains its own frame and receipt triplet. A cold entry
// is self-contained: absolute preview, absolute labels, and a correction
// from THAT preview, never from an earlier publication or another frame.
#include "lift24_live.h"

namespace pqlift::transit {
class Park {
    using Bytes=d::Bytes;
    using Keys=std::array<d::Hash,3>;
    struct Record {
        U frame=0;
        Keys route{},plain{};
        Bytes pilot,delta,labels;
        size_t capacity()const{return pilot.capacity()+delta.capacity()+labels.capacity();}
        size_t size()const{return pilot.size()+delta.size()+labels.size();}
    } slot;
    size_t peak=0;
    static constexpr size_t sites=1920*1080,rgb=3*sites,words=sizeof(U)*sites;
    static constexpr size_t planes=2*rgb+words,cells=sites/16,limit=96u<<20;
    static_assert(words>=rgb+5*cells);
    static Keys receipts(const Viewer& v){return {v.low.id,v.high.id,v.labelReceipt};}
    static Keys contents(const Viewer& v){
        return {d::blake3(v.low.pixels),d::blake3(v.high.pixels),owners::identity(v.ids)};
    }
    // Adapt already-rounded bytes to the existing exact correction codec
    // by value, not by allocating two planes of widened colours.
    struct Codes {
        d::View data;
        d::RGB operator[](size_t i)const{
            return {double(data[3*i]),double(data[3*i+1]),double(data[3*i+2])};
        }
    };
    struct Costs {
        size_t high=0,raw=0,codec=0,zstd=0;
        void charge(size_t live,size_t work){
            high=std::max(high,live+work);
            require(high<=limit,"park operation cap");
        }
    };
    // Named buffers and major objects, not stack size, allocator internals
    // or RSS. Charge both record objects during handoff, a staging Viewer
    // or control shell and codec bookkeeping. Other slots are caller-owned.
    static constexpr size_t fixed=sizeof(Record)+sizeof(Viewer)+sizeof(Keys)+sizeof(Costs)+
                                  sizeof(d::Bill)+sizeof(c::Stats)+2*sizeof(Bytes)+2*sizeof(Codes);
    static constexpr size_t directory=cells*sizeof(std::uint16_t)+sizeof(c::Octet<Byte>);
    static void admit(size_t held,size_t staged){
        // Largest packet is absolute owners. Include a temporary raw
        // plane, a worst-case encoding AND compacted entry, or the
        // reconstructed viewer and its largest decode scratch.
        require(held+fixed+staged+words+84+ZSTD_compressBound(words)+directory+
                c::codecReserve<=limit,"park admission");
    }

    // pack reserves the Zstd bound. Keep only a right-sized copy, and
    // bill both capacities during the copy, after the encoder is gone.
    static void save(Bytes& dst,d::Layout layout,Byte tag,d::Kind kind,const d::Hash& key,
                     const Bytes& raw,bool borrowed,size_t live,Costs& cost){
        d::Bill bill;
        const auto wire=d::pack(layout,tag,kind,key,raw,bill);
        cost.raw+=raw.size();
        cost.zstd+=!raw.empty();
        cost.codec=std::max(cost.codec,bill.enc);
        const auto source=borrowed?0:raw.capacity();
        cost.charge(live,source+wire.capacity()+bill.enc);
        Bytes compact(wire.begin(),wire.end());
        cost.charge(live,source+wire.capacity()+compact.capacity());
        dst.swap(compact);
    }
    struct WrongRoute:std::runtime_error {
        WrongRoute():std::runtime_error("wrong parked frame or receipts"){}
    };
    // Use the real restore entry on empty shells. Each rejection must
    // occur at the routing check, before any plane allocation or decode.
    void controls(const Viewer& original){
        const auto held=bytes();
        for(int fault=0;fault<4;++fault){
            Viewer other(original.layout.frame^U(fault==0));
            other.low.id=original.low.id;
            other.high.id=original.high.id;
            other.labelReceipt=original.labelReceipt;
            if(fault==1)other.low.id.bytes[0]^=1;
            if(fault==2)other.high.id.bytes[0]^=1;
            if(fault==3)other.labelReceipt.bytes[0]^=1;
            const auto before=receipts(other);
            try{
                restore(other);
                throw std::logic_error("misrouted parked viewer accepted");
            }catch(const WrongRoute&){}
            require(parked() && bytes()==held && other.bytes()==sizeof(Viewer) &&
                    receipts(other)==before && !other.low.done && !other.high.done,
                    "park refusal mutated state");
        }
        std::cout<<"liftParkControls frame="<<original.layout.frame
                 <<" wrong_frame=1 stale_low=1 stale_high=1 stale_labels=1"
                 <<" decoded_B=0 attempts=4 shell_B="<<sizeof(Viewer)<<'\n';
    }

public:
    Park()=default;
    Park(const Park&)=delete;
    Park& operator=(const Park&)=delete;
    bool parked()const{return !slot.pilot.empty();}
    size_t bytes()const{return sizeof(*this)+slot.capacity();}
    // Last successful operation, inclusive of this Park and Viewer only.
    size_t peakBytes()const{return peak;}

    void park(Viewer& v){
        require(!parked() && !v.low.done && !v.high.done &&
                v.low.pixels.size()==rgb && v.high.pixels.size()==rgb && v.ids.size()==sites &&
                !v.low.id.is_zero() && !v.high.id.is_zero() && !v.labelReceipt.is_zero(),
                "missing or already parked viewer");
        const size_t held=bytes()+v.bytes();
        admit(held,planes+5*cells+3*84);
        Record next;
        next.frame=v.layout.frame;
        next.route=receipts(v);
        next.plain=contents(v);
        Costs cost;
        const auto live=[&]{return held+fixed+next.capacity();};
        save(next.pilot,v.layout,1,d::Pilot,{},v.low.pixels,true,live(),cost);
        c::Stats stats;
        {
            const auto raw=c::encode<Byte>(v.layout,Codes{v.low.pixels},Codes{v.high.pixels},false,stats);
            cost.charge(live(),stats.assemble);
            save(next.delta,v.layout,1,d::Delta,d::tail(next.pilot),raw,false,live(),cost);
        }
        {
            Bytes raw(words);
            std::memcpy(raw.data(),v.ids.data(),words);
            save(next.labels,v.layout,6,d::Delta,v.labelReceipt,raw,false,live(),cost);
        }
        static_assert(std::is_nothrow_move_assignable_v<Record>);
        slot=std::move(next);
        controls(v);
        // Release every decoded allocation; keep the three live receipts
        // unchanged. Local cold packet tails are NOT live receipts.
        Bytes().swap(v.low.pixels);
        Bytes().swap(v.high.pixels);
        std::vector<U>().swap(v.ids);
        peak=cost.high;
        std::cout<<"liftPark frame="<<slot.frame<<" sites="<<sites<<" compared="<<sites
                 <<" cells="<<stats.cells<<" changed="<<stats.changed
                 <<" compare_read_B="<<2*rgb<<" changed_read_B="<<6*stats.changed
                 <<" label_copy_B="<<words<<" plain_hash_B="<<planes
                 <<" encode_calls=3 zstd_attempts="<<cost.zstd<<" encode_raw_B="<<cost.raw
                 <<" encoder_peak_B="<<cost.codec<<" correction_assembly_B="<<stats.assemble
                 <<" packet_hash_B="<<slot.size()-3*d::digestBytes
                 <<" pilot_B="<<slot.pilot.size()<<" correction_B="<<slot.delta.size()
                 <<" labels_B="<<slot.labels.size()<<" compact_copy_B="<<slot.size()
                 <<" input_B="<<held<<" park_B="<<bytes()<<" viewer_B="<<v.bytes()
                 <<" retained_B="<<bytes()+v.bytes()<<" fixed_B="<<fixed
                 <<" extra_peak_B="<<peak-held<<" phase_peak_B="<<peak<<'\n';
    }

    void restore(Viewer& v){decode(v,true);}

    void inspect(Viewer& v,const auto& present){
        decode(v,false);
        present();
        Bytes().swap(v.low.pixels);
        Bytes().swap(v.high.pixels);
        std::vector<U>().swap(v.ids);
    }

private:
    void decode(Viewer& v,bool consume){
        require(parked() && v.low.pixels.empty() && v.high.pixels.empty() && v.ids.empty() &&
                !v.low.done && !v.high.done,"missing parked slot or occupied viewer");
        if(slot.frame!=v.layout.frame || slot.route!=receipts(v))throw WrongRoute{};
        const size_t held=bytes()+v.bytes();
        admit(held,planes);
        Costs cost;
        // Nothing in v or slot changes until all three decoded planes
        // match their original byte hashes. No second decoded donor.
        Viewer out(v.layout.frame);
        const auto live=[&]{return held+fixed+out.bytes()-sizeof(Viewer);};
        {
            d::Bill bill;
            const auto raw=d::unpack(v.layout,6,d::Delta,v.labelReceipt,slot.labels,bill);
            require(raw.size()==words,"parked owner extent");
            cost.zstd+=bill.dec!=0;
            cost.codec=bill.dec;
            cost.charge(live(),raw.capacity()+bill.dec);
            out.ids.resize(sites);
            std::memcpy(out.ids.data(),raw.data(),words);
            cost.charge(live(),raw.capacity());
        }
        {
            d::Bill bill;
            out.low.pixels=d::unpack(v.layout,1,d::Pilot,{},slot.pilot,bill);
            cost.zstd+=bill.dec!=0;
            cost.codec=std::max(cost.codec,bill.dec);
            cost.charge(live(),bill.dec);
        }
        out.high.pixels=out.low.pixels;
        out.high.id=d::tail(slot.pilot);
        d::Bill bill;
        const auto changed=c::install<Byte>(v.layout,out.high,slot.delta,bill);
        cost.zstd+=bill.dec!=0;
        cost.codec=std::max(cost.codec,bill.dec);
        // install releases the codec before expanding its cell masks.
        const size_t rawCapacity=bill.receive-slot.delta.capacity()-bill.dec;
        cost.charge(live(),rawCapacity+std::max(bill.dec,changed?directory:size_t(0)));
        auto length=d::View(slot.delta).subspan(16,4);
        const size_t correction=d::take(length,4);
        require(contents(out)==slot.plain,"parked viewer byte mismatch");

        const auto payload=slot.size();
        v.low.pixels.swap(out.low.pixels);
        v.high.pixels.swap(out.high.pixels);
        v.ids.swap(out.ids);
        if(consume)slot=Record{};
        peak=cost.high;
        std::cout<<"liftRestore frame="<<v.layout.frame<<" consume="<<consume<<" sites="<<sites
                 <<" read_B="<<payload<<" packet_hash_B="<<payload-3*d::digestBytes
                 <<" decode_calls=3 zstd_decodes="<<cost.zstd<<" decoded_B="<<words+rgb+correction
                 <<" decoder_peak_B="<<cost.codec<<" label_copy_B="<<words
                 <<" pilot_copy_B="<<rgb<<" changed="<<changed<<" patch_read_B="<<3*changed
                 <<" patch_write_B="<<3*changed<<" patch_directory_B="<<(changed?directory:0)
                 <<" plain_hash_B="<<planes<<" input_B="<<held
                 <<" park_B="<<bytes()<<" viewer_B="<<v.bytes()<<" retained_B="<<bytes()+v.bytes()
                 <<" fixed_B="<<fixed<<" extra_peak_B="<<peak-held<<" phase_peak_B="<<peak<<'\n';
    }
};
} // namespace pqlift::transit
