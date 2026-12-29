/**
 * @file boot_core.h
 * @brief Update logic shared by the bootloader and the application.
 *
 * External flash layout (2 MB part, 4 KB sectors):
 *   0x000000  metadata copy A
 *   0x001000  metadata copy B
 *   0x010000  staging area   (new image)
 *   0x040000  backup area    (previous image, for rollback)
 *
 * States: EMPTY -> STAGED -> (bootloader copies) -> TRIAL -> CONFIRMED
 *                                                 -> ROLLED_BACK
 * A power cut at any point is safe: the copy restarts from the external flash.
 */
#ifndef BOOT_CORE_H
#define BOOT_CORE_H
#include <stdbool.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

#define XF_META_A       0x000000u
#define XF_META_B       0x001000u
#define XF_STAGING      0x010000u
#define XF_BACKUP       0x040000u
#define APP_MAX_SIZE    0x01A000u       /* 104 KB application partition */
#define BOOT_TRIALS_MAX 3u

typedef enum { BM_EMPTY = 0, BM_STAGED, BM_BACKED_UP, BM_TRIAL, BM_CONFIRMED, BM_ROLLBACK, BM_ROLLED_BACK } boot_state_t;

typedef struct {
    uint32_t magic, seq;
    uint32_t state;             /* boot_state_t */
    uint32_t version, size;
    uint32_t trials;
    uint32_t backup_valid;
    uint8_t  sha[32];           /* staged image */
    uint8_t  backup_sha[32];    /* APP_MAX_SIZE bytes of the previous image */
    uint32_t crc;
} boot_meta_t;

bool boot_meta_load(boot_meta_t *m);    /* false: nothing valid stored */
bool boot_meta_save(boot_meta_t *m);

/* internal application flash, implemented by the bootloader port */
bool boot_app_erase(void);
bool boot_app_write(uint32_t offset, const uint8_t *buf, uint32_t len);
void boot_app_read(uint32_t offset, uint8_t *buf, uint32_t len);

/** Bootloader decision. Returns true when an application may be started. */
bool boot_run(void);
/** Application side: accept the running trial image. */
bool boot_confirm(void);
#ifdef __cplusplus
}
#endif
#endif
