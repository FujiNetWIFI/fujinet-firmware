# lib/audio-dac

Feeds the Classic ESP32 DAC used by Atari boards with GPIO25 wired to SIO AUDIO IN.

## How it fits

The [audio engine](../audio/) feeds an internal ring from its pinned coordinator. The
DAC interrupt refills DMA descriptors with PCM or midpoint samples. Descriptor progress
gives estimated presentation. Guarded timed writes reserve physical slots, including
padding, while consumption and presentation count actual PCM.

## Build

The Classic Atari firmware demo opts in with `CONFIG_FN_AUDIO_DAC_DEMO` and
`CONFIG_DAC_ISR_IRAM_SAFE`. Its dedicated image reserves the DAC for the demo and
uses the debug UART for commands. The host tests use a fake DMA driver. See the
[hardware procedure](../../docs/classic-atari-audio.md) for setup and qualification.

## Notes

The Classic profile has one ordinary media lane and one reserved speech lane. Timed
reservations are exclusive. The timed SD profile uses native 22.05 kHz mono PCM.
