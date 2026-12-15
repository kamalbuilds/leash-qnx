#ifndef LEASH_COMMON_H
#define LEASH_COMMON_H
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <time.h>

#define LEASH_MAX_REQ   512
#define LEASH_MAX_REPLY 4096
#define LEASH_MAX_ARGS  6

#ifdef __QNX__
#define LEASH_PATH "/dev/leash"
#else
#define LEASH_PATH (getenv("LEASH_SOCK") ? getenv("LEASH_SOCK") : "/tmp/leash.sock")
#endif

static inline uint64_t now_ns(int clk) {
    struct timespec ts;
    clock_gettime(clk, &ts);
    return (uint64_t)ts.tv_sec * 1000000000ull + (uint64_t)ts.tv_nsec;
}

void json_escape(const char *in, char *out, size_t outsz);

#endif
