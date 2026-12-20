#pragma once
// Finite differences of displayed RGB (continuous sRGB codes, bytes
// rounded BEFORE differencing) and Rec.709 display-linear luminance.
// Input is a complete fixed crop in sorted (x,y) order.
namespace room::quality {
constexpr int left=896,top=344,width=180,height=90,count=width*height;
inline Pixel pixel(int i){return {left+i/height,top+i%height};}
struct Signal {
    V rgb{},bytes{};
    double y=0;
    Signal operator-(const Signal& b)const{return {rgb-b.rgb,bytes-b.bytes,y-b.y};}
};
inline Signal make(V codes,V linear){
    return {codes,motion_detail::rounded(codes),dot(linear,{.2126,.7152,.0722})};
}
using Field=std::vector<Signal>;
inline Field delta(const Field& a,const Field& b){
    check(a.size()==count&&b.size()==count,"incomplete quality pair");
    Field d(count);
    for(int i=0;i<count;++i)d[i]=a[i]-b[i];
    return d;
}
struct Score {
    long n=0,any=0,over=0;
    double sse=0,sseY=0,peakY=0,sseByte=0,signedPeak=0,signedByte=0;
    Pixel at{},atByte{};
    int channel=0,channelByte=0;
    void add(Pixel p,Signal d){
        check(std::isfinite(dot2(d.rgb)+dot2(d.bytes)+d.y*d.y),"invalid quality signal");
        sse+=dot2(d.rgb);sseByte+=dot2(d.bytes);sseY+=d.y*d.y;
        peakY=std::max(peakY,std::abs(d.y));
        ++n;any+=peak(d.bytes)>0;over+=peak(d.bytes)>1;
        for(int k=0;k<3;++k){
            if(std::abs(d.rgb[k])>std::abs(signedPeak)){at=p;channel=k;signedPeak=d.rgb[k];}
            if(std::abs(d.bytes[k])>std::abs(signedByte)){atByte=p;channelByte=k;signedByte=d.bytes[k];}
        }
    }
    void print(const std::string& label)const{
        std::cout<<"qualityScore "<<label<<" n="<<n;
        if(n)std::cout<<" sse="<<sse<<" rms="<<std::sqrt(sse/(3*n))
            <<" peak="<<std::abs(signedPeak)<<" signed="<<signedPeak
            <<" at="<<at.first<<","<<at.second<<","<<"RGB"[channel]
            <<" different="<<any<<" over1="<<over<<" rmsByte="<<std::sqrt(sseByte/(3*n))
            <<" signedByte="<<signedByte<<" atByte="<<atByte.first<<","<<atByte.second
            <<","<<"RGB"[channelByte]<<" rmsY="<<std::sqrt(sseY/n)<<" peakY="<<peakY;
        std::cout<<'\n';
    }
};
struct Scores {
    Score value,dx,dy;
    void print(const std::string& label)const{
        value.print(label+" value");dx.print(label+" dx");dy.print(label+" dy");
    }
};
template<class Active>
inline Scores score(const Field& field,Active include){
    check(field.size()==count,"wrong quality field");
    Scores m;
    for(int i=0;i<count;++i){
        const auto p=pixel(i);
        auto use=include(i);
        if(use)m.value.add(p,field[i]);
        // The pair is active if either endpoint qualifies. Never
        // difference across a column wrap or outside the image.
        if(i+height<count&&(use||include(i+height)))
            m.dx.add(p,field[i+height]-field[i]);
        if(i%height+1<height&&(use||include(i+1)))
            m.dy.add(p,field[i+1]-field[i]);
    }
    return m;
}
inline void report(const std::string& label,const Field& field){
    auto m=score(field,[](int){return true;});
    check(m.value.n==count&&m.dx.n==count-height&&m.dy.n==count-width,"invalid pair population");
    m.print(label);
}
inline void scoreControls(){
    // A constant residual disappears after differencing. A jump across
    // the column boundary must contribute to x, never to y. Rounding
    // the residual itself instead of its endpoints would lose a byte.
    auto one=make({10.51,30,40},{1,0,0})-make({10.49,30,40},{});
    check(one.bytes.x==1&&one.rgb.x<.03&&one.y==.2126,"endpoint rounding");
    Field field(count,one);
    for(int i=0;i<height;++i)field[i]={};
    auto m=score(field,[](int){return true;});
    check(m.dx.n==16110&&m.dy.n==16020&&m.dy.sse==0&&m.dx.any==90&&
          m.dx.at==Pixel{896,344}&&m.dx.signedByte==1,"neighbor layout or sign");
    auto corner=score(field,[](int i){return i==height-1;});
    check(corner.dx.n==1&&corner.dy.n==1&&corner.dx.any==1&&corner.dy.any==0,
          "boundary incidence or crop padding");
}
} // namespace room::quality
