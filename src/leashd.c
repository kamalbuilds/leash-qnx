/* leashd: the only process with authority over the (simulated) vehicle.
 * - Runs the vehicle control loop at 1 kHz on a SCHED_FIFO thread and measures its own lateness.
 * - Exposes /dev/leash as a QNX resource manager. A client write()s one command, then read()s the verdict.
 *   Node permissions (owner root, group leash, 0660) decide who may even ask.
 * - Every request is judged by the declarative policy and appended to the signed audit chain. */
#include "audit.h"
#include "policy.h"
#include <errno.h>
#include <pthread.h>
#include <sched.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#ifdef __QNX__
struct leash_ocb;
#define IOFUNC_OCB_T struct leash_ocb
#include <sys/iofunc.h>
#include <sys/dispatch.h>
#include <sys/neutrino.h>
struct leash_ocb {
    iofunc_ocb_t hdr;
    char reply[LEASH_MAX_REPLY];
    size_t len, pos;
};
#else
#include <sys/socket.h>
#include <sys/un.h>
#endif

/* ---------- vehicle state, owned by the control loop ---------- */
static pthread_mutex_t vmx = PTHREAD_MUTEX_INITIALIZER;
static struct {
    double speed_kmh;
    int doors_locked;
    int windows[4];
    int hvac_temp, volume, seat_heat[2], cabin_lights;
} veh = { 0, 1, {0, 0, 0, 0}, 21, 20, {0, 0}, 0 };

#define HIST_US 10000
static struct {
    uint32_t hist[HIST_US + 1];
    uint64_t ticks;
    uint32_t win_max_us, win_p99_us, all_max_us;
    uint64_t overruns;
} loopst;
static int loop_prio = 50, loop_cpu = -1;
static double cycle_offset_s = 0;

static double drive_cycle(double t) {
    /* 60 s urban-highway cycle: accelerate to 95 km/h, cruise, slow to 40, stop. */
    double p = t - 60.0 * (long)(t / 60.0);
    if (p < 5) return 0;
    if (p < 20) return (p - 5) / 15.0 * 95.0;
    if (p < 40) return 95.0;
    if (p < 45) return 95.0 - (p - 40) / 5.0 * 55.0;
    if (p < 52) return 40.0;
    if (p < 57) return 40.0 - (p - 52) / 5.0 * 40.0;
    return 0;
}

static void sleep_until(struct timespec *ts) {
#ifdef __QNX__
    while (clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, ts, NULL) == EINTR) {}
#else
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    long long d = (ts->tv_sec - now.tv_sec) * 1000000000ll + (ts->tv_nsec - now.tv_nsec);
    if (d > 0) { struct timespec r = { d / 1000000000ll, d % 1000000000ll }; nanosleep(&r, NULL); }
#endif
}

static void *control_loop(void *arg) {
    (void)arg;
#ifdef __QNX__
    if (loop_cpu >= 0) ThreadCtl(_NTO_TCTL_RUNMASK, (void *)(uintptr_t)(1u << loop_cpu));
#endif
    struct sched_param sp = { .sched_priority = loop_prio };
    int rc = pthread_setschedparam(pthread_self(), SCHED_FIFO, &sp);
    if (rc) fprintf(stderr, "leashd: control loop runs without SCHED_FIFO %d: %s\n", loop_prio, strerror(rc));
    uint64_t t0 = now_ns(CLOCK_MONOTONIC);
    struct timespec next;
    clock_gettime(CLOCK_MONOTONIC, &next);
    uint32_t win[1000];
    int wn = 0;
    uint64_t prev_wake = 0;
    for (;;) {
        next.tv_nsec += 1000000;
        if (next.tv_nsec >= 1000000000) { next.tv_nsec -= 1000000000; next.tv_sec++; }
        sleep_until(&next);
        uint64_t now = now_ns(CLOCK_MONOTONIC);
        /* jitter = how far this tick's interval strays from the 1 ms period */
        uint64_t interval = prev_wake ? now - prev_wake : 1000000;
        prev_wake = now;
        uint32_t late = (uint32_t)((interval > 1000000 ? interval - 1000000 : 1000000 - interval) / 1000);

        pthread_mutex_lock(&vmx);
        veh.speed_kmh = drive_cycle((now - t0) / 1e9 + cycle_offset_s);
        loopst.ticks++;
        if (late > loopst.all_max_us) loopst.all_max_us = late;
        if (late >= 1000) loopst.overruns++;
        win[wn++] = late;
        if (wn == 1000) {
            memset(loopst.hist, 0, sizeof loopst.hist);
            uint32_t mx = 0;
            for (int i = 0; i < wn; i++) {
                loopst.hist[win[i] > HIST_US ? HIST_US : win[i]]++;
                if (win[i] > mx) mx = win[i];
            }
            uint32_t acc = 0, p99 = 0;
            for (uint32_t us = 0; us <= HIST_US; us++) { acc += loopst.hist[us]; if (acc >= 990) { p99 = us; break; } }
            loopst.win_max_us = mx;
            loopst.win_p99_us = p99;
            wn = 0;
        }
        pthread_mutex_unlock(&vmx);
        if (late > 100000) {           /* fell >100 ms behind: resynchronise instead of bursting */
            clock_gettime(CLOCK_MONOTONIC, &next);
        }
    }
    return NULL;
}

