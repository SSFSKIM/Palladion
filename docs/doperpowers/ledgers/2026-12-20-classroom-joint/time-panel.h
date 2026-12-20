#pragma once
// Private CPU consumer, after time-camera.h and beam_time.h.
// Independent of the production emitter, retains direct input bits.
namespace room::sweep {
constexpr int width=16,height=90,count=width*height;
inline Pixel pixel(int i){return {918+i/height,344+i%height};}
inline joint::Input read(const pqbeam::Record& r){
    auto h=[&](int k){return double(std::bit_cast<_Float16>(r.raw[k]));};
    return {{{h(0),h(1),h(2)},h(3),{h(4),h(5),h(6),h(7)}},{0,0,-1},0,false};
}
inline boundary::Edges edges(const pqbeam::Record& r){
    boundary::Edges out;
    out.reserve(r.edges.size());
    for(auto e:r.edges)out.push_back({{e.a.x,e.a.y},{e.b.x,e.b.y},e.weight});
    return out;
}
inline void admit(const World& w,const pqbeam::time::Reader& src){
    auto start=src.tick(0,0);
    check(start==200*duration,"wrong start of panel");
    for(int f=0;f<2;++f)for(int j=0;j<128;++j){
        auto t=src.tick(f,j);
        check(t==(200+f)*duration+j*(duration/128)&&src.index(f,t)==j,"wrong SDK time");
        check(shift(t,start)==-6.+(128*f+j)*3./64,"wrong shift or phase");
    }
    check(pixel(0)==Pixel{918,344}&&pixel(89)==Pixel{918,433}&&pixel(90)==Pixel{919,344}&&
          pixel(count-1)==Pixel{933,433},"panel order");
    for(int f=0;f<2;++f)
        for(int j:{0,11,127})admitAt(w,src.tick(f,j),start);
    std::cout<<"sweepClock sites="<<count<<" ticks=256 first="<<start<<" last="<<src.tick(1,127)
             <<" packetDecodedBytes="<<src.bytes()<<" firstDx="<<shift(start,start)
             <<" lastDx="<<shift(src.tick(1,127),start)<<std::endl;
}
} // namespace room::sweep
