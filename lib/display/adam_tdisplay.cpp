#include "adam_tdisplay.h"

#ifdef PIN_TFT_BACKLIGHT

#include "adam_tdisplay_logo.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdio>
#include <cstring>

#include "driver/gpio.h"
#include "driver/spi_master.h"
#include "esp_attr.h"
#include "esp_lcd_io_spi.h"
#include "esp_lcd_panel_io.h"
#include "esp_lcd_panel_ops.h"
#include "esp_lcd_panel_vendor.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

#include "debug.h"
#include "fnSystem.h"

namespace
{
constexpr char tag[] = "adam_tdisplay";
constexpr int width = 240;
constexpr int display_height = 135;
constexpr int max_row_height = 22;
constexpr size_t text_capacity = 38;
constexpr size_t disk_name_capacity = text_capacity - 3;
constexpr unsigned disk_count = 4;

constexpr uint16_t header_color = 0x10cb;
constexpr uint16_t status_color = 0x08a7;
constexpr uint16_t disk_color = 0x0863;
constexpr uint16_t alternate_disk_color = 0x10a5;
constexpr uint16_t divider_color = 0x2989;
constexpr uint16_t white = 0xffff;
constexpr uint16_t muted = 0x94d2;
constexpr uint16_t cyan = 0x7f7f;
constexpr uint16_t green = 0x67d3;
constexpr uint16_t amber = 0xfd20;

using Text = std::array<char, text_capacity>;
using DiskName = std::array<char, disk_name_capacity>;
using Glyph = std::array<uint8_t, 7>;

enum class SDState { Starting, Ready, Unavailable };

struct Status
{
    std::array<DiskName, disk_count> disks{};
    SDState sd = SDState::Starting;
    bool bus_ready = false;
};

struct Row
{
    Text text{};
    uint16_t foreground = 0;
    uint16_t activity_color = 0;

