#pragma once
#include "stage.h"
#include "palladion/media/process.h"
#include "palladion/media/video.h"
#include <gtest/gtest.h>
#include <filesystem>
#include <sstream>
#include <map>

namespace palladion::sparse {

// The readback sink's FFV1 settings, not a hardware encoder. Use the
// production pipe, cap threads on shared machines, and refuse overwrite.
inline auto encoder(const std::string& path, U w, U h, std::string& error) {
    std::vector<std::string> args{"-nostdin","-v","error","-xerror","-n","-filter_threads","1",
        "-f","rawvideo","-pix_fmt","nv12","-s",std::to_string(w)+"x"+std::to_string(h),"-framerate","25/1"};
    auto tags = media::ffmpegTagArgs();
    args.insert(args.end(),tags.begin(),tags.end());
    args.insert(args.end(),{"-i","pipe:0","-c:v","ffv1","-threads","2","-level","3",
                            "-pix_fmt","yuv420p","-f","matroska"});
    args.insert(args.end(),tags.begin(),tags.end());
    args.push_back(path);
    return media::ChildProcess::start(media::pinnedTool("ffmpeg"),args,&error);
}

// 25 fps gives exact 40ms timestamps in Matroska. Decode after the
// writer has exited. No candidate bytes or hashes enter the oracle.
inline void verify_file(const std::string& path,U w,U h,const std::vector<std::byte>& expected) {
    const auto probe = media::run(media::pinnedTool("ffprobe"),{
        "-v","error","-threads","1","-select_streams","v:0","-count_frames","-show_entries",
        "stream=codec_name,width,height,r_frame_rate,nb_read_frames,pix_fmt,color_range,color_space,"
        "color_transfer,color_primaries,chroma_location,time_base:frame=pts",
        "-of","default=noprint_wrappers=1",path});
    ASSERT_EQ(probe.status,0) << probe.err;
    std::map<std::string,std::string> f;
    std::vector<std::string> pts;
    std::istringstream in(probe.out);
    for (std::string line;std::getline(in,line);) {
        if (line.starts_with("pts=")) pts.push_back(line.substr(4));
        else if (auto pos=line.find('=');pos!=std::string::npos)
            f[line.substr(0,pos)]=line.substr(pos+1);
    }
    EXPECT_EQ(pts,(std::vector<std::string>{"0","40","80","120","160"}));
    EXPECT_EQ(f["time_base"],"1/1000");
    EXPECT_EQ(f["r_frame_rate"],"25/1");
    EXPECT_EQ(f["nb_read_frames"],"5");
    EXPECT_EQ(f["width"],std::to_string(w));
    EXPECT_EQ(f["height"],std::to_string(h));
    EXPECT_EQ(f["codec_name"],"ffv1");
    EXPECT_EQ(f["pix_fmt"],"yuv420p");
    const auto tags = media::kVideoTags;
    EXPECT_EQ(f["color_range"],tags.rangeName);
    EXPECT_EQ(f["color_space"],tags.matrixName);
    EXPECT_EQ(f["color_transfer"],tags.transferName);
    EXPECT_EQ(f["color_primaries"],tags.primariesName);
    EXPECT_EQ(f["chroma_location"],tags.chromaLocationName);
    const auto decoded = media::run(media::pinnedTool("ffmpeg"),{
        "-nostdin","-v","error","-xerror","-filter_threads","1","-threads","1","-i",path,
        "-map","0:v:0","-fps_mode","passthrough","-threads","1","-pix_fmt","nv12","-f","rawvideo","pipe:1"});
    ASSERT_EQ(decoded.status,0) << decoded.err;
    const B frame = B(w)*h*3/2;
    ASSERT_EQ(expected.size(),5*frame);
    ASSERT_EQ(decoded.out.size(),expected.size());
    const auto* actual = reinterpret_cast<const std::byte*>(decoded.out.data());
    for (U i=0;i<5;++i) {
        const auto* begin = expected.data()+i*frame;
        auto diff = std::mismatch(begin,begin+frame,actual+i*frame).first;
        ASSERT_EQ(diff,begin+frame) << "frame=" << i << " first wrong decoded NV12 byte=" << diff-begin;
    }
}
}
