#ifndef LEASH_POLICY_H
#define LEASH_POLICY_H
#include "common.h"

typedef struct {
    double speed_kmh;
} vehicle_view_t;

typedef struct {
    int allow;
    char rule[32];
    char reason[160];
    char verb[32];
    int argc;
    char argv[LEASH_MAX_ARGS][32];
} decision_t;

int policy_load(const char *path, char *err, size_t errsz);
void policy_eval(const char *cmd, const vehicle_view_t *v, uint64_t now, decision_t *d);

#endif
