/** @file strbuf.h  Bounded string builder, integer only (no printf, no heap). */
#ifndef STRBUF_H
#define STRBUF_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

typedef struct { char *buf; size_t cap; size_t len; bool overflow; } sb_t;

void sb_init(sb_t *s, char *buf, size_t cap);
void sb_ch(sb_t *s, char c);
void sb_str(sb_t *s, const char *str);
void sb_u32(sb_t *s, uint32_t v);
void sb_i32(sb_t *s, int32_t v);
/** Fixed point: sb_fix(s, -12345, 2) appends "-123.45". */
void sb_fix(sb_t *s, int32_t v, uint8_t decimals);
void sb_hex(sb_t *s, const uint8_t *data, size_t len);

/** Minimal JSON lookup for flat objects. Return false when absent/invalid. */
bool json_str(const char *js, const char *key, char *out, size_t cap);
bool json_u32(const char *js, const char *key, uint32_t *out);
/** Hex string to bytes; returns byte count, or -1 on malformed input. */
int  hex_decode(const char *hex, uint8_t *out, size_t cap);
/** Parses decimal digits, advances *p. Returns false if no digit is found. */
bool parse_u32(const char **p, uint32_t *out);

/** Logs "TAG text value". */
void log_msg(const char *tag, const char *text);
void log_val(const char *tag, const char *text, int32_t value);

#ifdef __cplusplus
}
#endif
#endif
