#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/event_groups.h"
#include "esp_wifi.h"
#include "esp_event.h"
#include "esp_netif.h"
#include "esp_log.h"
#include "esp_system.h"
#include "nvs_flash.h"
#include "esp_http_client.h"
#include "esp_https_ota.h"
#include "esp_crt_bundle.h"
#include "esp_http_server.h"

// --- Fill these in ---
#define WIFI_SSID    "shree shyam ji 2.5g"
#define WIFI_PASS    "shreeshyam02"
#define FIRMWARE_URL "https://raw.githubusercontent.com/<vipinjangra-sudo>/<ota>/main/build/firmware.bin"

static const char *TAG = "OTA_WEB";

static EventGroupHandle_t wifi_event_group;
#define WIFI_CONNECTED_BIT BIT0

static httpd_handle_t server = NULL;

static httpd_handle_t start_webserver(void);   // forward declaration — used in ota_task on failure

// ---------- WiFi (STA mode: reaches both your phone AND GitHub) ----------
static void wifi_event_handler(void *arg, esp_event_base_t event_base,
                                int32_t event_id, void *event_data)
{
    if (event_base == WIFI_EVENT && event_id == WIFI_EVENT_STA_START) {
        esp_wifi_connect();
    } else if (event_base == WIFI_EVENT && event_id == WIFI_EVENT_STA_DISCONNECTED) {
        ESP_LOGW(TAG, "WiFi disconnected, retrying...");
        esp_wifi_connect();
    } else if (event_base == IP_EVENT && event_id == IP_EVENT_STA_GOT_IP) {
        xEventGroupSetBits(wifi_event_group, WIFI_CONNECTED_BIT);
    }
}

static void wifi_init_sta(void)
{
    wifi_event_group = xEventGroupCreate();

    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    esp_netif_create_default_wifi_sta();

    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&cfg));

    ESP_ERROR_CHECK(esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, &wifi_event_handler, NULL));
    ESP_ERROR_CHECK(esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, &wifi_event_handler, NULL));

    wifi_config_t wifi_config = {
        .sta = {
            .ssid = WIFI_SSID,
            .password = WIFI_PASS,
        },
    };

    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
    ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_STA, &wifi_config));
    ESP_ERROR_CHECK(esp_wifi_start());

    ESP_LOGI(TAG, "Waiting for IP...");
    xEventGroupWaitBits(wifi_event_group, WIFI_CONNECTED_BIT, pdFALSE, pdTRUE, portMAX_DELAY);
    ESP_LOGI(TAG, "Connected. Open this device's IP in a browser on the same WiFi network.");
}

// ---------- OTA ----------
static void ota_task(void *pvParameter)
{
    // Free the heap the web server was holding, BEFORE the TLS handshake needs it.
    if (server) {
        httpd_stop(server);
        server = NULL;
    }

    ESP_LOGI(TAG, "Free heap before OTA: %lu", (unsigned long)esp_get_free_heap_size());
    ESP_LOGI(TAG, "Starting GitHub HTTPS OTA update...");

    esp_http_client_config_t http_config = {
        .url = FIRMWARE_URL,
        .crt_bundle_attach = esp_crt_bundle_attach,   // full hostname/SNI validation stays on
        .keep_alive_enable = true,
    };

    esp_https_ota_config_t ota_config = {
        .http_config = &http_config,
    };

    esp_err_t ret = esp_https_ota(&ota_config);
    if (ret == ESP_OK) {
        ESP_LOGI(TAG, "Update successful! Rebooting...");
        esp_restart();
    } else {
        ESP_LOGE(TAG, "OTA failed: %s", esp_err_to_name(ret));
        server = start_webserver();   // bring the page back so you can retry without a manual reset
    }

    vTaskDelete(NULL);
}

// ---------- Web server ----------
static esp_err_t root_get_handler(httpd_req_t *req)
{
    const char *html =
        "<html><body>"
        "<h1>ESP32 Firmware Update</h1>"
        "<button onclick=\"fetch('/trigger_ota',{method:'POST'})"
        ".then(r=>r.text()).then(t=>document.getElementById('s').innerText=t)\">"
        "Update Firmware</button>"
        "<p id=\"s\"></p>"
        "</body></html>";
    httpd_resp_send(req, html, HTTPD_RESP_USE_STRLEN);
    return ESP_OK;
}

static esp_err_t trigger_ota_handler(httpd_req_t *req)
{
    // Reply first — the server is about to be torn down.
    httpd_resp_send(req, "OTA started, device will reboot shortly.", HTTPD_RESP_USE_STRLEN);

    // Hand off to a separate task: the server must not stop itself
    // from inside its own request-handler context.
    xTaskCreate(&ota_task, "ota_task", 8192, NULL, 5, NULL);

    return ESP_OK;
}

static httpd_handle_t start_webserver(void)
{
    httpd_config_t config = HTTPD_DEFAULT_CONFIG();
    httpd_handle_t srv = NULL;

    if (httpd_start(&srv, &config) == ESP_OK) {
        httpd_uri_t root_uri = { .uri = "/", .method = HTTP_GET, .handler = root_get_handler, .user_ctx = NULL };
        httpd_uri_t ota_uri  = { .uri = "/trigger_ota", .method = HTTP_POST, .handler = trigger_ota_handler, .user_ctx = NULL };
        httpd_register_uri_handler(srv, &root_uri);
        httpd_register_uri_handler(srv, &ota_uri);
    }
    return srv;
}

void app_main(void)
{
    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        err = nvs_flash_init();
    }
    ESP_ERROR_CHECK(err);

    wifi_init_sta();
    server = start_webserver();

    ESP_LOGI(TAG, "System ready. Open the printed IP in a browser and press the button to update.");
}
