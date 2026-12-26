// Shared declarations between the screen (ui.c), network (net.c) and sound (audio.c).
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define PABLO_VERSION    "0.5.0"
#define MAX_SAVED_NETS   5
#define MAX_SCAN         24
#define CHAT_PAGE        8      // chats per request; the bridge sends this many
#define MAX_CHATS        64     // and the list stops growing here
#define MAX_SESSIONS     16     // other sessions on the Mac; the bridge sends no more
#define RECORD_SECONDS   20
#define SAMPLE_RATE      16000

typedef enum { PET_SLEEP, PET_IDLE, PET_LISTEN, PET_THINK, PET_ASK, PET_HAPPY, PET_SAD } pet_mood_t;

// ---- settings, kept on the board ----
typedef enum { REPLY_BOTH, REPLY_TEXT, REPLY_VOICE } reply_mode_t;

typedef struct {
    uint8_t volume;       // 0..100
    uint8_t brightness;   // 10..100
    uint8_t replies;      // reply_mode_t
    uint8_t mic;          // 0 = muted
    uint8_t check;        // show what was heard before sending
    uint8_t quiet;        // stop listening when you go quiet
    uint8_t sounds;       // chimes
    uint8_t rest;         // 0: 30 s, 1: 1 min, 2: 5 min, 3: never
    uint8_t colour;       // 0..3
    uint8_t brain;        // 0 haiku, 1 sonnet, 2 opus
    uint8_t mac_time;     // the Mac keeps the clock right; setting it by hand turns this off
    uint8_t alerts;       // say when another session on the Mac stops working
} prefs_t;   // new settings go at the end, so saved ones survive an update

#define PREFS_DEFAULT { .volume = 80, .brightness = 80, .replies = REPLY_BOTH, .mic = 1, .check = 1, \
                        .quiet = 1, .sounds = 1, .rest = 1, .mac_time = 1, .alerts = 1 }

extern prefs_t prefs;

// ---- another session on the Mac, as the bridge describes it ----
typedef struct {
    char id[64];
    char name[48];
    char where[24];       // the folder it runs in
    char source[12];      // "Claude" or "T3 Code"
    char state[10];       // "working", "waiting" or "idle"
} session_t;

// ---- ui.c (safe to call from any task) ----
void ui_init(void);
void ui_status(const char *text);                  // the network's name
void ui_reply(const char *text, bool fresh);       // the agent's answer; fresh = just written
void ui_ask(const char *question);                 // the agent is waiting for an answer
void ui_note(pet_mood_t mood, const char *text);   // something Pablo tells you himself
void ui_busy(const char *what);                    // thinking; "" for the usual words
void ui_clear(void);                               // nothing to show
void ui_confirm(const char *transcript);
void ui_speaking(bool speaking);                   // the speaker started or stopped
void ui_login_qr(const char *url);                 // NULL closes it
void ui_tailscale(bool on, const char *detail);
void ui_battery(int percent, bool charging);       // percent -1: unknown
void ui_clock(int seconds_since_midnight);
void ui_wifi_list(const char ssids[][33], const bool *saved, const bool *home, int count);
void ui_chats(const char ids[][64], const char titles[][48], const char ages[][8], const bool *current,
              int count, int offset, bool more);   // one page, starting at offset
void ui_sessions(const session_t *found, int count);
bool ui_session(const char *id, const char *summary);      // false: no longer being looked at
void ui_session_event(const session_t *session);           // it stopped working

// ---- net.c (safe to call from the screen; they only queue work) ----
void net_load_prefs(void);       // before the screen starts
void net_start(void);
void net_save_prefs(void);
void net_send_text(const char *text);
void net_send_voice(int16_t *samples, size_t count);   // takes ownership of samples
void net_replay(void);                                 // say the latest reply again
void net_send_brain(void);                             // tell the bridge which model to use
void net_set_clock(int seconds_since_midnight);        // set the board's clock chip
void net_set_tailscale(bool on);
bool net_tailscale_enabled(void);
void net_scan_wifi(void);
void net_join_wifi(const char *ssid, const char *password);
void net_toggle_home(const char *ssid);
void net_forget_wifi(const char *ssid);
void net_load_chats(int offset);
void net_select_thread(const char *id);                // "" starts a new chat
void net_load_sessions(void);
void net_open_session(const char *id);                 // fetch its summary
void net_speak_session(const char *id);

// ---- audio.c ----
void audio_init(void);
// Begin recording; stops any speech. hands_free: started by a tap, so chime, and stop when quiet.
void audio_start(bool hands_free);
void audio_stop(bool send);  // send == false throws the recording away
void audio_hush(void);       // stop speaking
void audio_chime(void);      // a short sound at the current volume
unsigned audio_turn(void);   // changes whenever the user talks or hushes
void audio_play(int16_t *samples, size_t count, unsigned turn);   // takes ownership
float audio_level(void);     // how loud it is right now, 0..1
