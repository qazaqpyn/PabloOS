// Wi-Fi, Tailscale and the small HTTP client that talks to the bridge on your Mac.
// One task does all the slow work; the screen only queues commands for it.
#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "app.h"
#include "bsp/board.h"
#include "bsp/esp-bsp.h"
#include "cJSON.h"
#include "driver/i2c_master.h"
#include "esp_event.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/event_groups.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "lwip/netdb.h"
#include "lwip/sockets.h"
#include "microlink.h"
#include "nvs.h"
#include "pet_config.h"   // written by: node bridge/pet-bridge.mjs setup

#define TS_DEVICE_NAME  "pablo"
#define GOT_IP          BIT0
#define LOST            BIT1
#define REPLY_MAX       (16 * 1024)
#define SPEECH_MAX      (SAMPLE_RATE * 2 * 60)   // one minute of sound

static const char *TAG = "net";

typedef enum { CMD_SEND, CMD_VOICE, CMD_TS, CMD_SCAN, CMD_JOIN, CMD_HOME, CMD_FORGET, CMD_CHATS, CMD_SELECT,
               CMD_REPLAY, CMD_BRAIN, CMD_SESSIONS, CMD_SESSION, CMD_SPEAK_SESSION } cmd_kind_t;

typedef struct {
    cmd_kind_t kind;
    char *a, *b;
    int16_t *samples;
    size_t count;
    bool on;
} cmd_t;

typedef struct { char ssid[33]; char pass[65]; bool home; } saved_net_t;
typedef struct { uint8_t count; saved_net_t net[MAX_SAVED_NETS]; } saved_nets_t;

static saved_nets_t nets;
static bool ts_on;
static microlink_t *ml;
static bool ts_stopping;
static QueueHandle_t queue;
static EventGroupHandle_t events;
static volatile bool ip_changed;
static char ssid_now[33];
static char *reply_buf;

static char scan_ssids[MAX_SCAN][33];
static int scan_count;
static char retype_ssid[33];   // a saved network whose password stopped working

static int last_seq = -1;
static bool thinking;
static bool offline_shown;
static bool via_tailscale;
static bool speak_due;   // a new reply is waiting to be read aloud
static char speak_session[64];   // or another session's summary is
static volatile bool prefs_dirty;
prefs_t prefs = PREFS_DEFAULT;

// ---------------------------------------------------------------- settings

static void load_settings(void)
{
    nvs_handle_t h;
    if (nvs_open("pet", NVS_READONLY, &h) != ESP_OK) return;
    size_t size = sizeof(nets);
    if (nvs_get_blob(h, "nets", &nets, &size) != ESP_OK || size != sizeof(nets) ||
        nets.count > MAX_SAVED_NETS) {
        memset(&nets, 0, sizeof(nets));
    }
    uint8_t on = 0;
    nvs_get_u8(h, "ts_on", &on);
    ts_on = on;
    prefs_t saved = PREFS_DEFAULT;    // settings added since they were saved keep their default
    size = sizeof(saved);
    if (nvs_get_blob(h, "prefs", &saved, &size) == ESP_OK) {
        prefs = saved;
    } else {
        uint8_t speak = 1;            // 0.2 and 0.3 only had a speaker on/off
        nvs_get_u8(h, "speak", &speak);
        if (!speak) prefs.replies = REPLY_TEXT;
    }
    nvs_close(h);
}

static void save_settings(void)
{
    nvs_handle_t h;
    if (nvs_open("pet", NVS_READWRITE, &h) != ESP_OK) return;
    nvs_set_blob(h, "nets", &nets, sizeof(nets));
    nvs_set_u8(h, "ts_on", ts_on);
    nvs_set_blob(h, "prefs", &prefs, sizeof(prefs));
    nvs_commit(h);
    nvs_close(h);
}

static saved_net_t *find_saved(const char *ssid)
{
    for (int i = 0; i < nets.count; i++) {
        if (strcmp(nets.net[i].ssid, ssid) == 0) return &nets.net[i];
    }
    return NULL;
}

// ---------------------------------------------------------------- Wi-Fi

static bool wifi_up(void) { return xEventGroupGetBits(events) & GOT_IP; }

static void on_event(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
        xEventGroupClearBits(events, GOT_IP);
        xEventGroupSetBits(events, LOST);
    } else if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        ip_changed = true;
        xEventGroupSetBits(events, GOT_IP);
    }
}

static void wifi_init(void)
{
    events = xEventGroupCreate();
    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    esp_netif_create_default_wifi_sta();
    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&cfg));
    ESP_ERROR_CHECK(esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, on_event, NULL));
    ESP_ERROR_CHECK(esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, on_event, NULL));
    ESP_ERROR_CHECK(esp_wifi_set_storage(WIFI_STORAGE_RAM));
    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
    ESP_ERROR_CHECK(esp_wifi_start());
    esp_wifi_set_ps(WIFI_PS_NONE);
}