static const char *wname[4] = { "fl", "fr", "rl", "rr" };

static void apply(const decision_t *d) {
    const char *v = d->verb;
    if (!strcmp(v, "hvac.temp")) veh.hvac_temp = atoi(d->argv[0]);
    else if (!strcmp(v, "media.volume")) veh.volume = atoi(d->argv[0]);
    else if (!strcmp(v, "door.lock")) veh.doors_locked = 1;
    else if (!strcmp(v, "door.unlock")) veh.doors_locked = 0;
    else if (!strcmp(v, "lights.cabin")) veh.cabin_lights = !strcmp(d->argv[0], "on");
    else if (!strcmp(v, "seat.heat")) veh.seat_heat[strcmp(d->argv[0], "driver") ? 1 : 0] = atoi(d->argv[1]);
    else if (!strcmp(v, "window.set"))
        for (int i = 0; i < 4; i++)
            if (!strcmp(d->argv[0], "all") || !strcmp(d->argv[0], wname[i])) veh.windows[i] = atoi(d->argv[1]);
}

/* Handle one request line from the agent side; fill reply with one JSON line. */
static void handle(const char *req, long client_pid, char *reply, size_t rsz) {
    char esc[LEASH_MAX_REQ * 2];
    if (!strncmp(req, "CMD ", 4)) {
        const char *cmd = req + 4;
        decision_t d;
        char hash[65];
        pthread_mutex_lock(&vmx);
        vehicle_view_t view = { veh.speed_kmh };
        policy_eval(cmd, &view, now_ns(CLOCK_MONOTONIC), &d);
        if (d.allow) apply(&d);
        pthread_mutex_unlock(&vmx);
        char tagged[LEASH_MAX_REQ + 32];
        snprintf(tagged, sizeof tagged, "pid=%ld %s", client_pid, cmd);
        uint64_t s = audit_append(d.allow, d.rule, tagged, hash);
        char rs[sizeof d.reason * 2];
        json_escape(cmd, esc, sizeof esc);
        json_escape(d.reason, rs, sizeof rs);
        snprintf(reply, rsz, "{\"seq\":%llu,\"verdict\":\"%s\",\"rule\":\"%s\",\"reason\":\"%s\",\"cmd\":\"%s\",\"hash\":\"%s\"}\n",
                 (unsigned long long)s, d.allow ? "ALLOW" : "DENY", d.rule, rs, esc, hash);
    } else if (!strcmp(req, "STATE")) {
        pthread_mutex_lock(&vmx);
        snprintf(reply, rsz,
                 "{\"speed_kmh\":%.1f,\"gear\":\"%s\",\"doors_locked\":%s,"
                 "\"windows\":{\"fl\":%d,\"fr\":%d,\"rl\":%d,\"rr\":%d},"
                 "\"hvac_temp\":%d,\"volume\":%d,\"seat_heat\":{\"driver\":%d,\"passenger\":%d},\"cabin_lights\":%s,"
                 "\"loop_hz\":1000,\"loop_ticks\":%llu,\"loop_jitter_max_us\":%u,\"loop_jitter_p99_us\":%u,"
                 "\"loop_jitter_max_all_us\":%u,\"loop_overruns\":%llu,\"audit_seq\":%llu}\n",
                 veh.speed_kmh, veh.speed_kmh > 0.5 ? "D" : "P", veh.doors_locked ? "true" : "false",
                 veh.windows[0], veh.windows[1], veh.windows[2], veh.windows[3], veh.hvac_temp, veh.volume,
                 veh.seat_heat[0], veh.seat_heat[1], veh.cabin_lights ? "true" : "false",
                 (unsigned long long)loopst.ticks, loopst.win_max_us, loopst.win_p99_us, loopst.all_max_us,
                 (unsigned long long)loopst.overruns, (unsigned long long)audit_seq());
        pthread_mutex_unlock(&vmx);
    } else {
        json_escape(req, esc, sizeof esc);
        snprintf(reply, rsz, "{\"error\":\"unknown request: %s\"}\n", esc);
    }
}

