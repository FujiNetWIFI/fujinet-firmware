#ifndef FUJINET_AUDIO_MIXER_H
#define FUJINET_AUDIO_MIXER_H

#include "AudioTypes.h"

namespace audio::detail
{
class Mixer
{
public:
    class Ramp
    {
    public:
        void reset(Gain gain) noexcept;
        void retarget(Gain gain, uint32_t frames) noexcept;
        void advance(size_t frames) noexcept;
        int32_t scale_at(size_t frames) const noexcept;
        bool at_unity() const noexcept { return _target == Gain::unity && _elapsed == _duration; }

    private:
        int32_t _start = 0;
        int32_t _target = 0;
        uint32_t _duration = 0;
        uint32_t _elapsed = 0;
    };

    void clear(size_t samples) noexcept;
    void add(ConstPcmBuffer input, const Ramp &gain) noexcept;
    void output(PcmBuffer output, const Ramp &master) const noexcept;

private:
    std::array<int32_t, max_block_samples> _sum{};
};
} // namespace audio::detail
#endif
