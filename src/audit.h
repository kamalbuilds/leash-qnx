#ifndef LEASH_AUDIT_H
#define LEASH_AUDIT_H
#include "common.h"

#define CHECKPOINT_EVERY 8

int audit_open(const char *log_path, const char *key_path, const char *pub_path,
               const char *witness_path, char *err, size_t errsz);
/* Appends one entry, returns its seq and hex hash. Writes a signed checkpoint every CHECKPOINT_EVERY entries. */
uint64_t audit_append(int allow, const char *rule, const char *cmd, char hash_hex[65]);
uint64_t audit_seq(void);

void hex_encode(const uint8_t *in, size_t n, char *out);
int hex_decode(const char *in, uint8_t *out, size_t n);
void entry_hash(const uint8_t prev[32], const char *body, uint8_t out[32]);

#endif
