/**
 * @file modem.h
 * @brief SIM7600 link manager: power-up, registration, MQTT session, publish,
 *        subscribe and HTTP download, with back-off and power-cycle recovery.
 */
#ifndef MODEM_H
#define MODEM_H
#include <stdbool.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

typedef enum { LINK_OFF = 0, LINK_BOOT, LINK_NO_SIM, LINK_SEARCHING, LINK_REGISTERED,
               LINK_CONNECTING, LINK_ONLINE, LINK_BACKOFF } link_state_t;
typedef enum { MF_NONE = 0, MF_NO_RESPONSE, MF_SIM, MF_REGISTRATION, MF_CLOUD } modem_fault_t;
typedef enum { PUB_IDLE = 0, PUB_BUSY, PUB_OK, PUB_FAIL } pub_state_t;
typedef enum { HTTP_IDLE = 0, HTTP_BUSY, HTTP_OK, HTTP_FAIL } http_state_t;

typedef void (*modem_cmd_fn)(const char *payload);
typedef void (*modem_data_fn)(const uint8_t *data, uint16_t len);

void modem_init(modem_cmd_fn on_command, modem_data_fn on_http_data, uint32_t now);
void modem_task(uint32_t now);
void modem_enable(bool on);
link_state_t modem_link(void);
bool modem_online(void);
modem_fault_t modem_fault(void);        /* last failure class, MF_NONE once online */
uint8_t modem_csq(void);                /* 0..31, 99 = unknown */
const char *modem_imei(void);

/** Publishes to tcu/<vin>/<leaf>. The payload is copied. */
bool modem_publish(const char *leaf, const char *payload, bool retain);
pub_state_t modem_pub_state(void);
void modem_pub_release(void);

bool modem_http_open(const char *url);  /* GET; body is kept in the modem */
uint32_t modem_http_size(void);
bool modem_http_read(uint32_t offset, uint16_t len);
void modem_http_close(void);
http_state_t modem_http_state(void);
void modem_http_release(void);
#ifdef __cplusplus
}
#endif
#endif
