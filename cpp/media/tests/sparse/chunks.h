#pragma once
#include "file.h"

#include <array>
#include <fstream>

namespace palladion::sparse {
// These are fixed cuts for the five-position fixture, not an automatic
// boundary picker. Each part comes from a separate FFV1 process.
constexpr std::array<U,4> cuts{0,2,4,5};
using Parts = std::array<std::string,cuts.size()-1>;

// Hash compressed video packets, not the container (timestamps and mux
// headers can change). The first frame of every chunk must be a keyframe.
inline void packets(const std::string& path, U count, std::vector<std::string>& out) {
    const auto probe = media::run(media::pinnedTool("ffprobe"),{
        "-v","error","-select_streams","v:0","-show_packets","-show_data_hash","sha256",
        "-show_entries","packet=flags,data_hash","-of","csv=p=0",path});
    ASSERT_EQ(probe.status,0) << probe.err;
    std::istringstream lines(probe.out);
    const size_t start = out.size();
    for (std::string line; std::getline(lines,line);) {
        if (out.size()==start) ASSERT_TRUE(line.starts_with("K")) << line;
        auto pos = line.find("SHA256:");
        ASSERT_NE(pos,std::string::npos) << line;
        auto hash = line.substr(pos+7);
        ASSERT_EQ(hash.size(),64u);
        out.push_back(hash);
    }
    ASSERT_EQ(out.size()-start,count);
}

inline void assemble(const std::filesystem::path& root, std::span<const std::string> parts,
                     const std::string& name, std::span<const U> edges=cuts) {
    ASSERT_EQ(edges.size(),parts.size()+1);
    ASSERT_EQ(edges.front(),0u);
    const auto list = root/(name+".ffconcat");
    ASSERT_FALSE(std::filesystem::exists(list));
    std::ofstream manifest(list);
    ASSERT_TRUE(manifest);
    manifest << "ffconcat version 1.0\n";
    std::vector<std::string> source, output;
    for (U j=0;j<parts.size();++j) {
        ASSERT_NO_FATAL_FAILURE(packets((root/parts[j]).string(),edges[j+1]-edges[j],source));
        manifest << "file " << parts[j] << "\n";
    }
    manifest.close();
    ASSERT_TRUE(manifest);
    auto path = (root/(name+".mkv")).string();
    const auto mux = media::run(media::pinnedTool("ffmpeg"),{
        "-nostdin","-v","error","-xerror","-n","-f","concat","-safe","1","-i",list.string(),
        "-map","0:v:0","-c:v","copy",path});
    ASSERT_EQ(mux.status,0) << mux.err;
    ASSERT_NO_FATAL_FAILURE(packets(path,edges.back(),output));
    ASSERT_EQ(source,output);
}
}
