#ifndef _FLUX_MEDIA_
#define _FLUX_MEDIA_

#include <array>
#include <cstdint>

#include "DiskMedia.h"
#include "PSRAMMemoryResource.h"

constexpr uint8_t FLUX_MAX_TRACKS = 160;
constexpr uint8_t FLUX_MAX_SIDES = 2;

// A track's bits as recorded; tracks needn't be byte-aligned, so bitCount is
// the real length.
struct FluxTrack
{
    uint8_t *bits = nullptr;
    uint32_t byteCount = 0;
    uint32_t bitCount = 0;
};

// A disk presented as the bits of each track, numbered as the format numbers
// them. Every track is loaded at attach, because the head steps in an
// interrupt, which can neither read a file nor allocate. For the same reason
// track() and bitTiming() aren't virtual.
class FluxMedia : public DiskMedia
{
public:
    FluxMedia(const std::string &path, fnFile *handle) : DiskMedia(path, handle) {}
    ~FluxMedia() override;

    uint8_t sideCount() const override { return _sides; }
    uint16_t cylinderCount() const override { return _cylinders; }

    // nullptr where nothing is recorded. Numbers sharing a track share the pointer.
    const FluxTrack *track(uint8_t trackNumber, uint8_t side) const
    {
        if (trackNumber >= FLUX_MAX_TRACKS || side >= FLUX_MAX_SIDES
            || _trackMap[side][trackNumber] == NO_TRACK)
            return nullptr;
        const FluxTrack &found = _tracks[_trackMap[side][trackNumber]];
        return found.bits != nullptr ? &found : nullptr;
    }

    // The time each bit takes, in units of 125 ns.
    uint8_t bitTiming() const { return _bitTiming; }

    // bitCount bits the computer wrote on trackNumber and side, starting startBit
    // bits into the track. Formats that can't store a write keep this refusal.
    virtual error_is_true writeBits(uint8_t /*trackNumber*/, uint8_t /*side*/,
                                    uint32_t /*startBit*/, const uint8_t * /*bits*/,
                                    uint32_t /*bitCount*/)
    {
        RETURN_ERROR_AS_TRUE();
    }

protected:
    static constexpr uint8_t NO_TRACK = 0xff;

    using TrackMap = std::array<std::array<uint8_t, FLUX_MAX_TRACKS>, FLUX_MAX_SIDES>;

    // Which entry of _tracks each track number reads, on each side.
    TrackMap _trackMap = blankTrackMap();
    std::array<FluxTrack, FLUX_MAX_TRACKS> _tracks = {};
    uint16_t _cylinders = 0;
    uint8_t _sides = 1;
    uint8_t _bitTiming = 32; // 4 us, the 5.25" disk's nominal rate

    // Gives _tracks[index] byteCount zeroed bytes.
    error_is_true allocateTrack(uint8_t index, uint32_t byteCount);

private:
    PSRAMMemoryResource _psram;

    static constexpr TrackMap blankTrackMap()
    {
        TrackMap map = {};
        for (auto &side : map)
            side.fill(NO_TRACK);
        return map;
    }
};

#endif // _FLUX_MEDIA_
