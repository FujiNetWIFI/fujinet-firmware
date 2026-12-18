#include "ClassicDacSink.h"

#include <driver/dac_continuous.h>
#include <esp_attr.h>
#include <esp_heap_caps.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <hal/i2s_hal.h>
#include <algorithm>
#include <new>

#if !CONFIG_IDF_TARGET_ESP32 || !CONFIG_DAC_ISR_IRAM_SAFE
#error Configure the Classic ESP32 audio demo with CONFIG_DAC_ISR_IRAM_SAFE=y
#endif

namespace audio
{
namespace
{
class EspDacDriver final : public ClassicDacDriver
{
public:
    explicit EspDacDriver(int gpio) noexcept : _channel(gpio == 25 ? DAC_CHANNEL_MASK_CH0
                                                                  : DAC_CHANNEL_MASK_CH1) {}
    static void operator delete(void *pointer) noexcept { heap_caps_free(pointer); }

    bool accepts_timed_format(Format native, Format output) const noexcept override
    {
        return native == ClassicDacSink::timed_sd_format && output == native;
    }

    Error start(ClassicDacSink &sink, uint32_t requested, uint32_t &effective) noexcept override
    {
        if (heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA) < 12288 ||
            heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA) < 4096)
            return Error::Allocation;

        dac_continuous_config_t config{};
        config.chan_mask = _channel;
        config.desc_num = ClassicDacSink::descriptors;
        config.buf_size = ClassicDacSink::descriptor_frames * sizeof(uint16_t);
        config.freq_hz = requested;
        config.clk_src = DAC_DIGI_CLK_SRC_PLLD2;
        config.chan_mode = DAC_CHANNEL_MODE_SIMUL;
        const auto result = dac_continuous_new_channels(&config, &_handle);
        if (result != ESP_OK)
        {
            // IDF 5.4 can fail its initial handle allocation after claiming the channel.
            _uncertain_claim = result == ESP_ERR_NO_MEM && !_handle;
            return result == ESP_ERR_NO_MEM ? Error::Allocation : Error::Output;
        }

        dac_event_callbacks_t callbacks{};
        callbacks.on_convert_done = on_eof;
        _sink = &sink;
        _owner = xTaskGetCurrentTaskHandle();
        if (dac_continuous_register_event_callback(_handle, &callbacks, this) != ESP_OK ||
            dac_continuous_enable(_handle) != ESP_OK)
            return Error::Output;
        _enabled = true;
        if (dac_continuous_start_async_writing(_handle) != ESP_OK)
            return Error::Output;

        // IDF 5.4 programs a fractional divider of the 160 MHz PLL, followed by 2 × 16.
        hal_utils_clk_div_t divisor{};
        constexpr uint32_t pll = 160000000;
        constexpr uint32_t factor = 32;
        i2s_hal_calc_mclk_precise_division(pll, requested * factor, &divisor);
        const auto denominator = std::max<uint32_t>(divisor.denominator, 1);
        const auto total = factor * (divisor.integer * denominator + divisor.numerator);
        effective = (uint64_t{pll} * denominator + total / 2) / total;
        return Error::None;
    }

    Error stop() noexcept override
    {
        if (_uncertain_claim)
            return Error::Output;
        if (_enabled)
        {
            if (dac_continuous_disable(_handle) != ESP_OK)
                return Error::Output;
            _enabled = false;
        }
        if (_handle && dac_continuous_del_channels(_handle) != ESP_OK)
            return Error::Output;
        _handle = nullptr;
        _sink = nullptr;
        _owner = nullptr;
        return Error::None;
    }

    bool reboot_required() const noexcept override { return _uncertain_claim; }

private:
    static bool IRAM_ATTR on_eof(dac_continuous_handle_t, const dac_event_data_t *event,
                                void *context)
    {
        auto &driver = *static_cast<EspDacDriver *>(context);
        const auto fault = driver._sink->refill(
            static_cast<uint16_t *>(event->buf), event->buf_size / sizeof(uint16_t),
            static_cast<Tick>(esp_timer_get_time()));
        BaseType_t wake = pdFALSE;
        if (fault != DacFault::None)
            vTaskNotifyGiveFromISR(driver._owner, &wake);
        return wake == pdTRUE;
    }

    dac_channel_mask_t _channel;
    dac_continuous_handle_t _handle = nullptr;
    ClassicDacSink *_sink = nullptr;
    TaskHandle_t _owner = nullptr;
    bool _enabled = false;
    bool _uncertain_claim = false;
};
} // namespace

std::unique_ptr<ClassicDacSink> make_classic_dac_sink(int gpio) noexcept
{
    if (gpio != 25 && gpio != 26)
        return {};
    auto *storage = heap_caps_malloc(sizeof(EspDacDriver), MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    if (!storage)
        return {};
    auto driver = std::unique_ptr<ClassicDacDriver>(new (storage) EspDacDriver(gpio));
    auto *memory = heap_caps_malloc(sizeof(ClassicDacSink), MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    if (!memory)
        return {};
    return std::unique_ptr<ClassicDacSink>(new (memory) ClassicDacSink(std::move(driver)));
}
} // namespace audio
