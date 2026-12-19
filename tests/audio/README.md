# tests/audio

These generated MP3 fixtures exercise native sample rates, channel separation, and bounded streaming decode.

## How it fits

The stereo fixture has an ID3v2 header and different tones in its two channels. The mono fixture
starts with an MPEG frame. The codec tests derive clipped frames and transport faults from these
inputs at runtime.

## Build

CTest reads the committed fixtures directly. Regenerate them from the repository root with FFmpeg
and libmp3lame when needed.

```sh
ffmpeg -f lavfi -i 'aevalsrc=0.20*sin(2*PI*440*t)|0.10*sin(2*PI*997*t):s=22050:d=0.12' \
    -c:a libmp3lame -b:a 48k -write_xing 0 -metadata title=FujiNet-fixture \
    tests/audio/stereo-22050.mp3
ffmpeg -f lavfi -i 'sine=frequency=440:sample_rate=44100:duration=0.12' \
    -c:a libmp3lame -b:a 64k -write_xing 0 -id3v2_version 0 tests/audio/mono-44100.mp3
```
