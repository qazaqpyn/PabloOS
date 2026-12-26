#pragma once
#include <stdbool.h>
#include <stdint.h>
static inline bool bsp_display_lock(uint32_t t) { (void)t; return true; }
static inline void bsp_display_unlock(void) {}
#define ESP_OK 0
#define BSP_BUTTON_ID_BOOT 0
int bsp_display_brightness_set(int percent);
int bsp_user_button_init(void);
int bsp_button_get_pressed(int button, bool *pressed);
