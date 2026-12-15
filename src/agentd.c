/* leash-agentd: the untrusted side. It hosts the in-car AI assistant's command channel.
 * The language model on the infotainment host connects over TCP and proposes commands; agentd has no
 * vehicle authority of its own and can only forward requests to /dev/leash, where leashd decides.
 * On QNX it drops to an unprivileged uid/gid and runs every worker thread under SCHED_SPORADIC, so a
 * runaway model can burst at high priority for responsiveness but never exceed its CPU budget. */
#include "common.h"
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <grp.h>
#include <netinet/in.h>
#include <pthread.h>
#include <sched.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>
#ifdef __QNX__
#include <sys/neutrino.h>
#else
#include <sys/un.h>
#endif

static int prio = 55, budget_us = 1000, period_us = 10000, use_sporadic = 1, cpu = -1;
static const char *audit_path = "var/audit.log";

static void apply_sched(void) {
#ifdef __QNX__
    if (cpu >= 0) ThreadCtl(_NTO_TCTL_RUNMASK, (void *)(uintptr_t)(1u << cpu));
    struct sched_param p;
    memset(&p, 0, sizeof p);
    p.sched_priority = prio;
    int pol = SCHED_FIFO;
    if (use_sporadic) {
        pol = SCHED_SPORADIC;
        p.sched_ss_low_priority = 1;
        p.sched_ss_max_repl = 8;
        p.sched_ss_repl_period.tv_sec = period_us / 1000000;
        p.sched_ss_repl_period.tv_nsec = (period_us % 1000000) * 1000L;
        p.sched_ss_init_budget.tv_sec = budget_us / 1000000;
        p.sched_ss_init_budget.tv_nsec = (budget_us % 1000000) * 1000L;
    }
    int rc = pthread_setschedparam(pthread_self(), pol, &p);
    if (rc) fprintf(stderr, "agentd: setschedparam: %s\n", strerror(rc));
#endif
}

/* One connection to leashd per client thread. */
static int leash_connect(void) {
#ifdef __QNX__
    return open(LEASH_PATH, O_RDWR);
#else
    int s = socket(AF_UNIX, SOCK_STREAM, 0);
    struct sockaddr_un a = { .sun_family = AF_UNIX };
    snprintf(a.sun_path, sizeof a.sun_path, "%s", LEASH_PATH);
    if (s >= 0 && connect(s, (struct sockaddr *)&a, sizeof a) == 0) return s;
    if (s >= 0) close(s);
    return -1;
#endif
}

static int leash_call(int fd, const char *req, char *out, size_t outsz) {
#ifdef __QNX__
    if (write(fd, req, strlen(req)) < 0) return -1;
    ssize_t n = read(fd, out, outsz - 1);
    if (n <= 0) return -1;
    out[n] = 0;
    return 0;
#else
    char line[LEASH_MAX_REQ + 2];
    snprintf(line, sizeof line, "%s\n", req);
    if (write(fd, line, strlen(line)) < 0) return -1;
    size_t have = 0;
    while (have + 1 < outsz) {
        ssize_t n = read(fd, out + have, outsz - 1 - have);
        if (n <= 0) return -1;
        have += (size_t)n;
        if (out[have - 1] == '\n') break;
    }
    out[have] = 0;
    return 0;
#endif
}

static void reply_tail(int c, int n) {
    if (n < 1) n = 1;
    if (n > 200) n = 200;
    FILE *f = fopen(audit_path, "r");
    if (!f) { dprintf(c, "{\"error\":\"cannot read audit log\"}\n"); return; }
    static __thread char ring[200][1024];
    int count = 0;
    char line[1024];
    while (fgets(line, sizeof line, f)) {
        line[strcspn(line, "\n")] = 0;
        snprintf(ring[count % n], sizeof ring[0], "%s", line);
        count++;
    }
    fclose(f);
    dprintf(c, "{\"lines\":[");
    int start = count > n ? count - n : 0;
    for (int i = start; i < count; i++) {
        char esc[2048];
        json_escape(ring[i % n], esc, sizeof esc);
        dprintf(c, "%s\"%s\"", i == start ? "" : ",", esc);
    }
    dprintf(c, "]}\n");
}

static void reply_burn(int c, long ms) {
    if (ms < 1) ms = 1;
    if (ms > 10000) ms = 10000;
    uint64_t w0 = now_ns(CLOCK_MONOTONIC), c0 = now_ns(CLOCK_THREAD_CPUTIME_ID);
    volatile uint64_t x = 0;
    while (now_ns(CLOCK_THREAD_CPUTIME_ID) - c0 < (uint64_t)ms * 1000000ull)
        for (int i = 0; i < 10000; i++) x += (uint64_t)i * 2654435761u;
    uint64_t burned = (now_ns(CLOCK_THREAD_CPUTIME_ID) - c0) / 1000000, wall = (now_ns(CLOCK_MONOTONIC) - w0) / 1000000;
    dprintf(c, "{\"burned_ms\":%llu,\"wall_ms\":%llu,\"sporadic\":%s,\"budget_us\":%d,\"period_us\":%d}\n",
            (unsigned long long)burned, (unsigned long long)wall, use_sporadic ? "true" : "false", budget_us, period_us);
}

