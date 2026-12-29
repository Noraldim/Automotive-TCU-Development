/**
 * @file vehicle_can.h
 * @brief Vehicle signal database: decoding, E2E check and timeout supervision.
 *        Mirrors CAN/vehicle.dbc.
 */
#ifndef VEHICLE_CAN_H
#define VEHICLE_CAN_H
#include <stdbool.h>
#include <stdint.h>
#include "can_types.h"
#ifdef __cplusplus
extern "C" {
#endif

#define CAN_ID_ENGINE_1     0x0C0u  /* 20 ms,  from ECM */
#define CAN_ID_SPEED_1      0x0D0u  /* 20 ms,  from ABS */
#define CAN_ID_BODY_1       0x1A0u  /* 100 ms, from BCM */
#define CAN_ID_ODO_1        0x2F0u  /* 100 ms, from IPC */
#define CAN_ID_TCU_STATUS   0x5C0u  /* 500 ms, sent by TCU */
#define CAN_ID_DIAG_REQ     0x754u
#define CAN_ID_DIAG_RESP    0x75Cu
#define CAN_ID_DIAG_FUNC    0x7DFu

typedef enum { VMSG_ENGINE = 0, VMSG_SPEED, VMSG_BODY, VMSG_ODO, VMSG_COUNT } vmsg_t;
typedef enum { IGN_OFF = 0, IGN_ACC = 1, IGN_ON = 2, IGN_CRANK = 3 } ignition_t;

typedef struct {
    uint16_t speed_x100;    /* 0.01 km/h */
    uint16_t rpm;
    int16_t  coolant_c;
    uint8_t  throttle_pct;
    uint8_t  fuel_pct;
    uint8_t  ignition;      /* ignition_t */
    uint8_t  doors;         /* bit0 FL, 1 FR, 2 RL, 3 RR, 4 trunk */
    bool     locked;
    bool     brake;
    uint32_t odo_x10;       /* 0.1 km */
} vehicle_t;

void vcan_init(uint32_t now);
/** Returns true when the identifier belongs to the vehicle database. */
bool vcan_on_frame(const can_frame_t *f, uint32_t now);
const vehicle_t *vcan_data(void);
bool vcan_valid(vmsg_t m, uint32_t now);        /* received recently, E2E good */
bool vcan_timeout(vmsg_t m, uint32_t now);
bool vcan_e2e_failing(vmsg_t m);
uint32_t vcan_last_rx(void);
bool vcan_any_rx(void);
#ifdef __cplusplus
}
#endif
#endif
