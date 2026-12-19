#ifndef FUJINET_AUDIO_MP3_LIBRARY_H
#define FUJINET_AUDIO_MP3_LIBRARY_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

enum { AUDIO_MP3_MAX_FRAMES = 1152 };

typedef struct
{
    int consumed;
    int channels;
    int rate;
    int layer;
    int frames;
} AudioMp3Frame;

size_t audio_mp3_state_bytes(void);
void audio_mp3_init(void *state);
AudioMp3Frame audio_mp3_decode(void *state, const uint8_t *bytes, int size, int16_t *samples);

#ifdef __cplusplus
}
#endif
#endif
