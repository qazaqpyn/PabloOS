// PabloOS 2: everything on the 360x360 round screen (the design is docs/pablo-os-2.html).
// Tap Pablo to talk; small blue rings with large touch areas; swipe right to go back.
// Functions starting with ui_ lock the screen; everything else already runs inside LVGL.
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "app.h"
#include "bsp/esp-bsp.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_system.h"
#include "icons.h"
#include "lvgl.h"
#include "orb.h"

#define BG      lv_color_hex(0x000000)
#define PANEL   lv_color_hex(0x0c1e2a)
#define TEXT    lv_color_hex(0xe8fbff)
#define MUTED   lv_color_hex(0x7fa6b8)
#define AMBER   lv_color_hex(0xffb547)
#define GREEN   lv_color_hex(0x5fe0a0)

#define F_SMALL  (&lv_font_montserrat_14)
#define F_TEXT   (&lv_font_montserrat_16)
#define F_LARGE  (&lv_font_montserrat_20)
#define F_HUGE   (&lv_font_montserrat_48)

#define COUNT(a) ((int)(sizeof(a) / sizeof((a)[0])))

typedef enum {
    P_HOME, P_LISTEN, P_CONFIRM, P_THINK, P_REPLY, P_ASK, P_CHATS, P_SETTINGS, P_WIFI, P_NETWORK,
    P_VOLUME, P_SCREEN, P_TIME, P_ABOUT, P_QUICK, P_SAY, P_KEYBOARD, P_QR, P_REST, P_OFF,
    P_SESSIONS, P_SESSION, P_DONE
} page_t;

static page_t page = P_HOME;
static lv_obj_t *root;              // everything on the current page; replaced on every move
static lv_obj_t *status_label;      // the line under PABLO, on the pages that have it
static lv_obj_t *list, *thumb_track, *thumb;
static lv_obj_t *ts_value, *textarea, *clock_label;
static lv_obj_t *hour_label, *minute_label, *mac_label;

static pet_mood_t mood = PET_IDLE;
static uint32_t mood_since;
static bool speaking, held;         // held: listening because BOOT is down

static char net_status[48] = "waking up";
static char ts_detail[48] = "Off";
static char reply_text[2000], question_text[2000], note_text[240], transcript[1100], busy_text[64];
static pet_mood_t note_mood;
static bool unread_reply, unread_question, want_reply;
static bool unread_confirm, unread_qr;   // arrived while the screen was off
static int battery = -1;
static bool charging;
static lv_obj_t *power_label, *power_value;   // the battery, on the screens that show it
static int clock_at_sync = -1;
static uint32_t clock_synced;
static page_t before_rest;
static int settings_scroll;

static char qr_url[320];
static char join_ssid[33];          // non-empty while typing a Wi-Fi password
static char wifi_names[MAX_SCAN][33];
static bool wifi_saved[MAX_SCAN], wifi_home[MAX_SCAN];
static int wifi_count, picked_net;
static bool scanning;
static char chat_ids[MAX_CHATS][64];
static int chats_loaded;
static bool chats_more, chats_loading;
static session_t sessions[MAX_SESSIONS];
static int session_count;
static bool sessions_loading;
static session_t picked;                 // the session being looked at, or that just finished
static char session_summary[400];        // empty while it is on its way

static void show(page_t which);
static void go_back(void);

// ---------------------------------------------------------------- colours and moods

static const uint8_t THEMES[4][3] = {{0, 229, 255}, {255, 181, 71}, {170, 130, 255}, {90, 230, 140}};
static const char *const THEME_NAMES[4] = {"Cyan", "Amber", "Violet", "Green"};

static lv_color_t accent(void)
{
    const uint8_t *c = THEMES[prefs.colour % 4];
    return lv_color_make(c[0], c[1], c[2]);
}

typedef struct {
    const char *word;               // NULL: show the network instead
    uint8_t r, g, b;
    float speed;
} look_t;

static look_t look(void)
{
    const uint8_t *c = THEMES[prefs.colour % 4];
    bool cyan = prefs.colour % 4 == 0;
    switch (page == P_LISTEN ? PET_LISTEN : mood) {
    case PET_SLEEP:  return (look_t){"Offline", 70, 100, 130, 0.2f};
    case PET_LISTEN:
        if (cyan) return (look_t){"Listening...", 130, 255, 240, 1.6f};
        return (look_t){"Listening...", (c[0] + 255) / 2, (c[1] + 255) / 2, (c[2] + 255) / 2, 1.6f};
    case PET_THINK:
        if (cyan) return (look_t){"Thinking...", 60, 160, 255, 3.4f};
        return (look_t){"Thinking...", c[0], c[1], c[2], 3.4f};
    case PET_ASK:    return (look_t){"Needs you", 255, 181, 71, 1.4f};
    case PET_SAD:    return (look_t){"Problem", 255, 77, 94, 0.7f};
    default:         return (look_t){NULL, c[0], c[1], c[2], 1.0f};
    }
}

static void set_status_line(void)
{
    if (!status_label) return;
    look_t l = look();
    const char *text = speaking ? "Speaking" : l.word ? l.word : net_status;
    if (strcmp(lv_label_get_text(status_label), text)) lv_label_set_text(status_label, text);
    lv_obj_set_style_text_color(status_label, lv_color_make(l.r, l.g, l.b), 0);
}

static void set_mood(pet_mood_t next)
{
    mood = next;
    mood_since = lv_tick_get();
    set_status_line();
}

static void clear_note(void)
{
    note_text[0] = 0;
    if (mood != PET_THINK) set_mood(PET_IDLE);
}

// ---------------------------------------------------------------- building blocks

