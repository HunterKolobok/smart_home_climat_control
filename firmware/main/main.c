#include <stdio.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "driver/gpio.h"
#include "esp_log.h"
#include "esp_rom_sys.h"

#include "nvs_flash.h"
#include "esp_wifi.h"
#include "esp_event.h"
#include "esp_netif.h"

#define WIFI_SSID "MTS_GPON_01A5" 
#define WIFI_PASS "ik4aqE4tBE"

#define DHT_PIN GPIO_NUM_4

static const char *TAG = "SYS_CLIMAT";

static int wait_or_timeout(uint16_t microSeconds, int level) {
    int micros_elapsed = 0;
    while (gpio_get_level(DHT_PIN) == level) {
        if (micros_elapsed > microSeconds) return -1;
        micros_elapsed++;
        esp_rom_delay_us(1);
    }
    return micros_elapsed;
}

void read_dht11_task(void *pvParameters) {
    uint8_t data[5] = {0, 0, 0, 0, 0};

    while (1) {
        gpio_set_direction(DHT_PIN, GPIO_MODE_OUTPUT);
        gpio_set_level(DHT_PIN, 0);
        vTaskDelay(pdMS_TO_TICKS(20));
        
        gpio_set_level(DHT_PIN, 1);
        esp_rom_delay_us(30);
        
        gpio_set_direction(DHT_PIN, GPIO_MODE_INPUT);

        if (wait_or_timeout(100, 0) < 0 || wait_or_timeout(100, 1) < 0) {
            ESP_LOGE(TAG, "Ошибка: Датчик не ответил на стартовый сигнал");
            vTaskDelay(pdMS_TO_TICKS(2000));
            continue;
        }

        bool error = false;
        for (int i = 0; i < 40; i++) {
            if (wait_or_timeout(60, 0) < 0) { error = true; break; }
            
            int duration = wait_or_timeout(80, 1);
            if (duration < 0) { error = true; break; }
            
            data[i / 8] <<= 1;
            if (duration > 40) {
                data[i / 8] |= 1;
            }
        }

        if (!error && ((data[0] + data[1] + data[2] + data[3]) & 0xFF) == data[4]) {
            int humidity = data[0];
            int temperature = data[2];
            ESP_LOGI(TAG, "Климат: Температура = %d°C, Влажность = %d%%", temperature, humidity);
        } else {
            ESP_LOGE(TAG, "Ошибка чтения или несовпадение контрольной суммы");
        }

        vTaskDelay(pdMS_TO_TICKS(3000));
    }
}

static void wifi_event_handler(void* arg, esp_event_base_t event_base,
                                int32_t event_id, void* event_data) 
{
    if (event_base == WIFI_EVENT && event_id == WIFI_EVENT_STA_START) {
        ESP_LOGI(TAG, "Подключение к роутеру...");
        esp_wifi_connect();
    } else if (event_base == WIFI_EVENT && event_id == WIFI_EVENT_STA_DISCONNECTED) {
        ESP_LOGW(TAG, "Соединение потеряно! Переподключение...");
        esp_wifi_connect();
    } else if (event_base == IP_EVENT && event_id == IP_EVENT_STA_GOT_IP) {
        ip_event_got_ip_t* event = (ip_event_got_ip_t*) event_data;
        ESP_LOGI(TAG, "Успешно! Сетевой адрес платы (IP): " IPSTR, IP2STR(&event->ip_info.ip));
    }
}

void wifi_init_sta(void) {
    ESP_ERROR_CHECK(esp_netif_init());
    
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    
    esp_netif_create_default_wifi_sta();

    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&cfg));

    ESP_ERROR_CHECK(esp_event_handler_instance_register(WIFI_EVENT, ESP_EVENT_ANY_ID, &wifi_event_handler, NULL, NULL));
    ESP_ERROR_CHECK(esp_event_handler_instance_register(IP_EVENT, IP_EVENT_STA_GOT_IP, &wifi_event_handler, NULL, NULL));

    wifi_config_t wifi_config = {
        .sta = {
            .ssid = WIFI_SSID,
            .password = WIFI_PASS,
            .threshold.authmode = WIFI_AUTH_WPA2_PSK,
        },
    };

    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
    ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_STA, &wifi_config));
    
    ESP_ERROR_CHECK(esp_wifi_start());
}

void app_main(void) {
    ESP_LOGI(TAG, "Запуск системы контроля климата...");

    esp_err_t ret = nvs_flash_init();
    if (ret == ESP_ERR_NVS_NO_FREE_PAGES || ret == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        ret = nvs_flash_init();
    }
    ESP_ERROR_CHECK(ret);

    wifi_init_sta();

    xTaskCreate(read_dht11_task, "read_dht11_task", 4096, NULL, 5, NULL);
}