    bool operator==(const Row &) const = default;
};

Status status;
portMUX_TYPE status_lock = portMUX_INITIALIZER_UNLOCKED;
std::atomic<uint32_t> bus_activity{0};
std::atomic<uint32_t> disk_activity{0};
DMA_ATTR uint16_t pixels[width * max_row_height];

constexpr Glyph upper[] = {
    {14,17,17,31,17,17,17}, {30,17,17,30,17,17,30}, {14,17,16,16,16,17,14},
    {30,17,17,17,17,17,30}, {31,16,16,30,16,16,31}, {31,16,16,30,16,16,16},
    {14,17,16,23,17,17,14}, {17,17,17,31,17,17,17}, {14,4,4,4,4,4,14},
    {7,2,2,2,18,18,12},    {17,18,20,24,20,18,17}, {16,16,16,16,16,16,31},
    {17,27,21,21,17,17,17}, {17,25,21,19,17,17,17}, {14,17,17,17,17,17,14},
    {30,17,17,30,16,16,16}, {14,17,17,17,21,18,13}, {30,17,17,30,20,18,17},
    {15,16,16,14,1,1,30},  {31,4,4,4,4,4,4},       {17,17,17,17,17,17,14},
    {17,17,17,17,17,10,4}, {17,17,17,21,21,27,17}, {17,17,10,4,10,17,17},
    {17,17,10,4,4,4,4},    {31,1,2,4,8,16,31},
};

constexpr Glyph lower[] = {
    {0,0,14,1,15,17,15},   {16,16,22,25,17,17,30}, {0,0,14,17,16,17,14},
    {1,1,13,19,17,17,15},  {0,0,14,17,31,16,14},   {6,9,8,28,8,8,8},
    {0,0,15,17,15,1,14},   {16,16,22,25,17,17,17}, {4,0,12,4,4,4,14},
    {2,0,6,2,2,18,12},     {16,16,18,20,24,20,18}, {12,4,4,4,4,4,14},
    {0,0,26,21,21,21,21},  {0,0,22,25,17,17,17},   {0,0,14,17,17,17,14},
    {0,0,30,17,30,16,16},  {0,0,15,17,15,1,1},     {0,0,22,25,16,16,16},
    {0,0,15,16,14,1,30},   {8,8,28,8,8,9,6},       {0,0,17,17,17,19,13},
    {0,0,17,17,17,10,4},   {0,0,17,17,21,21,10},   {0,0,17,10,4,10,17},
    {0,0,17,17,15,1,14},   {0,0,31,2,4,8,31},
};

constexpr Glyph numbers[] = {
    {14,17,19,21,25,17,14}, {4,12,4,4,4,4,14},     {14,17,1,2,4,8,31},
    {30,1,1,14,1,1,30},    {2,6,10,18,31,2,2},    {31,16,16,30,1,1,30},
    {14,16,16,30,17,17,14}, {31,1,2,4,8,8,8},      {14,17,17,14,17,17,14},
    {14,17,17,15,1,1,14},
};

Glyph glyph_for(char c)
{
    if (c >= 'A' && c <= 'Z')
        return upper[c - 'A'];
    if (c >= 'a' && c <= 'z')
        return lower[c - 'a'];
    if (c >= '0' && c <= '9')
        return numbers[c - '0'];

    switch (c)
    {
    case ' ': return {};
    case '.': return {0,0,0,0,0,6,6};
    case ',': return {0,0,0,0,0,6,4};
    case ':': return {0,6,6,0,6,6,0};
    case '-': return {0,0,0,31,0,0,0};
    case '_': return {0,0,0,0,0,0,31};
    case '/': return {1,1,2,4,8,16,16};
    case '+': return {0,4,4,31,4,4,0};
    case '(': return {2,4,8,8,8,4,2};
    case ')': return {8,4,2,2,2,4,8};
    case '[': return {14,8,8,8,8,8,14};
    case ']': return {14,2,2,2,2,2,14};
    case '!': return {4,4,4,4,4,0,4};
    case '#': return {10,10,31,10,31,10,10};
    case '&': return {12,18,20,8,21,18,13};
    case '\'': return {4,4,8,0,0,0,0};
    default: return {14,17,1,2,4,0,4};
    }
}

void draw_text(const Text &text, int height, uint16_t color, int left = 8)
{
    constexpr int y_scale = 2;
    constexpr int character_height = 7 * y_scale;
    const int top = (height - character_height) / 2;
    for (char c : text)
    {
        if (c == '\0')
            break;

        const auto letter = glyph_for(c);
        for (unsigned y = 0; y < letter.size(); ++y)
        {
            for (int x = 0; x < 5; ++x)
            {
                if (letter[y] & (0x10 >> x))
                {
                    const size_t first = (top + y * y_scale) * width + left + x;
                    pixels[first] = color;
                    pixels[first + width] = color;
                }
            }
        }
        left += 6;
    }
}

void draw_activity_light(int height, uint16_t color)
{
    constexpr int center_x = width - 10;
    constexpr int radius = 4;
    const int center_y = height / 2;
    for (int y = -radius; y <= radius; ++y)
        for (int x = -radius; x <= radius; ++x)
            if (x * x + y * y <= radius * radius)
                pixels[(center_y + y) * width + center_x + x] = color;
}

class Panel
{
public:
    ~Panel()
    {
        if (panel != nullptr)
            gpio_set_level(PIN_TFT_BACKLIGHT, 0);
        // The driver drains any in-flight DMA before releasing its callback context.
        if (io != nullptr)
            esp_lcd_panel_io_del(io);
        if (panel != nullptr)
            esp_lcd_panel_del(panel);
        if (spi_started)
            spi_bus_free(SPI3_HOST);
    }

