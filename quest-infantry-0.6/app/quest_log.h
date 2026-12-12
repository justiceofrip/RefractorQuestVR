#pragma once
#include <cstdio>
#include <cstdarg>
#include <mutex>
#include <string>
#ifdef __ANDROID__
#include <android/log.h>
#else
#define ANDROID_LOG_INFO 4
#define ANDROID_LOG_WARN 5
#endif
inline std::mutex questLogMutex;
inline FILE* questLogFile=nullptr;
inline void questOpenLog(const std::string& directory){
    std::lock_guard lock(questLogMutex);
    if(questLogFile)std::fclose(questLogFile);
    const auto current=directory+"/quest-session.log",previous=directory+"/quest-previous.log";
    // Only these two small diagnostics in this application's own directory.
    if(FILE* old=std::fopen(current.c_str(),"rb")){std::fclose(old);std::remove(previous.c_str());std::rename(current.c_str(),previous.c_str());}
    questLogFile=std::fopen(current.c_str(),"w");
}
inline int questLog(int priority,const char* tag,const char* format,...){
    char buffer[4096];va_list args;va_start(args,format);int n=std::vsnprintf(buffer,sizeof(buffer),format,args);va_end(args);
#ifdef __ANDROID__
    __android_log_print(priority,tag,"%s",buffer);
#else
    (void)priority;std::printf("[%s] %s\n",tag,buffer);
#endif
    std::lock_guard lock(questLogMutex);if(questLogFile){std::fprintf(questLogFile,"[%s] %s\n",tag,buffer);std::fflush(questLogFile);}return n;
}
#define __android_log_print questLog
