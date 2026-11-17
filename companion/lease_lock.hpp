// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#ifndef NBTPM_COMPANION_LEASE_LOCK_HPP
#define NBTPM_COMPANION_LEASE_LOCK_HPP
#include "../src/operation_lock.hpp"
namespace npmcompanion {
// Separate from operation.lock: an idle agent must not block HMI reads or the
// short installation transaction. Never unlink a record-lock inode.
class LeaseLock {
    int fd;
    LeaseLock(const LeaseLock&);LeaseLock& operator=(const LeaseLock&);
public:
    explicit LeaseLock(const npm::SettingsRoot& settings):fd(-1){
        std::string path=settings.file("bt-agent.lock");
        try{
            struct statvfs volume;npm::need(statvfs(settings.base().c_str(),&volume)==0 && !(volume.f_flag&ST_RDONLY),"BT010","Agent lease volume is unavailable or read-only");
            struct stat before;bool present=lstat(path.c_str(),&before)==0;
            npm::need(present || errno==ENOENT,"BT010","Cannot inspect agent lock");
            npm::need(!present || npm::privateLock(before),"BT010","Unsafe agent lock");
            int flags=O_RDWR|O_CREAT|O_NONBLOCK;
#ifdef O_NOFOLLOW
            flags|=O_NOFOLLOW;
#endif
            fd=open(path.c_str(),flags,0600);npm::need(fd>=0,"BT010","Cannot open agent lease lock");
            struct stat opened;npm::need(fstat(fd,&opened)==0 && npm::privateLock(opened) && (!present || (before.st_dev==opened.st_dev && before.st_ino==opened.st_ino)),"BT010","Agent lease lock identity differs");
            npm::need(fcntl(fd,F_SETFD,FD_CLOEXEC)==0,"BT010","Cannot isolate agent lease lock");
            struct flock lock;memset(&lock,0,sizeof(lock));lock.l_type=F_WRLCK;lock.l_whence=SEEK_SET;
            npm::need(fcntl(fd,F_SETLK,&lock)==0,"BT010","Another temporary Bluetooth agent is running");
            struct stat after;npm::need(lstat(settings.file("bt-agent.lock").c_str(),&after)==0 && npm::privateLock(after) && after.st_dev==opened.st_dev && after.st_ino==opened.st_ino,"BT010","Agent lock changed after acquisition");
        }catch(...){if(fd>=0)close(fd);fd=-1;throw;}
    }
    ~LeaseLock(){if(fd>=0)close(fd);}
};
}
#endif
