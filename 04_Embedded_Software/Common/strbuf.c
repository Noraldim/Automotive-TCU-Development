/** @file strbuf.c */
#include "strbuf.h"
#include <string.h>
#include "tcu_port.h"

void sb_init(sb_t *s, char *buf, size_t cap)
{
    s->buf = buf; s->cap = cap; s->len = 0u; s->overflow = false;
    if (cap > 0u) { buf[0] = '\0'; }
}

void sb_ch(sb_t *s, char c)
{
    if ((s->len + 1u) < s->cap) {
        s->buf[s->len++] = c;
        s->buf[s->len] = '\0';
    } else {
        s->overflow = true;
    }
}

void sb_str(sb_t *s, const char *str)
{
    while (*str != '\0') { sb_ch(s, *str++); }
}

void sb_u32(sb_t *s, uint32_t v)
{
    char tmp[10];
    uint8_t n = 0u;
    do { tmp[n++] = (char)('0' + (v % 10u)); v /= 10u; } while (v != 0u);
    while (n > 0u) { sb_ch(s, tmp[--n]); }
}

static uint32_t mag(int32_t v)
{
    return (v < 0) ? (0u - (uint32_t)v) : (uint32_t)v;
}

void sb_i32(sb_t *s, int32_t v)
{
    if (v < 0) { sb_ch(s, '-'); }
    sb_u32(s, mag(v));
}

void sb_fix(sb_t *s, int32_t v, uint8_t decimals)
{
    uint32_t m = mag(v);
    uint32_t div = 1u;
    for (uint8_t i = 0u; i < decimals; i++) { div *= 10u; }
    if (v < 0) { sb_ch(s, '-'); }
    sb_u32(s, m / div);
    if (decimals > 0u) {
        uint32_t frac = m % div;
        sb_ch(s, '.');
        for (div /= 10u; div > 0u; div /= 10u) {
            sb_ch(s, (char)('0' + ((frac / div) % 10u)));
        }
    }
}

void sb_hex(sb_t *s, const uint8_t *data, size_t len)
{
    static const char digits[] = "0123456789ABCDEF";
    for (size_t i = 0u; i < len; i++) {
        sb_ch(s, digits[data[i] >> 4]);
        sb_ch(s, digits[data[i] & 0x0Fu]);
    }
}

static const char *json_find(const char *js, const char *key)
{
    size_t klen = strlen(key);
    for (const char *p = js; (p = strchr(p, '"')) != NULL; p++) {
        if ((strncmp(p + 1, key, klen) == 0) && (p[klen + 1u] == '"')) {
            const char *q = p + klen + 2u;
            while (*q == ' ') { q++; }
            if (*q == ':') {
                q++;
                while (*q == ' ') { q++; }
                return q;
            }
        }
    }
    return NULL;
}

bool json_str(const char *js, const char *key, char *out, size_t cap)
{
    const char *p = json_find(js, key);
    size_t n = 0u;
    if ((p == NULL) || (*p != '"') || (cap == 0u)) { return false; }
    for (p++; (*p != '"') && (*p != '\0'); p++) {
        if ((*p == '\\') || ((n + 1u) >= cap)) { return false; }
        out[n++] = *p;
    }
    out[n] = '\0';
    return (*p == '"');
}

bool json_u32(const char *js, const char *key, uint32_t *out)
{
    const char *p = json_find(js, key);
    return (p != NULL) && parse_u32(&p, out);
}

bool parse_u32(const char **p, uint32_t *out)
{
    uint32_t v = 0u;
    const char *s = *p;
    if ((*s < '0') || (*s > '9')) { return false; }
    while ((*s >= '0') && (*s <= '9')) {
        uint32_t d = (uint32_t)(*s - '0');
        if (v > ((UINT32_MAX - d) / 10u)) { return false; }
        v = (v * 10u) + d;
        s++;
    }
    *p = s; *out = v;
    return true;
}

static int hex_nibble(char c)
{
    if ((c >= '0') && (c <= '9')) { return c - '0'; }
    if ((c >= 'A') && (c <= 'F')) { return c - 'A' + 10; }
    if ((c >= 'a') && (c <= 'f')) { return c - 'a' + 10; }
    return -1;
}

int hex_decode(const char *hex, uint8_t *out, size_t cap)
{
    size_t n = 0u;
    while (hex[0] != '\0') {
        int hi = hex_nibble(hex[0]);
        int lo = (hi < 0) ? -1 : hex_nibble(hex[1]);
        if ((lo < 0) || (n >= cap)) { return -1; }
        out[n++] = (uint8_t)((hi << 4) | lo);
        hex += 2;
    }
    return (int)n;
}

void log_msg(const char *tag, const char *text)
{
    char line[96];
    sb_t s;
    sb_init(&s, line, sizeof line);
    sb_ch(&s, '['); sb_str(&s, tag); sb_str(&s, "] "); sb_str(&s, text);
    port_log(line);
}

void log_val(const char *tag, const char *text, int32_t value)
{
    char line[96];
    sb_t s;
    sb_init(&s, line, sizeof line);
    sb_ch(&s, '['); sb_str(&s, tag); sb_str(&s, "] "); sb_str(&s, text);
    sb_ch(&s, ' '); sb_i32(&s, value);
    port_log(line);
}