    esp_err_t init()
    {
        gpio_config_t backlight{};
        backlight.pin_bit_mask = 1ULL << PIN_TFT_BACKLIGHT;
        backlight.mode = GPIO_MODE_OUTPUT;
        esp_err_t error = gpio_config(&backlight);
        if (error != ESP_OK)
            return error;
        error = gpio_set_level(PIN_TFT_BACKLIGHT, 0);
        if (error != ESP_OK)
            return error;

        spi_bus_config_t spi{};
        spi.mosi_io_num = PIN_TFT_MOSI;
        spi.miso_io_num = -1;
        spi.sclk_io_num = PIN_TFT_SCLK;
        spi.quadwp_io_num = -1;
        spi.quadhd_io_num = -1;
        spi.data4_io_num = -1;
        spi.data5_io_num = -1;
        spi.data6_io_num = -1;
        spi.data7_io_num = -1;
        spi.max_transfer_sz = sizeof(pixels);
        // The ESP32 SD driver uses DMA channel 1, even if the display starts first.
        error = spi_bus_initialize(SPI3_HOST, &spi, SPI_DMA_CH2);
        if (error != ESP_OK)
            return error;
        spi_started = true;

        completed = xSemaphoreCreateBinaryStatic(&completion_storage);
        if (completed == nullptr)
            return ESP_ERR_NO_MEM;
        esp_lcd_panel_io_spi_config_t io_config{};
        io_config.cs_gpio_num = PIN_TFT_CS;
        io_config.dc_gpio_num = PIN_TFT_DC;
        io_config.pclk_hz = 20000000;
        io_config.trans_queue_depth = 1;
        io_config.on_color_trans_done = transfer_done;
        io_config.user_ctx = completed;
        io_config.lcd_cmd_bits = 8;
        io_config.lcd_param_bits = 8;
        error = esp_lcd_new_panel_io_spi(SPI3_HOST, &io_config, &io);
        if (error != ESP_OK)
            return error;

        esp_lcd_panel_dev_config_t panel_config{};
        panel_config.reset_gpio_num = PIN_TFT_RESET;
        panel_config.rgb_ele_order = LCD_RGB_ELEMENT_ORDER_BGR;
        panel_config.data_endian = LCD_RGB_DATA_ENDIAN_LITTLE;
        panel_config.bits_per_pixel = 16;
        error = esp_lcd_new_panel_st7789(io, &panel_config, &panel);
        if (error != ESP_OK)
            return error;
        return configure();
    }

    esp_err_t draw(const Row &row, int top, int height, uint16_t background) const
    {
        std::fill_n(pixels, width * height, background);
        std::fill_n(pixels + width * (height - 1), width, divider_color);
        draw_text(row.text, height, row.foreground);
        if (row.activity_color != 0)
            draw_activity_light(height, row.activity_color);
        return draw_pixels(top, height);
    }

    esp_err_t draw_pixels(int top, int height) const
    {
        const esp_err_t error =
            esp_lcd_panel_draw_bitmap(panel, 0, top, width, top + height, pixels);
        if (error != ESP_OK)
            return error;
        if (xSemaphoreTake(completed, pdMS_TO_TICKS(250)) != pdTRUE)
            return ESP_ERR_TIMEOUT;
        return ESP_OK;
    }

private:
    static bool transfer_done(esp_lcd_panel_io_handle_t, esp_lcd_panel_io_event_data_t *, void *context)
    {
        BaseType_t wake = pdFALSE;
        xSemaphoreGiveFromISR(static_cast<SemaphoreHandle_t>(context), &wake);
        return wake == pdTRUE;
    }

    esp_err_t configure() const
    {
        const esp_err_t reset = esp_lcd_panel_reset(panel);
        if (reset != ESP_OK)
            return reset;
        const esp_err_t init = esp_lcd_panel_init(panel);
        if (init != ESP_OK)
            return init;
        const esp_err_t invert = esp_lcd_panel_invert_color(panel, true);
        if (invert != ESP_OK)
            return invert;
        const esp_err_t swap = esp_lcd_panel_swap_xy(panel, true);
        if (swap != ESP_OK)
            return swap;
        const esp_err_t mirror = esp_lcd_panel_mirror(panel, true, false);
        if (mirror != ESP_OK)
            return mirror;
        // The original T-Display uses the 240 × 135 window at (40, 53) in landscape.
        const esp_err_t gap = esp_lcd_panel_set_gap(panel, 40, 53);
        if (gap != ESP_OK)
            return gap;
        return esp_lcd_panel_disp_on_off(panel, true);
    }