static void wifi_drop(void)
{
    if (wifi_up()) {
        xEventGroupClearBits(events, LOST);
        esp_wifi_disconnect();
        xEventGroupWaitBits(events, LOST, pdTRUE, pdTRUE, pdMS_TO_TICKS(2000));
    } else {
        esp_wifi_disconnect();
        vTaskDelay(pdMS_TO_TICKS(100));
    }
    ssid_now[0] = 0;
}

static bool wifi_connect(const char *ssid, const char *pass)
{
    wifi_drop();
    wifi_config_t cfg = {0};
    memcpy(cfg.sta.ssid, ssid, strnlen(ssid, sizeof(cfg.sta.ssid)));
    memcpy(cfg.sta.password, pass, strnlen(pass, sizeof(cfg.sta.password)));
    cfg.sta.scan_method = WIFI_ALL_CHANNEL_SCAN;
    if (esp_wifi_set_config(WIFI_IF_STA, &cfg) != ESP_OK) return false;
    xEventGroupClearBits(events, GOT_IP | LOST);
    if (esp_wifi_connect() != ESP_OK) return false;
    EventBits_t bits = xEventGroupWaitBits(events, GOT_IP | LOST, pdFALSE, pdFALSE, pdMS_TO_TICKS(15000));
    if (!(bits & GOT_IP)) {
        esp_wifi_disconnect();
        return false;
    }
    snprintf(ssid_now, sizeof(ssid_now), "%s", ssid);
    return true;
}

// Scan and remember the visible network names, strongest first.
static void wifi_scan(void)
{
    if (!wifi_up()) wifi_drop();
    scan_count = 0;
    if (esp_wifi_scan_start(NULL, true) != ESP_OK) return;
    uint16_t found = 32;
    wifi_ap_record_t *aps = calloc(found, sizeof(*aps));
    if (aps && esp_wifi_scan_get_ap_records(&found, aps) == ESP_OK) {
        for (int i = 0; i < found && scan_count < MAX_SCAN; i++) {
            const char *name = (const char *)aps[i].ssid;
            bool seen = !name[0];
            for (int k = 0; k < scan_count; k++) seen |= strcmp(scan_ssids[k], name) == 0;
            if (!seen) {
                ESP_LOGI(TAG, "scan: channel %d, %d dBm, %s", aps[i].primary, aps[i].rssi, name);
                snprintf(scan_ssids[scan_count++], 33, "%s", name);
            }
        }
    }
    free(aps);
}

static void show_wifi_list(void)
{
    bool saved[MAX_SCAN], home[MAX_SCAN];
    for (int i = 0; i < scan_count; i++) {
        saved_net_t *s = find_saved(scan_ssids[i]);
        saved[i] = s != NULL && strcmp(s->ssid, retype_ssid) != 0;
        home[i] = s && s->home;
    }
    ui_wifi_list(scan_ssids, saved, home, scan_count);
}

static void wifi_auto_connect(void)
{
    if (nets.count == 0) return;
    wifi_scan();
    for (int i = 0; i < scan_count; i++) {
        saved_net_t *s = find_saved(scan_ssids[i]);
        if (s && wifi_connect(s->ssid, s->pass)) return;
    }
}

static void wifi_join(const char *ssid, const char *pass)
{
    // An empty password on a saved network means "use the stored one".
    saved_net_t *old = find_saved(ssid);
    if (old && !pass[0]) pass = old->pass;
    ui_busy("Joining Wi-Fi...");
    if (!wifi_connect(ssid, pass)) {
        snprintf(retype_ssid, sizeof(retype_ssid), "%s", ssid);
        ui_note(PET_SAD, "Could not join. Tap the network again to retype the password.");
        return;
    }
    retype_ssid[0] = 0;
    if (!old) {
        if (nets.count == MAX_SAVED_NETS) {
            int drop = 0;
            while (drop < MAX_SAVED_NETS - 1 && nets.net[drop].home) drop++;
            memmove(&nets.net[drop], &nets.net[drop + 1], (MAX_SAVED_NETS - 1 - drop) * sizeof(saved_net_t));
            nets.count--;
        }
        old = &nets.net[nets.count++];
        memset(old, 0, sizeof(*old));
        snprintf(old->ssid, sizeof(old->ssid), "%s", ssid);
        old->home = nets.count == 1;   // the first network you add is "home"
    }
    if (pass != old->pass) snprintf(old->pass, sizeof(old->pass), "%s", pass);
    save_settings();
    last_seq = -1;
    ui_note(PET_IDLE, "Wi-Fi connected.");
}

// ---------------------------------------------------------------- Tailscale

