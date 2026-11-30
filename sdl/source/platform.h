#pragma once
/* The few libogc names the shared code uses, on top of SDL and POSIX threads
 * (macOS, Linux, Windows through MinGW-w64, iOS and Android). */
#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include <SDL2/SDL.h>

typedef uint8_t u8;
typedef uint16_t u16;
typedef uint32_t u32;
typedef uint64_t u64;
typedef int8_t s8;
typedef int16_t s16;
typedef int32_t s32;
typedef int64_t s64;

/* Ticks are microseconds */
static inline u64 gettime(void)
{
    return (u64)((double)SDL_GetPerformanceCounter() * 1e6 / (double)SDL_GetPerformanceFrequency());
}
#define ticks_to_millisecs(t) ((u64)(t) / 1000ULL)
#define ticks_to_microsecs(t) ((u64)(t))

/* Start a thread with its own stack; 0 on success */
#include <pthread.h>
static inline int thread_start(pthread_t *t, void *(*fn)(void *), size_t stack)
{
    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setstacksize(&attr, stack);
    int ret = pthread_create(t, &attr, fn, NULL);
    pthread_attr_destroy(&attr);
    return ret;
}

#include <unistd.h> /* usleep, which MinGW-w64 has too */