    bool spi_started = false;
    StaticSemaphore_t completion_storage{};
    SemaphoreHandle_t completed = nullptr;
    esp_lcd_panel_io_handle_t io = nullptr;
    esp_lcd_panel_handle_t panel = nullptr;
};

esp_err_t show_splash(const Panel &panel)
{
    namespace logo = adam_tdisplay_logo;
    constexpr int logo_left = (width - logo::width) / 2;
    constexpr int logo_top = 18;
    constexpr int version_top = 101;
    constexpr uint16_t palette[] = {white, 0xde6a, 0xd5e8, 0xfaaa, 0xda47, 0xb9e6};

    for (int top = 0; top < display_height; top += max_row_height)
    {
        const int height = std::min(max_row_height, display_height - top);
        std::fill_n(pixels, width * height, disk_color);
        const int first_logo_row = std::max(0, top - logo_top);
        const int end_logo_row = std::min(logo::height, top + height - logo_top);
        for (int y = first_logo_row; y < end_logo_row; ++y)
        {
            uint16_t *line = pixels + (logo_top + y - top) * width + logo_left;
            for (auto i = logo::row_offsets[y]; i < logo::row_offsets[y + 1]; ++i)
            {
                const auto &run = logo::runs[i];
                std::fill_n(line + run.x, run.length, palette[run.color]);
            }
        }
        const esp_err_t error = panel.draw_pixels(top, height);
        if (error != ESP_OK)
            return error;
    }

    Text version{};
    std::snprintf(version.data(), version.size(), "%s", fnSystem.get_fujinet_version(true));
    const int version_left = (width - 6 * static_cast<int>(std::strlen(version.data()))) / 2;
    std::fill_n(pixels, width * max_row_height, disk_color);
    draw_text(version, max_row_height, white, version_left);
    const esp_err_t error = panel.draw_pixels(version_top, max_row_height);
    if (error != ESP_OK)
        return error;
    const esp_err_t light = gpio_set_level(PIN_TFT_BACKLIGHT, 1);
    if (light != ESP_OK)
        return light;

    Debug_printf("T-Display splash: FujiNet %s\r\n", version.data());
    vTaskDelay(pdMS_TO_TICKS(1500));
    return ESP_OK;
}

constexpr int row_heights[] = {22, 19, 18, 19, 19, 19, 19};
constexpr uint16_t row_colors[] = {
    header_color, status_color, status_color, disk_color,
    alternate_disk_color, disk_color, alternate_disk_color,
};
using Rows = std::array<Row, std::size(row_heights)>;

Text network_status()
{
    Text result{};
    wifi_ap_record_t ap{};
    if (esp_wifi_sta_get_ap_info(&ap) != ESP_OK)
    {
        std::snprintf(result.data(), result.size(), "OFFLINE");
        return result;
    }

    esp_netif_t *station = esp_netif_get_handle_from_ifkey("WIFI_STA_DEF");
    esp_netif_ip_info_t ip{};
    if (station != nullptr && esp_netif_get_ip_info(station, &ip) == ESP_OK && ip.ip.addr != 0)
        std::snprintf(result.data(), result.size(), IPSTR, IP2STR(&ip.ip));
    else
        std::snprintf(result.data(), result.size(), "GETTING IP");
    return result;
}

Rows make_rows(const Status &snapshot, bool bus_active, bool disk_active, const Text &network)
{
    Rows rows{};
    std::snprintf(rows[0].text.data(), text_capacity, "FujiNet / ADAM            %s",
                  bus_active ? "BUS ACTIVE" : snapshot.bus_ready ? "BUS READY" : "STARTING");
    rows[0].foreground = cyan;
    rows[0].activity_color = disk_active ? amber : divider_color;

    std::snprintf(rows[1].text.data(), text_capacity, "WiFi  %.31s", network.data());
    rows[1].foreground = white;

    const char *sd = "STARTING";
    if (snapshot.sd == SDState::Ready)
        sd = "READY";
    else if (snapshot.sd == SDState::Unavailable)
        sd = "UNAVAILABLE";
    std::snprintf(rows[2].text.data(), text_capacity, "SD    %s", sd);
    rows[2].foreground = muted;

    for (unsigned slot = 0; slot < snapshot.disks.size(); ++slot)
    {
        Row &row = rows[slot + 3];
        const auto &name = snapshot.disks[slot];
        const bool loaded = name[0] != '\0';
        std::snprintf(row.text.data(), text_capacity, "D%u %s", slot + 1, loaded ? name.data() : "EMPTY");
        row.foreground = loaded ? green : muted;
    }
    return rows;
}

esp_err_t render_status(Panel &panel)
{
    Rows shown{};
    Text network{"STARTING"};
    TickType_t last_network_poll = 0;
    TickType_t bus_tick = 0;
    TickType_t disk_tick = 0;
    bool bus_active = false;
    bool disk_active = false;
    bool first_frame = true;
    for (;;)
    {
        Status snapshot;
        portENTER_CRITICAL(&status_lock);
        snapshot = status;
        portEXIT_CRITICAL(&status_lock);

        const TickType_t now = xTaskGetTickCount();
        if (bus_activity.exchange(0, std::memory_order_relaxed) != 0)
        {
            bus_active = true;
            bus_tick = now;
        }
        if (bus_active && now - bus_tick >= pdMS_TO_TICKS(750))
            bus_active = false;

        if (disk_activity.exchange(0, std::memory_order_relaxed) != 0)
        {
            disk_active = true;
            disk_tick = now;
        }
        if (disk_active && now - disk_tick >= pdMS_TO_TICKS(750))
            disk_active = false;
        if (snapshot.bus_ready && (last_network_poll == 0 || now - last_network_poll >= pdMS_TO_TICKS(500)))
        {
            last_network_poll = now;
            network = network_status();
        }

        const auto rows = make_rows(snapshot, bus_active, disk_active, network);
        int top = 0;
        for (size_t i = 0; i < rows.size(); ++i)
        {
            if (!(rows[i] == shown[i]))
            {
                const esp_err_t error = panel.draw(rows[i], top, row_heights[i], row_colors[i]);
                if (error != ESP_OK)
                    return error;
                shown[i] = rows[i];
            }
            top += row_heights[i];
        }

        if (first_frame)
        {
            Debug_println("T-Display status screen ready");
            first_frame = false;
        }
        vTaskDelay(pdMS_TO_TICKS(125));
    }
}

void display_task(void *)
{
    // Delete the FreeRTOS task after C++ resource cleanup has run.
    {
        Panel panel;
        esp_err_t error = panel.init();
        if (error == ESP_OK)
            error = show_splash(panel);
        if (error == ESP_OK)
            error = render_status(panel);
        ESP_LOGW(tag, "Display unavailable (%s)", esp_err_to_name(error));
    }
    vTaskDelete(nullptr);
}
}

