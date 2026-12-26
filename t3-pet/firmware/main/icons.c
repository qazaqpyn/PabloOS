// Line icons on a 24 x 24 grid, written as SVG path data (the same shapes as docs/pablo-os-2.html).
// Each one is turned into a smooth one-colour picture the first time it is used.
#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "esp_heap_caps.h"
#include "icons.h"

#define CIRCLE(cx_minus_r, cy, r, d) "M" cx_minus_r " " cy "a" r " " r " 0 1 0 " d " 0a" r " " r " 0 1 0 -" d " 0"

static const char *const PATHS[I_COUNT] = {
    [I_GEAR]   = CIRCLE("9", "12", "3", "6") CIRCLE("5.5", "12", "6.5", "13")
                 "M12 2.5v3M12 18.5v3M2.5 12h3M18.5 12h3M5.3 5.3l2.1 2.1M16.6 16.6l2.1 2.1M5.3 18.7l2.1-2.1M16.6 7.4l2.1-2.1",
    [I_LIST]   = "M9 6h11M9 12h11M9 18h11M4 6h.1M4 12h.1M4 18h.1",
    [I_BACK]   = "M15 5l-7 7 7 7",
    [I_X]      = "M6 6l12 12M18 6L6 18",
    [I_SEND]   = "M3 11L21 3l-7 18-3-8z",
    [I_CHECK]  = "M5 13l4.5 4.5L19 7",
    [I_MIC]    = "M9 6a3 3 0 0 1 6 0v5a3 3 0 0 1-6 0zM5.5 11a6.5 6.5 0 0 0 13 0M12 17.5V21",
    [I_AGAIN]  = "M20 12a8 8 0 1 1-2.5-5.8M19 2.5V7h-4.5",
    [I_PLUS]   = "M12 5v14M5 12h14",
    [I_MINUS]  = "M5 12h14",
    [I_CHAT]   = "M4 5h16v11H10l-5 4v-4H4z",
    [I_WIFI]   = "M2.5 9a14 14 0 0 1 19 0M6 13a9 9 0 0 1 12 0M9.5 16.5a4 4 0 0 1 5 0M12 20h.1",
    [I_LOCK]   = "M7 10.5h10a2 2 0 0 1 2 2v6a2 2 0 0 1-2 2H7a2 2 0 0 1-2-2v-6a2 2 0 0 1 2-2zM8 10.5V8a4 4 0 0 1 8 0v2.5",
    [I_VOLUME] = "M4 9.5h3.5L13 5v14l-5.5-4.5H4zM16.5 9a4 4 0 0 1 0 6M19 6.5a8 8 0 0 1 0 11",
    [I_SUN]    = CIRCLE("8", "12", "4", "8") "M12 2v3M12 19v3M2 12h3M19 12h3M5 5l2 2M17 17l2 2M5 19l2-2M17 7l2-2",
    [I_KEYS]   = "M4.5 6h15a2 2 0 0 1 2 2v8a2 2 0 0 1-2 2h-15a2 2 0 0 1-2-2V8a2 2 0 0 1 2-2z"
                 "M6 10h.1M10 10h.1M14 10h.1M18 10h.1M8 14.5h8",
    [I_PLAY]   = "M7 5l12 7-12 7z",
    [I_STOP]   = "M7 6h10a1 1 0 0 1 1 1v10a1 1 0 0 1-1 1H7a1 1 0 0 1-1-1V7a1 1 0 0 1 1-1z",
    [I_QUIET]  = "M4 11v2M8 8v8M12 4v16M16 8v8M20 11v2",
    [I_BELL]   = "M6 17v-6a6 6 0 0 1 12 0v6l1.5 2h-15zM10 21.5h4",
    [I_DROP]   = "M12 3s6.5 6.5 6.5 11a6.5 6.5 0 0 1-13 0C5.5 9.5 12 3 12 3z",
    [I_SPARK]  = "M12 3l2.2 6.8L21 12l-6.8 2.2L12 21l-2.2-6.8L3 12l6.8-2.2z",
    [I_INFO]   = CIRCLE("3", "12", "9", "18") "M12 11v6M12 7.5h.1",
    [I_HOME]   = "M3 11l9-8 9 8M5 9.5V21h14V9.5",
    [I_CLOCK]  = CIRCLE("3", "12", "9", "18") "M12 7v5l3.5 2",
    [I_BATTERY] = "M4 7.5h13a1.5 1.5 0 0 1 1.5 1.5v6a1.5 1.5 0 0 1-1.5 1.5H4A1.5 1.5 0 0 1 2.5 15V9A1.5 1.5 0 0 1 4 7.5z"
                  "M21.5 10.5v3M6 10.5v3M9.5 10.5v3",
};