static lv_obj_t *plain(lv_obj_t *parent, int x, int y, int w, int h)
{
    lv_obj_t *o = lv_obj_create(parent);
    lv_obj_remove_style_all(o);
    lv_obj_set_pos(o, x, y);
    lv_obj_set_size(o, w, h);
    lv_obj_remove_flag(o, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_remove_flag(o, LV_OBJ_FLAG_CLICKABLE);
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

// A network's name as the fonts can draw it: phones like curly quotes, as in "Anna’s iPhone".
static const char *drawable(const char *name)
{
    static char out[48];
    size_t n = 0;
    for (const unsigned char *c = (const unsigned char *)name; *c && n < sizeof(out) - 1; c++) {
        if (c[0] == 0xE2 && c[1] == 0x80 && c[2] >= 0x98 && c[2] <= 0x9D) {
            out[n++] = c[2] < 0x9C ? '\'' : '"';
            c += 2;
        } else {
            out[n++] = *c;
        }
    }
    out[n] = 0;
    return out;
}

// Centred words with their top at y.
static lv_obj_t *words(lv_obj_t *parent, int y, int w, const char *text, const lv_font_t *font, lv_color_t color)
{
    lv_obj_t *l = label(parent, text, font, color);
    lv_obj_set_width(l, w);
    lv_obj_set_pos(l, 180 - w / 2, y);
    return l;
}

// Longer text in a box that scrolls; short text sits in the middle of it.
static void reading(int y, int w, int h, const char *text, const lv_font_t *font)
{
    lv_obj_t *box = plain(root, 180 - w / 2, y, w, h);
    lv_obj_add_flag(box, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_scroll_dir(box, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(box, LV_SCROLLBAR_MODE_OFF);
    lv_obj_t *l = label(box, text, font, TEXT);
    lv_obj_set_width(l, w);
    lv_obj_update_layout(l);
    int spare = h - lv_obj_get_height(l);
    lv_obj_set_y(l, spare > 0 ? spare / 2 : 0);
}

// An invisible area that can be pressed.
static lv_obj_t *area(lv_obj_t *parent, int x, int y, int w, int h, lv_event_cb_t cb, intptr_t data)
{
    lv_obj_t *a = plain(parent, x, y, w, h);
    lv_obj_add_flag(a, LV_OBJ_FLAG_CLICKABLE);
    if (cb) lv_obj_add_event_cb(a, cb, LV_EVENT_CLICKED, (void *)data);
    return a;
}

// The ring inside an area lights up while the area is pressed.
static void press_look(lv_event_t *e)
{
    lv_event_code_t code = lv_event_get_code(e);
    lv_obj_t *ring = lv_obj_get_child(lv_event_get_current_target(e), 0);
    if (!ring) return;
    if (code == LV_EVENT_PRESSED) lv_obj_add_state(ring, LV_STATE_PRESSED);
    else if (code == LV_EVENT_RELEASED || code == LV_EVENT_PRESS_LOST) lv_obj_remove_state(ring, LV_STATE_PRESSED);
}

static lv_obj_t *circle(lv_obj_t *parent, int x, int y, int d, icon_t icon, int icon_size, bool on)
{
    lv_obj_t *c = plain(parent, x, y, d, d);
    lv_obj_set_style_radius(c, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_border_width(c, 2, 0);
    lv_obj_set_style_border_color(c, accent(), 0);
    lv_obj_set_style_border_opa(c, on ? 140 : 60, 0);
    lv_obj_set_style_bg_color(c, lv_color_mix(accent(), BG, 100), LV_STATE_PRESSED);
    lv_obj_set_style_bg_opa(c, LV_OPA_COVER, LV_STATE_PRESSED);
    lv_obj_center(icon_create(c, icon, icon_size, on ? TEXT : MUTED));
    return c;
}

// The one kind of button: a small ring to look at (centre cx, cy), a much larger area to touch.
static lv_obj_t *ring(int x, int y, int w, int h, int cx, int cy, int d, icon_t icon, int icon_size,
                      const char *word, bool on, lv_event_cb_t cb, intptr_t data)
{
    lv_obj_t *a = area(root, x, y, w, h, cb, data);
    circle(a, cx - x - d / 2, cy - y - d / 2, d, icon, icon_size, on);
    lv_obj_add_event_cb(a, press_look, LV_EVENT_ALL, NULL);
    if (word) {
        lv_obj_t *l = label(a, word, F_SMALL, MUTED);
        lv_obj_set_width(l, 120);
        lv_obj_set_pos(l, cx - x - 60, cy - y + d / 2 + 4);
    }
    return a;
}

static void on_back(lv_event_t *e) { go_back(); }

// The whole bottom slice goes back.
static void back_ring(icon_t icon)
{
    ring(0, 288, 360, 72, 180, 320, 44, icon, 22, NULL, true, on_back, 0);
}

static void header(void)
{
    lv_obj_t *name = words(root, 14, 200, "PABLO", F_SMALL, TEXT);
    lv_obj_set_style_text_letter_space(name, 6, 0);
    status_label = words(root, 34, 190, "", F_TEXT, accent());
    lv_label_set_long_mode(status_label, LV_LABEL_LONG_DOT);
    lv_obj_set_height(status_label, lv_font_get_line_height(F_TEXT));
    set_status_line();
}

// ---------------------------------------------------------------- lists

static void move_thumb(void)
{
    if (!list || !thumb) return;
    lv_obj_update_layout(list);
    int above = lv_obj_get_scroll_y(list), below = lv_obj_get_scroll_bottom(list);
    int room = above + (below > 0 ? below : 0);
    bool needed = room > 0;
    if (needed) {
        int at = above < 0 ? 0 : above > room ? room : above;
        lv_obj_set_y(thumb, 136 + 62 * at / room);
        lv_obj_remove_flag(thumb, LV_OBJ_FLAG_HIDDEN);
        lv_obj_remove_flag(thumb_track, LV_OBJ_FLAG_HIDDEN);
    } else {
        lv_obj_add_flag(thumb, LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(thumb_track, LV_OBJ_FLAG_HIDDEN);
    }
}

static void on_scroll(lv_event_t *e)
{
    move_thumb();
    if (page == P_CHATS && chats_more && !chats_loading && lv_obj_get_scroll_bottom(list) < 120) {
        chats_loading = true;
        net_load_chats(chats_loaded);
    }
}

// Black that fades to nothing, so rows slide out of sight softly.
static void fade(int y, int h, bool at_top)
{
    lv_obj_t *f = plain(root, 0, y, 360, h);
    lv_obj_set_style_bg_color(f, BG, 0);
    lv_obj_set_style_bg_grad_color(f, BG, 0);
    lv_obj_set_style_bg_grad_dir(f, LV_GRAD_DIR_VER, 0);
    lv_obj_set_style_bg_opa(f, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_main_opa(f, at_top ? LV_OPA_COVER : LV_OPA_TRANSP, 0);
    lv_obj_set_style_bg_grad_opa(f, at_top ? LV_OPA_TRANSP : LV_OPA_COVER, 0);
}

// A list that scrolls as far as it goes, with a bar on the right showing where you are.
static void make_list(int top)
{
    list = plain(root, 0, top, 360, 288 - top);
    lv_obj_add_flag(list, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_scroll_dir(list, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(list, LV_SCROLLBAR_MODE_OFF);
    lv_obj_set_flex_flow(list, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(list, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_row(list, 4, 0);
    lv_obj_set_style_pad_top(list, 4, 0);
    lv_obj_set_style_pad_bottom(list, 30, 0);
    lv_obj_add_event_cb(list, on_scroll, LV_EVENT_SCROLL, NULL);
    fade(top, 14, true);
    fade(288 - 20, 20, false);
    thumb_track = plain(root, 347, 136, 4, 88);
    thumb = plain(root, 347, 136, 4, 26);
    lv_obj_t *bars[] = { thumb_track, thumb };
    for (int i = 0; i < 2; i++) {
        lv_obj_set_style_radius(bars[i], 2, 0);
        lv_obj_set_style_bg_color(bars[i], TEXT, 0);
        lv_obj_set_style_bg_opa(bars[i], i ? LV_OPA_COVER : 30, 0);
        lv_obj_add_flag(bars[i], LV_OBJ_FLAG_HIDDEN);
    }
}

// Ringed icon, name, and a small value on the right. Returns the value's label.
static lv_obj_t *row(icon_t icon, const char *name, const char *value, lv_event_cb_t cb, intptr_t data)
{
    lv_obj_t *r = area(list, 0, 0, 272, 66, cb, data);
    circle(r, 4, 10, 46, icon, 22, true);
    lv_obj_add_event_cb(r, press_look, LV_EVENT_ALL, NULL);

    lv_obj_t *v = label(r, value, F_TEXT, MUTED);
    lv_obj_align(v, LV_ALIGN_RIGHT_MID, -2, 0);
    lv_obj_update_layout(v);
    int room = 200 - (value[0] ? lv_obj_get_width(v) : 0);

    lv_obj_t *n = label(r, name, F_LARGE, TEXT);
    lv_label_set_long_mode(n, LV_LABEL_LONG_DOT);
    lv_obj_set_style_text_align(n, LV_TEXT_ALIGN_LEFT, 0);
    lv_obj_set_size(n, room, lv_font_get_line_height(F_LARGE));
    lv_obj_align(n, LV_ALIGN_LEFT_MID, 62, 0);
    return v;
}

static void list_words(const char *text, const lv_font_t *font)
{
    lv_obj_t *l = label(list, text, font, MUTED);
    lv_obj_set_width(l, 280);
    lv_obj_set_style_pad_ver(l, 10, 0);
}

// ---------------------------------------------------------------- talking

static void talk(void)
{
    if (speaking) {                 // the first tap only stops him
        audio_hush();
    } else if (!prefs.mic) {
        note_mood = PET_IDLE;
        set_mood(PET_IDLE);
        snprintf(note_text, sizeof(note_text), "The microphone is muted. Swipe down to turn it on.");
        show(P_HOME);
    } else if (page == P_HOME && mood == PET_THINK) {
        show(P_THINK);              // still busy with the last one
    } else {
        note_text[0] = 0;
        held = false;
        audio_start(true);
        show(P_LISTEN);
    }
}

static void on_talk(lv_event_t *e) { talk(); }

static void on_done(lv_event_t *e)
{
    audio_stop(true);
    snprintf(busy_text, sizeof(busy_text), "Turning your voice into text...");
    show(P_THINK);
}

static void send(const char *text)
{
    net_send_text(text);
    unread_reply = unread_question = false;
    note_text[0] = busy_text[0] = 0;
    show(P_THINK);
}

// ---------------------------------------------------------------- home and the talking pages

static void home(void)
{
    if (unread_qr) show(P_QR);
    else if (unread_confirm) show(P_CONFIRM);
    else if (unread_question) show(P_ASK);
    else if (unread_reply) show(P_REPLY);
    else show(P_HOME);
}

static void on_settings(lv_event_t *e);
static void on_chats(lv_event_t *e) { show(P_CHATS); }

// Home shows it only while charging; the resting screen always; Settings has its own row.
static void show_power(void)
{
    char text[40] = "";
    if (power_label) {
        if (battery >= 0 && charging)
            snprintf(text, sizeof(text), LV_SYMBOL_CHARGE " %s%d%%", page == P_REST ? "Charging " : "", battery);
        else if (battery >= 0 && page == P_REST)
            snprintf(text, sizeof(text), "%d%%", battery);
        lv_label_set_text(power_label, text);
        lv_obj_set_style_text_color(power_label, charging ? GREEN : MUTED, 0);
    }
    if (power_value) {
        if (battery < 0) snprintf(text, sizeof(text), "None");
        else snprintf(text, sizeof(text), "%s%d%%", charging ? "Charging " : "", battery);
        lv_label_set_text(power_value, text);
        lv_obj_set_style_text_color(power_value, charging ? GREEN : MUTED, 0);
        lv_obj_align(power_value, LV_ALIGN_RIGHT_MID, -2, 0);
    }
}

static void build_home(void)
{
    if (note_text[0]) {             // something to read: Pablo makes room
        status_label = words(root, 18, 190, "", F_TEXT, accent());
        set_status_line();
        area(root, 130, 42, 100, 100, on_talk, 0);
        reading(148, 280, 96, note_text, F_LARGE);
    } else {
        header();
        area(root, 78, 68, 204, 188, on_talk, 0);
        words(root, 244, 250, mood == PET_THINK ? "Still working on it" : "Tap me to talk", F_TEXT, MUTED);
    }
    power_label = words(root, 288, 84, "", F_SMALL, GREEN);       // between the two buttons
    show_power();
    ring(47, 252, 130, 88, 112, 296, 48, I_GEAR, 24, NULL, true, on_settings, 0);
    ring(183, 252, 130, 88, 248, 296, 48, I_LIST, 24, NULL, true, on_chats, 0);
}

static void build_listen(void)
{
    set_mood(PET_LISTEN);
    header();
    area(root, 78, 68, 204, 188, held ? NULL : on_done, 0);
    words(root, 260, 260, held ? "Let go when done" : "Tap me when done", F_TEXT, TEXT);
    back_ring(I_X);
}

static void build_think(void)
{
    set_mood(PET_THINK);
    header();
    words(root, 262, 270, busy_text[0] ? busy_text : "Working on it", F_TEXT, MUTED);
    back_ring(I_BACK);
}

static void on_send_transcript(lv_event_t *e) { send(transcript); }

static void build_confirm(void)
{
    unread_confirm = false;
    words(root, 34, 200, "Send this?", F_TEXT, MUTED);
    reading(70, 270, 150, transcript, F_LARGE);
    ring(0, 224, 180, 136, 118, 276, 54, I_X, 24, "Cancel", true, on_back, 0);
    ring(180, 224, 180, 136, 242, 276, 54, I_SEND, 24, "Send", true, on_send_transcript, 0);
}

static void on_again(lv_event_t *e) { net_replay(); }

static void build_reply(void)
{
    unread_reply = false;
    area(root, 130, 26, 100, 100, on_talk, 0);
    if (prefs.replies != REPLY_VOICE) reading(128, 290, 110, reply_text, F_LARGE);
    ring(50, 240, 130, 120, 122, 290, 48, I_AGAIN, 24, NULL, true, on_again, 0);
    ring(180, 240, 130, 120, 238, 290, 48, I_MIC, 24, NULL, true, on_talk, 0);
}

static void on_answer(lv_event_t *e)
{
    send(lv_event_get_user_data(e) ? "Yes, go ahead." : "No.");
}

static void word_ring(int x, int cx, const char *word, intptr_t data)
{
    lv_obj_t *a = area(root, x, 240, 180, 120, on_answer, data);
    lv_obj_t *c = plain(a, cx - x - 30, 288 - 240 - 30, 60, 60);
    lv_obj_set_style_radius(c, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_border_width(c, 2, 0);
    lv_obj_set_style_border_color(c, accent(), 0);
    lv_obj_set_style_border_opa(c, 140, 0);
    lv_obj_set_style_bg_color(c, lv_color_mix(accent(), BG, 100), LV_STATE_PRESSED);
    lv_obj_set_style_bg_opa(c, LV_OPA_COVER, LV_STATE_PRESSED);
    lv_obj_center(label(c, word, F_LARGE, TEXT));
    lv_obj_add_event_cb(a, press_look, LV_EVENT_ALL, NULL);
}

static void build_ask(void)
{
    unread_question = false;
    words(root, 18, 200, "Needs you", F_TEXT, AMBER);
    area(root, 130, 42, 100, 100, on_talk, 0);
    reading(138, 280, 66, question_text, F_LARGE);
    words(root, 214, 280, "tap Pablo to say something else", F_SMALL, MUTED);
    word_ring(0, 118, "No", 0);
    word_ring(180, 242, "Yes", 1);
}

// ---------------------------------------------------------------- chats

static void on_chat_pick(lv_event_t *e)
{
    int i = (int)(intptr_t)lv_event_get_user_data(e);
    net_select_thread(i < 0 ? "" : chat_ids[i]);
    want_reply = i >= 0;
    unread_reply = unread_question = false;
    note_text[0] = 0;
    snprintf(busy_text, sizeof(busy_text), i < 0 ? "Starting a new chat..." : "Opening the chat...");
    show(P_THINK);
}

// ---------------------------------------------------------------- other sessions on the Mac

static lv_color_t state_colour(const char *state)
{
    if (!strcmp(state, "working")) return AMBER;
    if (!strcmp(state, "waiting")) return lv_color_hex(0xff4d5e);
    return MUTED;
}

static const char *state_word(const char *state)
{
    if (!strcmp(state, "working")) return "working";
    if (!strcmp(state, "waiting")) return "needs you";
    return "idle";
}

// An amber ring round the edge says: this is your Mac, not Pablo's chats.
static void edge_ring(lv_color_t color)
{
    lv_obj_t *c = plain(root, 2, 2, 356, 356);
    lv_obj_set_style_radius(c, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_border_width(c, 3, 0);
    lv_obj_set_style_border_color(c, color, 0);
}

static void open_session(const session_t *s)
{
    picked = *s;
    session_summary[0] = 0;
    net_open_session(picked.id);
    show(P_SESSION);
}

static void on_session_pick(lv_event_t *e) { open_session(&sessions[(int)(intptr_t)lv_event_get_user_data(e)]); }
static void on_sessions(lv_event_t *e) { show(P_SESSIONS); }

static void fill_sessions(void)
{
    lv_obj_clean(list);
    if (!session_count) list_words("Nothing else is running.", F_TEXT);
    for (int i = 0; i < session_count; i++) {
        const session_t *s = &sessions[i];
        if (!i || strcmp(s->source, sessions[i - 1].source)) list_words(s->source, F_SMALL);
        lv_obj_t *r = area(list, 0, 0, 272, 58, on_session_pick, i);
        lv_obj_t *dot = plain(r, 18, 17, 12, 12);
        lv_obj_set_style_radius(dot, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_bg_color(dot, state_colour(s->state), 0);
        lv_obj_set_style_bg_opa(dot, LV_OPA_COVER, 0);
        const lv_font_t *fonts[] = { F_LARGE, F_SMALL };
        char under[48];
        snprintf(under, sizeof(under), "%.20s - %s", s->where, state_word(s->state));
        const char *lines[] = { s->name, under };
        for (int k = 0; k < 2; k++) {
            lv_obj_t *l = label(r, lines[k], fonts[k], k ? MUTED : TEXT);
            lv_label_set_long_mode(l, LV_LABEL_LONG_DOT);
            lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_LEFT, 0);
            lv_obj_set_size(l, 228, lv_font_get_line_height(fonts[k]));
            lv_obj_set_pos(l, 42, k ? 33 : 8);
        }
    }
    move_thumb();
}

static void build_sessions(void)
{
    edge_ring(AMBER);
    words(root, 24, 200, "Sessions", F_TEXT, AMBER);
    make_list(56);
    list_words("Loading...", F_TEXT);
    back_ring(I_BACK);
    sessions_loading = true;
    net_load_sessions();
}

static void on_hear_again(lv_event_t *e) { net_speak_session(picked.id); }

static void build_session(void)
{
    edge_ring(AMBER);
    lv_obj_t *name = words(root, 36, 220, picked.name, F_LARGE, TEXT);
    lv_label_set_long_mode(name, LV_LABEL_LONG_DOT);
    lv_obj_set_height(name, lv_font_get_line_height(F_LARGE));
    words(root, 66, 220, state_word(picked.state), F_TEXT, state_colour(picked.state));
    reading(96, 280, 140, session_summary[0] ? session_summary : "Loading...", F_TEXT);
    ring(120, 238, 120, 56, 180, 264, 42, I_AGAIN, 20, NULL, true, on_hear_again, 0);
    back_ring(I_BACK);
}

static void on_done_open(lv_event_t *e) { open_session(&picked); }

static void build_done(void)
{
    bool waiting = !strcmp(picked.state, "waiting");
    lv_color_t color = waiting ? AMBER : GREEN;
    edge_ring(color);
    lv_obj_t *c = plain(root, 145, 62, 70, 70);
    lv_obj_set_style_radius(c, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_border_width(c, 3, 0);
    lv_obj_set_style_border_color(c, color, 0);
    lv_obj_center(icon_create(c, waiting ? I_BELL : I_CHECK, 34, color));
    lv_obj_t *name = words(root, 152, 280, picked.name, F_LARGE, TEXT);
    lv_label_set_long_mode(name, LV_LABEL_LONG_DOT);
    lv_obj_set_height(name, lv_font_get_line_height(F_LARGE));
    words(root, 184, 240, waiting ? "needs you" : "finished", F_TEXT, MUTED);
    words(root, 232, 240, "tap to hear it", F_TEXT, accent());
    area(root, 0, 0, 360, 288, on_done_open, 0);
    back_ring(I_X);
}

static void build_chats(void)
{
    words(root, 24, 200, "Chats", F_TEXT, MUTED);
    make_list(56);
    list_words("Loading...", F_TEXT);
    back_ring(I_BACK);
    chats_loaded = 0;
    chats_more = false;
    chats_loading = true;
    net_load_chats(0);
}

// ---------------------------------------------------------------- settings

enum { S_WIFI, S_TAILSCALE, S_VOLUME, S_REPLIES, S_MIC, S_CHECK, S_QUIET, S_SOUNDS, S_SCREEN, S_TIME, S_COLOUR, S_BRAIN, S_ABOUT, S_BATTERY, S_ALERTS };

static int clock_now(void);
static void clock_text(char *out, size_t size);

static void on_settings(lv_event_t *e)
{
    settings_scroll = 0;
    show(P_SETTINGS);
}

static const char *on_off(bool on) { return on ? "On" : "Off"; }

static const char *ts_word(void)
{
    if (!net_tailscale_enabled()) return "Off";
    if (strncmp(ts_detail, "Connected", 9) == 0) return "On";
    if (strncmp(ts_detail, "Sign", 4) == 0) return "Sign in";
    if (strncmp(ts_detail, "Error", 5) == 0 || strncmp(ts_detail, "Could", 5) == 0) return "Error";
    return "Starting";
}

static const char *const REPLY_NAMES[] = {"Both", "Text", "Voice"};
static const char *const BRAIN_NAMES[] = {"Haiku", "Sonnet", "Opus"};

static void on_setting(lv_event_t *e)
{
    int which = (int)(intptr_t)lv_event_get_user_data(e);
    lv_obj_t *value = lv_obj_get_child(lv_event_get_current_target(e), 1);
    const char *now = NULL;
    switch (which) {
    case S_WIFI:    scanning = true; net_scan_wifi(); show(P_WIFI); return;
    case S_VOLUME:  show(P_VOLUME); return;
    case S_SCREEN:  show(P_SCREEN); return;
    case S_TIME:    show(P_TIME); return;
    case S_BATTERY:
    case S_ABOUT:   show(P_ABOUT); return;
    case S_TAILSCALE: {
        bool on = !net_tailscale_enabled();
        net_set_tailscale(on);
        snprintf(ts_detail, sizeof(ts_detail), on ? "Starting..." : "Off");
        lv_label_set_text(value, on ? "Starting" : "Off");
        lv_obj_align(value, LV_ALIGN_RIGHT_MID, -2, 0);
        return;
    }
    case S_REPLIES:
        prefs.replies = (prefs.replies + 1) % 3;
        if (prefs.replies == REPLY_TEXT) audio_hush();
        now = REPLY_NAMES[prefs.replies];
        break;
    case S_MIC:     prefs.mic = !prefs.mic; now = prefs.mic ? "On" : "Muted"; break;
    case S_CHECK:   prefs.check = !prefs.check; now = on_off(prefs.check); break;
    case S_QUIET:   prefs.quiet = !prefs.quiet; now = on_off(prefs.quiet); break;
    case S_SOUNDS:
        prefs.sounds = !prefs.sounds;
        if (prefs.sounds) audio_chime();
        now = on_off(prefs.sounds);
        break;
    case S_ALERTS:  prefs.alerts = !prefs.alerts; now = on_off(prefs.alerts); break;
    case S_BRAIN:
        prefs.brain = (prefs.brain + 1) % 3;
        net_send_brain();
        now = BRAIN_NAMES[prefs.brain];
        break;
    case S_COLOUR:
        prefs.colour = (prefs.colour + 1) % 4;
        net_save_prefs();
        show(P_SETTINGS);           // redraw the rings in the new colour
        return;
    default: return;
    }
    net_save_prefs();
    lv_label_set_text(value, now);
    lv_obj_align(value, LV_ALIGN_RIGHT_MID, -2, 0);
}

static void build_settings(void)
{
    words(root, 24, 200, "Settings", F_TEXT, MUTED);
    make_list(56);
    char volume[8], bright[8];
    snprintf(volume, sizeof(volume), "%d", prefs.volume);
    snprintf(bright, sizeof(bright), "%d%%", prefs.brightness);
    power_value = row(I_BATTERY, "Battery", "100%", on_setting, S_BATTERY);
    show_power();
    row(I_WIFI, "Wi-Fi", net_status, on_setting, S_WIFI);
    ts_value = row(I_LOCK, "Tailscale", ts_word(), on_setting, S_TAILSCALE);
    row(I_VOLUME, "Volume", volume, on_setting, S_VOLUME);
    row(I_CHAT, "Replies", REPLY_NAMES[prefs.replies % 3], on_setting, S_REPLIES);
    row(I_MIC, "Microphone", prefs.mic ? "On" : "Muted", on_setting, S_MIC);
    row(I_CHECK, "Check words", on_off(prefs.check), on_setting, S_CHECK);
    row(I_QUIET, "Quiet stop", on_off(prefs.quiet), on_setting, S_QUIET);
    row(I_BELL, "Sounds", on_off(prefs.sounds), on_setting, S_SOUNDS);
    row(I_LIST, "Alerts", on_off(prefs.alerts), on_setting, S_ALERTS);
    row(I_SUN, "Screen", bright, on_setting, S_SCREEN);
    char time[8];
    clock_text(time, sizeof(time));
    row(I_CLOCK, "Time", clock_at_sync < 0 ? "Not set" : time, on_setting, S_TIME);
    row(I_DROP, "Colour", THEME_NAMES[prefs.colour % 4], on_setting, S_COLOUR);
    row(I_SPARK, "Brain", BRAIN_NAMES[prefs.brain % 3], on_setting, S_BRAIN);
    row(I_INFO, "About", PABLO_VERSION, on_setting, S_ABOUT);
    back_ring(I_BACK);
    lv_obj_update_layout(list);
    lv_obj_scroll_to_y(list, settings_scroll, LV_ANIM_OFF);
    move_thumb();
}

// ---- volume and brightness: a ring round the edge and two big buttons

static void edge_arc(int d, int width, int from, int to, int value, lv_color_t color, lv_color_t rest)
{
    lv_obj_t *a = lv_arc_create(root);
    lv_obj_remove_style_all(a);
    lv_obj_remove_flag(a, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_size(a, d, d);
    lv_obj_set_pos(a, 180 - d / 2, 180 - d / 2);
    lv_arc_set_bg_angles(a, from, to);
    lv_arc_set_range(a, 0, 100);
    lv_arc_set_value(a, value);
    lv_obj_set_style_arc_width(a, width, LV_PART_MAIN);
    lv_obj_set_style_arc_width(a, width, LV_PART_INDICATOR);
    lv_obj_set_style_arc_color(a, rest, LV_PART_MAIN);
    lv_obj_set_style_arc_color(a, color, LV_PART_INDICATOR);
    lv_obj_set_style_arc_opa(a, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_arc_opa(a, LV_OPA_COVER, LV_PART_INDICATOR);
}

static void on_volume(lv_event_t *e)
{
    int next = prefs.volume + (int)(intptr_t)lv_event_get_user_data(e);
    prefs.volume = next < 0 ? 0 : next > 100 ? 100 : next;
    net_save_prefs();
    audio_chime();
    show(P_VOLUME);
}

static void build_volume(void)
{
    edge_arc(332, 11, 135, 45, prefs.volume, accent(), lv_color_hex(0x123440));
    words(root, 64, 200, "Volume", F_TEXT, MUTED);
    char text[8];
    snprintf(text, sizeof(text), "%d", prefs.volume);
    words(root, 100, 200, text, F_HUGE, TEXT);
    ring(56, 176, 122, 112, 122, 232, 60, I_MINUS, 28, NULL, true, on_volume, -10);
    ring(182, 176, 122, 112, 238, 232, 60, I_PLUS, 28, NULL, true, on_volume, 10);
    back_ring(I_BACK);
}

static const char *const REST_NAMES[] = {"Rest after 30 s", "Rest after 1 min", "Rest after 5 min", "Never rest"};

static void on_brightness(lv_event_t *e)
{
    int next = prefs.brightness + (int)(intptr_t)lv_event_get_user_data(e);
    prefs.brightness = next < 10 ? 10 : next > 100 ? 100 : next;
    bsp_display_brightness_set(prefs.brightness);
    net_save_prefs();
    show(P_SCREEN);
}

static void on_rest_time(lv_event_t *e)
{
    prefs.rest = (prefs.rest + 1) % 4;
    net_save_prefs();
    show(P_SCREEN);
}

static void build_screen(void)
{
    edge_arc(332, 11, 135, 45, prefs.brightness, accent(), lv_color_hex(0x123440));
    words(root, 48, 200, "Brightness", F_TEXT, MUTED);
    char text[8];
    snprintf(text, sizeof(text), "%d", prefs.brightness);
    words(root, 78, 200, text, F_HUGE, TEXT);
    ring(56, 140, 122, 96, 122, 182, 60, I_MINUS, 28, NULL, true, on_brightness, -10);
    ring(182, 140, 122, 96, 238, 182, 60, I_PLUS, 28, NULL, true, on_brightness, 10);
    area(root, 60, 232, 240, 56, on_rest_time, 0);
    words(root, 250, 240, REST_NAMES[prefs.rest % 4], F_LARGE, TEXT);
    back_ring(I_BACK);
}

// ---- time: hours and minutes, each with a button above and below

static void show_time(void)
{
    int now = clock_now();
    char hours[4] = "--", minutes[4] = "--";
    if (now >= 0) {
        snprintf(hours, sizeof(hours), "%02d", now / 3600);
        snprintf(minutes, sizeof(minutes), "%02d", now / 60 % 60);
    }
    if (strcmp(lv_label_get_text(hour_label), hours)) lv_label_set_text(hour_label, hours);
    if (strcmp(lv_label_get_text(minute_label), minutes)) lv_label_set_text(minute_label, minutes);
}

static void show_mac_time(void)
{
    lv_label_set_text(mac_label, prefs.mac_time ? "Mac sets it: On" : "Mac sets it: Off");
}

static void on_time_step(lv_event_t *e)
{
    int step = (int)(intptr_t)lv_event_get_user_data(e);
    int now = clock_now();
    if (now < 0) now = 12 * 3600;                       // never set: start at noon
    else {
        if (step == 60 || step == -60) now -= now % 60;  // a new minute starts at its beginning
        now = (now + step + 86400) % 86400;
    }
    prefs.mac_time = 0;                                 // or the Mac would undo it at once
    net_save_prefs();
    clock_at_sync = now;
    clock_synced = lv_tick_get();
    net_set_clock(now);
    show_time();
    show_mac_time();
}

static void on_mac_time(lv_event_t *e)
{
    prefs.mac_time = !prefs.mac_time;
    net_save_prefs();
    show_mac_time();
}

// A tap moves one step; holding keeps going.
static void time_ring(int x, int y, int cx, int cy, icon_t icon, int step)
{
    lv_obj_t *a = ring(x, y, 122, 72, cx, cy, 52, icon, 26, NULL, true, NULL, 0);
    lv_obj_add_event_cb(a, on_time_step, LV_EVENT_SHORT_CLICKED, (void *)(intptr_t)step);
    lv_obj_add_event_cb(a, on_time_step, LV_EVENT_LONG_PRESSED_REPEAT, (void *)(intptr_t)step);
}

static void build_time(void)
{
    words(root, 22, 200, "Time", F_TEXT, MUTED);
    time_ring(56, 46, 122, 82, I_PLUS, 3600);
    time_ring(182, 46, 238, 82, I_PLUS, 60);
    hour_label = words(root, 118, 90, "--", F_HUGE, TEXT);
    lv_obj_set_x(hour_label, 122 - 45);
    words(root, 116, 24, ":", F_HUGE, MUTED);
    minute_label = words(root, 118, 90, "--", F_HUGE, TEXT);
    lv_obj_set_x(minute_label, 238 - 45);
    time_ring(56, 170, 122, 206, I_MINUS, -3600);
    time_ring(182, 170, 238, 206, I_MINUS, -60);
    area(root, 60, 242, 240, 46, on_mac_time, 0);
    mac_label = words(root, 254, 240, "", F_TEXT, TEXT);
    show_time();
    show_mac_time();
    back_ring(I_BACK);
}

static void on_restart(lv_event_t *e) { esp_restart(); }

static void build_about(void)
{
    words(root, 34, 200, "About", F_TEXT, MUTED);
    char text[200], power[32];
    if (battery < 0) snprintf(power, sizeof(power), "No battery");
    else snprintf(power, sizeof(power), "Battery %d%%%s", battery, charging ? ", charging" : "");
    snprintf(text, sizeof(text), "PabloOS %s\n%s\n%.32s\nTailscale: %.40s", PABLO_VERSION, power, net_status,
             ts_detail);
    reading(70, 290, 140, text, F_TEXT);
    ring(120, 212, 120, 76, 180, 244, 48, I_AGAIN, 22, "Restart", true, on_restart, 0);
    back_ring(I_BACK);
}

// ---- Wi-Fi

static void open_keyboard(const char *ssid);

static void on_network(lv_event_t *e)
{
    int i = (int)(intptr_t)lv_event_get_user_data(e);
    if (lv_event_get_code(e) == LV_EVENT_LONG_PRESSED) {
        if (wifi_saved[i]) {
            picked_net = i;
            lv_indev_wait_release(lv_indev_active());
            show(P_NETWORK);
        }
    } else if (wifi_saved[i]) {
        net_join_wifi(wifi_names[i], "");
        snprintf(busy_text, sizeof(busy_text), "Joining Wi-Fi...");
        show(P_THINK);
    } else {
        open_keyboard(wifi_names[i]);
    }
}

static void on_rescan(lv_event_t *e)
{
    scanning = true;
    net_scan_wifi();
    show(P_WIFI);
}

static void build_wifi(void)
{
    ring(0, 0, 360, 64, 212, 34, 42, I_AGAIN, 20, NULL, true, on_rescan, 0);
    words(root, 25, 70, "Wi-Fi", F_TEXT, MUTED);
    lv_obj_set_x(lv_obj_get_child(root, -1), 110);
    if (scanning) {
        words(root, 160, 280, "Looking for networks...", F_TEXT, MUTED);
    } else {
        make_list(66);
        if (!wifi_count) list_words("No networks found.", F_TEXT);
        for (int i = 0; i < wifi_count; i++) {
            lv_obj_t *value = row(I_WIFI, drawable(wifi_names[i]), wifi_home[i] ? "home" : wifi_saved[i] ? "saved" : "", NULL, 0);
            lv_obj_t *r = lv_obj_get_parent(value);
            lv_obj_add_event_cb(r, on_network, LV_EVENT_SHORT_CLICKED, (void *)(intptr_t)i);
            lv_obj_add_event_cb(r, on_network, LV_EVENT_LONG_PRESSED, (void *)(intptr_t)i);
        }
        list_words("Only 2.4 GHz networks show up.\nFor an iPhone hotspot, turn on\n"
                   "Maximize Compatibility.\nHold a saved one for more.", F_SMALL);
        lv_obj_update_layout(list);
        move_thumb();
    }
    back_ring(I_BACK);
}

static void on_make_home(lv_event_t *e)
{
    net_toggle_home(wifi_names[picked_net]);
    wifi_home[picked_net] = !wifi_home[picked_net];
    show(P_WIFI);
}

static void on_forget(lv_event_t *e)
{
    net_forget_wifi(wifi_names[picked_net]);
    scanning = true;                // the list comes back after a fresh scan
    show(P_WIFI);
}

static void build_network(void)
{
    lv_obj_t *name = words(root, 66, 250, drawable(wifi_names[picked_net]), F_LARGE, TEXT);
    lv_label_set_long_mode(name, LV_LABEL_LONG_DOT);
    lv_obj_set_height(name, lv_font_get_line_height(F_LARGE));
    words(root, 98, 270, wifi_home[picked_net] ? "This is a home network." : "Saved network.", F_SMALL, MUTED);
    ring(40, 132, 140, 110, 118, 176, 60, I_HOME, 28, wifi_home[picked_net] ? "Not home" : "Make home", true,
         on_make_home, 0);
    ring(180, 132, 140, 110, 242, 176, 60, I_X, 28, "Forget", true, on_forget, 0);
    words(root, 246, 250, "At home Pablo talks to your Mac directly.", F_SMALL, MUTED);
    back_ring(I_BACK);
}

// ---------------------------------------------------------------- quick controls and quick replies

static void on_quick(lv_event_t *e)
{
    switch ((int)(intptr_t)lv_event_get_user_data(e)) {
    case 0:
        prefs.replies = prefs.replies == REPLY_TEXT ? REPLY_BOTH : REPLY_TEXT;
        if (prefs.replies == REPLY_TEXT) audio_hush();
        break;
    case 1: prefs.mic = !prefs.mic; break;
    case 2:
        prefs.brightness = prefs.brightness >= 100 ? 30 : prefs.brightness >= 60 ? 100 : 60;
        bsp_display_brightness_set(prefs.brightness);
        break;
    default: show(P_SAY); return;
    }
    net_save_prefs();
    show(P_QUICK);
}

static void build_quick(void)
{
    bool sound = prefs.replies != REPLY_TEXT;
    char bright[20];
    snprintf(bright, sizeof(bright), "Bright %d%%", prefs.brightness);
    ring(62, 52, 118, 114, 122, 100, 58, I_VOLUME, 26, sound ? "Sound on" : "Sound off", sound, on_quick, 0);
    ring(180, 52, 118, 114, 238, 100, 58, I_MIC, 26, prefs.mic ? "Mic on" : "Mic off", prefs.mic, on_quick, 1);
    ring(62, 170, 118, 114, 122, 214, 58, I_SUN, 26, bright, true, on_quick, 2);
    ring(180, 170, 118, 114, 238, 214, 58, I_KEYS, 26, "Type", true, on_quick, 3);
    back_ring(I_X);
}

static const struct { icon_t icon; const char *name, *say; } PHRASES[] = {
    {I_PLAY, "Continue", "Continue."},
    {I_CHECK, "Yes, go ahead", "Yes, go ahead."},
    {I_STOP, "No, stop", "No, stop."},
    {I_LIST, "Summarize", "Summarize what you did."},
};

static void on_phrase(lv_event_t *e)
{
    int i = (int)(intptr_t)lv_event_get_user_data(e);
    if (i < 0) open_keyboard(NULL);
    else send(PHRASES[i].say);
}

static void build_say(void)
{
    words(root, 24, 220, "Say something", F_TEXT, MUTED);
    make_list(56);
    row(I_KEYS, "Type it", "", on_phrase, -1);
    for (int i = 0; i < COUNT(PHRASES); i++) row(PHRASES[i].icon, PHRASES[i].name, "", on_phrase, i);
    back_ring(I_BACK);
    move_thumb();
}

// ---------------------------------------------------------------- keyboard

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
    if (lv_event_get_code(e) != LV_EVENT_READY) {
        go_back();
        return;
    }
    const char *text = lv_textarea_get_text(textarea);
    if (join_ssid[0]) {
        net_join_wifi(join_ssid, text);
        snprintf(busy_text, sizeof(busy_text), "Joining Wi-Fi...");
        show(P_THINK);
    } else if (text[0]) {
        net_send_text(text);
        busy_text[0] = note_text[0] = 0;
        show(P_THINK);
    }
}

static void build_keyboard(void)
{
    char title[64];
    if (join_ssid[0]) snprintf(title, sizeof(title), "Password: %.20s", drawable(join_ssid));
    else snprintf(title, sizeof(title), "Message");
    words(root, 30, 240, title, F_TEXT, MUTED);

    textarea = lv_textarea_create(root);
    lv_textarea_set_one_line(textarea, true);
    lv_textarea_set_max_length(textarea, join_ssid[0] ? 64 : 500);
    lv_obj_set_width(textarea, 270);
    lv_obj_set_pos(textarea, 45, 62);
    lv_obj_set_style_bg_color(textarea, PANEL, 0);
    lv_obj_set_style_text_color(textarea, TEXT, 0);
    lv_obj_set_style_border_color(textarea, accent(), 0);

    lv_obj_t *kb = lv_keyboard_create(root);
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
    lv_obj_add_event_cb(kb, on_keyboard, LV_EVENT_READY, NULL);
    lv_obj_add_event_cb(kb, on_keyboard, LV_EVENT_CANCEL, NULL);
}

// ssid == NULL types a chat message, otherwise a Wi-Fi password.
static void open_keyboard(const char *ssid)
{
    snprintf(join_ssid, sizeof(join_ssid), "%s", ssid ? ssid : "");
    show(P_KEYBOARD);
}

// ---------------------------------------------------------------- Tailscale sign-in

static void build_qr(void)
{
    unread_qr = false;
    words(root, 34, 220, "Scan to add Pablo", F_TEXT, MUTED);
    lv_obj_t *card = plain(root, 68, 64, 224, 224);
    lv_obj_set_style_bg_color(card, lv_color_white(), 0);
    lv_obj_set_style_bg_opa(card, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(card, 8, 0);
    lv_obj_t *qr = lv_qrcode_create(card);
    lv_qrcode_set_size(qr, 204);
    lv_qrcode_update(qr, qr_url, strlen(qr_url));
    lv_obj_center(qr);
    ring(0, 292, 360, 68, 180, 322, 40, I_X, 20, NULL, true, on_back, 0);
}

// ---------------------------------------------------------------- resting

static int clock_now(void)     // seconds since midnight; -1: not known
{
    if (clock_at_sync < 0) return -1;
    return (clock_at_sync + lv_tick_elaps(clock_synced) / 1000) % 86400;
}

static void clock_text(char *out, size_t size)
{
    int now = clock_now();
    if (now < 0) snprintf(out, size, "--:--");
    else snprintf(out, size, "%02d:%02d", now / 3600, now / 60 % 60);
}

static void wake(void)
{
    if (page != P_REST && page != P_OFF) return;
    bool to_reading = page == P_REST && (before_rest == P_REPLY || before_rest == P_ASK);
    lv_display_trigger_activity(NULL);
    bsp_display_brightness_set(prefs.brightness);
    if (to_reading) show(before_rest);
    else home();
}

// Black and unlit until BOOT is pressed. Pablo stays connected, and can still be heard.
static void screen_off(void)
{
    bsp_display_brightness_set(0);
    show(P_OFF);
}

static void on_wake(lv_event_t *e) { wake(); }

static void build_rest(void)
{
    if (battery >= 0)
        edge_arc(344, 7, 270, 269, battery, charging ? lv_color_hex(0x2f8f62) : lv_color_hex(0x1d6b76), BG);
    char text[8];
    clock_text(text, sizeof(text));
    clock_label = words(root, 182, 200, text, F_HUGE, TEXT);
    lv_obj_set_style_transform_pivot_x(clock_label, 100, 0);
    lv_obj_set_style_transform_pivot_y(clock_label, lv_font_get_line_height(F_HUGE) / 2, 0);
    lv_obj_set_style_transform_scale(clock_label, 370, 0);
    words(root, 268, 200, "Tap to wake", F_TEXT, MUTED);
    power_label = words(root, 300, 200, "", F_TEXT, MUTED);
    show_power();
    area(root, 0, 0, 360, 360, on_wake, 0);
}

// ---------------------------------------------------------------- moving between pages

static void build_off(void) {}     // nothing to draw, nothing to touch

static void (*const BUILD[])(void) = {
    [P_HOME] = build_home,       [P_LISTEN] = build_listen,     [P_CONFIRM] = build_confirm,
    [P_THINK] = build_think,     [P_REPLY] = build_reply,       [P_ASK] = build_ask,
    [P_CHATS] = build_chats,     [P_SETTINGS] = build_settings, [P_WIFI] = build_wifi,
    [P_NETWORK] = build_network, [P_VOLUME] = build_volume,     [P_SCREEN] = build_screen,
    [P_TIME] = build_time,       [P_ABOUT] = build_about,     [P_QUICK] = build_quick,       [P_SAY] = build_say,
    [P_KEYBOARD] = build_keyboard, [P_QR] = build_qr,           [P_REST] = build_rest,     [P_OFF] = build_off,
    [P_SESSIONS] = build_sessions, [P_SESSION] = build_session, [P_DONE] = build_done,
};

static void show(page_t which)
{
    if (page == P_SETTINGS && list) settings_scroll = lv_obj_get_scroll_y(list);
    if (root) {
        lv_obj_add_flag(root, LV_OBJ_FLAG_HIDDEN);
        lv_obj_delete_async(root);      // often called from one of its own buttons
    }
    status_label = list = thumb = thumb_track = ts_value = textarea = clock_label = NULL;
    power_label = power_value = NULL;
    hour_label = minute_label = mac_label = NULL;
    if (which != page) {
        static const char *const NAMES[] = {"home", "listen", "confirm", "think", "reply", "ask", "chats", "settings",
            "wifi", "network", "volume", "screen", "time", "about", "quick", "say", "keyboard", "qr", "rest", "off",
            "sessions", "session", "done"};
        ESP_LOGI("ui", "screen: %s (last touch %u s ago)", NAMES[which],
                 (unsigned)(lv_display_get_inactive_time(NULL) / 1000));
    }
    page = which;
    root = plain(lv_screen_active(), 0, 0, 360, 360);
    BUILD[which]();
}

// Swipe right, the bottom slice, or a tap of the BOOT button.
static void go_back(void)
{
    switch (page) {
    case P_HOME:
        if (note_text[0]) {
            clear_note();
            show(P_HOME);
        }
        break;
    case P_LISTEN:
        audio_stop(false);
        set_mood(PET_IDLE);
        home();
        break;
    case P_CONFIRM: set_mood(PET_IDLE); home(); break;
    case P_REPLY:
    case P_ASK:     show(P_HOME); break;
    case P_THINK:   want_reply = false; show(P_HOME); break;
    case P_WIFI:
    case P_VOLUME:
    case P_SCREEN:
    case P_TIME:
    case P_ABOUT:
    case P_QR:      show(P_SETTINGS); break;
    case P_NETWORK: show(P_WIFI); break;
    case P_SESSIONS: show(P_CHATS); break;
    case P_SESSION:  audio_hush(); show(P_SESSIONS); break;
    case P_KEYBOARD:
        if (join_ssid[0]) show(P_WIFI);
        else show(P_SAY);
        break;
    case P_REST:
    case P_OFF:     wake(); break;
    default:        home(); break;
    }
}

static void on_gesture(lv_event_t *e)
{
    lv_indev_t *finger = lv_indev_active();
    if (!finger) return;
    lv_dir_t dir = lv_indev_get_gesture_dir(finger);
    lv_indev_wait_release(finger);      // a swipe is never also a tap
    if (page == P_OFF) return;          // only BOOT wakes a dark screen
    if (page == P_REST) wake();
    else if (dir == LV_DIR_RIGHT) go_back();
    else if (page == P_HOME && dir == LV_DIR_BOTTOM) show(P_QUICK);
    else if (page == P_HOME && dir == LV_DIR_TOP) show(P_SAY);
    else if (page == P_QUICK && dir == LV_DIR_TOP) home();
}

// ---------------------------------------------------------------- Pablo

#define ORB_BIG_S    0.95f   // the largest picture
#define ORB_PAGE_Y   156
#define ORB_PAGE_S   0.84f

static lv_obj_t *orb;
static uint8_t *orb_light;
static uint16_t *orb_pixels;
static uint16_t palette[256];
static int orb_size, particles = ORB_PARTICLES;
static float orb_s = ORB_PAGE_S, orb_y = ORB_PAGE_Y, spin, seconds, tint[3] = {0, 229, 255};

// Where Pablo sits on this page; false where he is not shown.
static bool orb_place(float *scale, float *y)
{
    switch (page) {
    case P_HOME:
        *scale = note_text[0] ? 0.4f : ORB_PAGE_S;
        *y = note_text[0] ? 92 : ORB_PAGE_Y;
        return true;
    case P_LISTEN:
    case P_THINK: *scale = ORB_PAGE_S; *y = ORB_PAGE_Y; return true;
    case P_REPLY:
        *scale = prefs.replies == REPLY_VOICE ? 0.7f : 0.36f;
        *y = prefs.replies == REPLY_VOICE ? 140 : 76;
        return true;
    case P_ASK:   *scale = 0.4f; *y = 92; return true;
    case P_REST:  *scale = 0.34f; *y = 112; return true;
    default:      return false;
    }
}

static void draw_orb(float dt, float to_s, float to_y)
{
    look_t l = look();
    float ease = 1 - expf(-7 * dt);
    orb_s += (to_s - orb_s) * ease;
    orb_y += (to_y - orb_y) * ease;
    tint[0] += (l.r - tint[0]) * ease;
    tint[1] += (l.g - tint[1]) * ease;
    tint[2] += (l.b - tint[2]) * ease;
    spin += dt * l.speed;
    seconds += dt;

    int size = ((int)(ORB_MAX * orb_s / ORB_BIG_S + 0.5f) + 3) & ~3;
    if (size > ORB_MAX) size = ORB_MAX;
    const orb_frame_t frame = {
        .scale = orb_s, .spin = spin, .time = seconds, .particles = particles,
        .level = page == P_LISTEN || speaking ? audio_level() : 0,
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

static void rest_when_idle(void)
{
    static const uint32_t AFTER[] = {30000, 60000, 300000, 0};
    uint32_t after = AFTER[prefs.rest % 4];
    if (!after || speaking || page == P_REST || page == P_OFF || page == P_LISTEN || page == P_THINK || page == P_CONFIRM ||
        page == P_KEYBOARD || page == P_QR) {
        return;
    }
    if (lv_display_get_inactive_time(NULL) < after) return;
    before_rest = page;
    int dim = prefs.brightness / 3;
    bsp_display_brightness_set(dim < 8 ? 8 : dim);
    show(P_REST);
}

static void animate(lv_timer_t *timer)
{
    static uint32_t last;
    static bool was_drawing;
    uint32_t start = lv_tick_get(), interval = start - last;
    last = start;

    if (mood == PET_HAPPY && lv_tick_elaps(mood_since) > 8000) set_mood(PET_IDLE);
    // Small remarks ("too short", "Wi-Fi connected") go away by themselves; problems stay.
    if (page == P_HOME && note_text[0] && note_mood == PET_IDLE && lv_tick_elaps(mood_since) > 8000) {
        note_text[0] = 0;
        show(P_HOME);
    }
    if (page == P_REST) {
        char now[8];
        clock_text(now, sizeof(now));
        if (strcmp(lv_label_get_text(clock_label), now)) lv_label_set_text(clock_label, now);
    }
    if (page == P_TIME) show_time();
    rest_when_idle();

    float to_s = orb_s, to_y = orb_y;
    bool drawing = orb_place(&to_s, &to_y) && orb_light && orb_pixels;
    uint32_t period = 40;
    if (drawing) {
        lv_obj_remove_flag(orb, LV_OBJ_FLAG_HIDDEN);
        draw_orb(interval > 100 ? 0.1f : interval / 1000.0f, to_s, to_y);
        if (was_drawing && page != P_REST) trim_particles(interval);
        // Leave at least as much time free as drawing took, so touch stays responsive.
        uint32_t cost = lv_tick_elaps(start);
        if (cost * 2 > period) period = cost * 2;
        if (page == P_REST && period < 100) period = 100;
    } else {
        lv_obj_add_flag(orb, LV_OBJ_FLAG_HIDDEN);
        if (page == P_OFF) period = 100;
    }
    lv_timer_set_period(timer, period);
    was_drawing = drawing;
}

static void build_orb(lv_obj_t *screen)
{
    orb_init();
    orb_light = heap_caps_malloc(ORB_MAX * ORB_MAX, MALLOC_CAP_SPIRAM);
    orb_pixels = heap_caps_calloc(ORB_MAX * ORB_MAX, sizeof(uint16_t), MALLOC_CAP_SPIRAM);
    orb = lv_canvas_create(screen);
    lv_obj_remove_flag(orb, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_flag(orb, LV_OBJ_FLAG_HIDDEN);
}

// ---------------------------------------------------------------- the BOOT button: tap = back, hold = talk
// On the first screen there is nothing to go back to, so there a tap turns the screen off.

#define HOLD_MS 500

static void boot_poll(lv_timer_t *timer)
{
    static bool was_down, listening, was_speaking, recording;
    static uint32_t since;
    bool down = false;
    if (bsp_button_get_pressed(BSP_BUTTON_ID_BOOT, &down) != ESP_OK) return;

    if (down) lv_display_trigger_activity(NULL);
    if (down && !was_down) {
        // Record from the first moment, so the first word is not cut off.
        since = lv_tick_get();
        listening = false;
        was_speaking = speaking;
        recording = prefs.mic && page != P_LISTEN;
        if (recording) audio_start(false);
        else audio_hush();
    } else if (down && !listening && lv_tick_elaps(since) >= HOLD_MS) {
        listening = true;
        ESP_LOGI("boot", "hold: listening");
        wake();                         // from resting or a dark screen
        if (recording) {
            note_text[0] = 0;
            held = true;
            show(P_LISTEN);
        } else if (!prefs.mic) {
            talk();                     // says that the microphone is muted
        }
    } else if (!down && was_down) {
        if (recording) audio_stop(listening);
        if (!listening) {
            ESP_LOGI("boot", "tap: back");
            // If he was talking, the press only meant "be quiet".
            if (page == P_HOME && !note_text[0]) {
                if (!was_speaking) screen_off();
            } else if (!was_speaking || page != P_HOME) {
                go_back();
            }
        } else if (recording && page == P_LISTEN) {
            snprintf(busy_text, sizeof(busy_text), "Turning your voice into text...");
            show(P_THINK);
        }
    }
    was_down = down;
}

void ui_init(void)
{
    bsp_display_lock(0);
    bsp_display_brightness_set(prefs.brightness);
    lv_obj_t *screen = lv_screen_active();
    lv_obj_set_style_bg_color(screen, BG, 0);
    lv_obj_set_style_bg_opa(screen, LV_OPA_COVER, 0);
    lv_obj_remove_flag(screen, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_event_cb(screen, on_gesture, LV_EVENT_GESTURE, NULL);

    build_orb(screen);      // first, so every page is drawn on top of it
    show(P_HOME);

    lv_timer_create(animate, 40, NULL);
    if (bsp_user_button_init() == ESP_OK) lv_timer_create(boot_poll, 20, NULL);
    bsp_display_unlock();
}

// ---------------------------------------------------------------- called by other tasks

// News may replace these pages; on any other page you are busy with something else.
static bool can_interrupt(void)
{
    return page == P_HOME || page == P_THINK || page == P_REPLY || page == P_ASK || page == P_REST;
}

static void news(void)
{
    lv_display_trigger_activity(NULL);
    if (page == P_REST) {
        bsp_display_brightness_set(prefs.brightness);
        page = P_HOME;
    }
}

void ui_speaking(bool on)
{
    bsp_display_lock(0);
    speaking = on;
    lv_display_trigger_activity(NULL);
    set_status_line();
    bsp_display_unlock();
}

void ui_status(const char *text)
{
    bsp_display_lock(0);
    const char *name = drawable(text);
    if (strcmp(net_status, name)) {
        snprintf(net_status, sizeof(net_status), "%s", name);
        set_status_line();
    }
    bsp_display_unlock();
}

void ui_reply(const char *text, bool fresh)
{
    bsp_display_lock(0);
    snprintf(reply_text, sizeof(reply_text), "%s", text);
    question_text[0] = note_text[0] = 0;
    unread_question = false;
    set_mood(fresh ? PET_HAPPY : PET_IDLE);
    bool wanted = fresh || want_reply || page == P_THINK || page == P_REPLY;
    want_reply = false;
    if (wanted) {
        news();
        if (can_interrupt()) show(P_REPLY);
        else unread_reply = true;
    } else if (page == P_HOME) {
        show(P_HOME);               // an old reply, found at start-up: nothing to announce
    }
    bsp_display_unlock();
}

void ui_ask(const char *question)
{
    bsp_display_lock(0);
    snprintf(question_text, sizeof(question_text), "%s", question);
    note_text[0] = 0;
    want_reply = unread_reply = false;
    set_mood(PET_ASK);
    news();
    if (can_interrupt()) show(P_ASK);
    else unread_question = true;
    bsp_display_unlock();
}

void ui_clear(void)
{
    bsp_display_lock(0);
    reply_text[0] = question_text[0] = note_text[0] = 0;
    want_reply = unread_reply = unread_question = false;
    set_mood(PET_IDLE);
    if (page == P_HOME || page == P_THINK || page == P_REPLY || page == P_ASK) show(P_HOME);
    bsp_display_unlock();
}

void ui_note(pet_mood_t next, const char *text)
{
    bsp_display_lock(0);
    want_reply = false;
    set_mood(next);
    if (page == P_SESSIONS && sessions_loading) {
        sessions_loading = false;
        lv_obj_clean(list);
        list_words(text, F_TEXT);
    } else if (page == P_SESSION && !session_summary[0]) {
        snprintf(session_summary, sizeof(session_summary), "%s", text);
        show(P_SESSION);
    } else if (page == P_CHATS && chats_loading) {
        chats_loading = chats_more = false;
        if (!chats_loaded && list) {
            lv_obj_clean(list);
            list_words(text, F_TEXT);
        }
    } else {
        snprintf(note_text, sizeof(note_text), "%s", text);
        note_mood = next;
        if (page == P_REST && next == PET_SLEEP) {
            bsp_display_unlock();           // shown when you wake him
            return;
        }
        news();
        if (can_interrupt() || page == P_LISTEN) show(P_HOME);
    }
    bsp_display_unlock();
}

void ui_busy(const char *what)
{
    bsp_display_lock(0);
    snprintf(busy_text, sizeof(busy_text), "%s", what);
    note_text[0] = 0;
    unread_reply = unread_question = false;
    set_mood(PET_THINK);
    news();
    if (can_interrupt() || page == P_LISTEN || page == P_CONFIRM) show(P_THINK);
    bsp_display_unlock();
}

void ui_confirm(const char *text)
{
    bsp_display_lock(0);
    snprintf(transcript, sizeof(transcript), "%s", text);
    set_mood(PET_ASK);
    note_text[0] = 0;
    news();
    if (page == P_OFF) unread_confirm = true;
    else show(P_CONFIRM);
    bsp_display_unlock();
}

void ui_sessions(const session_t *found, int count)
{
    bsp_display_lock(0);
    session_count = count > MAX_SESSIONS ? MAX_SESSIONS : count;
    memcpy(sessions, found, session_count * sizeof(session_t));
    sessions_loading = false;
    if (page == P_SESSIONS && list) fill_sessions();
    bsp_display_unlock();
}

bool ui_session(const char *id, const char *summary)
{
    bsp_display_lock(0);
    bool wanted = page == P_SESSION && !strcmp(id, picked.id);
    if (wanted) {
        snprintf(session_summary, sizeof(session_summary), "%s", summary);
        show(P_SESSION);
    }
    bsp_display_unlock();
    return wanted;
}

// A session stopped working: chime, and say which if you are not in the middle of something.
void ui_session_event(const session_t *session)
{
    bsp_display_lock(0);
    if (prefs.alerts && page != P_LISTEN) {
        if (prefs.sounds) audio_chime();
        if ((page == P_HOME && !note_text[0]) || page == P_REST || page == P_SESSIONS || page == P_DONE) {
            picked = *session;
            news();
            show(P_DONE);
        }
    }
    bsp_display_unlock();
}

void ui_tailscale(bool on, const char *detail)
{
    bsp_display_lock(0);
    snprintf(ts_detail, sizeof(ts_detail), "%s", detail);
    if (page == P_SETTINGS && ts_value) {
        lv_label_set_text(ts_value, ts_word());
        lv_obj_align(ts_value, LV_ALIGN_RIGHT_MID, -2, 0);
    }
    bsp_display_unlock();
}

void ui_battery(int percent, bool on_charge)
{
    bsp_display_lock(0);
    if (percent != battery || on_charge != charging) {
        battery = percent;
        charging = on_charge;
        show_power();
        if (page == P_REST || page == P_ABOUT) show(page);       // these draw more than words
    }
    bsp_display_unlock();
}

void ui_clock(int seconds_since_midnight)
{
    bsp_display_lock(0);
    clock_at_sync = seconds_since_midnight;
    clock_synced = lv_tick_get();
    bsp_display_unlock();
}

void ui_login_qr(const char *url)
{
    bsp_display_lock(0);
    if (!url) {
        unread_qr = false;
        if (page == P_QR) show(P_SETTINGS);
    } else {
        snprintf(qr_url, sizeof(qr_url), "%s", url);
        news();
        if (page == P_OFF) unread_qr = true;
        else show(P_QR);
    }
    bsp_display_unlock();
}

void ui_wifi_list(const char ssids[][33], const bool *saved, const bool *home_net, int count)
{
    bsp_display_lock(0);
    wifi_count = count > MAX_SCAN ? MAX_SCAN : count;
    for (int i = 0; i < wifi_count; i++) {
        snprintf(wifi_names[i], sizeof(wifi_names[i]), "%s", ssids[i]);
        wifi_saved[i] = saved[i];
        wifi_home[i] = home_net[i];
    }
    scanning = false;
    if (page == P_WIFI) show(P_WIFI);
    bsp_display_unlock();
}

void ui_chats(const char ids[][64], const char titles[][48], const char ages[][8], const bool *current,
              int count, int offset, bool more)
{
    bsp_display_lock(0);
    if (page == P_CHATS && list && offset == chats_loaded) {
        if (!offset) {
            lv_obj_clean(list);
            lv_obj_t *over = lv_obj_get_parent(row(I_LIST, "Sessions", LV_SYMBOL_RIGHT, on_sessions, 0));
            lv_obj_set_style_text_color(lv_obj_get_child(over, 1), AMBER, 0);
            lv_obj_set_style_text_color(lv_obj_get_child(over, 2), AMBER, 0);
            row(I_PLUS, "New chat", "", on_chat_pick, -1);
        }
        for (int i = 0; i < count && offset + i < MAX_CHATS; i++) {
            snprintf(chat_ids[offset + i], sizeof(chat_ids[0]), "%s", ids[i]);
            row(current[i] ? I_CHECK : I_CHAT, titles[i], ages[i], on_chat_pick, offset + i);
        }
        chats_loaded = offset + count > MAX_CHATS ? MAX_CHATS : offset + count;
        chats_more = more && chats_loaded < MAX_CHATS;
        chats_loading = false;
        move_thumb();
    }
    bsp_display_unlock();
}
