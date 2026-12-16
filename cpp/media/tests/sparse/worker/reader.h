// Private sequential decoder for a checked list of this probe's own FFV1
// parts. Never publish the file before finish(): a valid prefix is not EOF.
#pragma once
#include <cerrno>
#include <fcntl.h>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>
#include "palladion/ir/hash.h"
#include "palladion/media/process.h"

extern char** environ;

namespace palladion::sparse {
class PictureReader {
    int fd=-1;
    pid_t pid=-1;

    bool reap() {
        if (fd>=0) ::close(fd);
        fd=-1;
        if (pid<=0) return false;
        int status=0;
        pid_t done;
        do { done=waitpid(pid,&status,0); } while (done<0 && errno==EINTR);
        pid=-1;
        return done>0 && WIFEXITED(status) && WEXITSTATUS(status)==0;
    }
    ssize_t take(uint8_t* dst,size_t n) {
        ssize_t got;
        do { got=::read(fd,dst,n); } while (got<0 && errno==EINTR);
        return got;
    }

public:
    PictureReader()=default;
    PictureReader(const PictureReader&)=delete;
    PictureReader& operator=(const PictureReader&)=delete;
    ~PictureReader() { reap(); }

    bool start(const std::string& list,bool rgb,unsigned frames) {
        if (pid>0 || !frames) return false;
        std::vector<std::string> args{media::pinnedTool("ffmpeg"),"-nostdin","-v","error","-xerror",
            "-filter_threads","1","-threads","1","-f","concat","-safe","1","-i",list,
            "-map","0:v:0","-fps_mode","passthrough","-frames:v",std::to_string(uint64_t(frames)+1),
            "-threads","1","-pix_fmt",rgb?"rgba":"nv12","-f","rawvideo","pipe:1"};
        std::vector<char*> argv;
        for (auto& s:args) argv.push_back(s.data());
        argv.push_back(nullptr);
        int ends[2];
#ifdef __APPLE__
        if (pipe(ends)) return false;
#else
        if (pipe2(ends,O_CLOEXEC)) return false;
#endif
        // Only the decoder writes this pipe. The independently running
        // encoder owns its own stdin. Inherit stderr for diagnostics.
        posix_spawn_file_actions_t a;
        const bool ready=posix_spawn_file_actions_init(&a)==0;
        pid_t child=-1;
        bool ok=ready && ends[0]>2 && ends[1]>2 &&
            fcntl(ends[0],F_SETFD,FD_CLOEXEC)==0 && fcntl(ends[1],F_SETFD,FD_CLOEXEC)==0 &&
            posix_spawn_file_actions_adddup2(&a,ends[1],STDOUT_FILENO)==0 &&
            posix_spawnp(&child,argv.front(),&a,nullptr,argv.data(),environ)==0;
        if (ready) posix_spawn_file_actions_destroy(&a);
        ::close(ends[1]);
        if (!ok) { ::close(ends[0]); return false; }
        pid=child;
        fd=ends[0];
        return true;
    }

    // Fill the encoder input itself. Verify the position before patching.
    bool read(std::span<uint8_t> frame,const ir::Hash& expected) {
        if (fd<0 || frame.empty()) return false;
        for (size_t at=0;at<frame.size();) {
            auto n=take(frame.data()+at,frame.size()-at);
            if (n<=0) { reap(); return false; }
            at+=size_t(n);
        }
        if (ir::blake3(frame)==expected) return true;
        reap();
        return false;
    }

    bool finish() {
        uint8_t extra;
        const bool eof=fd>=0 && take(&extra,1)==0;
        return reap() && eof;
    }
};
} // namespace palladion::sparse
