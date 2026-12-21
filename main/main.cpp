#include <stdio.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_system.h"
#include "esp_netif.h"
#include "nvs_flash.h"
#include "esp_event.h"
#include <neopixel_app.h>
#include "animation_store.h"

extern "C" void tcp_server_task(void *pvParameters);

// The animation selected last time is started again, unless the controller restarted
// because of a crash : then the stored animation could be the reason, so the built-in one is used.
static void restore_startup_animation()
{
    switch (esp_reset_reason())
    {
        case ESP_RST_PANIC:
        case ESP_RST_INT_WDT:
        case ESP_RST_TASK_WDT:
        case ESP_RST_WDT:
            return;
        default:
            break;
    }
    static uint8_t command[AnimationStore::MAX_COMMAND_SIZE];
    const size_t size = AnimationStore::load(command, sizeof(command));
    if (size > 0) {
        NeopixelApp::set_startup_command(command, size);
    }
}

extern "C" void app_main(void)
{
    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        err = nvs_flash_init();
    }
    ESP_ERROR_CHECK(err);
    restore_startup_animation();
    uint16_t max_mA;
    if (AnimationStore::load_max_current(&max_mA)) {
        NeopixelApp::set_max_current(max_mA);
    }
    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    auto loop_handle = NeopixelApp::create_event_loop();

    //          function,                   name,       stack, params,priority, [out]handler
    xTaskCreate(tcp_server_task,             "tcp_server", 6144, (void*)loop_handle,  5, NULL);
    xTaskCreate(NeopixelApp::neopixel_main,  "neopixels",  4096, (void*)loop_handle,  5, NULL);
}
