#pragma once
#include "holdout_score.h"
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <span>
#include <string>
#include <utility>

namespace pqhold {
// Inspection only, after scoring. Never change viewport or re-rasterize
// a crop: show the same rounded endpoint pixels that the score uses.
inline void inspect(int first,std::span<const RGB> pair,const char* arm){
    constexpr int W=1920,P=W*1080;
    auto root=std::getenv("PLD_HOLDOUT_CROPS");
    if(!root)return;
    score_detail::require(pair.size()==2*P,"invalid pair");
    const std::filesystem::path dir(root);
    score_detail::require(dir.is_absolute()&&std::filesystem::is_directory(dir),"missing inspection directory");
    const auto [x0,y0]=[&]() -> std::pair<int,int>{
        switch(first){
        case 116:return {696,440};
        case 522:return {360,96};
        case 158:return {1504,432};
        default:throw std::runtime_error("no inspection window for this pair");
        }
    }();
    for(int f=0;f<2;++f){
        const auto dst=dir/(std::to_string(first+f)+"-"+arm+".ppm");
        score_detail::require(!std::filesystem::exists(dst),"occupied crop");
        std::ofstream out(dst,std::ios::binary);
        out<<"P6\n256 144\n255\n";
        for(int y=y0;y<y0+144;++y)for(int x=x0;x<x0+256;++x){
            auto rgb=pqhold::score_detail::p6(pair[P*f+y*W+x]);
            out.write(reinterpret_cast<const char*>(rgb.data()),3);
        }
        out.close();
        score_detail::require(bool(out),"cannot export crop");
    }
}
} // namespace pqhold