#ifdef __QNX__
static IOFUNC_OCB_T *ocb_calloc(resmgr_context_t *ctp, IOFUNC_ATTR_T *attr) {
    (void)ctp; (void)attr;
    return calloc(1, sizeof(struct leash_ocb));
}
static void ocb_free(IOFUNC_OCB_T *ocb) { free(ocb); }

static int io_write(resmgr_context_t *ctp, io_write_t *msg, RESMGR_OCB_T *ocb) {
    int status = iofunc_write_verify(ctp, msg, &ocb->hdr, NULL);
    if (status != EOK) return status;
    if ((msg->i.xtype & _IO_XTYPE_MASK) != _IO_XTYPE_NONE) return ENOSYS;
    size_t n = _IO_WRITE_GET_NBYTES(msg);
    char req[LEASH_MAX_REQ];
    if (n == 0 || n >= sizeof req) return E2BIG;
    if (MsgRead(ctp->rcvid, req, n, sizeof(msg->i)) != (ssize_t)n) return EFAULT;
    req[n] = 0;
    req[strcspn(req, "\r\n")] = 0;
    handle(req, (long)ctp->info.pid, ocb->reply, sizeof ocb->reply);
    ocb->len = strlen(ocb->reply);
    ocb->pos = 0;
    _IO_SET_WRITE_NBYTES(ctp, n);
    return EOK;
}

static int io_read(resmgr_context_t *ctp, io_read_t *msg, RESMGR_OCB_T *ocb) {
    int status = iofunc_read_verify(ctp, msg, &ocb->hdr, NULL);
    if (status != EOK) return status;
    if ((msg->i.xtype & _IO_XTYPE_MASK) != _IO_XTYPE_NONE) return ENOSYS;
    size_t want = _IO_READ_GET_NBYTES(msg), n = ocb->len - ocb->pos;
    if (n > want) n = want;
    SETIOV(ctp->iov, ocb->reply + ocb->pos, n);
    ocb->pos += n;
    _IO_SET_READ_NBYTES(ctp, n);
    return _RESMGR_NPARTS(n ? 1 : 0);
}

