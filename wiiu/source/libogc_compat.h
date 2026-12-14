#pragma once
/* The libogc names that the DS Room code (wd.c, ds_awc.c, ds_room.c) uses,
 * on wut: POSIX threads, IOSU ioctls and the OS timer. The Wii keeps these
 * in gccore.h; the code under this header is the same on both. */
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <pthread.h>
#include <coreinit/ios.h>
#include <coreinit/memorymap.h>
#include <coreinit/thread.h>
#include <coreinit/time.h>
#include "platform.h"

/* Threads and mutexes: the Wii's stack and priority are wut's to choose */
typedef pthread_mutex_t *mutex_t;
typedef pthread_t lwp_t;
#define LWP_MUTEX_NULL NULL

static inline int LWP_MutexInit(mutex_t *m, bool recursive)
{
    (void)recursive;  /* the DS Room code never locks a mutex it holds */
    *m = malloc(sizeof **m);
    return *m ? pthread_mutex_init(*m, NULL) : -1;
}
#define LWP_MutexLock(m) pthread_mutex_lock(m)
#define LWP_MutexUnlock(m) pthread_mutex_unlock(m)

static inline int LWP_CreateThread(lwp_t *t, void *(*fn)(void *), void *arg, void *stack, u32 size, u8 prio)
{
    (void)stack; (void)prio;
    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setstacksize(&attr, size);
    int ret = pthread_create(t, &attr, fn, arg);
    pthread_attr_destroy(&attr);
    return ret;
}
#define LWP_JoinThread(t, ret) pthread_join(t, ret)
/* ogc's tick count, in the timer's ticks */
static inline u32 gettick(void) { return (u32)gettime(); }

/* usleep, as the Wii's libogc has it */
static inline void ds_sleep_us(u32 us)
{
    OSSleepTicks(OSMicrosecondsToTicks(us));
}

/* ogc's ioctl vector: a buffer and its length */
typedef struct {
    void *data;
    u32 len;
} ioctlv;

/* IOS_Ioctlv in ogc's shape: vec holds vecIn input buffers, then vecOut output
 * buffers. The IOSU also needs each buffer's physical address. */
static inline int ds_ioctlv(int fd, u32 request, u32 vec_in, u32 vec_out, ioctlv *vec)
{
    IOSVec v[8];
    u32 n = vec_in + vec_out;
    if (n > 8) return -1;
    for (u32 i = 0; i < n; i++) {
        v[i].vaddr = vec[i].data;
        v[i].len = vec[i].len;
        v[i].paddr = vec[i].data ? (void *)(uintptr_t)OSEffectiveToPhysical((uint32_t)(uintptr_t)vec[i].data) : NULL;
    }
    return IOS_Ioctlv(fd, request, vec_in, vec_out, v);
}