static void *client(void *arg) {
    int c = (int)(intptr_t)arg;
    apply_sched();
    int lf = leash_connect();
    char buf[LEASH_MAX_REQ], out[LEASH_MAX_REPLY];
    size_t have = 0;
    ssize_t n;
    while ((n = read(c, buf + have, sizeof buf - 1 - have)) > 0) {
        have += (size_t)n;
        buf[have] = 0;
        char *nl;
        while ((nl = strchr(buf, '\n'))) {
            *nl = 0;
            if (nl > buf && nl[-1] == '\r') nl[-1] = 0;
            if (!strncmp(buf, "CMD ", 4) || !strcmp(buf, "STATE")) {
                if (lf < 0) lf = leash_connect();
                if (lf < 0 || leash_call(lf, buf, out, sizeof out) != 0) {
                    if (lf >= 0) close(lf);
                    lf = -1;
                    dprintf(c, "{\"error\":\"leashd unreachable at %s\"}\n", LEASH_PATH);
                } else if (!strcmp(buf, "STATE") && (nl = strrchr(out, '}')) != NULL) {
                    *nl = 0;
                    dprintf(c, "%s,\"agent_cpu_ms\":%llu,\"agent_sporadic\":%s}\n", out,
                            (unsigned long long)(now_ns(CLOCK_PROCESS_CPUTIME_ID) / 1000000), use_sporadic ? "true" : "false");
                    nl = strchr(buf, 0);
                } else {
                    dprintf(c, "%s", out);
                }
            } else if (!strncmp(buf, "TAIL", 4)) {
                reply_tail(c, buf[4] ? atoi(buf + 5) : 20);
            } else if (!strncmp(buf, "BURN ", 5)) {
                reply_burn(c, atol(buf + 5));
            } else if (buf[0]) {
                dprintf(c, "{\"error\":\"unknown request\"}\n");
            }
            memmove(buf, nl + 1, have - (size_t)(nl + 1 - buf) + 1);
            have = strlen(buf);
        }
        if (have >= sizeof buf - 1) { dprintf(c, "{\"error\":\"request too long\"}\n"); break; }
    }
    if (lf >= 0) close(lf);
    close(c);
    return NULL;
}

static void usage(void) {
    fprintf(stderr, "usage: leash-agentd [-a audit.log] [-p port] [-u uid -g gid] [-r prio] [-b budget_us] [-T period_us] [-F (plain FIFO, no budget)] [-c cpu]\n");
    exit(2);
}

int main(int argc, char **argv) {
    int port = 7700, o;
    long uid = -1, gid = -1;
    while ((o = getopt(argc, argv, "a:p:u:g:r:b:T:Fc:")) != -1) {
        switch (o) {
        case 'a': audit_path = optarg; break;
        case 'p': port = atoi(optarg); break;
        case 'u': uid = atol(optarg); break;
        case 'g': gid = atol(optarg); break;
        case 'r': prio = atoi(optarg); break;
        case 'b': budget_us = atoi(optarg); break;
        case 'T': period_us = atoi(optarg); break;
        case 'F': use_sporadic = 0; break;
        case 'c': cpu = atoi(optarg); break;
        default: usage();
        }
    }
    signal(SIGPIPE, SIG_IGN);
    int s = socket(AF_INET, SOCK_STREAM, 0), one = 1;
    setsockopt(s, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
    struct sockaddr_in a = { .sin_family = AF_INET, .sin_port = htons((uint16_t)port), .sin_addr.s_addr = htonl(INADDR_ANY) };
    if (s < 0 || bind(s, (struct sockaddr *)&a, sizeof a) || listen(s, 16)) { perror("listen"); return 1; }
    if (gid >= 0 && (setgroups(0, NULL) || setgid((gid_t)gid))) { perror("setgid"); return 1; }
    if (uid >= 0 && setuid((uid_t)uid)) { perror("setuid"); return 1; }
    if (uid >= 0 && setuid(0) == 0) { fprintf(stderr, "agentd: privilege drop failed\n"); return 1; }
    fprintf(stderr, "agentd: listening on %d, uid %d, %s prio %d budget %d/%d us\n", port, (int)getuid(),
            use_sporadic ? "SCHED_SPORADIC" : "SCHED_FIFO", prio, budget_us, period_us);
    apply_sched();
    for (;;) {
        int c = accept(s, NULL, NULL);
        if (c < 0) continue;
        pthread_t th;
        pthread_attr_t at;
        pthread_attr_init(&at);
        pthread_attr_setdetachstate(&at, PTHREAD_CREATE_DETACHED);
        if (pthread_create(&th, &at, client, (void *)(intptr_t)c)) close(c);
        pthread_attr_destroy(&at);
    }
}