namespace adam_tdisplay
{
void start()
{
    if (xTaskCreatePinnedToCore(display_task, "adam_tdisplay", 4096, nullptr, 2, nullptr, 0) != pdPASS)
        ESP_LOGW(tag, "Could not create display task");
}

void set_disk(unsigned slot, const char *filename)
{
    if (slot >= disk_count)
        return;

    DiskName name{};
    if (filename != nullptr)
    {
        const char *slash = std::strrchr(filename, '/');
        const char *base = slash != nullptr ? slash + 1 : filename;
        const size_t length = std::strlen(base);
        if (length < name.size())
            std::memcpy(name.data(), base, length);
        else
            std::snprintf(name.data(), name.size(), "%.22s...%.9s", base, base + length - 9);
    }

    portENTER_CRITICAL(&status_lock);
    status.disks[slot] = name;
    portEXIT_CRITICAL(&status_lock);
}

void set_sd_status(bool mounted)
{
    portENTER_CRITICAL(&status_lock);
    status.sd = mounted ? SDState::Ready : SDState::Unavailable;
    portEXIT_CRITICAL(&status_lock);
}

void set_bus_ready()
{
    portENTER_CRITICAL(&status_lock);
    status.bus_ready = true;
    portEXIT_CRITICAL(&status_lock);
}

void note_bus_activity()
{
    bus_activity.store(1, std::memory_order_relaxed);
}

void note_disk_activity()
{
    disk_activity.store(1, std::memory_order_relaxed);
}
}

#endif
