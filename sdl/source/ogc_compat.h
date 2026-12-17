#pragma once
/* The libogc threads, mutexes and ticks that the Wii's DS room code
 * (ds_room.c, ds_awc.c) uses, on POSIX threads */
#include <stdlib.h>
#include <pthread.h>
#include "platform.h"

typedef pthread_mutex_t *mutex_t;
typedef pthread_t lwp_t;
#define LWP_MUTEX_NULL NULL

static inline int LWP_MutexInit(mutex_t *m, bool recursive)
{
    (void)recursive;
    *m = malloc(sizeof **m);
    return *m ? pthread_mutex_init(*m, NULL) : -1;
}
#define LWP_MutexLock(m)   pthread_mutex_lock(m)
#define LWP_MutexUnlock(m) pthread_mutex_unlock(m)

/* the stack and priority are the Wii's concern */
static inline int LWP_CreateThread(lwp_t *t, void *(*fn)(void *), void *arg, void *stack, u32 size, u8 prio)
{
    (void)stack;
    (void)size;
    (void)prio;
    return pthread_create(t, NULL, fn, arg);
}
#define LWP_JoinThread(t, ret) pthread_join(t, ret)

static inline u32 gettick(void)
{
    return (u32)gettime();
}
