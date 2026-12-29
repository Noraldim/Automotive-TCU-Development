/** @file tcu_app.h  Application entry points. */
#ifndef TCU_APP_H
#define TCU_APP_H
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
typedef enum { MODE_INIT = 0, MODE_RUN, MODE_DEGRADED, MODE_SLEEP } tcu_mode_t;
void tcu_init(void);
void tcu_task(void);            /* call continuously; never blocks for long */
tcu_mode_t tcu_mode(void);
uint16_t tcu_backlog(void);     /* stored records waiting for upload */
#ifdef __cplusplus
}
#endif
#endif
