// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#ifndef NBTPM_OPERATION_LOCK_HPP
#define NBTPM_OPERATION_LOCK_HPP
#include "settings.hpp"
namespace npm {
inline void lockFailure(const std::string& path, const char* phase, int error) {
    std::ostringstream detail;
    detail << "Operation lock unavailable: path=" << path << " phase=" << phase << " errno=" << error;
    throw Error("PM016", detail.str());
}
inline bool privateLock(const struct stat& s) {
    return S_ISREG(s.st_mode) && s.st_uid == geteuid() && s.st_nlink == 1 &&
        (s.st_mode & 07777) == 0600 && s.st_size == 0;
}
// QNX /dev/shmem does not support record locks. Both writers must use this one
// inode on the checked settings filesystem. Never unlink it or fall back to RAM.
class OperationLock {
    int fd;
    OperationLock(const OperationLock&);
    OperationLock& operator=(const OperationLock&);
public:
    explicit OperationLock(const SettingsRoot& settings): fd(-1) {
        const std::string file = settings.file("operation.lock");
        try {
            struct statvfs volume;
            if(statvfs(settings.base().c_str(),&volume) != 0)lockFailure(file,"volume_flags",errno);
            if(volume.f_flag&ST_RDONLY)lockFailure(file,"volume_readonly",EROFS);
            struct stat before;
            bool present = lstat(file.c_str(), &before) == 0;
            if (!present && errno != ENOENT) lockFailure(file,"lstat",errno);
            if (present && !privateLock(before)) lockFailure(file,"metadata_before",0);
            int flags = O_RDWR | O_CREAT | O_NONBLOCK;
#ifdef O_NOFOLLOW
            flags |= O_NOFOLLOW;
#endif
            fd = open(file.c_str(),flags,0600);
            if (fd < 0) lockFailure(file,"open",errno);
            struct stat opened;
            if (fstat(fd,&opened) != 0) lockFailure(file,"fstat",errno);
            if (!privateLock(opened) || (present && (before.st_dev != opened.st_dev || before.st_ino != opened.st_ino)))
                lockFailure(file,"metadata_opened",0);
            if (fcntl(fd,F_SETFD,FD_CLOEXEC) < 0) lockFailure(file,"cloexec",errno);
            struct flock lock; memset(&lock,0,sizeof(lock));lock.l_type=F_WRLCK;lock.l_whence=SEEK_SET;
            if (fcntl(fd,F_SETLK,&lock) < 0) lockFailure(file,"fcntl_setlk",errno);
            struct stat after;
            if (lstat(settings.file("operation.lock").c_str(),&after) != 0) lockFailure(file,"lstat_after",errno);
            if (!privateLock(after) || after.st_dev != opened.st_dev || after.st_ino != opened.st_ino)
                lockFailure(file,"identity_after",0);
        } catch (...) { if(fd>=0){close(fd);fd=-1;} throw; }
    }
    void release() { if(fd>=0){close(fd);fd=-1;} }
    void releaseChecked() {
        if(fd<0)return;
        struct flock unlocked;memset(&unlocked,0,sizeof(unlocked));unlocked.l_type=F_UNLCK;unlocked.l_whence=SEEK_SET;
        need(fcntl(fd,F_SETLK,&unlocked)==0,"PM016","Cannot release operation lock before HMI handoff");
        int closing=fd;fd=-1;
        need(close(closing)==0,"PM016","Cannot close released operation lock");
    }
    ~OperationLock() { release(); } // Kernel releases ownership, including on process death.
};
// Read-only diagnostics: no O_CREAT, lock acquisition, unlink or metadata changes.
inline void describeLock(const std::string& file,std::ostream& out) {
    out << "lock_path=" << file;
    struct stat s;
    if(lstat(file.c_str(),&s) != 0){out << " lstat_errno=" << errno << "\n";return;}
    out << " mode=" << (unsigned long)s.st_mode << " uid=" << s.st_uid << " links=" << s.st_nlink << " size=" << s.st_size;
    if(!S_ISREG(s.st_mode)){out << " query=not_regular\n";return;}
    int flags=O_RDONLY|O_NONBLOCK;
#ifdef O_NOFOLLOW
    flags|=O_NOFOLLOW;
#endif
    int fd=open(file.c_str(),flags);
    if(fd<0){out << " open_errno=" << errno << "\n";return;}
    struct flock query;memset(&query,0,sizeof(query));query.l_type=F_WRLCK;query.l_whence=SEEK_SET;
    int result=fcntl(fd,F_GETLK,&query);int error=result<0?errno:0;close(fd);
    out << " getlk_result=" << result << " errno=" << error;
    if(result==0)out << " held=" << (query.l_type!=F_UNLCK?1:0) << " owner_pid=" << (query.l_type!=F_UNLCK?query.l_pid:0);
    out << "\n";
}
inline void describeOperationEnvironment(const SettingsRoot& settings,const std::string& root,std::ostream& out) {
    std::string base=settings.base();struct statvfs state;
    out << "NBTPM-OPERATION-ENV-1\nsettings_path=" << base;
    int result=statvfs(base.c_str(),&state);int error=result<0?errno:0;
    out << " statvfs_result=" << result << " errno=" << error;
    if(result==0)out << " readonly=" << ((state.f_flag&ST_RDONLY)?1:0);
    out << "\n";describeLock(settings.file("operation.lock"),out);
    describeLock(root+"/dev/shmem/nbtpm.lock",out);
    out << "END-NBTPM-OPERATION-ENV\n";
}
}
#endif
