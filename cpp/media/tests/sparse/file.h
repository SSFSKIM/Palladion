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
inline auto encoder(const std::string& path, U w, U h, std::string& error,U fps=25,
                    U framesPerPart=0,U parts=1,bool rgb=false,bool atlas=false) {
    std::vector<std::string> args{"-nostdin","-v","error","-xerror","-n","-filter_threads","1",
        "-f","rawvideo","-pix_fmt",rgb?"rgba":"nv12","-s",std::to_string(w)+"x"+std::to_string(h),"-framerate",std::to_string(fps)+"/1"};
    auto tags = media::ffmpegTagArgs();
    if (rgb) tags.resize(4); // The daemon's RGB contract: primaries and transfer only.
    args.insert(args.end(),tags.begin(),tags.end());
    args.insert(args.end(),{"-i","pipe:0","-c:v","ffv1","-threads","2","-level","3",
                            "-pix_fmt",rgb?"bgra":"yuv420p"});
    if (atlas) args.insert(args.end(),{"-slices","100","-slicecrc","1"});
    if (parts>1) {
        // Only inside a newly created private directory: -n alone does not
        // guard the segment muxer's individual outputs. Reset the codec at
        // every cut so each part can be the start of a new file.
        std::string boundaries;
        for (U i=1;i<parts;++i) {
            if (i!=1) boundaries+=',';
            boundaries+=std::to_string(i*framesPerPart);
        }
        args.insert(args.end(),{"-g",std::to_string(framesPerPart),"-f","segment",
                                "-segment_format","matroska","-segment_frames",boundaries,
                                "-reset_timestamps","1"});
    } else {
        args.insert(args.end(),{"-f","matroska"});
    }
    args.insert(args.end(),tags.begin(),tags.end());
    args.push_back(path);
    return media::ChildProcess::start(media::pinnedTool("ffmpeg"),args,&error);
}

// Matroska timestamps round to the nearest millisecond at these rates.
inline void verify_info(const std::string& path,U w,U h,U fps,U count,bool rgb=false) {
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
    ASSERT_EQ(pts.size(),count);
    for (U i=0;i<count;++i) EXPECT_EQ(pts[i],std::to_string((1000*i+fps/2)/fps)) << i;
    EXPECT_EQ(f["time_base"],"1/1000");
    EXPECT_EQ(f["r_frame_rate"],std::to_string(fps)+"/1");
    EXPECT_EQ(f["nb_read_frames"],std::to_string(count));
    EXPECT_EQ(f["width"],std::to_string(w));
    EXPECT_EQ(f["height"],std::to_string(h));
    EXPECT_EQ(f["codec_name"],"ffv1");
    EXPECT_EQ(f["pix_fmt"],rgb?"bgra":"yuv420p");
    const auto tags = media::kVideoTags;
    if (!rgb) {
        EXPECT_EQ(f["color_range"],tags.rangeName);
        EXPECT_EQ(f["color_space"],tags.matrixName);
        EXPECT_EQ(f["chroma_location"],tags.chromaLocationName);
    }
    EXPECT_EQ(f["color_transfer"],tags.transferName);
    EXPECT_EQ(f["color_primaries"],tags.primariesName);
}

inline void verify_file(const std::string& path,U w,U h,const std::vector<std::byte>& expected) {
    ASSERT_NO_FATAL_FAILURE(verify_info(path,w,h,25,5));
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
