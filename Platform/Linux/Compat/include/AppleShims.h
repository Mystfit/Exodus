// Linux versions of the few macOS functions used by Platform/MacOS/Win32Compat/src/Kernel.cpp, so that it can be built without
// being changed. This is temporary. See stage 1 of Platform/Linux/Plan.md.
#ifndef __APPLESHIMS_H__
#define __APPLESHIMS_H__
#include <dlfcn.h>
#include <limits.h>
#include <pthread.h>
#include <stdint.h>
#include <sys/syscall.h>
#include <time.h>
#include <unistd.h>

// Environment
extern char** environ;
inline char*** _NSGetEnviron() { return &environ; }

// Time. All of these use nanoseconds.
#define CLOCK_UPTIME_RAW CLOCK_MONOTONIC
inline uint64_t clock_gettime_nsec_np(clockid_t clock)
{
	timespec time;
	clock_gettime(clock, &time);
	return ((uint64_t)time.tv_sec * 1000000000ull) + (uint64_t)time.tv_nsec;
}
inline uint64_t mach_absolute_time() { return clock_gettime_nsec_np(CLOCK_MONOTONIC); }
struct mach_timebase_info_data_t { uint32_t numer; uint32_t denom; };
inline int mach_timebase_info(mach_timebase_info_data_t* info) { info->numer = 1; info->denom = 1; return 0; }

// Threads. Priorities aren't applied.
inline int pthread_threadid_np(void*, uint64_t* threadID) { *threadID = (uint64_t)syscall(SYS_gettid); return 0; }
typedef int qos_class_t;
enum { QOS_CLASS_BACKGROUND, QOS_CLASS_UTILITY, QOS_CLASS_USER_INITIATED, QOS_CLASS_USER_INTERACTIVE };
inline int pthread_set_qos_class_self_np(qos_class_t, int) { return 0; }

// Loaded modules. None are reported, so LoadLibrary, module resources, and version information don't work.
struct mach_header { uint32_t filetype; };
#define MH_EXECUTE 2
#define RTLD_MAIN_ONLY RTLD_DEFAULT
inline uint32_t _dyld_image_count() { return 0; }
inline const mach_header* _dyld_get_image_header(uint32_t) { return nullptr; }
inline const char* _dyld_get_image_name(uint32_t) { return ""; }

#endif
