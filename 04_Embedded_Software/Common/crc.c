/** @file crc.c  Bitwise versions: small, and fast enough for 8-byte frames. */
#include "crc.h"

uint8_t crc8_j1850(const uint8_t *data, size_t len)
{
    uint8_t crc = 0xFFu;
    for (size_t i = 0u; i < len; i++) {
        crc ^= data[i];
        for (uint8_t b = 0u; b < 8u; b++) {
            crc = (uint8_t)(((uint32_t)crc << 1) ^ (((crc & 0x80u) != 0u) ? 0x1Du : 0u));
        }
    }
    return (uint8_t)(crc ^ 0xFFu);
}

uint32_t crc32_ieee(const void *data, size_t len)
{
    const uint8_t *p = (const uint8_t *)data;
    uint32_t crc = 0xFFFFFFFFu;
    for (size_t i = 0u; i < len; i++) {
        crc ^= p[i];
        for (uint8_t b = 0u; b < 8u; b++) {
            crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1u)));
        }
    }
    return ~crc;
}