static int serve(gid_t gid) {
    static resmgr_connect_funcs_t cf;
    static resmgr_io_funcs_t iof;
    static iofunc_attr_t attr;
    static iofunc_funcs_t ocb_funcs = { _IOFUNC_NFUNCS, ocb_calloc, ocb_free };
    static iofunc_mount_t mount = { .funcs = &ocb_funcs };
    dispatch_t *dpp = dispatch_create();
    if (!dpp) { perror("dispatch_create"); return 1; }
    iofunc_func_init(_RESMGR_CONNECT_NFUNCS, &cf, _RESMGR_IO_NFUNCS, &iof);
    iof.write = io_write;
    iof.read = io_read;
    iofunc_attr_init(&attr, S_IFCHR | 0660, NULL, NULL);
    attr.gid = gid;
    attr.mount = &mount;
    resmgr_attr_t rattr = { .nparts_max = 1, .msg_max_size = 2048 };
    if (resmgr_attach(dpp, &rattr, LEASH_PATH, _FTYPE_ANY, 0, &cf, &iof, &attr) == -1) {
        perror("resmgr_attach " LEASH_PATH);
        return 1;
    }
    dispatch_context_t *ctp = dispatch_context_alloc(dpp);
    fprintf(stderr, "leashd: serving %s (group %d, 0660)\n", LEASH_PATH, (int)gid);
    for (;;) {
        if (!(ctp = dispatch_block(ctp))) { perror("dispatch_block"); return 1; }
        dispatch_handler(ctp);
    }
}
#else
/* Host transport mirrors the resmgr semantics: many clients, each request judged atomically. */
static pthread_mutex_t hmx = PTHREAD_MUTEX_INITIALIZER;

static void *host_client(void *arg) {
    int c = (int)(intptr_t)arg;
    char req[LEASH_MAX_REQ], reply[LEASH_MAX_REPLY];
    ssize_t n;
    size_t have = 0;
    while ((n = read(c, req + have, sizeof req - 1 - have)) > 0) {
        have += (size_t)n;
        req[have] = 0;
        char *nl;
        while ((nl = strchr(req, '\n'))) {
            *nl = 0;
            pthread_mutex_lock(&hmx);
            handle(req, -1, reply, sizeof reply);
            pthread_mutex_unlock(&hmx);
            if (write(c, reply, strlen(reply)) < 0) break;
            memmove(req, nl + 1, have - (size_t)(nl + 1 - req) + 1);
            have = strlen(req);
        }
        if (have >= sizeof req - 1) break;
    }
    close(c);
    return NULL;
}

static int serve(gid_t gid) {
    (void)gid;
    int s = socket(AF_UNIX, SOCK_STREAM, 0);
    struct sockaddr_un a = { .sun_family = AF_UNIX };
    snprintf(a.sun_path, sizeof a.sun_path, "%s", LEASH_PATH);
    unlink(LEASH_PATH);
    if (s < 0 || bind(s, (struct sockaddr *)&a, sizeof a) || listen(s, 16)) { perror("bind"); return 1; }
    fprintf(stderr, "leashd: serving %s (host build)\n", LEASH_PATH);
    for (;;) {
        int c = accept(s, NULL, NULL);
        if (c < 0) continue;
        pthread_t th;
        if (pthread_create(&th, NULL, host_client, (void *)(intptr_t)c)) close(c);
        else pthread_detach(th);
    }
}
#endif

static void usage(void) {
    fprintf(stderr, "usage: leashd -p policy -l audit.log -k vehicle.key -P vehicle.pub [-w witness.log] [-g gid] [-r prio] [-c cpu] [-t drive-cycle offset s]\n");
    exit(2);
}

int main(int argc, char **argv) {
    const char *pol = NULL, *logp = NULL, *key = NULL, *pub = NULL, *wit = NULL;
    gid_t gid = 0;
    int o;
    while ((o = getopt(argc, argv, "p:l:k:P:w:g:r:c:t:")) != -1) {
        switch (o) {
        case 'p': pol = optarg; break;
        case 'l': logp = optarg; break;
        case 'k': key = optarg; break;
        case 'P': pub = optarg; break;
        case 'w': wit = optarg; break;
        case 'g': gid = (gid_t)atoi(optarg); break;
        case 'r': loop_prio = atoi(optarg); break;
        case 'c': loop_cpu = atoi(optarg); break;
        case 't': cycle_offset_s = atof(optarg); break;
        default: usage();
        }
    }
    if (!pol || !logp || !key || !pub) usage();
    signal(SIGPIPE, SIG_IGN);
    char err[256];
    if (policy_load(pol, err, sizeof err) || audit_open(logp, key, pub, wit, err, sizeof err)) {
        fprintf(stderr, "leashd: %s\n", err);
        return 1;
    }
    pthread_t th;
    if (pthread_create(&th, NULL, control_loop, NULL)) { perror("pthread_create"); return 1; }
    return serve(gid);
}
