#pragma once
// Post-seal only, after parallax-display.h. Compare revisions at a
// fixed eye/frame, not successive frames. The reference is finite 24mid.
namespace room::refine {
namespace edit_detail {
struct Worst {
    double error=0,predicted=0,actual=0;
    Pixel at{};
    int channel=0;
    void see(Pixel p,int k,double e,double guess,double truth){
        if(std::abs(e)>error)*this={std::abs(e),guess,truth,p,k};
    }
    void print(const char* name)const{
        cout<<" "<<name<<"="<<error;
        if(error)cout<<"@"<<at.first<<","<<at.second<<","<<"RGB"[channel]
                     <<":"<<predicted<<"/"<<actual;
    }
};

struct Prediction {
    int changed=0,falseStable=0,falseChanged=0,reversed=0,wrong=0;
    double sse=0;
    Worst worst,miss,extra,reverse;
    void add(Pixel p,V guess,V truth,V error){
        check(std::isfinite(dot2(guess)+dot2(truth)+dot2(error)),"invalid edit signal");
        const bool a=peak(guess)>0,b=peak(truth)>0;
        changed+=a;falseStable+=!a&&b;falseChanged+=a&&!b;
        wrong+=peak(error)>0;sse+=dot2(error);
        bool opposite=false;
        for(int k=0;k<3;++k){
            auto note=[&](Worst& w){w.see(p,k,error[k],guess[k],truth[k]);};
            note(worst);
            if(!a&&b)note(miss);
            if(a&&!b)note(extra);
            // Count the pixel once; localize only to a reversing channel.
            if((guess[k]<0&&truth[k]>0)||(guess[k]>0&&truth[k]<0)){
                opposite=true;note(reverse);
            }
        }
        reversed+=opposite;
    }
    void print(const string& key,const char* mode,int actualChanged)const{
        check(changed+falseStable==actualChanged+falseChanged,"edit support accounting");
        cout<<"editScore"<<key<<" mode="<<mode<<" n="<<count<<" actualChanged="<<actualChanged
            <<" predictedChanged="<<changed<<" falseStable="<<falseStable<<" falseChanged="<<falseChanged
            <<" reversed="<<reversed<<" wrong="<<wrong<<" sse="<<sse<<" rms="<<sqrt(sse/(3*count));
        // Absolute residual @ x,y,channel : signed prediction / signed truth.
        worst.print("peak");miss.print("missPeak");extra.print("extraPeak");reverse.print("reversePeak");
        cout<<'\n';
    }
};

// Compare worst absolute channel per pixel; SSE still uses all three.
struct Choice {
    int pilot=0,tie=0,hold=0;
    double pilotSSE=0,holdSSE=0;
    void add(V stale,V current){
        double a=peak(stale),b=peak(current);
        pilot+=b<a;tie+=a==b;hold+=b>a;
        pilotSSE+=dot2(current);holdSSE+=dot2(stale);
    }
    int size()const{return pilot+tie+hold;}
    void print(const string& key,const char* group)const{
        cout<<"editChoice"<<key<<" truth="<<group<<" n="<<size()<<" pilotCloser="<<pilot
            <<" tie="<<tie<<" holdCloser="<<hold<<" pilotSSE="<<pilotSSE<<" holdSSE="<<holdSSE<<'\n';
    }
};

struct Panel {
    Prediction delta,hold,switched;
    Choice stable,changed;
    void add(Pixel p,V old8,V old24,V now8,V now24){
        V truth=now24-old24,guess=now8-old8;
        delta.add(p,guess,truth,guess-truth);
        // If the last image on screen was old24, either leave it up
        // or switch to now8. Subtract endpoints directly for both errors.
        hold.add(p,{},truth,old24-now24);
        switched.add(p,now8-old24,truth,now8-now24);
        (peak(truth)>0?changed:stable).add(old24-now24,now8-now24);
    }
    void print(const string& key)const{
        check(stable.size()+changed.size()==count,"incomplete edit panel");
        delta.print(key,"pilotDelta",changed.size());
        hold.print(key,"hold",changed.size());
        switched.print(key,"switch",changed.size());
        stable.print(key,"stable");changed.print(key,"changed");
    }
};

inline void controls(){
    Panel x;
    // Common pilot bias cancels in the edit but not on switching from 24.
    x.add({918,344},{12},{10},{13},{11});
    x.add({918,345},{5},{5},{5},{7}); // missed
    x.add({918,346},{3},{3},{4},{3}); // invented
    x.add({918,347},{7,1},{7,1},{6,3},{8,0}); // two reversals, one pixel
    auto a=quality::make({10.49},{}).bytes,b=quality::make({10.51},{}).bytes;
    x.add({918,348},a,a,b,b); // round before subtraction: one level
    check(x.delta.falseStable==1&&x.delta.falseChanged==1&&x.delta.reversed==1&&
          x.delta.reverse.channel==1&&x.delta.reverse.error==3&&x.delta.wrong==3&&
          x.switched.wrong==4&&x.changed.hold==2&&x.changed.tie==1&&x.changed.pilot==1&&
          x.changed.holdSSE==8&&x.stable.hold==1,
          "edit direction or preview baseline drift");
}
} // namespace edit_detail

inline void editScore(int r,int f,const Pair& old,const Pair& now){
    check((r==1||r==2)&&(f==0||f==1),"wrong edit link or frame");
    for(auto image:{&old.preview,&old.final,&now.preview,&now.final})
        check(image->data.size()==count,"missing sealed edit image");
    edit_detail::controls();
    edit_detail::Panel codes,bytes;
    for(int i=0;i<count;++i){
        // Image::signal rounds each displayed endpoint in double before
        // subtraction. Never use the alternate material's .edit plane.
        auto a=old.preview.signal(i),b=old.final.signal(i);
        auto c=now.preview.signal(i),d=now.final.signal(i);
        codes.add(pixel(i),a.rgb,b.rgb,c.rgb,d.rgb);
        bytes.add(pixel(i),a.bytes,b.bytes,c.bytes,d.bytes);
    }
    const string key=" r="+to_string(r)+" frame="+to_string(200+f);
    codes.print(key+" domain=continuous");
    bytes.print(key+" domain=RGB8");
}
} // namespace room::refine
