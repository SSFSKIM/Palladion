// What the pinned ffmpeg decodes an HEVC stream to.
#pragma once

#include <gtest/gtest.h>

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <span>
#include <string>
#include <vector>

#include <unistd.h>

// The stream's pictures in 8-bit brightness, one after another.
inline std::vector<uint8_t> decodedGrey(std::span<const uint8_t> stream) {
    std::string path = ::testing::TempDir() + "pld_hevc_XXXXXX";
    const int fd = mkstemp(path.data());
    std::FILE* f = fd < 0 ? nullptr : fdopen(fd, "wb");
    EXPECT_TRUE(f && std::fwrite(stream.data(), 1, stream.size(), f) == stream.size() && std::fclose(f) == 0) << path;
    const char* install = std::getenv("PALLADION_INSTALL");
    const std::string ffmpeg = install && *install ? std::string(install) + "/bin/ffmpeg" : "ffmpeg";
    std::vector<uint8_t> out;
    std::FILE* p = popen(("'" + ffmpeg + "' -v error -xerror -threads 2 -f hevc -i '" + path + "' -vf extractplanes=y -fps_mode passthrough -f rawvideo -").c_str(), "r");
    uint8_t part[1 << 16];
    for (size_t n; p && (n = std::fread(part, 1, sizeof part, p));) out.insert(out.end(), part, part + n);
    EXPECT_TRUE(p && pclose(p) == 0) << path;
    unlink(path.c_str());
    return out;
}

// Each picture's MD5, through `filter` if there is one.
inline std::vector<std::string> decodedMd5(std::span<const uint8_t> stream, const std::string& label, const std::string& filter = {}) {
    std::string path = ::testing::TempDir() + "pld_hevc_XXXXXX";  // other checkouts run these tests too
    const int fd = mkstemp(path.data());
    std::FILE* f = fd < 0 ? nullptr : fdopen(fd, "wb");
    if (!f) {
        ADD_FAILURE() << "cannot make " << path;
        return {};
    }
    const bool written = std::fwrite(stream.data(), 1, stream.size(), f) == stream.size();
    EXPECT_TRUE(std::fclose(f) == 0 && written) << path;
    const char* install = std::getenv("PALLADION_INSTALL");
    const std::string ffmpeg = install && *install ? std::string(install) + "/bin/ffmpeg" : "ffmpeg";
    const std::string command = "'" + ffmpeg + "' -v error -xerror -err_detect explode -threads 2 -f hevc -i '" + path +
                                "'" + (filter.empty() ? "" : " -vf " + filter) + " -fps_mode passthrough -f framemd5 - 2>&1";
    std::vector<std::string> out;
    std::FILE* p = popen(command.c_str(), "r");
    char line[1024];
    while (p && std::fgets(line, sizeof line, p)) {
        if (line[0] == '#') continue;
        std::string s(line);
        const size_t comma = s.rfind(',');
        if (comma == std::string::npos) ADD_FAILURE() << label << ": ffmpeg: " << s;
        out.push_back(s.substr(comma + 1));
    }
    EXPECT_TRUE(p && pclose(p) == 0) << label << ": " << command;
    std::remove(path.c_str());
    return out;
}
