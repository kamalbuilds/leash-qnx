#include "audit.h"
#include "../third_party/monocypher/monocypher.h"
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static FILE *logf, *witf;
static uint8_t sk[64], pk[32], prev[32];
static uint64_t seq;

void hex_encode(const uint8_t *in, size_t n, char *out) {
    static const char d[] = "0123456789abcdef";
    for (size_t i = 0; i < n; i++) { out[2 * i] = d[in[i] >> 4]; out[2 * i + 1] = d[in[i] & 15]; }
    out[2 * n] = 0;
}

int hex_decode(const char *in, uint8_t *out, size_t n) {
    for (size_t i = 0; i < n; i++) {
        unsigned v;
        if (sscanf(in + 2 * i, "%2x", &v) != 1) return -1;
        out[i] = (uint8_t)v;
    }
    return in[2 * n] == 0 || in[2 * n] == '\n' || in[2 * n] == '|' ? 0 : -1;
}

void entry_hash(const uint8_t p[32], const char *body, uint8_t out[32]) {
    crypto_blake2b_ctx ctx;
    crypto_blake2b_init(&ctx, 32);
    crypto_blake2b_update(&ctx, p, 32);
    crypto_blake2b_update(&ctx, (const uint8_t *)body, strlen(body));
    crypto_blake2b_final(&ctx, out);
}

static int load_or_create_key(const char *key_path, const char *pub_path, char *err, size_t errsz) {
    int fd = open(key_path, O_RDONLY);
    if (fd >= 0) {
        ssize_t n = read(fd, sk, sizeof sk);
        close(fd);
        if (n != (ssize_t)sizeof sk) { snprintf(err, errsz, "%s: short key", key_path); return -1; }
        memcpy(pk, sk + 32, 32);
    } else {
        uint8_t seed[32];
        int r = open("/dev/urandom", O_RDONLY);
        if (r < 0 || read(r, seed, sizeof seed) != (ssize_t)sizeof seed) {
            snprintf(err, errsz, "/dev/urandom: %s", strerror(errno));
            if (r >= 0) close(r);
            return -1;
        }
        close(r);
        crypto_eddsa_key_pair(sk, pk, seed);
        fd = open(key_path, O_WRONLY | O_CREAT | O_EXCL, 0600);
        if (fd < 0 || write(fd, sk, sizeof sk) != (ssize_t)sizeof sk) {
            snprintf(err, errsz, "write %s: %s", key_path, strerror(errno));
            if (fd >= 0) close(fd);
            return -1;
        }
        fsync(fd);
        close(fd);
    }
    FILE *p = fopen(pub_path, "w");
    if (!p) { snprintf(err, errsz, "write %s: %s", pub_path, strerror(errno)); return -1; }
    char hex[65];
    hex_encode(pk, 32, hex);
    fprintf(p, "%s\n", hex);
    fclose(p);
    return 0;
}

/* Resume the chain from the last entry already on disk. */
static int resume(const char *log_path, char *err, size_t errsz) {
    memset(prev, 0, sizeof prev);
    seq = 0;
    FILE *f = fopen(log_path, "r");
    if (!f) return 0;
    char line[1024];
    while (fgets(line, sizeof line, f)) {
        if (line[0] != 'E') continue;
        char *last = strrchr(line, '|');
        if (!last || hex_decode(last + 1, prev, 32) != 0) {
            snprintf(err, errsz, "%s: corrupt tail, run leash-verify", log_path);
            fclose(f);
            return -1;
        }
        seq = strtoull(line + 2, NULL, 10);
    }
    fclose(f);
    return 0;
}

int audit_open(const char *log_path, const char *key_path, const char *pub_path,
               const char *witness_path, char *err, size_t errsz) {
    if (load_or_create_key(key_path, pub_path, err, errsz) != 0) return -1;
    if (resume(log_path, err, errsz) != 0) return -1;
    logf = fopen(log_path, "a");
    if (!logf) { snprintf(err, errsz, "open %s: %s", log_path, strerror(errno)); return -1; }
    if (witness_path) {
        witf = fopen(witness_path, "a");
        if (!witf) { snprintf(err, errsz, "open %s: %s", witness_path, strerror(errno)); return -1; }
    }
    return 0;
}

uint64_t audit_seq(void) { return seq; }

static void sanitize(const char *in, char *out, size_t n) {
    size_t j = 0;
    for (size_t i = 0; in[i] && j + 1 < n; i++)
        out[j++] = (in[i] == '|' || in[i] == '\n' || in[i] == '\r' || (unsigned char)in[i] < 0x20) ? '_' : in[i];
    out[j] = 0;
}

uint64_t audit_append(int allow, const char *rule, const char *cmd, char hash_hex[65]) {
    char clean[LEASH_MAX_REQ], body[LEASH_MAX_REQ + 128], prev_hex[65];
    sanitize(cmd, clean, sizeof clean);
    seq++;
    snprintf(body, sizeof body, "%llu|%llu|%s|%s|%s", (unsigned long long)seq,
             (unsigned long long)now_ns(CLOCK_REALTIME), allow ? "ALLOW" : "DENY", rule, clean);
    uint8_t h[32];
    entry_hash(prev, body, h);
    hex_encode(prev, 32, prev_hex);
    hex_encode(h, 32, hash_hex);
    fprintf(logf, "E|%s|%s|%s\n", body, prev_hex, hash_hex);
    memcpy(prev, h, 32);
    if (seq % CHECKPOINT_EVERY == 0) {
        char msg[96], sig_hex[129];
        uint8_t sig[64];
        snprintf(msg, sizeof msg, "%llu|%s", (unsigned long long)seq, hash_hex);
        crypto_eddsa_sign(sig, sk, (const uint8_t *)msg, strlen(msg));
        hex_encode(sig, 64, sig_hex);
        fprintf(logf, "C|%s|%s\n", msg, sig_hex);
        if (witf) { fprintf(witf, "C|%s|%s\n", msg, sig_hex); fflush(witf); fsync(fileno(witf)); }
    }
    fflush(logf);
    fsync(fileno(logf));
    return seq;
}
