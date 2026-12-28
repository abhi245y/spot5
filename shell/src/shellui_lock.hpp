// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once
#include "loader_control.h"
#include "protocol.hpp"
#include <cerrno>
#include <fcntl.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>

namespace overlay {
// Payloads that inject into SceShellUI take turns by holding an exclusive flock on
// /data/shellui-coord/pt.lock while they trace it. Advisory: when the lock is unavailable
// or stays busy, the caller goes on, and pt_attach still retries on EBUSY.
class ShelluiLock {
public:
    enum class Result { held, unavailable, timed_out };
    explicit ShelluiLock(unsigned timeout_ms=5000,const char* dir="/data/shellui-coord"){
        (void)mkdir(dir,0777);
        char file[256];if(!spot5_shell::join_path(file,sizeof file,dir,"pt.lock"))return;
        fd=open(file,O_CREAT|O_RDWR|O_CLOEXEC|O_NOFOLLOW,0666);if(fd<0)return;
        for(const auto until=spot5_shell::now_ms()+timeout_ms;;usleep(20000)){
            if(!flock(fd,LOCK_EX|LOCK_NB)){result=Result::held;return;}
            if(errno!=EWOULDBLOCK&&errno!=EINTR)break;
            if(spot5_shell::now_ms()>=until||overlay_cancelled()){result=Result::timed_out;break;}
        }
        release();
    }
    ~ShelluiLock(){release();}
    ShelluiLock(const ShelluiLock&)=delete;
    ShelluiLock& operator=(const ShelluiLock&)=delete;
    void release(){if(fd>=0)close(fd);fd=-1;}
    Result result=Result::unavailable;
private:
    int fd=-1;
};
} // namespace overlay
