// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once
#include <cstdio>
#include <cstring>
#include <sys/stat.h>
#include <unistd.h>

namespace overlay {
constexpr off_t log_limit=1024*1024;
// Called before each append; all callers flush or close after each line.
// Shared logs/ sinks (overlay-loader/overlay-worker, menu-loader/menu-worker) and optional USB logs each keep
// one backup, replacing .log with .prev.log. Runtime files never enter logs/.
inline FILE* rotate_log(FILE* file,const char* filename){
    if(!file||!filename||!filename[0])return file;
    struct stat info{};
    if(fstat(fileno(file),&info))return file;
    // The loader forks: another process may have rotated this inherited fd,
    // or a prior rotation may have renamed filename before reopen failed.
    struct stat active{};
    if(stat(filename,&active)){
        FILE* fresh=std::fopen(filename,"a");if(!fresh)return file;
        std::fclose(file);file=fresh;
        if(fstat(fileno(file),&info))return file;
    }else if(info.st_dev!=active.st_dev||info.st_ino!=active.st_ino){
        FILE* fresh=std::fopen(filename,"a");if(!fresh)return file;
        std::fclose(file);file=fresh;info=active;
    }
    if(info.st_size<=log_limit)return file;
    const auto length=std::strlen(filename);
    char previous[512];
    if(length<4||std::strcmp(filename+length-4,".log")||
       length-4+sizeof ".prev.log">sizeof previous)return file;
    std::snprintf(previous,sizeof previous,"%.*s.prev.log",int(length-4),filename);
    if(std::fflush(file)||std::rename(filename,previous))return file;
    FILE* fresh=std::fopen(filename,"a");
    if(!fresh)return file;
    std::fclose(file);
    return fresh;
}
}
