// The line icons of PabloOS, drawn on the board from the paths in icons.c.
#pragma once
#include "lvgl.h"

typedef enum {
    I_GEAR, I_LIST, I_BACK, I_X, I_SEND, I_CHECK, I_MIC, I_AGAIN, I_PLUS, I_MINUS, I_CHAT, I_WIFI,
    I_LOCK, I_VOLUME, I_SUN, I_KEYS, I_PLAY, I_STOP, I_QUIET, I_BELL, I_DROP, I_SPARK, I_INFO, I_HOME, I_CLOCK,
    I_BATTERY,
    I_COUNT
} icon_t;

// An image of the icon, size x size pixels. It does not take touches.
lv_obj_t *icon_create(lv_obj_t *parent, icon_t icon, int size, lv_color_t color);
