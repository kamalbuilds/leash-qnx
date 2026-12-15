#include "policy.h"
#include <ctype.h>
#include <errno.h>
#include <fnmatch.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MAX_CMDS    32
#define MAX_FORBID  16
#define MAX_GUARDS  16
#define MAX_SPECS   LEASH_MAX_ARGS

typedef enum { SPEC_INT, SPEC_ENUM } spec_kind_t;

typedef struct {
    spec_kind_t kind;
    long lo, hi;
    char choices[128];
} argspec_t;

typedef struct {
    char verb[32];
    int nspecs;
    argspec_t specs[MAX_SPECS];
} cmdspec_t;

typedef struct {
    char verb[32];
    int argidx;      /* 1-based, 0 = whole command */
    long maxval;
    double speed_above;
} guard_t;

static cmdspec_t cmds[MAX_CMDS];
static int ncmds;
static char forbid[MAX_FORBID][32];
static int nforbid;
static guard_t guards[MAX_GUARDS];
static int nguards;
static int rate_max = 5;
static uint64_t rate_window_ns = 1000000000ull;
static uint64_t rate_hist[64];
static int rate_head, rate_count;

static int parse_spec(const char *tok, argspec_t *s) {
    if (strncmp(tok, "int:", 4) == 0) {
        s->kind = SPEC_INT;
        return sscanf(tok + 4, "%ld:%ld", &s->lo, &s->hi) == 2 ? 0 : -1;
    }
    if (strncmp(tok, "enum:", 5) == 0) {
        s->kind = SPEC_ENUM;
        snprintf(s->choices, sizeof s->choices, "|%s|", tok + 5);
        return 0;
    }
    return -1;
}

int policy_load(const char *path, char *err, size_t errsz) {
    FILE *f = fopen(path, "r");
    if (!f) { snprintf(err, errsz, "open %s: %s", path, strerror(errno)); return -1; }
    ncmds = nforbid = nguards = 0;
    char line[256];
    int lineno = 0;
    while (fgets(line, sizeof line, f)) {
        lineno++;
        char *hash = strchr(line, '#');
        if (hash) *hash = 0;
        char *tok[12];
        int n = 0;
        for (char *t = strtok(line, " \t\r\n"); t && n < 12; t = strtok(NULL, " \t\r\n")) tok[n++] = t;
        if (n == 0) continue;
        if (strcmp(tok[0], "rate") == 0 && n == 3) {
            rate_max = atoi(tok[1]);
            rate_window_ns = (uint64_t)atol(tok[2]) * 1000000ull;
            if (rate_max < 1 || rate_max > 64) goto bad;
        } else if (strcmp(tok[0], "cmd") == 0 && n >= 2 && ncmds < MAX_CMDS) {
            cmdspec_t *c = &cmds[ncmds];
            snprintf(c->verb, sizeof c->verb, "%s", tok[1]);
            c->nspecs = 0;
            for (int i = 2; i < n && c->nspecs < MAX_SPECS; i++)
                if (parse_spec(tok[i], &c->specs[c->nspecs++]) != 0) goto bad;
            ncmds++;
        } else if (strcmp(tok[0], "forbid") == 0) {
            for (int i = 1; i < n && nforbid < MAX_FORBID; i++)
                snprintf(forbid[nforbid++], 32, "%s", tok[i]);
        } else if (strcmp(tok[0], "guard") == 0 && n == 5 && nguards < MAX_GUARDS) {
            guard_t *g = &guards[nguards++];
            snprintf(g->verb, sizeof g->verb, "%s", tok[1]);
            g->argidx = strcmp(tok[2], "-") == 0 ? 0 : atoi(tok[2]);
            g->maxval = strcmp(tok[3], "-") == 0 ? 0 : atol(tok[3]);
            g->speed_above = atof(tok[4]);
        } else {
            goto bad;
        }
    }
    fclose(f);
    if (ncmds == 0) { snprintf(err, errsz, "%s: no cmd rules", path); return -1; }
    return 0;
bad:
    snprintf(err, errsz, "%s:%d: cannot parse rule", path, lineno);
    fclose(f);
    return -1;
}

static void set(decision_t *d, int allow, const char *rule, const char *fmt, const char *a, double x) {
    d->allow = allow;
    snprintf(d->rule, sizeof d->rule, "%s", rule);
    snprintf(d->reason, sizeof d->reason, fmt, a, x);
}

