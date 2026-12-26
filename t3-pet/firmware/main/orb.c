// Draws the orb of docs/pablo-designs.html (design A). All shapes add light on top of each other.
#include "orb.h"

#include <math.h>
#include <string.h>

#define TAU        6.2831853f
#define RING_STEPS 72

static uint8_t *px;                  // picture being drawn
static int dim;                      // its width and height
static float dots[ORB_PARTICLES][3]; // particle positions on the sphere

static double noise(int i, int k)
{
    double x = sin(i * 91.7 + k * 17.3) * 43758.5453;
    return x - floor(x);
}

void orb_init(void)
{
    for (int i = 0; i < ORB_PARTICLES; i++) {
        float u = noise(i, 1) * 2 - 1, v = noise(i, 2) * TAU, r = 66 + noise(i, 3) * 44;
        float q = sqrtf(1 - u * u);
        dots[i][0] = r * q * cosf(v);
        dots[i][1] = r * u;
        dots[i][2] = r * q * sinf(v);
    }
}

static inline void add(int i, int light)
{
    int v = px[i] + light;
    px[i] = v > 255 ? 255 : v;
}

// Clips a box to the picture.
static int lo(float v) { int i = (int)floorf(v); return i < 0 ? 0 : i; }
static int hi(float v) { int i = (int)ceilf(v); return i > dim - 1 ? dim - 1 : i; }

static void disc(float cx, float cy, float r, float light)
{
    float inner = r > 0.5f ? (r - 0.5f) * (r - 0.5f) : -1, outer = (r + 0.5f) * (r + 0.5f);
    for (int y = lo(cy - r - 1); y <= hi(cy + r + 1); y++) {
        for (int x = lo(cx - r - 1); x <= hi(cx + r + 1); x++) {
            float dx = x - cx, dy = y - cy, d2 = dx * dx + dy * dy;
            if (d2 >= outer) continue;
            float cover = d2 <= inner ? 1 : r + 0.5f - sqrtf(d2);
            if (cover > 0) add(y * dim + x, (int)(light * (cover > 1 ? 1 : cover)));
        }
    }
}

// A thick line. The far end is left open so that joined pieces do not double up.
static void stroke(float x0, float y0, float x1, float y1, float width, float light)
{
    float dx = x1 - x0, dy = y1 - y0, len2 = dx * dx + dy * dy;
    if (len2 < 0.01f) return;
    float inv = 1 / sqrtf(len2), half = width / 2, pad = half + 1;
    for (int y = lo(fminf(y0, y1) - pad); y <= hi(fmaxf(y0, y1) + pad); y++) {
        for (int x = lo(fminf(x0, x1) - pad); x <= hi(fmaxf(x0, x1) + pad); x++) {
            float ax = x - x0, ay = y - y0, along = ax * dx + ay * dy;
            if (along < 0 || along >= len2) continue;
            float cover = half + 0.5f - fabsf(dx * ay - dy * ax) * inv;
            if (cover > 0) add(y * dim + x, (int)(light * (cover > 1 ? 1 : cover)));
        }
    }
}

// Soft round light, brightest in the middle. Whole numbers only: it covers many pixels.
static void glow(int c, float radius, int peak)
{
    int r = (int)radius;
    if (r < 2) return;
    int r2 = r * r;
    uint32_t k = (256u << 16) / r2;
    for (int y = lo(c - r); y <= hi(c + r); y++) {
        int dy = y - c;
        int reach = (int)sqrtf((float)(r2 - dy * dy > 0 ? r2 - dy * dy : 0));
        for (int x = lo(c - reach); x <= hi(c + reach); x++) {
            int dx = x - c, left = r2 - dx * dx - dy * dy;
            if (left <= 0) continue;
            uint32_t q = ((uint32_t)left * k) >> 16;            // 0..256
            add(y * dim + x, (int)((peak * q * q) >> 16));
        }
    }
}

// Turns a point around the vertical axis, tips it towards the viewer and adds perspective.
typedef struct { float cy, sy, cx, sx; } turn_t;
typedef struct { float x, y, z; } point_t;

static turn_t turning(float yaw, float pitch)
{
    return (turn_t){ cosf(yaw), sinf(yaw), cosf(pitch), sinf(pitch) };
}

