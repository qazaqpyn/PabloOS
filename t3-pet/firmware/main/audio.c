// Push-to-talk recording from the board's two microphones (16 kHz mono PCM16).
#include "app.h"
#include "bsp_board_extra.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#define BLOCK_FRAMES 320   // 20 ms

static const char *TAG = "audio";
static TaskHandle_t task;
static volatile bool holding, wanted;
static bool ready;
static volatile float level;

static void record(void)
{
    const size_t max = SAMPLE_RATE * RECORD_SECONDS;
    int16_t *mono = heap_caps_malloc(max * sizeof(int16_t), MALLOC_CAP_SPIRAM);
    int16_t stereo[BLOCK_FRAMES * BSP_AUDIO_VOICE_CHANNELS];
    size_t count = 0;

    if (!mono || !ready ||
        bsp_extra_audio_session_acquire(BSP_EXTRA_AUDIO_OWNER_RECORDER) != ESP_OK) {
        free(mono);
        ui_chat(PET_SAD, "The microphone is not available.");
        return;
    }
    if (bsp_audio_voice_open(SAMPLE_RATE, true) == ESP_OK) {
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
            // Average loudness of these 20 ms; 3000 is taken as "speaking up".
            float loud = frames ? (float)(sum / (int)frames) / 3000 : 0;
            level = loud > 1 ? 1 : loud;
        }
        bsp_audio_voice_close();
        level = 0;
    } else {
        ESP_LOGE(TAG, "Could not open the microphones");
    }
    bsp_extra_audio_session_release(BSP_EXTRA_AUDIO_OWNER_RECORDER);

    if (wanted && count >= SAMPLE_RATE / 2) {
        ui_chat(PET_THINK, "Turning your voice into text...");
        net_send_voice(mono, count);
    } else {
        free(mono);
        ui_chat(PET_IDLE, wanted ? "Hold the button while you talk." : "Cancelled.");
    }
}

static void audio_task(void *arg)
{
    for (;;) {
        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
        record();
    }
}

void audio_init(void)
{
    ready = bsp_extra_codec_init() == ESP_OK;
    if (!ready) ESP_LOGE(TAG, "Audio codec did not start");
    xTaskCreate(audio_task, "audio", 6144, NULL, 6, &task);
}

void audio_start(void)
{
    if (!task) return;
    holding = wanted = true;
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
