/** @file crc.h  CRC-8 SAE J1850 (E2E protection) and CRC-32 (NVM, boot metadata). */
#ifndef CRC_H
#define CRC_H
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
uint8_t  crc8_j1850(const uint8_t *data, size_t len);
uint32_t crc32_ieee(const void *data, size_t len);
#ifdef __cplusplus
}
#endif
#endif
