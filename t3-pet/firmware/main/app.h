// Shared declarations between the screen (ui.c), network (net.c) and mic (audio.c).
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define MAX_SAVED_NETS   5
#define MAX_SCAN         12
#define MAX_THREADS      8
#define RECORD_SECONDS   20
#define SAMPLE_RATE      16000

typedef enum { PET_SLEEP, PET_IDLE, PET_LISTEN, PET_THINK, PET_ASK, PET_HAPPY, PET_SAD } pet_mood_t;

// ---- ui.c (safe to call from any task) ----
void ui_init(void);
void ui_status(const char *text);
void ui_chat(pet_mood_t mood, const char *text);
void ui_mood(pet_mood_t mood);
void ui_confirm(const char *transcript);
void ui_speaking(bool speaking);   // the speaker started or stopped
void ui_login_qr(const char *url);      // NULL closes it
void ui_tailscale(bool on, const char *detail);
void ui_wifi_list(const char ssids[][33], const bool *saved, const bool *home, int count);
void ui_thread_list(const char ids[][64], const char titles[][48], const bool *current, int count);

// ---- net.c (safe to call from the screen; they only queue work) ----
void net_start(void);
void net_send_text(const char *text);
void net_send_voice(int16_t *samples, size_t count);   // takes ownership of samples
void net_set_tailscale(bool on);
bool net_tailscale_enabled(void);
void net_scan_wifi(void);
void net_join_wifi(const char *ssid, const char *password);
void net_toggle_home(const char *ssid);
void net_load_threads(void);
void net_select_thread(const char *id);                // "" starts a new chat
void net_set_speak(bool on);      // read replies aloud? Turning on reads the latest one.
bool net_speak_enabled(void);

// ---- audio.c ----
void audio_init(void);
void audio_start(void);      // begin recording (finger or BOOT button down); stops any speech
void audio_stop(bool send);  // release; send == false throws the recording away
void audio_hush(void);       // stop speaking
unsigned audio_turn(void);   // changes whenever the user talks or hushes
void audio_play(int16_t *samples, size_t count, unsigned turn);   // takes ownership
float audio_level(void);     // how loud it is right now, 0..1
