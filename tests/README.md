# tests

Host-side unit tests and policy checks for the FujiNet-PC build. ctest runs them at the end of
`./build.sh -p <TARGET>` and in the Build FujiNet-PC workflow.

## How it fits
- Added by the root `CMakeLists.txt` after `fujinet_pc.cmake`, only when `FUJINET_TARGET` is set.
- doctest comes from [components_pc/doctest/](../components_pc/doctest/); the test file that owns
  `main()` defines `DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN`.

## Build
PC only. `make atari-lwm` (or `./build.sh -p ATARI`) configures, builds and runs `ctest -V`; a
failing test aborts the whole invocation. The firmware workflows compile and never run tests.
The shared audio suites run for every host target. In a configured build, select them with
`ctest -R '^audio_'`. The service suite uses a manual executor and clock. The runtime suite
exercises joinable native workers and deliberately blocked adapters. The codec suite uses
generated WAV data and the [MP3 fixtures](audio/) to exercise playback and seek. The conversion
suite checks rate ratios, channel mapping, starvation and end-of-stream behavior.

## Notes
To add a test, add an executable and an `add_test` to `CMakeLists.txt`, and keep the unit under
test free of hardware and FujiNet globals so it links alone.

`corpus_manifest.txt` records the provenance of the StuffIt sample archives; nothing reads it.
