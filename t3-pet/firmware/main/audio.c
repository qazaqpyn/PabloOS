// Push-to-talk recording from the two microphones, and speech on the speaker (16 kHz mono PCM16).
// One task does both, so they never use the audio chips at the same time.
#include <math.h>

#include "app.h"
#include "bsp_board_extra.h"
#include "driver/gpio.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#define BLOCK_FRAMES 320   // 20 ms

static const char *TAG = "audio";
static TaskHandle_t task;
static volatile bool holding, wanted, record_pending, hush, hands_free, chime_pending;
static volatile unsigned turn;
static portMUX_TYPE lock = portMUX_INITIALIZER_UNLOCKED;
static int16_t *speech;           // waiting to be played
static size_t speech_count;
static bool ready;
static volatile float level;

// Two soft notes, made on the spot.
static void write_tones(int first, int second)
{
    int16_t stereo[BLOCK_FRAMES * BSP_AUDIO_VOICE_CHANNELS];
    for (int block = 0; block < 6; block++) {
        float step = 2 * (float)M_PI * (block < 3 ? first : second) / SAMPLE_RATE;
        for (int i = 0; i < BLOCK_FRAMES; i++) {
            int at = (block % 3) * BLOCK_FRAMES + i;
            float fade = sinf((float)M_PI * at / (3 * BLOCK_FRAMES));
            stereo[2 * i] = stereo[2 * i + 1] = (int16_t)(5000 * fade * sinf(step * at));
        }
        size_t sent = 0;
        if (bsp_audio_voice_write(stereo, sizeof(stereo), &sent, 500) != ESP_OK) return;
    }
}

static void chime(int first, int second)
{
    if (!ready || bsp_extra_audio_session_acquire(BSP_EXTRA_AUDIO_OWNER_RECORDER) != ESP_OK) return;
    bsp_extra_codec_volume_set(prefs.volume, NULL);
    if (bsp_audio_voice_open(SAMPLE_RATE, false) == ESP_OK) {
        write_tones(first, second);
        vTaskDelay(pdMS_TO_TICKS(120));
        bsp_audio_voice_close();
        gpio_set_level(BSP_AUDIO_PA, 0);
    }
    bsp_extra_audio_session_release(BSP_EXTRA_AUDIO_OWNER_RECORDER);
}

static void record(void)
{
    const size_t max = SAMPLE_RATE * RECORD_SECONDS;
    int16_t *mono = heap_caps_malloc(max * sizeof(int16_t), MALLOC_CAP_SPIRAM);
    int16_t stereo[BLOCK_FRAMES * BSP_AUDIO_VOICE_CHANNELS];
    size_t count = 0;
    bool tapped = hands_free;
    chime_pending = false;           // no late chimes after a recording

    if (tapped && prefs.sounds) chime(880, 1320);   // before the microphone opens
    if (!mono || !ready ||
        bsp_extra_audio_session_acquire(BSP_EXTRA_AUDIO_OWNER_RECORDER) != ESP_OK) {
        free(mono);
        ui_note(PET_SAD, "The microphone is not available.");
        return;
    }
    if (bsp_audio_voice_open(SAMPLE_RATE, true) == ESP_OK) {
        // "Stop when I'm quiet": speech is anything well above the room's own noise.
        int room = 0, loudest = 0, silent = 0, blocks = 0;
        bool spoke = false;
        while (holding && count < max) {
            size_t bytes = 0;
            if (bsp_audio_voice_read(stereo, sizeof(stereo), &bytes, 100) != ESP_OK) break;
            size_t frames = bytes / (sizeof(int16_t) * BSP_AUDIO_VOICE_CHANNELS);
            int sum = 0;
            for (size_t i = 0; i < frames && count < max; i++) {
                int16_t sample = (int16_t)(((int)stereo[2 * i] + stereo[2 * i + 1]) / 2);
                sum += sample < 0 ? -sample : sample;
                mono[count++] = sample;
            }
            int average = frames ? sum / (int)frames : 0;
            // Average loudness of these 20 ms; 3000 is taken as "speaking up".
            float loud = (float)average / 3000;
            level = loud > 1 ? 1 : loud;

            if (++blocks < 3) continue;                     // the first moments can click
            if (!room || average < room) room = average;
            if (average > loudest) loudest = average;
            if (average > room * 3 + 200) {
                spoke = true;
                silent = 0;
            } else {
                silent++;
            }
            // 1.6 s of quiet after speaking, or 7 s without a word.
            if (tapped && prefs.quiet && (spoke ? silent > 80 : blocks > 350)) break;
        }
        bsp_audio_voice_close();
        level = 0;
        ESP_LOGI(TAG, "recorded %u ms, room %d, loudest %d, speech %d", (unsigned)(count / (SAMPLE_RATE / 1000)),
                 room, loudest, spoke);
    } else {
        ESP_LOGE(TAG, "Could not open the microphones");
    }
    bsp_extra_audio_session_release(BSP_EXTRA_AUDIO_OWNER_RECORDER);
    if (!record_pending) holding = false;   // it may have stopped by itself

    if (!wanted) {
        free(mono);           // cancelled, or a press that only meant "back"
        return;
    }
    if (prefs.sounds) chime(1320, 880);
    if (count >= SAMPLE_RATE / 2) {
        ui_busy("Turning your voice into text...");
        net_send_voice(mono, count);
    } else {
        free(mono);
        ui_note(PET_IDLE, "That was too short. Try again.");
    }
}

