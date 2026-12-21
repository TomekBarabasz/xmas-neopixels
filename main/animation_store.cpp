#include <string.h>
#include "esp_log.h"
#include "nvs.h"
#include "esp_event.h"
#include <neopixel_app.h>
#include "animation_store.h"

namespace AnimationStore
{
static const char* TAG = "anim-store";
static const char* NVS_NAMESPACE = "neopixels";
static const char* NVS_KEY = "start_cmd";
static const char* NVS_KEY_MAX_CURRENT = "max_ma";
static constexpr size_t HEADER_SIZE = 5;

bool is_start_command(const uint8_t* data, size_t size)
{
    if (size < HEADER_SIZE || size > MAX_COMMAND_SIZE) return false;
    if (data[0] != NeopixelApp::CmdStartAnimation) return false;
    const size_t params_size = data[3] | (data[4] << 8);
    return params_size == size - HEADER_SIZE;
}

size_t load(uint8_t* data, size_t capacity)
{
    nvs_handle_t nvs;
    if (nvs_open(NVS_NAMESPACE, NVS_READONLY, &nvs) != ESP_OK) return 0;   // nothing stored yet
    size_t size = capacity;
    const esp_err_t err = nvs_get_blob(nvs, NVS_KEY, data, &size);
    nvs_close(nvs);
    if (err != ESP_OK || !is_start_command(data, size)) return 0;
    return size;
}

bool is_max_current_command(const uint8_t* data, size_t size)
{
    return size == 3 && data[0] == NeopixelApp::CmdSetMaxCurrent;
}

bool load_max_current(uint16_t* max_mA)
{
    nvs_handle_t nvs;
    if (nvs_open(NVS_NAMESPACE, NVS_READONLY, &nvs) != ESP_OK) return false;
    const esp_err_t err = nvs_get_u16(nvs, NVS_KEY_MAX_CURRENT, max_mA);
    nvs_close(nvs);
    return err == ESP_OK;
}

void save_max_current(const uint8_t* data, size_t size)
{
    if (!is_max_current_command(data, size)) return;
    const uint16_t max_mA = data[1] | (data[2] << 8);
    uint16_t stored;
    if (load_max_current(&stored) && stored == max_mA) return;

    nvs_handle_t nvs;
    esp_err_t err = nvs_open(NVS_NAMESPACE, NVS_READWRITE, &nvs);
    if (err == ESP_OK) {
        err = nvs_set_u16(nvs, NVS_KEY_MAX_CURRENT, max_mA);
        if (err == ESP_OK) err = nvs_commit(nvs);
        nvs_close(nvs);
    }
    if (err == ESP_OK) {
        ESP_LOGI(TAG, "max current %d mA stored", max_mA);
    } else {
        ESP_LOGE(TAG, "storing the max current failed: %s", esp_err_to_name(err));
    }
}

void save(const uint8_t* data, size_t size)
{
    if (!is_start_command(data, size)) return;

    uint8_t stored[MAX_COMMAND_SIZE];
    if (load(stored, sizeof(stored)) == size && memcmp(stored, data, size) == 0) return;

    nvs_handle_t nvs;
    esp_err_t err = nvs_open(NVS_NAMESPACE, NVS_READWRITE, &nvs);
    if (err == ESP_OK) {
        err = nvs_set_blob(nvs, NVS_KEY, data, size);
        if (err == ESP_OK) err = nvs_commit(nvs);
        nvs_close(nvs);
    }
    if (err == ESP_OK) {
        ESP_LOGI(TAG, "animation %d stored as the startup animation", data[1] | (data[2] << 8));
    } else {
        ESP_LOGE(TAG, "storing the startup animation failed: %s", esp_err_to_name(err));
    }
}
}
