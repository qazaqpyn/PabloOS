#pragma once
#include <stdbool.h>
#include <stdint.h>
static inline bool bsp_display_lock(uint32_t t) { (void)t; return true; }
static inline void bsp_display_unlock(void) {}