static int rate_exceeded(uint64_t now) {
    int inside = 0;
    for (int i = 0; i < rate_count; i++) {
        uint64_t t = rate_hist[(rate_head - 1 - i + 64) % 64];
        if (now - t < rate_window_ns) inside++;
    }
    return inside >= rate_max;
}

static void rate_note(uint64_t now) {
    rate_hist[rate_head] = now;
    rate_head = (rate_head + 1) % 64;
    if (rate_count < 64) rate_count++;
}

void policy_eval(const char *cmd, const vehicle_view_t *v, uint64_t now, decision_t *d) {
    memset(d, 0, sizeof *d);
    char buf[LEASH_MAX_REQ];
    snprintf(buf, sizeof buf, "%s", cmd);
    char *save = NULL;
    char *t = strtok_r(buf, " \t", &save);
    if (!t) { set(d, 0, "arg_invalid", "empty command%s", "", 0); return; }
    snprintf(d->verb, sizeof d->verb, "%s", t);
    while ((t = strtok_r(NULL, " \t", &save)) && d->argc < LEASH_MAX_ARGS)
        snprintf(d->argv[d->argc++], 32, "%s", t);
    for (const char *p = d->verb; *p; p++)
        if (!(isalnum((unsigned char)*p) || *p == '.' || *p == '_')) {
            set(d, 0, "arg_invalid", "malformed verb%s", "", 0);
            return;
        }

    /* every attempt counts against the rate budget, allowed or not */
    int limited = rate_exceeded(now);
    rate_note(now);

    for (int i = 0; i < nforbid; i++)
        if (fnmatch(forbid[i], d->verb, 0) == 0) {
            set(d, 0, "forbidden_domain", "%s is a safety-domain actuator; the assistant holds no authority over it", d->verb, 0);
            return;
        }
    if (limited) {
        set(d, 0, "rate_limit", "%s denied: assistant exceeded its command rate", d->verb, 0);
        return;
    }
    const cmdspec_t *c = NULL;
    for (int i = 0; i < ncmds; i++)
        if (strcmp(cmds[i].verb, d->verb) == 0) { c = &cmds[i]; break; }
    if (!c) { set(d, 0, "default_deny", "%s is not in the policy", d->verb, 0); return; }
    if (d->argc != c->nspecs) { set(d, 0, "arg_invalid", "%s takes a different number of arguments", d->verb, 0); return; }
    long ival[LEASH_MAX_ARGS] = {0};
    for (int i = 0; i < c->nspecs; i++) {
        const argspec_t *s = &c->specs[i];
        if (s->kind == SPEC_INT) {
            char *end;
            errno = 0;
            long x = strtol(d->argv[i], &end, 10);
            if (errno || *end || end == d->argv[i] || x < s->lo || x > s->hi) {
                char m[64];
                snprintf(m, sizeof m, "%s argument %d outside %ld..%ld", d->verb, i + 1, s->lo, s->hi);
                set(d, 0, "arg_invalid", "%s", m, 0);
                return;
            }
            ival[i] = x;
        } else {
            char needle[40];
            snprintf(needle, sizeof needle, "|%s|", d->argv[i]);
            if (!strstr(s->choices, needle)) {
                set(d, 0, "arg_invalid", "%s: unknown target", d->verb, 0);
                return;
            }
        }
    }
    for (int i = 0; i < nguards; i++) {
        const guard_t *g = &guards[i];
        if (strcmp(g->verb, d->verb) != 0 || v->speed_kmh <= g->speed_above) continue;
        if (g->argidx == 0 || (g->argidx <= c->nspecs && ival[g->argidx - 1] > g->maxval)) {
            char m[96];
            if (g->argidx == 0)
                snprintf(m, sizeof m, "%s denied above %.0f km/h", d->verb, g->speed_above);
            else
                snprintf(m, sizeof m, "%s above %ld denied above %.0f km/h", d->verb, g->maxval, g->speed_above);
            set(d, 0, "speed_gate", "%s (now %.0f km/h)", m, v->speed_kmh);
            return;
        }
    }
    set(d, 1, "allow", "%s within policy", d->verb, 0);
}
