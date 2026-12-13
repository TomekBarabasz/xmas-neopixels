/* Firmware update over WiFi.

   A tiny TCP server (port 1235). Protocol, everything little endian:
     client -> "XOTA" (4 bytes) | image size (uint32)
     server -> "READY\n"                     (or "ERR <reason>\n")
     client -> <image size> bytes of build/xmas-neopixels.bin
     server -> "OK\n" and restarts into the new firmware (or "ERR <reason>\n")
   Use python/ota-flash.py to send an image.

   With CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE the new firmware has to prove that it works:
   it is marked valid only when WiFi is up and this server is listening again (so another
   update is possible). If it crashes before that, the bootloader returns to the old one. */
#include <string.h>
#include <errno.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_system.h"
#include "esp_event.h"
#include "esp_log.h"
#include "esp_ota_ops.h"
#include "esp_partition.h"
#include "lwip/err.h"
#include "lwip/sockets.h"
#include "lwip/sys.h"
#include <neopixel_app.h>

#define OTA_PORT                1235
#define OTA_RECV_TIMEOUT_S      15
#define OTA_BUFFER_SIZE         2048
#define ESP_IMAGE_MAGIC         0xE9

static const char *TAG = "OTA";

static void reply(int sock, const char* text)
{
    send(sock, text, strlen(text), 0);
}
// receives exactly len bytes, false on error / timeout / closed connection
static bool recv_all(int sock, uint8_t* buffer, int len)
{
    while (len > 0)
    {
        const int n = recv(sock, buffer, len, 0);
        if (n <= 0) return false;
        buffer += n;
        len -= n;
    }
    return true;
}
// returns nullptr when the image was written and verified, otherwise the reason of the failure
static const char* receive_image(int sock, uint32_t image_size, uint8_t* buffer, const esp_partition_t* partition)
{
    esp_ota_handle_t handle = 0;
    // sequential writes : flash is erased block by block while the data arrives
    esp_err_t err = esp_ota_begin(partition, OTA_WITH_SEQUENTIAL_WRITES, &handle);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "esp_ota_begin failed: %s", esp_err_to_name(err));
        return "ERR cannot start the update\n";
    }
    reply(sock, "READY\n");

    uint32_t received = 0;
    uint32_t next_log = 0;
    while (received < image_size)
    {
        const uint32_t left = image_size - received;
        const int n = recv(sock, buffer, left < OTA_BUFFER_SIZE ? left : OTA_BUFFER_SIZE, 0);
        if (n <= 0) {
            ESP_LOGE(TAG, "connection lost after %u bytes (errno %d)", (unsigned)received, errno);
            esp_ota_abort(handle);
            return "ERR connection lost or timeout\n";
        }
        if (received == 0 && buffer[0] != ESP_IMAGE_MAGIC) {
            esp_ota_abort(handle);
            return "ERR not an esp32 application image\n";
        }
        err = esp_ota_write(handle, buffer, n);
        if (err != ESP_OK) {
            ESP_LOGE(TAG, "esp_ota_write failed: %s", esp_err_to_name(err));
            esp_ota_abort(handle);
            return "ERR flash write failed\n";
        }
        received += n;
        if (received >= next_log) {
            ESP_LOGI(TAG, "%u / %u bytes", (unsigned)received, (unsigned)image_size);
            next_log += 128 * 1024;
        }
    }
    // checks the image (header, checksum, sha256)
    err = esp_ota_end(handle);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "esp_ota_end failed: %s", esp_err_to_name(err));
        return "ERR image verification failed\n";
    }
    err = esp_ota_set_boot_partition(partition);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "esp_ota_set_boot_partition failed: %s", esp_err_to_name(err));
        return "ERR cannot select the new firmware\n";
    }
    return nullptr;
}
static void handle_client(int sock, esp_event_loop_handle_t neopixel_loop, uint8_t* buffer)
{
    struct timeval timeout = { OTA_RECV_TIMEOUT_S, 0 };
    setsockopt(sock, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout));

    uint8_t header[8];
    if (!recv_all(sock, header, sizeof(header)) || memcmp(header, "XOTA", 4) != 0) {
        reply(sock, "ERR bad header\n");
        return;
    }
    uint32_t image_size;
    memcpy(&image_size, header + 4, sizeof(image_size));

    const esp_partition_t* partition = esp_ota_get_next_update_partition(NULL);
    if (partition == NULL) {
        reply(sock, "ERR no OTA partition - flash the OTA partition table over USB first\n");
        return;
    }
    if (image_size == 0 || image_size > partition->size) {
        reply(sock, "ERR image does not fit into the partition\n");
        return;
    }
    ESP_LOGI(TAG, "receiving %u bytes to partition %s", (unsigned)image_size, partition->label);

    // writing to flash disturbs the timing of the led signal : switch the lamps off first
    const uint8_t stop = NeopixelApp::CmdStopAnimation;
    esp_event_post_to(neopixel_loop, NeopixelApp::NEOPIXEL_EVENTS, 0, &stop, sizeof(stop), pdMS_TO_TICKS(1000));
    vTaskDelay(pdMS_TO_TICKS(300));

    const char* error = receive_image(sock, image_size, buffer, partition);
    if (error != nullptr) {
        reply(sock, error);
        return;
    }
    ESP_LOGI(TAG, "update done, restarting");
    reply(sock, "OK\n");
    shutdown(sock, SHUT_RDWR);
    vTaskDelay(pdMS_TO_TICKS(500));
    close(sock);
    esp_restart();
}
// the firmware started after an update is on probation until this is called
static void confirm_running_firmware()
{
    const esp_partition_t* running = esp_ota_get_running_partition();
    esp_ota_img_states_t state;
    if (running != NULL && esp_ota_get_state_partition(running, &state) == ESP_OK && state == ESP_OTA_IMG_PENDING_VERIFY)
    {
        ESP_LOGI(TAG, "new firmware works, rollback cancelled");
        esp_ota_mark_app_valid_cancel_rollback();
    }
    if (running != NULL) {
        ESP_LOGI(TAG, "running from partition %s", running->label);
    }
}
// start it when the network is up; params = event loop of the neopixel application
extern "C" void ota_server_task(void* params)
{
    auto neopixel_loop = reinterpret_cast<esp_event_loop_handle_t>(params);

    struct sockaddr_in addr = {};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    addr.sin_port = htons(OTA_PORT);

    const int listen_sock = socket(AF_INET, SOCK_STREAM, IPPROTO_IP);
    int opt = 1;
    if (listen_sock >= 0) setsockopt(listen_sock, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));
    if (listen_sock < 0 ||
        bind(listen_sock, (struct sockaddr*)&addr, sizeof(addr)) != 0 ||
        listen(listen_sock, 1) != 0)
    {
        ESP_LOGE(TAG, "cannot open port %d: errno %d", OTA_PORT, errno);
        if (listen_sock >= 0) close(listen_sock);
        vTaskDelete(NULL);
        return;
    }
    ESP_LOGI(TAG, "waiting for firmware updates on port %d", OTA_PORT);
    confirm_running_firmware();

    auto * buffer = new uint8_t[OTA_BUFFER_SIZE];
    for (;;)
    {
        const int sock = accept(listen_sock, NULL, NULL);
        if (sock < 0) {
            ESP_LOGE(TAG, "accept failed: errno %d", errno);
            vTaskDelay(pdMS_TO_TICKS(1000));
            continue;
        }
        handle_client(sock, neopixel_loop, buffer);   // does not return after a successful update
        shutdown(sock, SHUT_RDWR);
        close(sock);
    }
}
