/** @file sha256.c */
#include "sha256.h"
#include <string.h>

static const uint32_t K[64] = {
    0x428a2f98u,0x71374491u,0xb5c0fbcfu,0xe9b5dba5u,0x3956c25bu,0x59f111f1u,0x923f82a4u,0xab1c5ed5u,
    0xd807aa98u,0x12835b01u,0x243185beu,0x550c7dc3u,0x72be5d74u,0x80deb1feu,0x9bdc06a7u,0xc19bf174u,
    0xe49b69c1u,0xefbe4786u,0x0fc19dc6u,0x240ca1ccu,0x2de92c6fu,0x4a7484aau,0x5cb0a9dcu,0x76f988dau,
    0x983e5152u,0xa831c66du,0xb00327c8u,0xbf597fc7u,0xc6e00bf3u,0xd5a79147u,0x06ca6351u,0x14292967u,
    0x27b70a85u,0x2e1b2138u,0x4d2c6dfcu,0x53380d13u,0x650a7354u,0x766a0abbu,0x81c2c92eu,0x92722c85u,
    0xa2bfe8a1u,0xa81a664bu,0xc24b8b70u,0xc76c51a3u,0xd192e819u,0xd6990624u,0xf40e3585u,0x106aa070u,
    0x19a4c116u,0x1e376c08u,0x2748774cu,0x34b0bcb5u,0x391c0cb3u,0x4ed8aa4au,0x5b9cca4fu,0x682e6ff3u,
    0x748f82eeu,0x78a5636fu,0x84c87814u,0x8cc70208u,0x90befffau,0xa4506cebu,0xbef9a3f7u,0xc67178f2u };

static uint32_t ror(uint32_t x, uint8_t n) { return (x >> n) | (x << (32u - n)); }

static void block(sha256_t *c, const uint8_t *p)
{
    uint32_t w[16];
    uint32_t s[8];
    for (uint8_t i = 0u; i < 16u; i++) {
        w[i] = ((uint32_t)p[4u*i] << 24) | ((uint32_t)p[4u*i+1u] << 16) |
               ((uint32_t)p[4u*i+2u] << 8) | (uint32_t)p[4u*i+3u];
    }
    memcpy(s, c->h, sizeof s);
    for (uint8_t i = 0u; i < 64u; i++) {
        if (i >= 16u) {
            uint32_t a = w[(i + 1u) & 15u];
            uint32_t b = w[(i + 14u) & 15u];
            w[i & 15u] += (ror(a, 7) ^ ror(a, 18) ^ (a >> 3)) + w[(i + 9u) & 15u] +
                          (ror(b, 17) ^ ror(b, 19) ^ (b >> 10));
        }
        uint32_t t1 = s[7] + (ror(s[4], 6) ^ ror(s[4], 11) ^ ror(s[4], 25)) +
                      ((s[4] & s[5]) ^ (~s[4] & s[6])) + K[i] + w[i & 15u];
        uint32_t t2 = (ror(s[0], 2) ^ ror(s[0], 13) ^ ror(s[0], 22)) +
                      ((s[0] & s[1]) ^ (s[0] & s[2]) ^ (s[1] & s[2]));
        s[7] = s[6]; s[6] = s[5]; s[5] = s[4]; s[4] = s[3] + t1;
        s[3] = s[2]; s[2] = s[1]; s[1] = s[0]; s[0] = t1 + t2;
    }
    for (uint8_t i = 0u; i < 8u; i++) { c->h[i] += s[i]; }
}

void sha256_init(sha256_t *c)
{
    static const uint32_t iv[8] = { 0x6a09e667u,0xbb67ae85u,0x3c6ef372u,0xa54ff53au,
                                    0x510e527fu,0x9b05688cu,0x1f83d9abu,0x5be0cd19u };
    memcpy(c->h, iv, sizeof iv);
    c->total = 0u; c->used = 0u;
}

void sha256_update(sha256_t *c, const uint8_t *data, size_t len)
{
    c->total += (uint32_t)len;                  /* images are far below 512 MB */
    for (size_t i = 0u; i < len; i++) {
        c->buf[c->used++] = data[i];
        if (c->used == 64u) { block(c, c->buf); c->used = 0u; }
    }
}

void sha256_final(sha256_t *c, uint8_t out[SHA256_LEN])
{
    uint32_t bits = c->total << 3;
    uint32_t hi = c->total >> 29;
    c->buf[c->used++] = 0x80u;
    if (c->used > 56u) {
        memset(&c->buf[c->used], 0, 64u - (size_t)c->used);
        block(c, c->buf); c->used = 0u;
    }
    memset(&c->buf[c->used], 0, 56u - (size_t)c->used);
    for (uint8_t i = 0u; i < 4u; i++) {
        c->buf[56u + i] = (uint8_t)(hi >> (24u - (8u * i)));
        c->buf[60u + i] = (uint8_t)(bits >> (24u - (8u * i)));
    }
    block(c, c->buf);
    for (uint8_t i = 0u; i < 32u; i++) { out[i] = (uint8_t)(c->h[i / 4u] >> (24u - (8u * (i % 4u)))); }
}

void hmac_sha256(const uint8_t *key, size_t klen, const uint8_t *msg, size_t mlen, uint8_t out[SHA256_LEN])
{
    uint8_t pad[64];
    uint8_t k[64] = { 0 };
    sha256_t c;
    if (klen > sizeof k) { sha256_init(&c); sha256_update(&c, key, klen); sha256_final(&c, k); }
    else { memcpy(k, key, klen); }
    for (uint8_t i = 0u; i < 64u; i++) { pad[i] = (uint8_t)(k[i] ^ 0x36u); }
    sha256_init(&c); sha256_update(&c, pad, 64u); sha256_update(&c, msg, mlen); sha256_final(&c, out);
    for (uint8_t i = 0u; i < 64u; i++) { pad[i] = (uint8_t)(k[i] ^ 0x5Cu); }
    sha256_init(&c); sha256_update(&c, pad, 64u); sha256_update(&c, out, SHA256_LEN); sha256_final(&c, out);
}

bool secure_equal(const uint8_t *a, const uint8_t *b, size_t len)
{
    uint8_t d = 0u;
    for (size_t i = 0u; i < len; i++) { d |= (uint8_t)(a[i] ^ b[i]); }
    return d == 0u;
}
