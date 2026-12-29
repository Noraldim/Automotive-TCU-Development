/** @file console.h  Text commands of the simulation. */
#ifndef CONSOLE_H
#define CONSOLE_H
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
extern const uint16_t TCU_CAN_IDS[6];
void tcu_console(const char *line);
#ifdef __cplusplus
}
#endif
#endif
