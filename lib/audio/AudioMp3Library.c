// SAM has its own miniaudio build. Export only the frame decoder bridge.
#define MA_API static
#define MA_NO_DEVICE_IO
#define MA_NO_RUNTIME_LINKING
#define MA_NO_THREADING
#define MA_NO_RESOURCE_MANAGER
#define MA_NO_ENGINE
#define MA_NO_GENERATION
#define MA_NO_ENCODING
#define MA_NO_WAV
#define MA_NO_FLAC

#define MINIAUDIO_IMPLEMENTATION
#include "miniaudio.h"

#include "AudioMp3Library.h"

_Static_assert(AUDIO_MP3_MAX_FRAMES == MA_DR_MP3_MAX_PCM_FRAMES_PER_MP3_FRAME,
               "Bundled MP3 frame capacity changed");
typedef struct {
    ma_dr_mp3dec decoder;
    ma_dr_mp3dec_scratch scratch;
} AudioMp3State;

_Static_assert(_Alignof(AudioMp3State) <= _Alignof(max_align_t),
               "Bundled MP3 state requires extended alignment");

size_t audio_mp3_state_bytes(void)
{
    return sizeof(AudioMp3State);
}

void audio_mp3_init(void *state)
{
    AudioMp3State *mp3 = state;
    memset(&mp3->decoder, 0, sizeof(mp3->decoder));
    ma_dr_mp3dec_init(&mp3->decoder);
}

AudioMp3Frame audio_mp3_decode(void *state, const uint8_t *bytes, int size, int16_t *samples)
{
    ma_dr_mp3dec_frame_info info = {0};
    AudioMp3State *mp3 = state;
    const int frames = ma_dr_mp3dec_decode_frame_with_scratch(
        &mp3->decoder, bytes, size, samples, &info, &mp3->scratch);
    return (AudioMp3Frame){info.frame_bytes, info.channels, info.hz, info.layer, frames};
}