// ---------------------------------------------------------------- path to line pieces

#define MAX_PIECES 320

typedef struct { float ax, ay, bx, by; } piece_t;

typedef struct {
    piece_t *piece;
    int count;
    float x, y;
} pen_t;

static void line_to(pen_t *pen, float x, float y)
{
    if (pen->count < MAX_PIECES) pen->piece[pen->count++] = (piece_t){ pen->x, pen->y, x, y };
    pen->x = x;
    pen->y = y;
}

static void curve_to(pen_t *pen, float x1, float y1, float x2, float y2, float x, float y)
{
    float x0 = pen->x, y0 = pen->y;
    for (int i = 1; i <= 12; i++) {
        float t = i / 12.0f, u = 1 - t;
        line_to(pen, u * u * u * x0 + 3 * u * u * t * x1 + 3 * u * t * t * x2 + t * t * t * x,
                     u * u * u * y0 + 3 * u * u * t * y1 + 3 * u * t * t * y2 + t * t * t * y);
    }
}

// A round arc of radius r to (x, y), with SVG's "large" and "sweep" flags.
static void arc_to(pen_t *pen, float r, bool large, bool sweep, float x, float y)
{
    float x0 = pen->x, y0 = pen->y;
    float dx = (x0 - x) / 2, dy = (y0 - y) / 2;
    float half = dx * dx + dy * dy;
    if (half <= 0) return;
    if (r * r < half) r = sqrtf(half);
    float k = sqrtf((r * r - half) / half) * (large == sweep ? -1 : 1);
    float cx = k * dy + (x0 + x) / 2, cy = -k * dx + (y0 + y) / 2;
    float from = atan2f(y0 - cy, x0 - cx), turn = atan2f(y - cy, x - cx) - from;
    if (sweep && turn < 0) turn += 2 * (float)M_PI;
    if (!sweep && turn > 0) turn -= 2 * (float)M_PI;
    int steps = (int)(fabsf(turn) * 7) + 2;
    for (int i = 1; i < steps; i++) {
        float a = from + turn * i / steps;
        line_to(pen, cx + r * cosf(a), cy + r * sinf(a));
    }
    line_to(pen, x, y);
}

static float number(const char **at)
{
    while (**at == ' ' || **at == ',') (*at)++;
    char *end;
    float value = strtof(*at, &end);
    *at = end;
    return value;
}

