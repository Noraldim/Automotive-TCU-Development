/**
 * @file at_client.h
 * @brief Non-blocking AT command engine.
 *
 * One command covers the full SIM7600 pattern:
 *   send "AT+X\r" -> optional '>' prompt and raw data -> "OK" -> optional
 *   result URC ("+CMQTTCONNECT: 0,0") that may arrive before or after "OK".
 */
#ifndef AT_CLIENT_H
#define AT_CLIENT_H
#include <stdbool.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

typedef enum { AT_IDLE = 0, AT_BUSY, AT_OK, AT_ERROR, AT_TIMEOUT } at_result_t;
typedef enum { AT_RAW_TOPIC = 0, AT_RAW_PAYLOAD, AT_RAW_HTTP } at_raw_t;

typedef void (*at_urc_fn)(const char *line);
/** Raw bytes; `last` is true with the final byte block. */
typedef void (*at_raw_fn)(at_raw_t kind, const uint8_t *data, uint16_t len, bool last);

void at_init(at_urc_fn urc, at_raw_fn raw);
/**
 * @param info   prefix of an information line to capture, or NULL
 * @param urc    prefix of the final result URC to wait for, or NULL
 * @param data   raw data sent after '>', or NULL
 */
bool at_start(const char *cmd, const char *info, const char *urc,
              const uint8_t *data, uint16_t len, uint32_t timeout_ms, uint32_t now);
void at_task(uint32_t now);
at_result_t at_result(void);
/** Captured info/URC text after the prefix (leading blanks removed). */
const char *at_text(void);
void at_release(void);              /* back to AT_IDLE after reading the result */
void at_abort(void);
#ifdef __cplusplus
}
#endif
#endif
