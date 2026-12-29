/**
 * @file ota.h
 * @brief Download, verify and stage a firmware image.
 *
 * Manifest (MQTT command):
 *  {"cmd":"ota","id":"7","ver":10300,"size":51200,"url":"http://...",
 *   "sha":"<64 hex>","sig":"<64 hex>"}
 *  sig = HMAC-SHA-256(key, "<ver>|<size>|<sha>")
 */
#ifndef OTA_H
#define OTA_H
#include <stdbool.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
typedef enum { OTA_IDLE = 0, OTA_OPEN, OTA_DOWNLOAD, OTA_VERIFY, OTA_READY, OTA_FAILED } ota_state_t;
typedef enum { OTA_E_NONE = 0, OTA_E_MANIFEST, OTA_E_SIGNATURE, OTA_E_VERSION, OTA_E_SIZE,
               OTA_E_DOWNLOAD, OTA_E_HASH, OTA_E_FLASH, OTA_E_BUSY, OTA_E_ROLLED_BACK } ota_error_t;

void ota_init(uint32_t now);
ota_error_t ota_start(const char *manifest);
void ota_http_data(const uint8_t *data, uint16_t len);
/** @param safe  vehicle is parked and the ignition is off: reset is allowed */
void ota_task(uint32_t now, bool safe, bool online);
ota_state_t ota_state(void);
ota_error_t ota_error(void);
uint8_t ota_progress(void);         /* percent */
bool ota_on_trial(void);
#ifdef __cplusplus
}
#endif
#endif
