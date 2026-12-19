# Classic Atari audio demonstration

Use a Classic ESP32 FujiNet Atari v1 with PSRAM and GPIO25 connected to SIO AUDIO IN.
The opt-in image uses the debug UART for audio commands and reserves the DAC for the
demo. Its speech-lane command synthesizes a short tone. Run the legacy SAM regression
with the normal image.

## Build both images

Use separate checkouts for normal and demo builds so the generated SDK settings stay
with their images. Select `fujinet-atari-v1` with `./build.sh -y -s fujinet-atari-v1`
and build with `./build.sh -b`. For the demo checkout, set these options in
`sdkconfig.fujinet-atari-v1` before building. If the configuration file does not yet
exist, run a normal build once to generate it.

```ini
CONFIG_DAC_ISR_IRAM_SAFE=y
CONFIG_FN_AUDIO_DAC_DEMO=y
CONFIG_SPIRAM_MALLOC_ALWAYSINTERNAL=4096
CONFIG_SPIRAM_MALLOC_RESERVE_INTERNAL=32768
```

Leave `FN_AUDIO_DAC_DEMO` disabled in the normal image. Verify the demo ELF places the
DAC ISR callback, refill, and EOF observer in IRAM. Check that the normal ELF contains
legacy SAM and omits the demo and continuous audio route symbols. Keep each ELF, binary,
SDK config, and firmware Git revision with the capture. Flash the application with
`./build.sh -u` using the verified partition layout for the board.

## Prepare SD media

Run the fixture generator from the repository root. It requires Python 3, FFmpeg with
the `libmp3lame` encoder, and the cc65 tools `ca65` and `ld65` on your PATH. Choose a
staging directory for the generated files and substitute its path for `audio-fixtures`
if desired.

```sh
python3 tools/atari-audio-fixtures.py audio-fixtures
```

Copy the generated `audio` directory and `TIMEDSIO.ATR` to the root of the SD card.
The output also includes a fixture manifest and SHA-256 checksums. Use `timed441.wav`
for ordinary WAV playback, `timed.mp3` for ordinary MP3 and speech overlays, and
`timed22050.wav` for exclusive timed playback. `timed441s.wav` exercises timed
format rejection. Cold-boot the Atari with `TIMEDSIO.ATR` mounted as D1 to start
the sector verification workload.

The host CTest codec suite creates WAV samples in memory and reads the two committed
MP3 fixtures described in [tests/audio](../tests/audio/). The fixture generator
creates the SD and Atari files for the hardware procedure.

## Run

Connect a serial terminal at the configured debug baud rate and save the transcript.
The normal network configuration applies to the demo image. Associate Wi-Fi for the
connected runs. Finish each playback or send `audio stop` before starting the next one.

| Send | Check |
|---|---|
| `audio tone` | Hear a short tone. Repeat after `audio done` to exercise route reclamation. |
| `audio wav timed441.wav` and `audio mp3 timed.mp3` | Hear each file. While the MP3 plays, send `audio speech` and confirm the overlay plays without interrupting media. Send `audio status` during playback. |
| `audio timed timed22050.wav` | Check the prefill, submitted and presented counts, contiguous reported slots, zero skipped frames, and zero application and route errors. |
| `audio timed timed22050.wav` followed by `audio pause` and `audio resume` | Pause during playback, wait for the route to drain, then resume. Check the logged native position, a new route epoch, and zero unexpected skips. Send `audio speech` while paused and expect Busy. Repeat with a 60-second pause. |
| `audio timed timed441s.wav` | Expect a failed run with no scheduled PCM. Repeat with the matching file to verify recovery. |

Repeat complete ordinary MP3 plays with speech overlays for 30 minutes while a physical
Atari repeatedly verifies sectors on an SD-backed D1. Then repeat the timed pause/resume
cycle for 30 minutes with SD alone and again with the same SD/SIO workload. Use
`TIMEDSIO.ATR` and record the Atari GOOD, ERRORS, and SIO
TICKS counters before and after each run. For the connected disk comparisons, also record
an idle SIO baseline with the same card and video mode. On every timed cycle require a
completed pause/resume, contiguous slots for the resumed span, zero skipped PCM, zero
route and application errors, and advancing error-free disk counters during the SIO
run. Check free internal, DMA, and PSRAM readings after each `audio done` for drift.
Record audible interruptions and output tails with the serial capture. Repeated known
short files exercise reopen and release while a long file exercises sustained delivery.

Repeat stop and replay with missing files, malformed WAV/MP3, and a card read failure.
A cleanup quarantine is a failure to meet the release deadline. Leave the quarantined
route owned until cleanup completes or reset the entire device. Run disk, network, and
P3: speech smoke tests on the normal image. These checks provide digital timing evidence.
Wired analog calibration and TNFS coexistence have separate acceptance gates.
