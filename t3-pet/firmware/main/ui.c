// Everything on the 360x360 round screen: Pablo, the chat text and the settings pages.
// Functions starting with ui_ lock the screen; everything else already runs inside LVGL.
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "app.h"
#include "bsp/esp-bsp.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "lvgl.h"
#include "orb.h"

#define BG      lv_color_hex(0x000000)
#define PANEL   lv_color_hex(0x0c1e2a)
#define TEXT    lv_color_hex(0xe8fbff)
#define MUTED   lv_color_hex(0x6d96a8)
#define ACCENT  lv_color_hex(0x00e5ff)

typedef enum { P_HOME, P_CONFIRM, P_QUICK, P_KEYBOARD, P_SETTINGS, P_WIFI, P_CHATS, P_QR } page_t;

static page_t page = P_HOME;
static lv_obj_t *overlay;
static lv_obj_t *status_label, *reply_box, *reply_label;
static lv_obj_t *orb, *talk_ring, *home_buttons[4], *speak_label;
static bool speaking;
static lv_obj_t *ts_label, *wifi_list, *chat_list, *textarea;
static pet_mood_t mood = PET_IDLE;
static uint32_t mood_since, message_since;
static bool message_open;
static char net_status[48] = "waking up";

static char ts_detail[48] = "Off";
static char transcript[1100];
static char join_ssid[33];        // non-empty while typing a Wi-Fi password
static char wifi_names[MAX_SCAN][33];
static bool wifi_saved[MAX_SCAN];
static char chat_ids[MAX_THREADS][64];

static const char *const PHRASES[] = {
    "What are you working on?",
    "Continue.",
    "Yes, go ahead.",
    "No, stop.",
    "Summarize what you did.",
};

// ---------------------------------------------------------------- helpers

static lv_obj_t *box(lv_obj_t *parent, int w, int h, lv_color_t color, int radius)
{
    lv_obj_t *o = lv_obj_create(parent);
    lv_obj_remove_style_all(o);
    lv_obj_set_size(o, w, h);
    lv_obj_set_style_bg_color(o, color, 0);
    lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(o, radius, 0);
    lv_obj_remove_flag(o, LV_OBJ_FLAG_SCROLLABLE);
    return o;
}

static lv_obj_t *label(lv_obj_t *parent, const char *text, const lv_font_t *font, lv_color_t color)
{
    lv_obj_t *l = lv_label_create(parent);
    lv_label_set_text(l, text);
    lv_obj_set_style_text_font(l, font, 0);
    lv_obj_set_style_text_color(l, color, 0);
    lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
    return l;
}

static lv_obj_t *button(lv_obj_t *parent, const char *text, int w, int h, lv_color_t color)
{
    lv_obj_t *b = lv_button_create(parent);
    lv_obj_set_size(b, w, h);
    lv_obj_set_style_bg_color(b, color, 0);
    lv_obj_set_style_radius(b, h / 2, 0);
    lv_obj_set_style_shadow_width(b, 0, 0);
    bool bright = lv_color_eq(color, ACCENT);
    lv_obj_t *l = label(b, text, &lv_font_montserrat_16, bright ? BG : TEXT);
    lv_label_set_long_mode(l, LV_LABEL_LONG_DOT);
    lv_obj_set_width(l, w - 16);
    lv_obj_center(l);
    return b;
}

