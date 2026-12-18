# lib/audio

Runs bounded PCM playback jobs on a shared output route.

## How it fits

Platform assembly owns the domain, its adapter tables, and the route coordinator. Each
client has one replaceable session. Media and speech have separate budgets. The engine
performs source I/O and decoding on workers, then borrows ready PCM for bounded mixes on
the coordinator. Source factories and their contexts live until the domain is destroyed.

Close the service facade before destroying the domain. The facade waits for calls already
using it. Assembly must also keep the facade alive for its callers and stop the coordinator
after worker and sink cleanup. A retirement timeout retains resources until the worker hands
them back.

A timed reservation controls admission independently of physical sink activity. The sink
reports which timed formats and presentation evidence it supports. Output completion and
worker release are separate from presentation. Clients that need an audible boundary must
check the sink's presentation quality and the session fence.

## Build

FujiNet-PC CTest links the engine with native and controlled host runtimes. Firmware links
the native runtime for the opt-in [Classic Atari DAC demo](../audio-dac/).

## Notes

ESP allocates PCM FIFOs, bulk domain control, and the MP3 workspace in PSRAM. Worker
stacks, RTOS synchronization, and hot MP3 synthesis scratch stay in internal RAM. Board
assembly supplies the resource budgets and worker placement.
