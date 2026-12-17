/* XORBIT: the app's half of the contract with fm1-base (device/unity.c, host/plat_host.c). */
#pragma once
#include <stdint.h>
#include "plat.h"

#define APP_NAME "XORBIT"
#define XORBIT_VERSION "1.0.0"            /* shown small at the top of the settings (bump it with each build) */
#define APP_SPLASH_RGB RGB(63, 182, 220)
#define APP_SPLASH                        /* the boot screen: black, the intro grows out of it (not the name on paper) */
#define APP_BLOCK 256u                   /* frames per audio block: 5.8 ms at 44.1 kHz */
#define APP_DIM_LEVELS                    /* plat_dim_ns: the intro's lights fade in and out (intro_lights) */
#define APP_TOUCH                         /* velocity from the keys (lib/touch.h) */
#define APP_CANVAS_PX (240u * 80u)        /* the screen is drawn in three strips of 80 rows */

/* the store: the sound being played (kept across a power-off), the 16 saved sounds (two objects of 8), the panel's
 * calibration (the platform's; the same place other fm1-base firmwares keep it), the settings (0.1.32: the free pair
 * between the slots and the panel; an object keeps its number: added after OBJ_PANEL) */
enum { OBJ_STATE, OBJ_SLOTS0, OBJ_SLOTS1, OBJ_PANEL, OBJ_SET, OBJ_SEQ, OBJ_SONG0, OBJ_SONG1, OBJ_SONG2, OBJ_SONG3,
       OBJ_NOBJ };
#define APP_STORE_MAP {0xD4000u, 0xD6000u, 0xD8000u, 0xDC000u, 0xDA000u, 0xDE000u, 0xCC000u, 0xCE000u, 0xD0000u, \
                       0xD2000u}   /* (OBJ_SEQ 0.1.33: the pattern; OBJ_SONG0-3 0.1.89 doll: the pasted songs) */

void app_init(void);
void app_render(int32_t *lr, uint32_t n, uint32_t master_q12);
void app_panic(void);
void app_ui_init(void);
void app_splash(void);
void app_frame(void);
void app_input_only(void);
void app_say(const char *a, const char *b);

#define APP_HOST_EXPECT
int app_expect(const char *what, int *got);
#define APP_RESTART                        /* (0.2.08: CPU CORE changed in SETTINGS: K2-K4 restart now, plat_restart) */
#define APP_SYSEX_BYTE                     /* (0.1.89 doll: the paste page's SysEx, every byte, any length) */
#define APP_SYSEX                          /* (0.3.00: plat_sysex_send: the MINE sounds backed up to the paste page) */
void app_sysex_byte(uint8_t b);
