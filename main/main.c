#include <assert.h>
#include <inttypes.h>
#include <stdbool.h>
#include <stdint.h>

#include "driver/gpio.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "led_strip.h"
#include "sdkconfig.h"

#define REED_GPIO GPIO_NUM_4
#define LED_GPIO GPIO_NUM_8
#define DEBOUNCE_US (50 * 1000LL)
#define LED_ON_US (500 * 1000LL)
#define EVENT_QUEUE_SIZE 32
#define LED_BRIGHTNESS 16
#define LED_RMT_RESOLUTION_HZ (10 * 1000 * 1000)

static const char *TAG = "gas_meter";
static QueueHandle_t events;
static int64_t last_pulse_us = -DEBOUNCE_US;
static volatile uint32_t dropped_events;

#if CONFIG_GAS_LED_WS2812
static led_strip_handle_t led;
#endif

static void set_led(bool on)
{
#if CONFIG_GAS_LED_WS2812
    if (on) {
        ESP_ERROR_CHECK(led_strip_set_pixel(led, 0, 0, LED_BRIGHTNESS, 0));
        ESP_ERROR_CHECK(led_strip_refresh(led));
    } else {
        ESP_ERROR_CHECK(led_strip_clear(led));
    }
#else
    ESP_ERROR_CHECK(gpio_set_level(LED_GPIO, on ? 0 : 1));
#endif
}

static void init_led(void)
{
#if CONFIG_GAS_LED_WS2812
    const led_strip_config_t strip_config = {
        .strip_gpio_num = LED_GPIO,
        .max_leds = 1,
    };
    const led_strip_rmt_config_t rmt_config = {
        .resolution_hz = LED_RMT_RESOLUTION_HZ,
    };
    ESP_ERROR_CHECK(led_strip_new_rmt_device(&strip_config, &rmt_config, &led));
    ESP_LOGI(TAG, "LED: WS2812 on GPIO%d, startup green", LED_GPIO);
#else
    ESP_ERROR_CHECK(gpio_reset_pin(LED_GPIO));
    ESP_ERROR_CHECK(gpio_set_direction(LED_GPIO, GPIO_MODE_OUTPUT));
    ESP_LOGI(TAG, "LED: active-low GPIO%d, startup on", LED_GPIO);
#endif
    set_led(true);
}

static void reed_isr(void *arg)
{
    const int64_t now = esp_timer_get_time();
    if (now - last_pulse_us < DEBOUNCE_US) {
        return;
    }
    last_pulse_us = now;
    BaseType_t woken = pdFALSE;
    if (xQueueSendFromISR(events, &now, &woken) != pdTRUE) {
        dropped_events++;
    }
    if (woken) {
        portYIELD_FROM_ISR();
    }
}

void app_main(void)
{
    events = xQueueCreate(EVENT_QUEUE_SIZE, sizeof(int64_t));
    assert(events != NULL);

    init_led();
    int64_t led_deadline = esp_timer_get_time() + LED_ON_US;

    const gpio_config_t reed_config = {
        .pin_bit_mask = 1ULL << REED_GPIO,
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_NEGEDGE,
    };
    ESP_ERROR_CHECK(gpio_config(&reed_config));
    ESP_ERROR_CHECK(gpio_install_isr_service(0));
    ESP_ERROR_CHECK(gpio_isr_handler_add(REED_GPIO, reed_isr, NULL));
    ESP_LOGI(TAG, "Reed: GPIO%d pull-up, initial level=%d (0=closed)",
             REED_GPIO, gpio_get_level(REED_GPIO));
    ESP_LOGI(TAG, "Waiting for falling edges; debounce=50 ms");

    uint32_t count = 0;
    uint32_t reported_drops = 0;
    for (;;) {
        int64_t now = esp_timer_get_time();
        if (led_deadline && now >= led_deadline) {
            set_led(false);
            led_deadline = 0;
        }
        TickType_t wait = portMAX_DELAY;
        if (led_deadline) {
            const int64_t remaining_ms = (led_deadline - now + 999) / 1000;
            wait = pdMS_TO_TICKS(remaining_ms);
            if (wait == 0) {
                wait = 1;
            }
        }
        int64_t pulse_us;
        if (xQueueReceive(events, &pulse_us, wait) == pdTRUE) {
            ESP_LOGI(TAG, "Pulse #%" PRIu32 ", uptime=%" PRId64 " ms", ++count, pulse_us / 1000);
            set_led(true);
            led_deadline = esp_timer_get_time() + LED_ON_US;
        }
        if (dropped_events != reported_drops) {
            reported_drops = dropped_events;
            ESP_LOGW(TAG, "Event queue overflow: dropped=%" PRIu32, reported_drops);
        }
    }
}