static point_t project(const turn_t *t, float x, float y, float z, float scale)
{
    float X = x * t->cy + z * t->sy, Z = -x * t->sy + z * t->cy;
    float Y = y * t->cx - Z * t->sx;
    Z = y * t->sx + Z * t->cx;
    float p = (1 + Z * 0.0016f) * scale;
    return (point_t){ X * p, Y * p, Z };
}

void orb_render(uint8_t *light, int size, const orb_frame_t *f)
{
    // radius, tilt, spin, roll, width. The different rolls cross the rings like a gyroscope.
    static const float rings[4][5] = {
        {98, 1.20f,  0.45f,  0.35f, 5},
        {86, 0.90f, -0.70f, -0.90f, 7},
        {70, 1.35f,  1.10f,  1.45f, 6},
        {50, 0.60f,  1.70f, -0.30f, 3},
    };
    px = light;
    dim = size;
    memset(px, 0, (size_t)size * size);

    float s = f->scale, c = (size - 1) / 2.0f;
    int mid = size / 2;
    glow(mid, 110 * s, 40);

    float swell = (1 + f->level * 0.14f) * s;
    float fine = s > 0.6f ? s : 0.6f;                          // dots stay visible when small
    turn_t t = turning(f->spin * 0.35f, 0.35f);
    int count = f->particles > ORB_PARTICLES ? ORB_PARTICLES : f->particles;
    for (int i = 0; i < count; i++) {
        point_t p = project(&t, dots[i][0], dots[i][1], dots[i][2], swell);
        float depth = fminf(fmaxf((p.z + 110) / 220, 0), 1);
        disc(c + p.x, c + p.y, (0.6f + depth * 1.5f) * fine, 200 * (0.2f + depth * 0.75f));
    }

    for (int n = 0; n < 4; n++) {
        float r = rings[n][0], spin = rings[n][2];
        float roll = rings[n][3] + sinf(f->spin * spin * 0.5f) * 0.35f;
        float cr = cosf(roll), sr = sinf(roll);
        int phase = (int)floorf(spin * 10);
        turn_t rt = turning(f->spin * spin, rings[n][1]);
        float lx = 0, ly = 0;
        for (int i = 0; i <= RING_STEPS; i++) {
            float a = i * (TAU / RING_STEPS);
            point_t p = project(&rt, r * cosf(a), 0, r * sinf(a), s);
            float x = c + p.x * cr - p.y * sr, y = c + p.x * sr + p.y * cr;
            if (i && (i + phase) % 36 > 4) {                   // leaves gaps in the ring
                stroke(lx, ly, x, y, rings[n][4] * s, 200 * (0.12f + (p.z + r) / (2 * r) * 0.45f));
            }
            lx = x;
            ly = y;
        }
    }

    float beat = (1 + sinf(f->time * 2.4f) * 0.05f + f->level * 0.5f) * s;
    glow(mid, 46 * beat, 190);
    float lx = c + 30 * beat, ly = c;
    for (int i = 1; i <= 48; i++) {
        float a = i * (TAU / 48);
        float x = c + 30 * beat * cosf(a), y = c + 30 * beat * sinf(a);
        stroke(lx, ly, x, y, 1.2f, 140);
        lx = x;
        ly = y;
    }
    disc(c, c, 9 * beat, 255);
}

void orb_palette(uint16_t lut[256], int r, int g, int b)
{
    for (int v = 0; v < 256; v++) {
        int a = v > 200 ? 200 : v;
        int white = v > 200 ? (v - 200) * 230 / 55 : 0;        // the brightest light turns white
        int cr = r * a / 200, cg = g * a / 200, cb = b * a / 200;
        cr += (255 - cr) * white / 255;
        cg += (255 - cg) * white / 255;
        cb += (255 - cb) * white / 255;
        lut[v] = (uint16_t)(((cr >> 3) << 11) | ((cg >> 2) << 5) | (cb >> 3));
    }
}

void orb_colorize(const uint8_t *light, uint16_t *rgb565, int pixels, const uint16_t lut[256])
{
    for (int i = 0; i < pixels; i++) rgb565[i] = lut[light[i]];
}