static bool ts_ready(void)
{
    return ml && !ts_stopping && microlink_get_state(ml) == ML_STATE_CONNECTED;
}

static void ts_start(void)
{
    microlink_config_t cfg = {
        .auth_key = "",   // no key: the pet shows a QR code to sign in with
        .device_name = TS_DEVICE_NAME,
        .max_peers = 16,
        .priority_peer_ip = microlink_parse_ip(PET_HOST_TAIL),
    };
    ml = microlink_init(&cfg);
    if (ml && microlink_start(ml) != ESP_OK) {
        microlink_destroy(ml);
        ml = NULL;
    }
    if (!ml) ui_tailscale(ts_on, "Could not start");
}

static void ts_stop(void)
{
    ts_stopping = true;
    ui_login_qr(NULL);
    ui_tailscale(false, "Turning off...");
    if (microlink_stop(ml) != ESP_OK) return;   // tried again on the next tick
    microlink_destroy(ml);
    ml = NULL;
    ts_stopping = false;
    ui_tailscale(ts_on, "Off");
}

static void ts_tick(void)
{
    static int shown_state = -1;
    static char shown_url[MICROLINK_AUTH_URL_MAX];

    if (ml && (!ts_on || ts_stopping)) {
        ts_stop();
        shown_state = -1;
        shown_url[0] = 0;
        return;
    }
    if (ts_on && !ml && wifi_up()) ts_start();
    if (!ml) return;

    int state = microlink_get_state(ml);
    if (state == ML_STATE_NEEDS_LOGIN) {
        char url[MICROLINK_AUTH_URL_MAX];
        if (microlink_get_auth_url(ml, url, sizeof(url)) == ESP_OK && strcmp(url, shown_url)) {
            strcpy(shown_url, url);
            ui_login_qr(url);
        }
    }
    if (state == shown_state) return;
    shown_state = state;

    char detail[48];
    switch (state) {
    case ML_STATE_CONNECTED: {
        char ip[16];
        microlink_ip_to_str(microlink_get_vpn_ip(ml), ip);
        snprintf(detail, sizeof(detail), "Connected: %s", ip);
        ui_login_qr(NULL);
        break;
    }
    case ML_STATE_NEEDS_LOGIN: snprintf(detail, sizeof(detail), "Sign in: scan the code"); break;
    case ML_STATE_AUTH_FAILED: snprintf(detail, sizeof(detail), "Sign-in refused"); break;
    case ML_STATE_ERROR:       snprintf(detail, sizeof(detail), "Error, retrying"); break;
    default:                   snprintf(detail, sizeof(detail), "Connecting..."); break;
    }
    ui_tailscale(true, detail);
}

// ---------------------------------------------------------------- HTTP

typedef struct { int fd; microlink_tcp_socket_t *tun; } conn_t;

static int lan_connect(const char *host)
{
    if (!host[0]) return -1;
    char port[8];
    snprintf(port, sizeof(port), "%d", PET_PORT);
    struct addrinfo hints = { .ai_family = AF_INET, .ai_socktype = SOCK_STREAM }, *res = NULL;
    if (getaddrinfo(host, port, &hints, &res) != 0 || !res) return -1;

    int fd = socket(res->ai_family, res->ai_socktype, 0);
    if (fd >= 0) {
        // Connect with a short timeout so a missing Mac does not stall the pet.
        int flags = fcntl(fd, F_GETFL, 0);
        fcntl(fd, F_SETFL, flags | O_NONBLOCK);
        int rc = connect(fd, res->ai_addr, res->ai_addrlen);
        if (rc != 0 && errno == EINPROGRESS) {
            fd_set writable;
            FD_ZERO(&writable);
            FD_SET(fd, &writable);
            struct timeval tv = { .tv_sec = 2 };
            int err = 0;
            socklen_t len = sizeof(err);
            if (select(fd + 1, NULL, &writable, NULL, &tv) == 1 &&
                getsockopt(fd, SOL_SOCKET, SO_ERROR, &err, &len) == 0 && err == 0) {
                rc = 0;
            }
        }
        if (rc != 0) {
            close(fd);
            fd = -1;
        } else {
            fcntl(fd, F_SETFL, flags);
            struct timeval tv = { .tv_sec = 10 };
            setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));
        }
    }
    freeaddrinfo(res);
    return fd;
}

// Home network: the local address. Anywhere else (only if the switch is on): Tailscale.
// The token is never sent to a local address on a network you did not mark as home.
static bool conn_open(conn_t *c)
{
    c->fd = -1;
    c->tun = NULL;
    if (!wifi_up()) return false;

    saved_net_t *s = find_saved(ssid_now);
    if (s && s->home) {
        c->fd = lan_connect(PET_HOST_MDNS);
        if (c->fd < 0) c->fd = lan_connect(PET_HOST_LAN);
        if (c->fd >= 0) {
            via_tailscale = false;
            return true;
        }
    }
    if (ts_on && ts_ready()) {
        c->tun = microlink_tcp_connect(ml, microlink_parse_ip(PET_HOST_TAIL), PET_PORT, 10000);
        if (c->tun) {
            via_tailscale = true;
            return true;
        }
    }
    return false;
}

