/**
 * @file uds.h
 * @brief ISO 14229 server. Requests arrive over CAN (ISO-TP) or from the cloud.
 *
 * Services: 10 session, 11 reset, 14 clear, 19 read DTC, 22 read DID,
 * 27 security access, 2E write DID, 3E tester present.
 * The cloud channel is limited to 10 (default), 14, 19, 22 and 3E.
 */
#ifndef UDS_H
#define UDS_H
#include <stdbool.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
typedef enum { UDS_SRC_CAN = 0, UDS_SRC_CLOUD } uds_src_t;
#define UDS_RESP_MAX 200u

void uds_init(uint32_t now);
void uds_task(uint32_t now);                /* S3 timer, delayed reset */
void uds_request(const uint8_t *req, uint16_t len, bool functional, uds_src_t src);
/** Runs a request and returns the response length (0 = no response). */
uint16_t uds_process(const uint8_t *req, uint16_t len, bool functional, uds_src_t src, uint8_t *resp);
uint8_t uds_session(void);
#ifdef __cplusplus
}
#endif
#endif