// Understands the commands these icons use: M L H V C S A Z, and their relative forms.
static int trace(const char *d, piece_t *piece)
{
    pen_t pen = { .piece = piece };
    float start_x = 0, start_y = 0, c2x = 0, c2y = 0;
    char cmd = 'M';
    while (*d) {
        while (*d == ' ') d++;
        if ((*d >= 'A' && *d <= 'Z') || (*d >= 'a' && *d <= 'z')) cmd = *d++;
        bool rel = cmd >= 'a';
        float ox = rel ? pen.x : 0, oy = rel ? pen.y : 0;
        switch (cmd | 32) {
        case 'm':
            pen.x = ox + number(&d);
            pen.y = oy + number(&d);
            start_x = pen.x;
            start_y = pen.y;
            cmd = rel ? 'l' : 'L';      // further pairs are lines
            break;
        case 'l': {
            float x = ox + number(&d);
            line_to(&pen, x, oy + number(&d));
            break;
        }
        case 'h': line_to(&pen, ox + number(&d), pen.y); break;
        case 'v': line_to(&pen, pen.x, oy + number(&d)); break;
        case 'c':
        case 's': {
            float x1 = pen.x, y1 = pen.y;
            if ((cmd | 32) == 'c') {
                x1 = ox + number(&d);
                y1 = oy + number(&d);
            }
            c2x = ox + number(&d);
            c2y = oy + number(&d);
            float x = ox + number(&d);
            float y = oy + number(&d);
            curve_to(&pen, x1, y1, c2x, c2y, x, y);
            break;
        }
        case 'a': {
            float r = number(&d);
            number(&d);                 // second radius: always the same here
            number(&d);                 // rotation: means nothing for a circle
            bool large = number(&d) != 0;
            bool sweep = number(&d) != 0;
            float x = ox + number(&d);
            arc_to(&pen, r, large, sweep, x, oy + number(&d));
            break;
        }
        case 'z':
            line_to(&pen, start_x, start_y);
            break;
        default:
            return pen.count;
        }
    }
    return pen.count;
}

// ---------------------------------------------------------------- line pieces to picture

static float distance(float px, float py, const piece_t *p)
{
    float vx = p->bx - p->ax, vy = p->by - p->ay;
    float len = vx * vx + vy * vy;
    float t = len > 0 ? ((px - p->ax) * vx + (py - p->ay) * vy) / len : 0;
    t = t < 0 ? 0 : t > 1 ? 1 : t;
    float dx = px - p->ax - t * vx, dy = py - p->ay - t * vy;
    return sqrtf(dx * dx + dy * dy);
}

static const lv_image_dsc_t *picture(icon_t icon, int size)
{
    static struct { icon_t icon; int size; lv_image_dsc_t image; } cache[48];
    static int used;
    for (int i = 0; i < used; i++) {
        if (cache[i].icon == icon && cache[i].size == size) return &cache[i].image;
    }
    if (used == (int)(sizeof(cache) / sizeof(cache[0]))) return NULL;

    uint8_t *alpha = heap_caps_malloc(size * size, MALLOC_CAP_SPIRAM);
    piece_t *piece = heap_caps_malloc(MAX_PIECES * sizeof(piece_t), MALLOC_CAP_SPIRAM);
    if (!alpha || !piece) {
        free(alpha);
        free(piece);
        return NULL;
    }
    int count = trace(PATHS[icon], piece);
    float unit = size / 24.0f;              // pixels per grid step; strokes are 2 steps wide
    for (int y = 0; y < size; y++) {
        for (int x = 0; x < size; x++) {
            float gx = (x + 0.5f) / unit, gy = (y + 0.5f) / unit, near = 100;
            for (int i = 0; i < count; i++) {
                float d = distance(gx, gy, &piece[i]);
                if (d < near) near = d;
            }
            float cover = (1 - near) * unit + 0.5f;
            alpha[y * size + x] = cover >= 1 ? 255 : cover <= 0 ? 0 : (uint8_t)(cover * 255);
        }
    }
    free(piece);

    cache[used].icon = icon;
    cache[used].size = size;
    cache[used].image = (lv_image_dsc_t){
        .header = { .magic = LV_IMAGE_HEADER_MAGIC, .cf = LV_COLOR_FORMAT_A8, .w = size, .h = size, .stride = size },
        .data_size = size * size,
        .data = alpha,
    };
    return &cache[used++].image;
}

lv_obj_t *icon_create(lv_obj_t *parent, icon_t icon, int size, lv_color_t color)
{
    lv_obj_t *image = lv_image_create(parent);
    const lv_image_dsc_t *source = picture(icon, size);
    if (source) lv_image_set_src(image, source);
    lv_obj_set_style_image_recolor(image, color, 0);
    lv_obj_remove_flag(image, LV_OBJ_FLAG_CLICKABLE);
    return image;
}
