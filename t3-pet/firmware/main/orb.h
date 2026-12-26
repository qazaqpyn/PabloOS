// Pablo's orb: a particle sphere inside gyroscope rings, drawn without LVGL.
// It is drawn as brightness only (one byte per pixel), then tinted with the colour of the mood.
#pragma once
#include <stdint.h>

#define ORB_MAX        240   // largest picture, width and height
#define ORB_PARTICLES  260

typedef struct {
    float scale;       // 1.0 = full size
    float spin;        // seconds, running faster when Pablo is busy
    float time;        // seconds
    float level;       // microphone level, 0..1
    int particles;     // fewer = faster
} orb_frame_t;

void orb_init(void);
void orb_render(uint8_t *light, int size, const orb_frame_t *frame);
void orb_palette(uint16_t lut[256], int r, int g, int b);
void orb_colorize(const uint8_t *light, uint16_t *rgb565, int pixels, const uint16_t lut[256]);
