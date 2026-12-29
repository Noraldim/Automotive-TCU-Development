/** @file sha256.h  SHA-256 and HMAC-SHA-256 (FIPS 180-4 / RFC 2104). */
#ifndef SHA256_H
#define SHA256_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
#define SHA256_LEN 32u
typedef struct { uint32_t h[8]; uint32_t total; uint8_t buf[64]; uint8_t used; } sha256_t;
void sha256_init(sha256_t *c);
void sha256_update(sha256_t *c, const uint8_t *data, size_t len);
void sha256_final(sha256_t *c, uint8_t out[SHA256_LEN]);
void hmac_sha256(const uint8_t *key, size_t klen, const uint8_t *msg, size_t mlen, uint8_t out[SHA256_LEN]);
/** Constant-time comparison. */
bool secure_equal(const uint8_t *a, const uint8_t *b, size_t len);
#ifdef __cplusplus
}
#endif
#endif
