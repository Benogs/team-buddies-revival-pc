// POSIX differences between Linux and macOS, in one place.
#pragma once
#ifndef _WIN32
#include <limits.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <unistd.h>
#ifdef __APPLE__
#include <mach-o/dyld.h>
#endif

// Path of the running executable (not NUL-terminated by contract: returns the length, 0 on failure).
inline long tb_exe_path(char* buf, size_t cap) {
#ifdef __APPLE__
    char tmp[PATH_MAX * 2];
    uint32_t n = (uint32_t)sizeof tmp;
    if (_NSGetExecutablePath(tmp, &n) != 0) return 0;
    char real[PATH_MAX];
    const char* p = realpath(tmp, real) ? real : tmp;
    size_t len = strlen(p);
    if (len >= cap) return 0;
    memcpy(buf, p, len);
    return (long)len;
#else
    return (long)readlink("/proc/self/exe", buf, cap);
#endif
}

#ifndef SOCK_CLOEXEC // macOS: no such flag (callers set FD_CLOEXEC themselves)
#define SOCK_CLOEXEC 0
#endif
#ifndef MSG_NOSIGNAL // macOS: SIGPIPE is ignored process-wide instead (platform_start_watchdog)
#define MSG_NOSIGNAL 0
#endif
#endif