static void play(const int16_t *samples, size_t count)
{
    if (!ready || bsp_extra_audio_session_acquire(BSP_EXTRA_AUDIO_OWNER_RECORDER) != ESP_OK) return;
    bsp_extra_codec_volume_set(prefs.volume, NULL);
    if (bsp_audio_voice_open(SAMPLE_RATE, false) == ESP_OK) {
        ui_speaking(true);
        int16_t stereo[BLOCK_FRAMES * BSP_AUDIO_VOICE_CHANNELS];
        for (size_t at = 0; at < count && !hush; at += BLOCK_FRAMES) {
            size_t frames = count - at < BLOCK_FRAMES ? count - at : BLOCK_FRAMES, sent = 0;
            int sum = 0;
            for (size_t i = 0; i < frames; i++) {
                int16_t sample = samples[at + i];
                sum += sample < 0 ? -sample : sample;
                stereo[2 * i] = stereo[2 * i + 1] = sample;
            }
            float loud = (float)(sum / (int)frames) / 4000;
            level = loud > 1 ? 1 : loud;
            if (bsp_audio_voice_write(stereo, frames * 4, &sent, 1000) != ESP_OK) break;
        }
        if (!hush) vTaskDelay(pdMS_TO_TICKS(150));   // let the last samples leave the buffers
        level = 0;
        bsp_audio_voice_close();
        gpio_set_level(BSP_AUDIO_PA, 0);             // amplifier off: no hiss while quiet
        ui_speaking(false);
    } else {
        ESP_LOGE(TAG, "Could not open the speaker");
    }
    bsp_extra_audio_session_release(BSP_EXTRA_AUDIO_OWNER_RECORDER);
}

static int16_t *take_speech(size_t *count)
{
    portENTER_CRITICAL(&lock);
    int16_t *samples = speech;
    *count = speech_count;
    speech = NULL;
    portEXIT_CRITICAL(&lock);
    return samples;
}

static void audio_task(void *arg)
{
    for (;;) {
        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
        if (record_pending) {
            record_pending = false;
            record();
        }
        if (chime_pending) {
            chime_pending = false;
            if (!holding) chime(660, 990);
        }
        size_t count;
        int16_t *samples = take_speech(&count);
        if (samples && !holding) play(samples, count);
        free(samples);
    }
}

void audio_init(void)
{
    ready = bsp_extra_codec_init() == ESP_OK;
    if (!ready) ESP_LOGE(TAG, "Audio codec did not start");
    xTaskCreate(audio_task, "audio", 12288, NULL, 6, &task);   // it redraws screens too
}

void audio_start(bool tapped)
{
    if (!task) return;
    audio_hush();
    hands_free = tapped;
    holding = wanted = record_pending = true;
    xTaskNotifyGive(task);
}

void audio_chime(void)
{
    if (!task) return;
    chime_pending = true;
    xTaskNotifyGive(task);
}

float audio_level(void)
{
    return level;
}

void audio_stop(bool send)
{
    wanted = send;
    holding = false;
}

void audio_hush(void)
{
    turn++;
    hush = true;
}

unsigned audio_turn(void)
{
    return turn;
}

void audio_play(int16_t *samples, size_t count, unsigned asked_at)
{
    if (!task || asked_at != turn) {   // the user has moved on since this was asked for
        free(samples);
        return;
    }
    size_t old_count;
    int16_t *old = take_speech(&old_count);
    free(old);
    hush = false;
    portENTER_CRITICAL(&lock);
    speech = samples;
    speech_count = count;
    portEXIT_CRITICAL(&lock);
    xTaskNotifyGive(task);
}
