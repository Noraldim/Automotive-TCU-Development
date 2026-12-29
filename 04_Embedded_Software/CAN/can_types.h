/** @file can_types.h */
#ifndef CAN_TYPES_H
#define CAN_TYPES_H
#include <stdint.h>
typedef struct { uint32_t id; uint8_t dlc; uint8_t data[8]; } can_frame_t;  /* 11-bit IDs */
#endif