static bool conn_send(conn_t *c, const void *data, size_t len)
{
    const uint8_t *p = data;
    while (len) {
        size_t n = len < 4096 ? len : 4096;
        if (c->tun) {
            if (microlink_tcp_send(c->tun, p, n) != ESP_OK) return false;
        } else {
            int sent = send(c->fd, p, n, 0);
            if (sent <= 0) return false;
            n = sent;
        }
        p += n;
        len -= n;
    }
    return true;
}

static int conn_recv(conn_t *c, void *buf, size_t len, int timeout_ms)
{
    if (c->tun) return microlink_tcp_recv(c->tun, buf, len, timeout_ms);
    struct timeval tv = { .tv_sec = timeout_ms / 1000, .tv_usec = (timeout_ms % 1000) * 1000 };
    setsockopt(c->fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
    return recv(c->fd, buf, len, 0);
}

static void conn_close(conn_t *c)
{
    if (c->tun) microlink_tcp_close(c->tun);
    else if (c->fd >= 0) close(c->fd);
}

// Returns the HTTP status (0 = could not reach the Mac). *json must be freed by the caller.
static int request(const char *method, const char *path, const char *type,
                   const void *body, size_t len, int timeout_ms, cJSON **json)
{
    *json = NULL;
    conn_t c;
    if (!conn_open(&c)) return 0;

    char head[320];
    int n = snprintf(head, sizeof(head),
                     "%s %s HTTP/1.1\r\nHost: pet\r\nX-Pet-Token: %s\r\n"
                     "Content-Type: %s\r\nContent-Length: %u\r\nConnection: close\r\n\r\n",
                     method, path, PET_TOKEN, type, (unsigned)len);
    int status = 0;
    if (conn_send(&c, head, n) && (!len || conn_send(&c, body, len))) {
        size_t got = 0;
        while (got < REPLY_MAX - 1) {
            int r = conn_recv(&c, reply_buf + got, REPLY_MAX - 1 - got, timeout_ms);
            if (r <= 0) break;   // the bridge closes the connection when done
            got += r;
        }
        reply_buf[got] = 0;
        char *start = strstr(reply_buf, "\r\n\r\n");
        if (start && sscanf(reply_buf, "HTTP/1.1 %d", &status) == 1) {
            *json = cJSON_Parse(start + 4);
            if (!*json) status = 0;
        }
    }
    conn_close(&c);
    return status;
}

static const char *str(const cJSON *json, const char *key)
{
    const char *value = cJSON_GetStringValue(cJSON_GetObjectItem(json, key));
    return value ? value : "";
}

static void show_error(int status, const cJSON *json, pet_mood_t mood)
{
    saved_net_t *s = find_saved(ssid_now);
    const char *text = str(json, "error");
    if (!status && !ts_on && !(s && s->home)) {
        text = "This isn't your home Wi-Fi. Turn on Tailscale in settings.";
    } else if (!status && ts_on && !ts_ready()) {
        text = "Tailscale isn't connected yet.";
    } else if (!status && ts_on && !(s && s->home)) {
        text = "Your Mac doesn't answer on Tailscale. Check the bridge and access rules.";
    } else if (!status) {
        text = "I can't reach your Mac. Is the bridge running?";
    }
    ui_note(mood, text);
}

// ---------------------------------------------------------------- clock

// The board's clock chip keeps the time of day. You set it in Settings, or the Mac does while
// "Mac sets it" is on. Pablo never shows a date, so the date is only a marker: the chip is given
// 2025 when nobody has ever set it.
static volatile int clock_to_set = -1;   // set by hand, waiting to be written
static int64_t clock_asked;

static int rtc_seconds(void)   // since midnight; -1: not set
{
    bsp_sensor_datetime_t t;
    if (bsp_rtc_get_datetime(&t) != ESP_OK || t.year < 2026) return -1;
    return t.hour * 3600 + t.minute * 60 + t.second;
}

static void write_clock(int seconds)
{
    bsp_sensor_datetime_t t = { .year = 2026, .month = 1, .day = 1, .weekday = 4,
                                .hour = seconds / 3600, .minute = seconds / 60 % 60, .second = seconds % 60 };
    if (bsp_rtc_set_datetime(&t) == ESP_OK) ESP_LOGI(TAG, "clock chip set to %02d:%02d", t.hour, t.minute);
}

static void clock_from_mac(int seconds)
{
    if (!prefs.mac_time) return;
    ui_clock(seconds);
    int have = rtc_seconds();
    if (have < 0 || abs(have - seconds) > 2) write_clock(seconds);
}

// ---------------------------------------------------------------- chat

// Show the bridge's state, but only when something changed.
static void apply_state(const cJSON *json)
{
    int seq = (int)cJSON_GetNumberValue(cJSON_GetObjectItem(json, "seq"));
    const char *state = str(json, "state");
    const char *reply = str(json, "reply");
    bool was_thinking = thinking;
    thinking = strcmp(state, "thinking") == 0;
    if (seq == last_seq) return;
    last_seq = seq;
    ESP_LOGI(TAG, "state: %s (%d characters)", state, (int)strlen(reply));

    bool fresh = was_thinking && !thinking;   // we watched it being written
    if (thinking) {
        ui_busy("");
    } else if (strcmp(state, "waiting") == 0) {
        ui_ask(reply);
    } else if (strcmp(state, "error") == 0) {
        ui_note(PET_SAD, reply);
    } else if (reply[0]) {
        ui_reply(reply, fresh);
    } else {
        ui_clear();
    }
    // Only fresh replies are announced and read aloud, not old ones found at start-up.
    if (fresh && reply[0] && strcmp(state, "error") != 0) {
        if (prefs.sounds) audio_chime();
        if (prefs.replies != REPLY_TEXT) speak_due = true;
    }
}

// A session id is safe inside a query once anything unusual is written as %xx.
static void with_id(char *out, size_t size, const char *path, const char *id)
{
    size_t n = snprintf(out, size, "%s", path);
    for (const unsigned char *c = (const unsigned char *)id; *c && n + 4 < size; c++) {
        if (isalnum(*c) || strchr("-_.:", *c)) out[n++] = *c;
        else n += snprintf(out + n, size - n, "%%%02X", *c);
    }
    out[n] = 0;
}

// Fetches the latest reply, or a session's summary, as sound and hands it to the speaker.
static void fetch_speech(const char *path)
{
    unsigned turn = audio_turn();
    ESP_LOGI(TAG, "fetching speech");
    conn_t c;
    if (!conn_open(&c)) {
        ESP_LOGW(TAG, "speech: cannot reach the Mac");
        return;
    }

    char head[400];
    int n = snprintf(head, sizeof(head),
                     "GET %s HTTP/1.1\r\nHost: pet\r\nX-Pet-Token: %s\r\nConnection: close\r\n\r\n",
                     path, PET_TOKEN);
    size_t got = 0, size = 0;
    char *start = NULL;
    uint8_t *sound = NULL;
    if (conn_send(&c, head, n)) {
        // First the headers, which may arrive together with the first of the sound.
        while (!start && got < REPLY_MAX - 1) {
            int r = conn_recv(&c, reply_buf + got, REPLY_MAX - 1 - got, 30000);
            if (r <= 0) break;
            got += r;
            reply_buf[got] = 0;
            start = strstr(reply_buf, "\r\n\r\n");
        }
    }
    int status = 0;
    if (start && sscanf(reply_buf, "HTTP/1.1 %d", &status) == 1 && status == 200) {
        start += 4;
        char *length = strcasestr(reply_buf, "content-length:");
        size = length && length < start ? strtoul(length + 15, NULL, 10) : 0;
        if (size > 1 && size <= SPEECH_MAX) sound = heap_caps_malloc(size, MALLOC_CAP_SPIRAM);
    }
    if (sound) {
        size_t have = got - (start - reply_buf);
        if (have > size) have = size;
        memcpy(sound, start, have);
        while (have < size && turn == audio_turn()) {   // stop if the user starts talking
            int r = conn_recv(&c, sound + have, size - have, 15000);
            if (r <= 0) break;
            have += r;
        }
        ESP_LOGI(TAG, "speech: %u of %u bytes", (unsigned)have, (unsigned)size);
        audio_play((int16_t *)sound, have / 2, turn);
    } else if (status != 404) {
        ESP_LOGW(TAG, "no speech (status %d)", status);
    }
    conn_close(&c);
}

// The bridge counts sessions that stopped working; tell about each new one.
static void check_event(const cJSON *json)
{
    static int seen = -1;   // the count at the last look; -1: not looked yet
    const cJSON *event = cJSON_GetObjectItem(json, "event");
    if (!event) return;
    int n = (int)cJSON_GetNumberValue(cJSON_GetObjectItem(event, "n"));
    if (seen >= 0 && n > seen) {
        session_t s = {0};
        snprintf(s.id, sizeof(s.id), "%s", str(event, "id"));
        snprintf(s.name, sizeof(s.name), "%s", str(event, "name"));
        snprintf(s.state, sizeof(s.state), "%s", str(event, "state"));
        ui_session_event(&s);
    }
    seen = n;
}

static void poll_state(void)
{
    cJSON *json;
    int status = request("GET", "/v1/state", "application/json", NULL, 0, 6000, &json);
    if (status == 200) {
        if (offline_shown) last_seq = -1;
        offline_shown = false;
        const cJSON *clock = cJSON_GetObjectItem(json, "clock");
        if (cJSON_IsNumber(clock)) clock_from_mac(clock->valueint);
        apply_state(json);
        check_event(json);
    } else {
        // Say it again only when the reason changes, such as Tailscale having connected since.
        static int told;
        int why = status ? status : ts_on && !ts_ready() ? -1 : ts_on ? -2 : -3;
        if (!offline_shown || why != told) {
            offline_shown = true;
            told = why;
            thinking = false;
            show_error(status, json, PET_SLEEP);
        }
    }
    cJSON_Delete(json);
}

static void post_json(const char *path, const char *key, const char *value)
{
    cJSON *body = cJSON_CreateObject();
    cJSON_AddStringToObject(body, key, value);
    char *text = cJSON_PrintUnformatted(body);
    cJSON_Delete(body);
    if (!text) return;

    cJSON *json;
    int status = request("POST", path, "application/json", text, strlen(text), 15000, &json);
    if (status == 200) {
        last_seq = -1;
        apply_state(json);
    } else {
        show_error(status, json, PET_SAD);
    }
    cJSON_Delete(json);
    free(text);
}

static void send_voice(const int16_t *samples, size_t count)
{
    cJSON *json;
    int status = request("POST", "/v1/voice", "application/octet-stream",
                         samples, count * sizeof(int16_t), 90000, &json);
    if (status == 200) {
        const char *text = str(json, "text");
        if (!text[0]) ui_note(PET_ASK, "I didn't catch that. Try again.");
        else if (prefs.check) ui_confirm(text);
        else post_json("/v1/chat", "text", text);
    } else {
        show_error(status, json, PET_SAD);
    }
    cJSON_Delete(json);
}

static void load_chats(int offset)
{
    static char ids[CHAT_PAGE][64], titles[CHAT_PAGE][48], ages[CHAT_PAGE][8];
    static bool current[CHAT_PAGE];
    char path[40];
    snprintf(path, sizeof(path), "/v1/threads?offset=%d", offset);
    cJSON *json;
    int status = request("GET", path, "application/json", NULL, 0, 20000, &json);
    if (status != 200) {
        show_error(status, json, PET_SAD);
    } else {
        int n = 0;
        const cJSON *item;
        cJSON_ArrayForEach(item, cJSON_GetObjectItem(json, "threads")) {
            if (n == CHAT_PAGE) break;
            snprintf(ids[n], sizeof(ids[n]), "%s", str(item, "id"));
            snprintf(titles[n], sizeof(titles[n]), "%s", str(item, "title"));
            snprintf(ages[n], sizeof(ages[n]), "%s", str(item, "age"));
            current[n] = cJSON_IsTrue(cJSON_GetObjectItem(item, "current"));
            n++;
        }
        ui_chats(ids, titles, ages, current, n, offset, cJSON_IsTrue(cJSON_GetObjectItem(json, "more")));
    }
    cJSON_Delete(json);
}

static void load_sessions(void)
{
    static session_t found[MAX_SESSIONS];
    cJSON *json;
    int status = request("GET", "/v1/sessions", "application/json", NULL, 0, 10000, &json);
    if (status != 200) {
        show_error(status, json, PET_SAD);
    } else {
        int n = 0;
        const cJSON *item;
        cJSON_ArrayForEach(item, cJSON_GetObjectItem(json, "sessions")) {
            if (n == MAX_SESSIONS) break;
            session_t *s = &found[n++];
            snprintf(s->id, sizeof(s->id), "%s", str(item, "id"));
            snprintf(s->name, sizeof(s->name), "%s", str(item, "name"));
            snprintf(s->where, sizeof(s->where), "%s", str(item, "where"));
            snprintf(s->source, sizeof(s->source), "%s", str(item, "source"));
            snprintf(s->state, sizeof(s->state), "%s", str(item, "state"));
        }
        ui_sessions(found, n);
    }
    cJSON_Delete(json);
}

static void open_session(const char *id)
{
    char path[240];
    with_id(path, sizeof(path), "/v1/session?id=", id);
    cJSON *json;
    int status = request("GET", path, "application/json", NULL, 0, 10000, &json);
    if (status != 200) {
        show_error(status, json, PET_SAD);
    } else {
        const char *summary = str(json, "summary");
        if (ui_session(id, summary[0] ? summary : "No reply yet.") && prefs.replies != REPLY_TEXT) {
            snprintf(speak_session, sizeof(speak_session), "%s", id);
        }
    }
    cJSON_Delete(json);
}

static void forget_wifi(const char *ssid)
{
    saved_net_t *s = find_saved(ssid);
    if (!s) return;
    int at = s - nets.net;
    memmove(s, s + 1, (nets.count - at - 1) * sizeof(saved_net_t));
    nets.count--;
    save_settings();
    if (strcmp(ssid, ssid_now) == 0) wifi_drop();
}

// ---------------------------------------------------------------- battery

// Only reads the fuel gauge (BQ27220); its configuration is left exactly as it is.
static int gauge_word(i2c_master_dev_handle_t gauge, uint8_t reg)
{
    uint8_t word[2];
    if (i2c_master_transmit_receive(gauge, &reg, 1, word, sizeof(word), 100) != ESP_OK) return -1;
    return word[0] | word[1] << 8;
}

// Percent, or -1 with no battery. *charging: current is flowing into it.
static int battery_read(bool *charging, int *milliamps)
{
    *charging = false;
    *milliamps = 0;
    static i2c_master_dev_handle_t gauge;
    if (!gauge) {
        i2c_device_config_t cfg = { .dev_addr_length = I2C_ADDR_BIT_LEN_7, .device_address = 0x55,
                                    .scl_speed_hz = 400000 };
        if (bsp_i2c_init() != ESP_OK ||
            i2c_master_bus_add_device(bsp_i2c_get_handle(), &cfg, &gauge) != ESP_OK) {
            gauge = NULL;
            return -1;
        }
    }
    int status = gauge_word(gauge, 0x0a);                    // bit 3: a battery is connected
    int percent = gauge_word(gauge, 0x2c);
    if (status < 0 || !(status & 8) || percent < 0 || percent > 100) return -1;
    int current = gauge_word(gauge, 0x0c);                   // signed: positive goes in
    if (current >= 0) *milliamps = (int16_t)current;
    *charging = *milliamps > 5;
    return percent;
}

// ---------------------------------------------------------------- task

static void handle(const cmd_t *cmd)
{
    switch (cmd->kind) {
    case CMD_SEND:    post_json("/v1/chat", "text", cmd->a); break;
    case CMD_REPLAY:  speak_due = true; break;
    case CMD_BRAIN: {
        static const char *const BRAINS[] = {"haiku", "sonnet", "opus"};
        post_json("/v1/model", "model", BRAINS[prefs.brain % 3]);
        break;
    }
    case CMD_VOICE:   send_voice(cmd->samples, cmd->count); break;
    case CMD_SELECT:  post_json("/v1/thread", "id", cmd->a); break;
    case CMD_CHATS:   load_chats((int)cmd->count); break;
    case CMD_SESSIONS: load_sessions(); break;
    case CMD_SESSION:  open_session(cmd->a); break;
    case CMD_SPEAK_SESSION: snprintf(speak_session, sizeof(speak_session), "%s", cmd->a); break;
    case CMD_FORGET:  forget_wifi(cmd->a); wifi_scan(); show_wifi_list(); break;
    case CMD_SCAN:    wifi_scan(); show_wifi_list(); break;
    case CMD_JOIN:    wifi_join(cmd->a, cmd->b); break;
    case CMD_HOME: {
        saved_net_t *s = find_saved(cmd->a);
        if (s) {
            s->home = !s->home;
            save_settings();
        }
        show_wifi_list();
        break;
    }
    case CMD_TS:
        ts_on = cmd->on;
        save_settings();
        ui_tailscale(ts_on, ts_on ? "Starting..." : "Off");
        offline_shown = false;
        break;
    }
}

static void show_status(void)
{
    char text[64];
    if (!wifi_up()) snprintf(text, sizeof(text), "No Wi-Fi");
    else if (via_tailscale) snprintf(text, sizeof(text), "Tailscale");
    else snprintf(text, sizeof(text), "%.20s", ssid_now);
    ui_status(text);
}

static void net_task(void *arg)
{
    int64_t next_poll = 0, next_join = 0;
    ui_tailscale(ts_on, ts_on ? "Waiting for Wi-Fi" : "Off");
    if (nets.count == 0) ui_note(PET_ASK, "Hi! Tap the gear, then Wi-Fi, to get me online.");
    int64_t next_battery = 0, save_at = 0;
    int kept = bsp_rtc_init() == ESP_OK ? rtc_seconds() : -1;
    if (kept >= 0) ui_clock(kept);
    ESP_LOGI(TAG, "clock chip: %s", kept >= 0 ? "has the time" : "no time set");

    for (;;) {
        if (prefs_dirty) {            // wait a moment, in case more settings are being tapped
            prefs_dirty = false;
            save_at = esp_timer_get_time() + 1000000LL;
        }
        if (save_at && esp_timer_get_time() >= save_at) {
            save_at = 0;
            save_settings();
        }
        if (clock_to_set >= 0) {      // the time moved on while this waited
            int seconds = clock_to_set + (int)((esp_timer_get_time() - clock_asked) / 1000000);
            clock_to_set = -1;
            write_clock(seconds % 86400);
        }
        if (esp_timer_get_time() >= next_battery) {
            bool charging;
            int milliamps, percent = battery_read(&charging, &milliamps);
            static int logged = -2;
            if (percent * 2 + charging != logged) {
                logged = percent * 2 + charging;
                ESP_LOGI(TAG, "battery: %d%% (-1: none found), %d mA%s", percent, milliamps,
                         charging ? ", charging" : "");
            }
            ui_battery(percent, charging);
            next_battery = esp_timer_get_time() + 3 * 1000000LL;   // soon enough to see a cable go in
        }
        cmd_t cmd;
        if (xQueueReceive(queue, &cmd, pdMS_TO_TICKS(250)) == pdTRUE) {
            handle(&cmd);
            free(cmd.a);
            free(cmd.b);
            free(cmd.samples);
            next_poll = 0;
            continue;
        }
        int64_t now = esp_timer_get_time();
        if (!wifi_up() && nets.count && now >= next_join) {
            wifi_auto_connect();
            next_join = esp_timer_get_time() + 10 * 1000000LL;
        }
        if (ip_changed) {
            ip_changed = false;
            offline_shown = false;
            last_seq = -1;
            if (ml && !ts_stopping) microlink_rebind(ml);
        }
        ts_tick();
        if (speak_due && !thinking) {
            speak_due = false;
            if (wifi_up()) fetch_speech("/v1/speech");
        }
        if (speak_session[0]) {
            char path[240];
            with_id(path, sizeof(path), "/v1/speech?session=", speak_session);
            speak_session[0] = 0;
            if (wifi_up()) fetch_speech(path);
        }
        if (wifi_up() && now >= next_poll) {
            poll_state();
            next_poll = esp_timer_get_time() + (thinking ? 1000000LL : 4000000LL);
        }
        show_status();
    }
}

// ---------------------------------------------------------------- public

static void post(cmd_t cmd)
{
    if (!queue || xQueueSend(queue, &cmd, 0) != pdTRUE) {
        ESP_LOGW(TAG, "Busy, dropped a command");
        free(cmd.a);
        free(cmd.b);
        free(cmd.samples);
    }
}

void net_send_text(const char *text) { post((cmd_t){ .kind = CMD_SEND, .a = strdup(text) }); }
void net_send_voice(int16_t *samples, size_t count) { post((cmd_t){ .kind = CMD_VOICE, .samples = samples, .count = count }); }
void net_set_tailscale(bool on) { post((cmd_t){ .kind = CMD_TS, .on = on }); }
bool net_tailscale_enabled(void) { return ts_on; }
void net_save_prefs(void) { prefs_dirty = true; }
void net_set_clock(int seconds) { clock_asked = esp_timer_get_time(); clock_to_set = seconds; }
void net_replay(void) { post((cmd_t){ .kind = CMD_REPLAY }); }
void net_send_brain(void) { post((cmd_t){ .kind = CMD_BRAIN }); }
void net_forget_wifi(const char *ssid) { post((cmd_t){ .kind = CMD_FORGET, .a = strdup(ssid) }); }
void net_scan_wifi(void) { post((cmd_t){ .kind = CMD_SCAN }); }
void net_join_wifi(const char *ssid, const char *pass) { post((cmd_t){ .kind = CMD_JOIN, .a = strdup(ssid), .b = strdup(pass) }); }
void net_toggle_home(const char *ssid) { post((cmd_t){ .kind = CMD_HOME, .a = strdup(ssid) }); }
void net_load_chats(int offset) { post((cmd_t){ .kind = CMD_CHATS, .count = offset }); }
void net_select_thread(const char *id) { post((cmd_t){ .kind = CMD_SELECT, .a = strdup(id) }); }
void net_load_sessions(void) { post((cmd_t){ .kind = CMD_SESSIONS }); }
void net_open_session(const char *id) { post((cmd_t){ .kind = CMD_SESSION, .a = strdup(id) }); }
void net_speak_session(const char *id) { post((cmd_t){ .kind = CMD_SPEAK_SESSION, .a = strdup(id) }); }

void net_load_prefs(void) { load_settings(); }

void net_start(void)
{
    reply_buf = heap_caps_malloc(REPLY_MAX, MALLOC_CAP_SPIRAM);
    queue = xQueueCreate(6, sizeof(cmd_t));
    wifi_init();
    xTaskCreate(net_task, "net", 12288, NULL, 5, NULL);
}
