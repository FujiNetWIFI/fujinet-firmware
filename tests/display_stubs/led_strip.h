// Stands in for Espressif's led_strip component: keeps the colors of the last frame sent.
#ifndef LED_STRIP_H
#define LED_STRIP_H

#include <array>
#include <cstdint>
#include <vector>

typedef int esp_err_t;
#define ESP_OK 0

enum
{
    LED_MODEL_WS2812,
    LED_STRIP_COLOR_COMPONENT_FMT_GRB,
    RMT_CLK_SRC_DEFAULT,
};

struct led_strip_config_t
{
    int strip_gpio_num;
    uint32_t max_leds;
    int led_model;
    int color_component_format;
};

struct led_strip_rmt_config_t
{
    int clk_src;
    uint32_t resolution_hz;
};

typedef std::vector<std::array<uint32_t, 3>> StripFrame;

struct led_strip_t
{
    StripFrame pixels;
};

inline StripFrame sentFrame;

inline const char *esp_err_to_name(esp_err_t) { return "error"; }

inline esp_err_t led_strip_new_rmt_device(const led_strip_config_t *config,
                                          const led_strip_rmt_config_t *, led_strip_t **strip)
{
    *strip = new led_strip_t{StripFrame(config->max_leds)};
    return ESP_OK;
}

inline esp_err_t led_strip_del(led_strip_t *strip)
{
    delete strip;
    return ESP_OK;
}

inline esp_err_t led_strip_set_pixel(led_strip_t *strip, uint32_t index, uint32_t red,
                                     uint32_t green, uint32_t blue)
{
    strip->pixels.at(index) = {red, green, blue};
    return ESP_OK;
}

inline esp_err_t led_strip_refresh(led_strip_t *strip)
{
    sentFrame = strip->pixels;
    return ESP_OK;
}

#endif // LED_STRIP_H
