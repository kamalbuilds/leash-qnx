/* leash-verify: offline proof that a Leash audit log is intact.
 * Recomputes the BLAKE2b chain, checks every EdDSA checkpoint against the vehicle's public key,
 * and (optionally) against an independent witness copy of the checkpoints. Exit 0 intact, 1 tampered. */
#include "audit.h"
#include "../third_party/monocypher/monocypher.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MAX_CP 100000

typedef struct { unsigned long long seq; char hash[65]; char sig[129]; } cp_t;

static int read_pub(const char *path, uint8_t pk[32]) {
    FILE *f = fopen(path, "r");
    char hex[80] = {0};
    if (!f || !fgets(hex, sizeof hex, f)) { if (f) fclose(f); return -1; }
    fclose(f);
    return hex_decode(hex, pk, 32);
}

static int parse_cp(char *line, cp_t *c) {
    char *s = line + 2, *h = strchr(s, '|');
    if (!h) return -1;
    char *g = strchr(h + 1, '|');
    if (!g || g - h - 1 != 64) return -1;
    c->seq = strtoull(s, NULL, 10);
    memcpy(c->hash, h + 1, 64); c->hash[64] = 0;
    snprintf(c->sig, sizeof c->sig, "%.128s", g + 1);
    return 0;
}

static int cp_valid(const cp_t *c, const uint8_t pk[32]) {
    uint8_t sig[64];
    char msg[96];
    if (hex_decode(c->sig, sig, 64) != 0) return 0;
    snprintf(msg, sizeof msg, "%llu|%s", c->seq, c->hash);
    return crypto_eddsa_check(sig, pk, (const uint8_t *)msg, strlen(msg)) == 0;
}

int main(int argc, char **argv) {
    if (argc < 3) {
        fprintf(stderr, "usage: leash-verify <audit.log> <vehicle.pub> [witness.log]\n");
        return 2;
    }
    uint8_t pk[32];
    if (read_pub(argv[2], pk) != 0) { fprintf(stderr, "cannot read public key %s\n", argv[2]); return 2; }
    FILE *f = fopen(argv[1], "r");
    if (!f) { perror(argv[1]); return 2; }

    static cp_t wit[MAX_CP];
    int nwit = 0;
    if (argc > 3) {
        FILE *w = fopen(argv[3], "r");
        if (!w) { perror(argv[3]); return 2; }
        char line[512];
        while (fgets(line, sizeof line, w) && nwit < MAX_CP)
            if (line[0] == 'C' && parse_cp(line, &wit[nwit]) == 0) {
                if (!cp_valid(&wit[nwit], pk)) {
                    printf("TAMPERED witness checkpoint seq %llu has an invalid signature\n", wit[nwit].seq);
                    return 1;
                }
                nwit++;
            }
        fclose(w);
    }

    uint8_t prev[32] = {0}, h[32];
    unsigned long long expect = 1, entries = 0, cps = 0, witness_hits = 0;
    char line[2048], hash_hex[65] = {0};
    unsigned long long lineno = 0;
    while (fgets(line, sizeof line, f)) {
        lineno++;
        line[strcspn(line, "\n")] = 0;
        if (line[0] == 'E') {
            /* E|seq|ns|verdict|rule|cmd|prev|hash : body is everything between "E|" and "|prev|hash" */
            char *hpos = strrchr(line, '|');
            if (!hpos) goto malformed;
            *hpos = 0;
            char *ppos = strrchr(line, '|');
            if (!ppos) goto malformed;
            *ppos = 0;
            const char *body = line + 2;
            unsigned long long s = strtoull(body, NULL, 10);
            uint8_t claimed_prev[32], claimed[32];
            if (hex_decode(ppos + 1, claimed_prev, 32) || hex_decode(hpos + 1, claimed, 32)) goto malformed;
            if (s != expect) {
                printf("TAMPERED line %llu: entry seq %llu, expected %llu (entry removed or reordered)\n", lineno, s, expect);
                return 1;
            }
            if (memcmp(claimed_prev, prev, 32) != 0) {
                printf("TAMPERED entry %llu: prev-hash link broken\n", s);
                return 1;
            }
            entry_hash(prev, body, h);
            if (memcmp(h, claimed, 32) != 0) {
                printf("TAMPERED entry %llu: content does not match its hash\n  %s\n", s, body);
                return 1;
            }
            memcpy(prev, h, 32);
            hex_encode(h, 32, hash_hex);
            expect++;
            entries++;
        } else if (line[0] == 'C') {
            cp_t c;
            if (parse_cp(line, &c) != 0) goto malformed;
            if (c.seq != expect - 1 || strcmp(c.hash, hash_hex) != 0) {
                printf("TAMPERED checkpoint %llu: does not match the recomputed chain\n", c.seq);
                return 1;
            }
            if (!cp_valid(&c, pk)) {
                printf("TAMPERED checkpoint %llu: signature invalid for vehicle key\n", c.seq);
                return 1;
            }
            for (int i = 0; i < nwit; i++)
                if (wit[i].seq == c.seq) {
                    if (strcmp(wit[i].hash, c.hash) != 0) {
                        printf("TAMPERED checkpoint %llu: log disagrees with the independent witness (log rewritten and re-signed)\n", c.seq);
                        return 1;
                    }
                    witness_hits++;
                }
            cps++;
        } else if (line[0]) {
            goto malformed;
        }
    }
    fclose(f);
    if (nwit) {
        unsigned long long last_wit = wit[nwit - 1].seq;
        if (last_wit > entries) {
            printf("TAMPERED log ends at entry %llu but the witness holds a checkpoint at %llu (log truncated)\n", entries, last_wit);
            return 1;
        }
    }
    printf("INTACT %llu entries, %llu signed checkpoints", entries, cps);
    if (nwit) printf(", %llu matched against witness", witness_hits);
    printf(", head %.16s\n", hash_hex[0] ? hash_hex : "(empty)");
    if (entries % CHECKPOINT_EVERY)
        printf("note: last %llu entries are after the newest checkpoint\n", entries % CHECKPOINT_EVERY);
    return 0;
malformed:
    printf("TAMPERED line %llu: malformed record\n", lineno);
    return 1;
}
