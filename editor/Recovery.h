#pragma once
#import "StudioIO.h"
#include <cerrno>
#include <fcntl.h>
#include <system_error>
#include <unistd.h>

namespace studio {

// A rename alone is enough for concurrent readers but does not establish the
// order of writes after power loss. Flush each dependency before publication.
inline void syncRecoveryFD(int fd) {
    while (::fcntl(fd,F_FULLFSYNC)==-1) {
        if (errno==EINTR) continue;
        if (errno!=EINVAL && errno!=ENOTSUP && errno!=ENOTTY && errno!=ENOSYS)
            throw std::system_error(errno,std::generic_category(),"Cannot flush render data");
        while (::fsync(fd)==-1)
            if (errno!=EINTR) throw std::system_error(errno,std::generic_category(),"Cannot sync render data");
        break;
    }
}

inline void syncRecoveryFile(const std::filesystem::path &path) {
    int fd=::open(path.c_str(),O_RDONLY|O_NONBLOCK|O_NOFOLLOW|O_CLOEXEC);
    if (fd<0) throw std::system_error(errno,std::generic_category(),"Cannot open "+path.string());
    try { syncRecoveryFD(fd); }
    catch (...) { ::close(fd); throw; }
    ::close(fd);
}

inline void publishRecovery(const std::filesystem::path &path,NSData *data) {
    if (!data) throw std::runtime_error("Cannot encode recovery record.");
    auto temp=path.parent_path()/str(NSUUID.UUID.UUIDString);
    NSError *error=nil;
    if (![data writeToFile:ns(temp.string()) options:NSDataWritingWithoutOverwriting error:&error])
        throw std::runtime_error(str(error.localizedDescription));
    try {
        syncRecoveryFile(temp);
        std::filesystem::rename(temp,path);
        syncRecoveryFile(path.parent_path());
    } catch (...) {
        ::unlink(temp.c_str());
        throw;
    }
}

// The child retains the same open-file-description lock through export even
// after the UI dies. It only checks its own parent, never a saved PID.
inline void bindLiveRenderer(NSTask *task,NSFileHandle *lease) {
    NSMutableDictionary *env=[NSProcessInfo.processInfo.environment mutableCopy];
    env[@"VXR_LIVE_PARENT"]=@(getpid()).stringValue;
    task.environment=env;
    task.standardInput=lease;
}

inline bool recoveryBusy(const std::filesystem::path &path) {
    int fd=::open(path.c_str(),O_RDONLY|O_SHLOCK|O_NONBLOCK|O_CLOEXEC|O_NOFOLLOW);
    if (fd<0) return errno==EWOULDBLOCK;
    ::close(fd);
    return false;
}
}