static lv_obj_t *scroll_column(lv_obj_t *parent, int w, int h)
{
    lv_obj_t *c = lv_obj_create(parent);
    lv_obj_remove_style_all(c);
    lv_obj_set_size(c, w, h);
    lv_obj_set_flex_flow(c, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(c, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_row(c, 8, 0);
    lv_obj_set_scroll_dir(c, LV_DIR_VER);
    return c;
}

// ---------------------------------------------------------------- pages

static void close_page(void)
{
    if (overlay) lv_obj_delete_async(overlay);
    overlay = NULL;
    ts_label = wifi_list = chat_list = textarea = NULL;
    page = P_HOME;
}

static lv_obj_t *open_page(page_t which, const char *title)
{
    close_page();
    page = which;
    overlay = box(lv_screen_active(), 360, 360, BG, 0);
    lv_obj_t *t = label(overlay, title, &lv_font_montserrat_16, MUTED);
    lv_obj_align(t, LV_ALIGN_TOP_MID, 0, 30);
    return overlay;
}

static void on_close(lv_event_t *e) { close_page(); }

static void add_close(const char *text)
{
    lv_obj_t *b = button(overlay, text, 110, 40, PANEL);
    lv_obj_align(b, LV_ALIGN_TOP_MID, 0, 302);
    lv_obj_add_event_cb(b, on_close, LV_EVENT_CLICKED, NULL);
}

// ---- keyboard

#define W(n)  (lv_buttonmatrix_ctrl_t)(n)
#define FN(n) (lv_buttonmatrix_ctrl_t)(LV_BUTTONMATRIX_CTRL_CHECKED | (n))
#define GAP   (lv_buttonmatrix_ctrl_t)(LV_BUTTONMATRIX_CTRL_HIDDEN | 1)

static const char *const map_lower[] = {
    "q", "w", "e", "r", "t", "y", "u", "i", "o", "p", "\n",
    "a", "s", "d", "f", "g", "h", "j", "k", "l", "\n",
    "ABC", "z", "x", "c", "v", "b", "n", "m", LV_SYMBOL_BACKSPACE, "\n",
    " ", LV_SYMBOL_CLOSE, "1#", " ", ".", LV_SYMBOL_OK, " ", ""};
static const char *const map_upper[] = {
    "Q", "W", "E", "R", "T", "Y", "U", "I", "O", "P", "\n",
    "A", "S", "D", "F", "G", "H", "J", "K", "L", "\n",
    "abc", "Z", "X", "C", "V", "B", "N", "M", LV_SYMBOL_BACKSPACE, "\n",
    " ", LV_SYMBOL_CLOSE, "1#", " ", ".", LV_SYMBOL_OK, " ", ""};
static const lv_buttonmatrix_ctrl_t ctrl_letters[] = {
    W(1), W(1), W(1), W(1), W(1), W(1), W(1), W(1), W(1), W(1),
    W(1), W(1), W(1), W(1), W(1), W(1), W(1), W(1), W(1),
    FN(2), W(1), W(1), W(1), W(1), W(1), W(1), W(1), FN(2),
    GAP, FN(2), FN(2), W(6), W(2), FN(3), GAP};
static const char *const map_symbols[] = {
    "1", "2", "3", "4", "5", "6", "7", "8", "9", "0", "\n",
    "@", "#", "$", "%", "&", "-", "_", "+", "=", "*", "\n",
    "(", ")", "[", "]", "{", "}", "<", ">", "/", "\\", "\n",
    "abc", "!", "?", "\"", "'", ":", ";", "~", LV_SYMBOL_BACKSPACE, "\n",
    " ", LV_SYMBOL_CLOSE, ",", " ", "|", "^", LV_SYMBOL_OK, " ", ""};
static const lv_buttonmatrix_ctrl_t ctrl_symbols[] = {
    W(1), W(1), W(1), W(1), W(1), W(1), W(1), W(1), W(1), W(1),
    W(1), W(1), W(1), W(1), W(1), W(1), W(1), W(1), W(1), W(1),
    W(1), W(1), W(1), W(1), W(1), W(1), W(1), W(1), W(1), W(1),
    FN(2), W(1), W(1), W(1), W(1), W(1), W(1), W(1), FN(2),
    GAP, FN(2), W(2), W(4), W(2), W(2), FN(3), GAP};

static void on_keyboard(lv_event_t *e)
{
    if (lv_event_get_code(e) == LV_EVENT_READY) {
        const char *text = lv_textarea_get_text(textarea);
        if (join_ssid[0]) net_join_wifi(join_ssid, text);
        else if (text[0]) net_send_text(text);
        else return;
    }
    close_page();
}

// ssid == NULL types a chat message, otherwise a Wi-Fi password.
static void open_keyboard(const char *ssid)
{
    snprintf(join_ssid, sizeof(join_ssid), "%s", ssid ? ssid : "");
    char title[64];
    if (ssid) snprintf(title, sizeof(title), "Password: %.20s", ssid);
    else snprintf(title, sizeof(title), "Message");
    open_page(P_KEYBOARD, title);

    textarea = lv_textarea_create(overlay);
    lv_textarea_set_one_line(textarea, true);
    lv_textarea_set_max_length(textarea, ssid ? 64 : 500);
    lv_obj_set_width(textarea, 270);
    lv_obj_align(textarea, LV_ALIGN_TOP_MID, 0, 62);

    lv_obj_t *kb = lv_keyboard_create(overlay);
    lv_keyboard_set_map(kb, LV_KEYBOARD_MODE_TEXT_LOWER, map_lower, ctrl_letters);
    lv_keyboard_set_map(kb, LV_KEYBOARD_MODE_TEXT_UPPER, map_upper, ctrl_letters);
    lv_keyboard_set_map(kb, LV_KEYBOARD_MODE_SPECIAL, map_symbols, ctrl_symbols);
    lv_keyboard_set_mode(kb, LV_KEYBOARD_MODE_TEXT_LOWER);
    lv_keyboard_set_textarea(kb, textarea);
    lv_obj_set_size(kb, 326, 176);
    lv_obj_align(kb, LV_ALIGN_TOP_MID, 0, 118);
    lv_obj_set_style_bg_color(kb, BG, 0);
    lv_obj_set_style_pad_all(kb, 0, 0);
    lv_obj_set_style_pad_gap(kb, 3, 0);
    lv_obj_set_style_bg_color(kb, PANEL, LV_PART_ITEMS);
    lv_obj_set_style_bg_color(kb, lv_color_hex(0x123a4a), LV_PART_ITEMS | LV_STATE_CHECKED);
    lv_obj_set_style_text_color(kb, TEXT, LV_PART_ITEMS);
    lv_obj_set_style_text_color(kb, TEXT, LV_PART_ITEMS | LV_STATE_CHECKED);
    lv_obj_set_style_bg_color(textarea, PANEL, 0);
    lv_obj_set_style_text_color(textarea, TEXT, 0);
    lv_obj_set_style_border_color(textarea, ACCENT, 0);
    lv_obj_add_event_cb(kb, on_keyboard, LV_EVENT_READY, NULL);
    lv_obj_add_event_cb(kb, on_keyboard, LV_EVENT_CANCEL, NULL);
}

// ---- quick phrases

static void on_phrase(lv_event_t *e)
{
    int i = (int)(intptr_t)lv_event_get_user_data(e);
    if (i < 0) {
        open_keyboard(NULL);
        return;
    }
    net_send_text(PHRASES[i]);
    close_page();
}

static void on_type(lv_event_t *e)
{
    open_page(P_QUICK, "Say something");
    lv_obj_t *col = scroll_column(overlay, 270, 232);
    lv_obj_align(col, LV_ALIGN_TOP_MID, 0, 62);
    lv_obj_t *b = button(col, LV_SYMBOL_KEYBOARD "  Type it", 250, 44, ACCENT);
    lv_obj_add_event_cb(b, on_phrase, LV_EVENT_CLICKED, (void *)(intptr_t)-1);
    for (int i = 0; i < (int)(sizeof(PHRASES) / sizeof(PHRASES[0])); i++) {
        b = button(col, PHRASES[i], 250, 42, PANEL);
        lv_obj_add_event_cb(b, on_phrase, LV_EVENT_CLICKED, (void *)(intptr_t)i);
    }
    add_close("Back");
}

// ---- Wi-Fi

static void on_network(lv_event_t *e)
{
    int i = (int)(intptr_t)lv_event_get_user_data(e);
    if (lv_event_get_code(e) == LV_EVENT_LONG_PRESSED) {
        if (wifi_saved[i]) net_toggle_home(wifi_names[i]);
    } else if (wifi_saved[i]) {
        net_join_wifi(wifi_names[i], "");
        close_page();
    } else {
        open_keyboard(wifi_names[i]);
    }
}

static void on_wifi(lv_event_t *e)
{
    open_page(P_WIFI, "Wi-Fi");
    wifi_list = scroll_column(overlay, 280, 232);
    lv_obj_align(wifi_list, LV_ALIGN_TOP_MID, 0, 62);
    label(wifi_list, "Scanning...", &lv_font_montserrat_16, TEXT);
    add_close("Back");
    net_scan_wifi();
}

// ---- chats

static void on_chat_pick(lv_event_t *e)
{
    int i = (int)(intptr_t)lv_event_get_user_data(e);
    net_select_thread(i < 0 ? "" : chat_ids[i]);
    close_page();
}

static void on_chats(lv_event_t *e)
{
    open_page(P_CHATS, "Chats");
    chat_list = scroll_column(overlay, 280, 232);
    lv_obj_align(chat_list, LV_ALIGN_TOP_MID, 0, 62);
    label(chat_list, "Loading...", &lv_font_montserrat_16, TEXT);
    add_close("Back");
    net_load_threads();
}

// ---- settings

static void on_switch(lv_event_t *e)
{
    lv_obj_t *sw = lv_event_get_target(e);
    net_set_tailscale(lv_obj_has_state(sw, LV_STATE_CHECKED));
}

static void on_settings(lv_event_t *e)
{
    open_page(P_SETTINGS, "Settings");

    lv_obj_t *row = box(overlay, 260, 54, PANEL, 27);
    lv_obj_align(row, LV_ALIGN_TOP_MID, 0, 62);
    lv_obj_t *name = label(row, "Tailscale", &lv_font_montserrat_20, TEXT);
    lv_obj_align(name, LV_ALIGN_LEFT_MID, 22, 0);
    lv_obj_t *sw = lv_switch_create(row);
    lv_obj_set_size(sw, 64, 34);
    lv_obj_align(sw, LV_ALIGN_RIGHT_MID, -14, 0);
    lv_obj_set_style_bg_color(sw, ACCENT, LV_PART_INDICATOR | LV_STATE_CHECKED);
    if (net_tailscale_enabled()) lv_obj_add_state(sw, LV_STATE_CHECKED);
    lv_obj_add_event_cb(sw, on_switch, LV_EVENT_VALUE_CHANGED, NULL);

    ts_label = label(overlay, ts_detail, &lv_font_montserrat_14, MUTED);
    lv_obj_set_width(ts_label, 280);
    lv_obj_align(ts_label, LV_ALIGN_TOP_MID, 0, 124);

    lv_obj_t *b = button(overlay, LV_SYMBOL_WIFI "  Wi-Fi", 230, 48, PANEL);
    lv_obj_align(b, LV_ALIGN_TOP_MID, 0, 154);
    lv_obj_add_event_cb(b, on_wifi, LV_EVENT_CLICKED, NULL);
    b = button(overlay, LV_SYMBOL_LIST "  Chats", 230, 48, PANEL);
    lv_obj_align(b, LV_ALIGN_TOP_MID, 0, 212);
    lv_obj_add_event_cb(b, on_chats, LV_EVENT_CLICKED, NULL);
    add_close("Done");
}

// ---- confirm what you said

static void on_send_transcript(lv_event_t *e)
{
    net_send_text(transcript);
    close_page();
}

static void set_mood(pet_mood_t next);
static void set_message(bool open);

static void on_discard(lv_event_t *e)
{
    set_mood(PET_IDLE);
    set_message(false);
    close_page();
}

static void show_confirm(void)
{
    open_page(P_CONFIRM, "Send this?");
    lv_obj_t *col = scroll_column(overlay, 270, 180);
    lv_obj_align(col, LV_ALIGN_TOP_MID, 0, 68);
    lv_obj_t *l = label(col, transcript, &lv_font_montserrat_16, TEXT);
    lv_obj_set_width(l, 260);
    lv_obj_t *no = button(overlay, "Cancel", 100, 46, PANEL);
    lv_obj_align(no, LV_ALIGN_TOP_MID, -56, 266);
    lv_obj_add_event_cb(no, on_discard, LV_EVENT_CLICKED, NULL);
    lv_obj_t *yes = button(overlay, "Send", 100, 46, ACCENT);
    lv_obj_align(yes, LV_ALIGN_TOP_MID, 56, 266);
    lv_obj_add_event_cb(yes, on_send_transcript, LV_EVENT_CLICKED, NULL);
}

// ---------------------------------------------------------------- Pablo

#define ORB_BIG_S    0.95f   // full screen
#define ORB_BIG_Y    164
#define ORB_SMALL_S  0.45f   // makes room for a message
#define ORB_SMALL_Y  104
#define MESSAGE_MS   45000   // then the message is put away

typedef struct {
    const char *word;        // NULL: show the network instead
    uint8_t r, g, b;
    float speed;
} look_t;

static const look_t LOOKS[] = {
    [PET_SLEEP]  = {"OFFLINE",    70, 100, 130, 0.2f},
    [PET_IDLE]   = {NULL,          0, 229, 255, 1.0f},
    [PET_LISTEN] = {"LISTENING", 130, 255, 240, 1.6f},
    [PET_THINK]  = {"THINKING",   60, 160, 255, 3.4f},
    [PET_ASK]    = {"NEEDS YOU", 255, 181,  71, 1.4f},
    [PET_HAPPY]  = {NULL,          0, 229, 255, 1.0f},
    [PET_SAD]    = {"FAULT",     255,  77,  94, 0.7f},
};

static uint8_t *orb_light;
static uint16_t *orb_pixels;
static uint16_t palette[256];
static int orb_size, particles = ORB_PARTICLES;
static float orb_s = ORB_BIG_S, orb_y = ORB_BIG_Y, spin, seconds, tint[3] = {0, 229, 255};

static void set_status_line(void)
{
    const look_t *l = &LOOKS[mood];
    const char *text = speaking ? "SPEAKING" : l->word ? l->word : net_status;
    if (strcmp(lv_label_get_text(status_label), text)) lv_label_set_text(status_label, text);
    lv_color_t color = lv_color_make(l->r, l->g, l->b);
    lv_obj_set_style_text_color(status_label, color, 0);
    for (int i = 0; i < 4; i++) {
        if (home_buttons[i]) lv_obj_set_style_border_color(home_buttons[i], color, 0);
    }
    if (talk_ring) lv_obj_set_style_arc_color(talk_ring, color, LV_PART_MAIN);
}

static void set_mood(pet_mood_t next)
{
    mood = next;
    mood_since = lv_tick_get();
    if (status_label) set_status_line();
}

static void set_message(bool open)
{
    message_open = open && lv_label_get_text(reply_label)[0];
    message_since = lv_tick_get();
    if (message_open) lv_obj_remove_flag(reply_box, LV_OBJ_FLAG_HIDDEN);
    else lv_obj_add_flag(reply_box, LV_OBJ_FLAG_HIDDEN);
}

// A tap on Pablo stops him speaking; otherwise it shows or hides the message.
static void on_orb(lv_event_t *e)
{
    if (speaking) audio_hush();
    else set_message(!message_open);
}

static void draw_orb(float dt)
{
    const look_t *l = &LOOKS[mood];
    float ease = 1 - expf(-7 * dt);
    orb_s += ((message_open ? ORB_SMALL_S : ORB_BIG_S) - orb_s) * ease;
    orb_y += ((message_open ? ORB_SMALL_Y : ORB_BIG_Y) - orb_y) * ease;
    tint[0] += (l->r - tint[0]) * ease;
    tint[1] += (l->g - tint[1]) * ease;
    tint[2] += (l->b - tint[2]) * ease;
    spin += dt * l->speed;
    seconds += dt;

    int size = ((int)(ORB_MAX * orb_s / ORB_BIG_S + 0.5f) + 3) & ~3;
    if (size > ORB_MAX) size = ORB_MAX;
    const orb_frame_t frame = {
        .scale = orb_s, .spin = spin, .time = seconds, .particles = particles,
        .level = mood == PET_LISTEN || speaking ? audio_level() : 0,
    };
    orb_render(orb_light, size, &frame);
    orb_palette(palette, (int)(tint[0] + 0.5f), (int)(tint[1] + 0.5f), (int)(tint[2] + 0.5f));
    orb_colorize(orb_light, orb_pixels, size * size, palette);
    if (size != orb_size) {
        orb_size = size;
        lv_canvas_set_buffer(orb, orb_pixels, size, size, LV_COLOR_FORMAT_RGB565);
    }
    lv_obj_set_pos(orb, 180 - size / 2, (int)(orb_y + 0.5f) - size / 2);
    lv_obj_invalidate(orb);
}

// If the board cannot keep up, draw fewer particles. They come back when there is time.
static void trim_particles(uint32_t interval)
{
    static uint32_t total, frames, logged;
    total += interval;
    if (++frames < 20) return;
    uint32_t average = total / frames;
    total = frames = 0;
    if (average > 65 && particles > 80) particles -= 30;
    else if (average < 55 && particles < ORB_PARTICLES) particles += 15;
    if (lv_tick_elaps(logged) > 5000) {
        logged = lv_tick_get();
        ESP_LOGI("orb", "%u ms per frame, %d particles", (unsigned)average, particles);
    }
}

static void animate(lv_timer_t *timer)
{
    static uint32_t last;
    static bool was_home;
    uint32_t start = lv_tick_get(), interval = start - last;
    last = start;

    if (mood == PET_HAPPY && lv_tick_elaps(mood_since) > 8000) set_mood(PET_IDLE);
    if (message_open && mood == PET_IDLE && !speaking && lv_tick_elaps(message_since) > MESSAGE_MS) set_message(false);

    bool home = page == P_HOME;     // nothing to draw behind another page
    if (home && orb_light && orb_pixels) {
        lv_arc_set_rotation(talk_ring, (int)(seconds * 70) % 360);
        draw_orb(interval > 100 ? 0.1f : interval / 1000.0f);
        if (was_home) trim_particles(interval);
        uint32_t cost = lv_tick_elaps(start);
        // Leave at least as much time free as drawing took, so touch stays responsive.
        lv_timer_set_period(timer, cost * 2 > 40 ? cost * 2 : 40);
    }
    was_home = home;
}

static void build_orb(lv_obj_t *screen)
{
    orb_init();
    orb_light = heap_caps_malloc(ORB_MAX * ORB_MAX, MALLOC_CAP_SPIRAM);
    orb_pixels = heap_caps_calloc(ORB_MAX * ORB_MAX, sizeof(uint16_t), MALLOC_CAP_SPIRAM);
    orb = lv_canvas_create(screen);
    lv_obj_add_flag(orb, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(orb, on_orb, LV_EVENT_CLICKED, NULL);
}

// ---------------------------------------------------------------- home

static void show_reply(const char *text)
{
    lv_label_set_text(reply_label, text);
    lv_obj_scroll_to_y(reply_box, 0, LV_ANIM_OFF);
    set_message(true);
}

static void on_talk(lv_event_t *e)
{
    if (lv_event_get_code(e) == LV_EVENT_PRESSED) {
        set_mood(PET_LISTEN);
        set_message(false);
        audio_start();
    } else {
        audio_stop(true);
    }
}

// ---- speaker on/off

static void show_speak_button(void)
{
    bool on = net_speak_enabled();
    lv_label_set_text(speak_label, on ? LV_SYMBOL_VOLUME_MAX : LV_SYMBOL_MUTE);
    lv_obj_set_style_text_color(speak_label, on ? TEXT : MUTED, 0);
}

static void on_speak(lv_event_t *e)
{
    bool on = !net_speak_enabled();
    if (!on) audio_hush();
    net_set_speak(on);
    show_speak_button();
}

// ---- the BOOT button on the side: tap = back, hold = talk

#define HOLD_MS 300

static void go_back(bool was_speaking)
{
    switch (page) {
    case P_HOME:     if (!was_speaking) set_message(false); break;   // the press already hushed him
    case P_CONFIRM:  on_discard(NULL); break;
    case P_KEYBOARD: if (join_ssid[0]) on_wifi(NULL); else close_page(); break;
    case P_WIFI:
    case P_CHATS:    on_settings(NULL); break;
    default:         close_page(); break;
    }
}

static void boot_poll(lv_timer_t *timer)
{
    static bool was_down, listening, was_speaking;
    static uint32_t since;
    bool down = false;
    if (bsp_button_get_pressed(BSP_BUTTON_ID_BOOT, &down) != ESP_OK) return;

    if (down && !was_down) {
        // Record from the first moment, so the first word is not cut off.
        since = lv_tick_get();
        listening = false;
        was_speaking = speaking;
        audio_start();
    } else if (down && !listening && lv_tick_elaps(since) >= HOLD_MS) {
        listening = true;
        ESP_LOGI("boot", "hold: listening");
        close_page();
        set_mood(PET_LISTEN);
        set_message(false);
    } else if (!down && was_down) {
        audio_stop(listening);
        if (!listening) {
            ESP_LOGI("boot", "tap: back");
            go_back(was_speaking);
        }
    }
    was_down = down;
}

// A thin glowing circle that can be pressed.
static lv_obj_t *round_button(lv_obj_t *screen, int d, int x, int y, const char *symbol)
{
    lv_obj_t *b = button(screen, symbol, d, d, BG);
    lv_obj_align(b, LV_ALIGN_TOP_MID, x, y - d / 2);
    lv_obj_set_style_border_width(b, 2, 0);
    lv_obj_set_style_border_color(b, ACCENT, 0);
    lv_obj_set_style_border_opa(b, symbol[0] ? LV_OPA_50 : LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(b, lv_color_hex(0x005c70), LV_STATE_PRESSED);
    return b;
}

// Decoration: it must not swallow the press meant for the button.
static lv_obj_t *mic_part(lv_obj_t *talk, int w, int h, int y, int radius)
{
    lv_obj_t *o = box(talk, w, h, TEXT, radius);
    lv_obj_remove_flag(o, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_align(o, LV_ALIGN_CENTER, 0, y);
    return o;
}

static lv_obj_t *thin_arc(lv_obj_t *parent, int d, int from, int to, lv_color_t color)
{
    lv_obj_t *a = lv_arc_create(parent);
    lv_obj_remove_style_all(a);
    lv_obj_remove_flag(a, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_size(a, d, d);
    lv_arc_set_bg_angles(a, from, to);
    lv_obj_set_style_arc_width(a, 2, LV_PART_MAIN);
    lv_obj_set_style_arc_color(a, color, LV_PART_MAIN);
    lv_obj_set_style_arc_opa(a, LV_OPA_COVER, LV_PART_MAIN);
    return a;
}

void ui_init(void)
{
    bsp_display_lock(0);
    lv_obj_t *screen = lv_screen_active();
    lv_obj_set_style_bg_color(screen, BG, 0);
    lv_obj_set_style_bg_opa(screen, LV_OPA_COVER, 0);
    lv_obj_remove_flag(screen, LV_OBJ_FLAG_SCROLLABLE);

    build_orb(screen);      // first, so everything else is drawn on top of it

    lv_obj_t *name = label(screen, "PABLO", &lv_font_montserrat_14, TEXT);
    lv_obj_set_style_text_letter_space(name, 6, 0);
    lv_obj_align(name, LV_ALIGN_TOP_MID, 3, 16);
    status_label = label(screen, "", &lv_font_montserrat_14, ACCENT);
    lv_obj_set_width(status_label, 180);
    lv_label_set_long_mode(status_label, LV_LABEL_LONG_DOT);
    lv_obj_align(status_label, LV_ALIGN_TOP_MID, 0, 34);
    set_status_line();

    reply_box = scroll_column(screen, 290, 106);
    lv_obj_align(reply_box, LV_ALIGN_TOP_MID, 0, 162);
    reply_label = label(reply_box, "", &lv_font_montserrat_16, TEXT);
    lv_obj_set_width(reply_label, 278);
    lv_obj_add_flag(reply_box, LV_OBJ_FLAG_HIDDEN);

    lv_obj_t *gear = round_button(screen, 46, -72, 298, LV_SYMBOL_SETTINGS);
    lv_obj_add_event_cb(gear, on_settings, LV_EVENT_CLICKED, NULL);

    lv_obj_t *talk = round_button(screen, 56, 0, 308, "");
    lv_obj_add_event_cb(talk, on_talk, LV_EVENT_PRESSED, NULL);
    lv_obj_add_event_cb(talk, on_talk, LV_EVENT_RELEASED, NULL);
    lv_obj_add_event_cb(talk, on_talk, LV_EVENT_PRESS_LOST, NULL);
    mic_part(talk, 10, 18, -5, 5);                                      // microphone
    lv_obj_align(thin_arc(talk, 20, 0, 180, TEXT), LV_ALIGN_CENTER, 0, 0);
    mic_part(talk, 2, 6, 13, 0);

    talk_ring = thin_arc(screen, 66, 0, 90, ACCENT);
    lv_obj_align(talk_ring, LV_ALIGN_TOP_MID, 0, 308 - 33);

    lv_obj_t *type = round_button(screen, 46, 72, 298, LV_SYMBOL_KEYBOARD);
    lv_obj_add_event_cb(type, on_type, LV_EVENT_CLICKED, NULL);
    home_buttons[0] = gear;
    home_buttons[1] = talk;
    home_buttons[2] = type;

    lv_obj_t *speak = button(screen, "", 40, 40, BG);
    lv_obj_align(speak, LV_ALIGN_TOP_MID, 92, 52);
    lv_obj_set_style_border_width(speak, 2, 0);
    lv_obj_set_style_border_opa(speak, LV_OPA_50, 0);
    lv_obj_add_event_cb(speak, on_speak, LV_EVENT_CLICKED, NULL);
    speak_label = label(speak, "", &lv_font_montserrat_16, TEXT);
    lv_obj_center(speak_label);
    show_speak_button();
    home_buttons[3] = speak;
    set_status_line();

    lv_timer_create(animate, 40, NULL);
    if (bsp_user_button_init() == ESP_OK) lv_timer_create(boot_poll, 20, NULL);
    bsp_display_unlock();
}

// ---------------------------------------------------------------- called by other tasks

void ui_speaking(bool on)
{
    bsp_display_lock(0);
    speaking = on;
    message_since = lv_tick_get();
    set_status_line();
    bsp_display_unlock();
}

void ui_status(const char *text)
{
    bsp_display_lock(0);
    snprintf(net_status, sizeof(net_status), "%s", text);
    set_status_line();
    bsp_display_unlock();
}

void ui_chat(pet_mood_t next, const char *text)
{
    bsp_display_lock(0);
    set_mood(next);
    show_reply(text);
    bsp_display_unlock();
}

void ui_mood(pet_mood_t next)
{
    bsp_display_lock(0);
    set_mood(next);
    bsp_display_unlock();
}

void ui_confirm(const char *text)
{
    bsp_display_lock(0);
    snprintf(transcript, sizeof(transcript), "%s", text);
    set_mood(PET_ASK);
    show_reply(transcript);
    show_confirm();
    bsp_display_unlock();
}

void ui_tailscale(bool on, const char *detail)
{
    bsp_display_lock(0);
    snprintf(ts_detail, sizeof(ts_detail), "%s", detail);
    if (ts_label) lv_label_set_text(ts_label, ts_detail);
    bsp_display_unlock();
}

void ui_login_qr(const char *url)
{
    bsp_display_lock(0);
    if (!url) {
        if (page == P_QR) close_page();
    } else {
        open_page(P_QR, "Scan to add Pablo");
        lv_obj_set_style_bg_color(overlay, lv_color_white(), 0);
        lv_obj_t *qr = lv_qrcode_create(overlay);
        lv_qrcode_set_size(qr, 210);
        lv_qrcode_update(qr, url, strlen(url));
        lv_obj_align(qr, LV_ALIGN_TOP_MID, 0, 70);
        add_close("Close");
    }
    bsp_display_unlock();
}

void ui_wifi_list(const char ssids[][33], const bool *saved, const bool *home, int count)
{
    bsp_display_lock(0);
    if (page == P_WIFI && wifi_list) {
        lv_obj_clean(wifi_list);
        if (!count) label(wifi_list, "No networks found.", &lv_font_montserrat_16, TEXT);
        for (int i = 0; i < count && i < MAX_SCAN; i++) {
            snprintf(wifi_names[i], sizeof(wifi_names[i]), "%s", ssids[i]);
            wifi_saved[i] = saved[i];
            char text[64];
            snprintf(text, sizeof(text), "%s%.24s", home[i] ? LV_SYMBOL_HOME " " : saved[i] ? LV_SYMBOL_OK " " : "", ssids[i]);
            lv_obj_t *b = button(wifi_list, text, 260, 44, PANEL);
            lv_obj_add_event_cb(b, on_network, LV_EVENT_SHORT_CLICKED, (void *)(intptr_t)i);
            lv_obj_add_event_cb(b, on_network, LV_EVENT_LONG_PRESSED, (void *)(intptr_t)i);
        }
        if (count) label(wifi_list, "Hold a saved one: set as Home", &lv_font_montserrat_14, MUTED);
    }
    bsp_display_unlock();
}

void ui_thread_list(const char ids[][64], const char titles[][48], const bool *current, int count)
{
    bsp_display_lock(0);
    if (page == P_CHATS && chat_list) {
        lv_obj_clean(chat_list);
        lv_obj_t *b = button(chat_list, LV_SYMBOL_PLUS "  New chat", 260, 44, ACCENT);
        lv_obj_add_event_cb(b, on_chat_pick, LV_EVENT_CLICKED, (void *)(intptr_t)-1);
        for (int i = 0; i < count && i < MAX_THREADS; i++) {
            snprintf(chat_ids[i], sizeof(chat_ids[i]), "%s", ids[i]);
            char text[64];
            snprintf(text, sizeof(text), "%s%s", current[i] ? LV_SYMBOL_OK " " : "", titles[i]);
            b = button(chat_list, text, 260, 44, PANEL);
            lv_obj_add_event_cb(b, on_chat_pick, LV_EVENT_CLICKED, (void *)(intptr_t)i);
        }
    }
    bsp_display_unlock();
}
