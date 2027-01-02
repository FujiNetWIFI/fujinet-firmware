# Contributing to FujiNet firmware

FujiNet firmware is one C++20 codebase that builds network-adapter firmware for many retro computers
(Atari, Apple II, Coleco ADAM, CoCo, Commodore IEC, Lynx, RS232 and more) as an ESP32/ESP32-S3
ESP-IDF project driven by PlatformIO, plus a host "FujiNet-PC" binary built with CMake.

This is the working reference for anyone changing the code — new contributors, regulars, and AI
coding assistants alike. The rules apply repo-wide unless a section names a narrower path. Detailed
C++ and code-structure rules live in [`docs/cpp-style.md`](docs/cpp-style.md).

## Before you start

No document can tell you what is currently planned. Work is often staged as a series of topic
branches (`git branch -r` shows things like `heap-02-leaks` through `heap-05-internal-dram`, plus
several `*-bringup` branches), so the area you are about to change may already be in flight.

- Check `git log --oneline -20 -- <paths>` and `git branch -r` before touching an area. If recent
  work or an open branch overlaps, raise it before proceeding rather than duplicating or conflicting.
- For anything beyond a contained fix — a new abstraction, a new device or bus, a change to a shared
  base, a pattern you intend to repeat across platforms — describe the approach and get agreement
  before writing the code. A rejected design costs a reviewer far more than a question does.
- If a maintainer asks you to hold off because another change is coming, stop. Do not rework the
  change to land it sooner.
- Ask on Discord or in the issue if any of this is unclear. That is cheaper than a rewrite.

## Build the firmware (ESP32)

There are two entry points: the `Makefile` for the common cases and `./build.sh` for the full flag
set. The `Makefile` wraps `build.sh`.

```sh
make build        # == ./build.sh -b
make upload       # == ./build.sh -u    (firmware)
make uploadfs     # == ./build.sh -f    (LittleFS/webUI image)
make zip          # == ./build.sh -z
make clean        # == ./build.sh -c
make all          # == ./build.sh -a    (every board)
make pico-de-coco # builds pico/coco separately
make build YES=1  # any target: pass -y, install missing prerequisites without asking
```

Every `build.sh` run regenerates `platformio-generated.ini` by merging
`platformio-ini-files/platformio.common.ini` -> `build-platforms/platformio-<build_board>.ini` ->
`platformio.local.ini`, then calls `pio`.

```sh
./build.sh -y -s fujinet-atari-v1   # once per checkout: writes platformio.local.ini
./build.sh -b                       # build
./build.sh -cb                      # clean + build
./build.sh -cbum                    # clean, build, upload firmware, monitor
./build.sh -S                       # list every supported board name
./build.sh -a                       # build every board; results in build-results.txt
```

- `platformio.local.ini` is git-ignored and absent on a fresh clone. Without it every build exits
  with an error. `-s <board>` overwrites it; pass `-y` to skip the confirmation prompt.
- The active target comes solely from `build_board` in the `[fujinet]` section of
  `platformio.local.ini`, which names `build-platforms/platformio-<build_board>.ini`.
- Flags combine in any order. `-f` is **upload filesystem** (`uploadfs`, the LittleFS/webUI image),
  not "flash". `-u` uploads firmware. `-z` builds a flashable release zip. `-n` disables autoclean.
  After a `data/` change, `-u` alone is not enough; `-f` is required.

## Build and test on the host (FujiNet-PC)

```sh
make coco-lwm             # == ./build.sh -p COCO -g : host debug build
./build.sh -p ATARI       # configure, build, build dist/, then run ctest -V --progress
./build.sh -p ATARI -g    # same, debug build
(cd build/dist && ./run-fujinet)
```

The `%-lwm` pattern rule uppercases the name and adds `-g`, so `make atari-lwm`, `make apple-lwm`,
`make coco-lwm`, `make rs232-lwm`, `make lynx-lwm`, `make adam-lwm` and `make iec-lwm` are the seven host
builds.

This is the fastest real feedback available without hardware and the only path that runs tests.
Valid `-p` targets are exactly `ATARI`, `APPLE`, `COCO`, `RS232`, `LYNX`, `ADAM`, `IEC`; anything else is a
CMake `FATAL_ERROR`. A failing test aborts the whole invocation. Switching targets triggers an
automatic clean. Needs `cmake`, a C++20 compiler, MbedTLS 3.x, and `python_modules.txt`.

## Validate a change before proposing it

CI for the firmware is **build-only**: `autobuild.yml` compiles only the boards in its
`target-platform` matrix (not every board `build.sh -S` lists) and runs no tests, and the ctest
suite runs in `build-fujinet-pc.yml` only because `build.sh -p` invokes it. No
workflow runs a linter or a formatter. So:

1. `make atari-lwm` (or `./build.sh -p ATARI`) — compiles host code and runs every ctest,
   including the three policy checks. Use the target matching the platform you changed.
2. `./build.sh -b` for at least one board of each platform your change touches.
3. `./build.sh -a` if you touched shared code under `lib/` or `src/main.cpp`.
4. `git diff` and re-read the comments in it: each must still be true of the code as changed.
5. `git diff --stat` and confirm every listed file is one you meant to change.

## Tests

- The live suite is `tests/`, doctest-based, wired in only for the PC build. The ctest names are
  the `add_test` entries in `tests/CMakeLists.txt`. Three are Python policy checks
  (`no_build_ifdefs_in_fujidevice`, `no_system_bus_in_media`,
  `no_header_case_clashes`), two build only when
  `FUJINET_TARGET=ATARI` (`sio_dstats_tests`, `nquery_output_mode_tests`), and the StuffIt and
  NDIF sample tests register only when their sample corpus and tools are present.
- Run them with `./build.sh -p ATARI`, or `ctest -V` from `build/` after a PC configure. After
  that configure, `make tests/<name>` builds and runs one.
- To add one, add an `add_executable` + `add_test` pair to `tests/CMakeLists.txt`; keep the unit
  under test free of hardware and FujiNet globals so it links alone, as `fn_time.cpp` does.

## Enforced architecture rules

A `#if`, `#ifdef`, `#ifndef` or `#elif` anywhere under `lib/device/fujiDevice`,
`lib/device/fujiClock`, `lib/device/FujiDiskDrive`, or `lib/device/NDevice` may name only an
allowed macro: `__cplusplus`, an include guard, an entry in `tests/ifdef_check_config.json`, or one
named by a
`// ifdef-check-allow: NAME` comment on that line or the line above. Every other name fails, so a
new macro is no way around it. `tests/check_no_build_ifdefs.py` enforces this as the
`no_build_ifdefs_in_fujidevice` ctest, ignoring comments and string literals. Customize by
overriding a virtual in the per-bus subclass under
`lib/device/<bus>/`, or by a mixin in `lib/device/fujiDevice/`.

`SYSTEM_BUS` may not appear anywhere under `lib/media`; `tests/check_no_system_bus.py` enforces
this as the `no_system_bus_in_media` ctest. A media class receives a file handle and knows nothing
about the bus; the device that mounts it does the talking.

Two headers may not have names that differ only in case, such as `DSI.h` and a
component's `dsi.h`, because macOS and Windows disks ignore case by default and
the compiler can find the wrong one. `tests/check_header_case.py` enforces this
as the `no_header_case_clashes` ctest.

The codebase is actively unifying per-platform code into shared bases: `fujiDevice` (plus its
mixins) and `NDevice` replaced the per-bus Fuji and network devices, and `MediaType` with one
subclass per image format is the same shape in `lib/media`. The ctests above cover only the
directories they name; the rule they enforce applies to every layer (see Design principles), and a
reviewer holds the rest of the tree to it by hand. Extend the shared layer rather than copying an
existing implementation into a new platform, board or format directory.

## Design principles

Reviewers hold changes to the direction below. A change that works but cuts against it will be sent
back, so raise the design first when yours does not fit.

- One implementation, many variants, in every layer. Whatever the layer — bus, device, disk,
  media, file system, network protocol, clock, printer, hardware — behavior common to two or more
  variants belongs in a shared base, and a variant (a platform, a bus, a board on a bus, an image
  format, a protocol) is a subclass that overrides a virtual. Never a branch inside shared code,
  and never a copy. Duplicating an implementation into a new platform directory is the single most
  common rejection; a `#ifdef` on a platform or board macro inside a function is the second.
- This is object-oriented code, so the SOLID principles apply and reviewers name them. The two that
  matter most here: single responsibility (one class, one concern — a mixin or strategy object for
  a second one) and open/closed (a new board, format or protocol is a new subclass; existing code
  is not edited to know about it).
- A board that differs from the others on its bus has two sanctioned mechanisms: a capability the
  pinmap declares and one piece of shared code honors (`FN_USB_EXPECTED_VID`, `PIN_LED_STRIP`), or
  a per-board subclass of the bus's device, selected in the switchboards below. Not a `PINMAP_*`
  test in the device.
- Keep the layers apart: `lib/bus/<bus>/` owns wire protocol and timing, `lib/device/<bus>/` owns
  device behavior, `lib/media/<platform>/` owns image formats. Do not reach across them, and do not
  put protocol details in a device or filesystem knowledge in a bus.
- Go through the existing abstractions — `fnConfig`, `FileSystem`/`fnFS`, `IOChannel`, the
  `network-protocol` adapters, `include/pinmap/` — rather than calling ESP-IDF or touching GPIO
  directly from a device. If an abstraction does not fit, propose extending it; do not bypass it.
- Adding a platform means a new bus/device directory plus a pinmap header, not edits scattered
  through shared files.
- Do not add global state or a new singleton. Hang state off the owning device or bus object.

## Platform conditional compilation

- Platform macros are `BUILD_ADAM`, `BUILD_APPLE`, `BUILD_ATARI`, `BUILD_COCO`,
  `BUILD_IEC`, `BUILD_LYNX`, `BUILD_MAC`, `BUILD_RC2014`, `BUILD_RS232`
  (plus `NEW_TARGET`, the skeleton port). Exactly one is defined per build. They come from
  `build_platform` in `build-platforms/platformio-<board>.ini`, or from `fujinet_pc.cmake`.
- Firmware vs host is `#ifdef ESP_PLATFORM` / `#ifndef ESP_PLATFORM`. There is **no** `FUJINET_PC`
  macro; `FUJINET_TARGET` is a CMake variable, not a preprocessor symbol. Board/hardware variants
  are a separate `PINMAP_*` family, one per header in `include/pinmap/`.
- `lib/bus/bus.h`, `lib/device/device.h` and `lib/device/disk.h` are the `#ifdef BUILD_*`
  switchboards that select the bus, the device set and the disk drive header (`printer.h`,
  `modem.h`, `cassette.h`, `netstream.h`, `siocpm.h` and `lib/media/media.h` do the same for their
  classes), and `src/main.cpp` assembles the platform's devices.
- Those switchboards, `include/pinmap/` and a whole-file guard (`#ifdef BUILD_X` as the first line
  of a file that exists only for that platform) are the only places a `BUILD_*` or `PINMAP_*` macro
  belongs in a preprocessor conditional. Anywhere else under `lib/`, a `#if` on a platform or
  board macro is a defect: it means a variant was branched in instead of subclassed. Do not add
  one, and remove the ones you touch.

## Never hand-edit or commit these

- `platformio-generated.ini` — rewritten on every `build.sh` run; edits are silently destroyed.
- `platformio.ini`, `platformio-ini-files/platformio.common.ini` (DO NOT EDIT banner),
  `managed_components/`, `.pio/`, `build/`, `firmware/`, `dependencies.lock`, `data/BUILD_*/`.

Put personal board settings, extra `build_flags`, monitor port and debug defines in the git-ignored
`platformio.local.ini`. There `+=` appends to an inherited value and plain `=` replaces it; using
`=` on `build_flags` silently drops the shared platform defines.

The sdkconfig trap: `sdkconfig.*` and `include/version.h` are in `.gitignore` but **tracked**, so
the ignore has no effect. PlatformIO/ESP-IDF rewrites `sdkconfig.<env>` on essentially every
firmware build and it shows up dirty in `git status`. Never sweep an incidental `sdkconfig.*` diff
into an unrelated commit; `git checkout --` it. A deliberate sdkconfig change (flash size, PSRAM
mode, socket counts) is normal and correct to commit. Read `git diff --stat` before staging.

Don't commit a ROM you built yourself, or a header generated from one. A ROM built from FujiNet
source is built by CI: either the build here makes it, or the CI of the repo that holds its source
sends it to `pico/roms/` in an automatic pull request. The build makes any header from the ROM, as
`fujicart_rom()` does. A ROM that only its author can build can't be reviewed, fixed or
released by anyone else.

The hand-built ROMs still in `pico/roms/` are to be replaced the same way. Until then, change one
only to fix a bug, and give the source commit and the toolchain version in the pull request.

## Keep the source tree clean

A build must not leave temporary files in a source directory. Scratch files, logs and intermediate
outputs go under the build's own output directory (`.pio/`, `build/`) or the system temp directory. This applies to a new build script or CMake/PlatformIO rule and to any change
to an existing one. Before committing, check `git status` for untracked files and remove any your
work left behind; never commit them or add them to `.gitignore` to hide them.

## Scripts that are broken or obsolete

- `verify-webui.sh`, `verify-webui-progress.sh`, `full-verify.sh` — one-off scripts from an
  already-merged PR. They `git checkout consolidate-webui` and `full-verify.sh` also stashes your
  work. Do not run them; `verify-webui.sh` is additionally broken.
- `fujinet.py` is an empty stub. `.travis.yml`, `platformio-sample.ini` and the README's
  "MAJOR ANNOUNCEMENT" are dead legacy; do not fix them as part of unrelated work.

## Code style

`.clang-format` exists (LLVM base, `IndentWidth: 4`, `ColumnLimit: 95`, `UseTab: Never`, Allman
braces, `SortIncludes: false`, `IncludeBlocks: Preserve`), but nothing enforces it and much of the
tree does not conform.

- Match the surrounding file. Never bulk-reformat, and never reformat lines your change does not
  otherwise touch. Do not reorder or sort includes; the formatter is configured not to.
- `coding-standard.py` checks only trailing whitespace and tabs today (its clang-format path is
  hard-disabled) and no workflow invokes it. `./coding-standard.py --addhook` installs it locally.
- Use `std::string`, not Arduino `String`. Prefix new private members with `_`. Use fixed-width
  types and `__attribute__((packed))` structs for wire formats, never `std::string`.
- Name variables, parameters and members for what they hold, in at least three letters, loop
  indices included (`idx`, not `i`): a one-letter name can't be searched for or replaced. Rename
  an existing short name only on lines your change already touches.
- Keep each acronym in one case in new names, file names, comments and docs: all lower if it
  starts lower (`tnfs_open()`, `httpClient`), all upper if it starts upper (`TNFS`,
  `fnHTTPClient`), never mixed (`Tnfs`, `Http`). Existing names like `fnHttpService` and
  `PeoplesUrlParser` change only in a rename PR.
- Give the values of one parameter (modes, types, command codes) an `enum class`, not a list of
  `#define`s. A lone constant can stay a named `constexpr` or `#define`.

## C++ and code structure

Full rules, with the worked `fujiDevice` example, are in **`docs/cpp-style.md`**. Read it
before writing device-side code or anything non-trivial. The rules broken most often:

- **Never use a bare `bool` for success or failure**, whether returned, stored in a member or local,
  or passed as an argument. Use `success_is_true` or `error_is_true` from `include/global_types.h`,
  whichever the file already uses; return them via `RETURN_SUCCESS_AS_TRUE()`,
  `RETURN_ERROR_IF(expr)` and friends. Test the result only with `.is_success()` or `.is_error()` —
  never against `true`/`false`/`0`/`1` and never by truthiness, since the two types carry opposite
  polarity. A flag a callback sets for its caller to read is the common way this slips in. Do not
  add a comment saying what the result means, such as `// Returns FALSE on error`; the type
  already says it, and the comment encourages treating it as a `bool`.
- **Compare `fujiError_t` against `FUJI_ERROR::NONE`, never `FUJI_ERROR::UNSPECIFIED`.** Use
  `if (err != FUJI_ERROR::NONE)` for failure and `== FUJI_ERROR::NONE` for success. `UNSPECIFIED` is
  a placeholder that is expected to be replaced by a real list of error codes, so any test written
  against it stops detecting failures the day the first new code lands.
- **Use the endian-sized types for anything on the wire**: `u16le_t`, `u24le_t`, `u32le_t`,
  `u16be_t`, `u24be_t`, `u32be_t`, and `u16ne_t`/`u24ne_t`/`u32ne_t` for native (all in
  `include/global_types.h`). Embed them in packed structs and pass the address of one straight to a
  read or write. No bit shifts over `uint8_t` arrays, no `htole*()`/`htobe*()`.
- **One capability per class; dispatch through a table, not a switch.** `Base64Mixin`, `HashMixin`,
  `QRMixin` and `AppKeyMixin` each own one feature and register their own commands. A new feature is
  a new mixin; a new command is one table entry plus one short handler. Vary behavior by overriding
  a virtual, never by branching in shared code.
- **Own every resource and check every allocation**, including on error and teardown paths. Prefer
  `std::unique_ptr` or a container to a bare `new`/`delete` pair. Heap leaks on error paths are a
  recurring bug class here.
- **Exceptions are disabled in firmware builds** (`CONFIG_COMPILER_CXX_EXCEPTIONS` is unset), so a
  `throw` aborts the device at runtime. Return error types instead; do not add `try`/`catch` to
  firmware paths.

## Comments

Keep comments short. One or two lines above the code, or a brief trailing `//`. A multi-paragraph
block comment is almost always wrong here.

- Comment the *why* of a non-obvious choice — a timing constraint, a hardware quirk, a protocol
  requirement. Do not restate what the code already says.
- Do not narrate your own edit. No "added to fix X", no change logs, no dated notes, no
  before/after explanations, no `TODO` naming whoever wrote it. That belongs in the commit message
  and the PR, which is where reviewers look for it.
- Do not leave commented-out code. Delete it; git has it.
- Match the density of the file you are editing. If the surrounding functions carry no comments,
  adding a header block to yours makes the diff harder to review, not easier.

Before every commit, re-read each comment that appears in `git diff` — including ones you did not
write but whose code you changed. For each, confirm it is still **accurate** for the code as it now
stands, then that it is still brief and still says something the code does not. Fix or delete any
comment the change has falsified or made redundant. A comment that describes the old behavior is
worse than no comment, and this is the easiest defect to leave behind.

## Logging

Use `Debug_print`, `Debug_printf`, `Debug_println`, `Debug_printv`, `Debug_memory()` and
`HEAP_CHECK(x)` from `include/debug.h`. They compile to nothing unless `DEBUG` is defined (set by
`__PLATFORMIO_BUILD_DEBUG__`, `__PC_BUILD_DEBUG__` or `DBUG2`), so never put a side effect inside a
`Debug_*` argument. Extra verbosity is compile-time and per-subsystem: `VERBOSE_SIO`, `VERBOSE_TNFS`,
`VERBOSE_DISK`, `VERBOSE_HTTP`, `VERBOSE_ATX`, `VERBOSE_PROTCOL` (spelled that way).

The main loop has no delay, so per-iteration output is unreadable at bus rates. Do not add
unconditional logging to `fn_service_loop`, a `systemBus::service` path, or an ISR; rate-limit it
with a `static` timestamp the way the 10-second heap report in `src/main.cpp` does. `HEAP_CHECK`
walks the whole heap and is a temporary diagnostic only.

## Memory and timing

- The scarce resource is **internal DRAM**, not total heap; exhaustion has been observed with PSRAM
  sitting idle. Prefer `include/PSRAMAllocator.h` or `heap_caps_malloc(..., MALLOC_CAP_SPIRAM)` for
  bulk buffers; reserve `MALLOC_CAP_INTERNAL`/`MALLOC_CAP_DMA` for buffers hardware requires.
- Do not add allocation, logging, or calls into non-IRAM code on a bus ISR or hot path. Anything
  reachable from one must be `IRAM_ATTR`; `lib/bus/iec/IECBusHandler.cpp` `#error`s if it is
  undefined on ESP. Use `volatile` for ISR/task-shared state.
- FreeRTOS stack sizes are hand-tuned literals per task (1024 to 32768). Do not change one without
  a measured reason; check the return value of new `xTaskCreate*` calls.
- Give a buffer the narrowest lifetime its data needs: a local for one request, a member only
  when the contents must survive between calls. Don't keep scratch space in a member or a static.
- Keep large buffers off the task stack. Firmware has no exceptions, so a failed `std::vector` or
  plain `new` aborts: allocate with `heap_caps_malloc()` into a `std::unique_ptr`, or with
  `new (std::nothrow)`, and check the result. Requests under
  `CONFIG_SPIRAM_MALLOC_ALWAYSINTERNAL` (4 KB on most boards) come from internal DRAM even with
  PSRAM, so short-lived bulk buffers belong in PSRAM as the first bullet says.
- Preallocate only for a stated reason, such as an ISR, DMA, a bus timing limit or measured
  fragmentation, and name the reason in a comment.

## Scope of a change

One concern per pull request. Large mixed diffs are the most common reason a change is sent back.

- Do not combine a refactor with a behavior change, a bug fix with a feature, or a rename with
  either. Land the refactor first, then the change that needed it.
- Keep formatting, whitespace and comment edits out of a functional diff entirely.
- A change that touches a shared base and then rolls the result out to several platforms is at least
  two pull requests: the base change, then the per-platform adoption.
- If a change cannot be explained in a couple of sentences, it is probably more than one change.
  Split it into a series of small branches that each open their **own pull request against
  `master`**, landing in order, as the `heap-02`..`heap-05` series did. Do not chain a PR onto
  another open branch — every PR targets `master` and must stand on its own.
- When you find an unrelated problem mid-change, leave it and mention it. Do not fix it in passing.
  Open a GitHub issue for it so it does not get lost — `gh issue create` is enough, a title and a
  few lines of context. Do this even when you intend to fix it yourself later; an intention that
  only exists in your head is the most common way a known bug survives for a year.

## Commits and pull requests

- `master` is the main branch. Work on a topic branch; do not commit directly to `master`.
- The project squash-merges (0 merge commits in the last 300). GitHub appends the `(#NNNN)` suffix
  at squash time — **never type it yourself**. Use imperative mood: "Add foo", not "Added foo".
- An optional `[subsystem]` prefix is common (about half of recent commits) and can stack, e.g.
  `[config][rs232] Add default fnconfig.ini ...`. Observed tags: `[adam]`, `[iwm]`, `[coco]`,
  `[sio]`, `[rs232]`, `[atari]`, `[iec]`, `[lynx]`, `[apple2]`, `[drivewire]`, `[adamnet]`,
  `[network-protocol]`, `[fujiDevice]`, `[config]`, `[http]`, `[webui]`, `[all]`.
- `include/version.h` is bumped by hand at release time only; do not touch it incidentally.
- Name no AI tool or its vendor in anything that lands in the repo or on GitHub: code, comments,
  docs, file and directory names, commit messages and PR descriptions. That includes the
  `Co-Authored-By:` trailer and "Generated with" footer some assistants add by default.
- Never commit an assistant's own instruction, memory or scratch files. `AGENTS.md` is the one
  such file the project keeps.

When the change fixes a tracked issue, put `Fixes #NNNN` on its own line in the **pull request
description**. GitHub links the two straight away and closes the issue automatically when the PR
merges, so nobody has to go back and tidy up.

- `Fixes`, `Closes` and `Resolves` all work, as do their `-es`/`-ed` forms. One keyword per issue:
  `Fixes #1610, #1611` only closes the first, so write `Fixes #1610` and `Fixes #1611`.
- It belongs in the PR description, not only in a commit message. The squash commit's body is
  written from the PR, so that is the one place it reliably takes effect.
- Only use a closing keyword when the PR actually finishes the issue. For partial work write
  `Refs #NNNN` or `Part of #NNNN`, which links without closing.

## Write a short pull request description

The description exists to tell a reviewer what the diff cannot: why the change exists, what to look
at first. Anything else is text they have to read past to find those two things.
`.github/PULL_REQUEST_TEMPLATE.md` has the shape. Treat it as a prompt sheet, not a form to
complete — delete every section you have nothing to say in.

- Aim for something that fits on one screen: a summary of one or two sentences, the changes as a
  handful of bullets.
- Say what changed and why. The diff already says how, and says it more accurately than a paragraph
  of prose ever will.
- One bullet per real change, not per file. A file-by-file walkthrough is the diff with worse
  formatting.
- Do not paste build output, test logs, file listings or diff excerpts. Quote the one line that
  matters, if any line does.
- Do not narrate the work — no "first I refactored X, then I updated Y", no summary of the commits.
  The commit list is already on the page.
- Cut the throat-clearing. No "This PR introduces a comprehensive...", no restating the title, no
  concluding paragraph about how the change improves the codebase. Start with the thing itself.
- If the description is long because the change is large, that is the change's problem, not the
  description's; see Scope of a change above.

This applies with particular force to descriptions written by an AI assistant, which by default run
several times longer than a reviewer needs, restate the diff, and pad each section to look complete.
Write the short version instead, and leave a section out rather than filling it with "N/A".

## Common mistakes

- **Assuming Arduino.** This is ESP-IDF (`framework = espidf`). There is no `setup()`/`loop()`;
  the entry points are `app_main()` and `main()` in `src/main.cpp`. Arduino `String` is vestigial
  (8 uses in all of `lib/`).
- **Copying a device implementation per platform.** Extend `fujiDevice`/`NDevice` and override in
  the bus subclass instead. Adding `#ifdef BUILD_X` in the shared bases fails a ctest.
- **Editing generated files** such as `platformio-generated.ini` or `data/BUILD_*/www/`. The web UI
  is authored in `data/{webui,common,boards}/` plus `lib/http/httpServiceParser.cpp`.
- **Committing sdkconfig churn** produced by a local build.
- **Committing a ROM built by hand**, or a header generated from one, instead of having CI build it.
- **A build that leaves temporary files** in a source directory, or committing them.
- **Bulk reformatting** a file because it does not match `.clang-format`.
- **Over-commenting.** Long explanatory block comments and edit narration inflate the diff and go
  stale; see Comments above.
- **One big diff.** Bundling a refactor, a fix and a rollout together; see Scope of a change.
- **A bare `bool`** for success/failure — returned, kept in a member, or set by a callback — or
  testing a result with `if (result)` or `== true` instead of `.is_success()`/`.is_error()`.
- **A comment that spells out a `success_is_true`/`error_is_true` result** (`// Returns true on
  error`) instead of letting the type say it.
- **Testing a `fujiError_t` against `FUJI_ERROR::UNSPECIFIED`** instead of `FUJI_ERROR::NONE`.
- **Hand-rolling endian conversion** with shifts or `htole*()` instead of the `u*le_t`/`u*be_t` types.
- **A list of `#define`s** for the values of one parameter instead of an `enum class`.
- **Leaving a comment that the change made untrue.**
- **Opening a PR that fixes a tracked issue without `Fixes #NNNN` in the description**, leaving the
  issue to be closed by hand.
- **A PR description that restates the diff.** File-by-file walkthroughs, pasted build logs and
  padded sections bury the two things a reviewer needs — why, and where to look; see
  Write a short pull request description above.
- **Growing a god class or a giant switch** instead of adding a mixin, a handler-table entry, or an
  `NParser` subclass; see `docs/cpp-style.md`.
- **Building before asking.** Inventing an abstraction or a cross-platform pattern without agreeing
  the design first, when a branch already in flight may change it.
- **Assuming CI tests the firmware.** It only compiles it.

## Directory READMEs

Every source directory carries a `README.md` saying what it is for; `lib/README.md` is the
architecture overview and the place to start. Keep it to what a reader can't get from the code, in
the same terse register as the code comments.

- Fixed shape: a title line that is the repo-relative path (`# lib/bus/sio`), one sentence of
  purpose, `## How it fits` (who uses it, what it uses), `## Build` (how it reaches the ESP and PC
  builds), and `## Notes` only when there is something to say. Omit a section rather than pad it.
- Don't list the directory's files and what each defines, or the methods a class overrides. The code
  already says that, and such a list goes stale with every change. A table belongs only where each
  row carries something the code can't show, such as a vendored component's upstream and license.
- Links are relative. Point at a directory with a trailing slash (`[lib/fuji/](../fuji/)`), not at
  its `README.md`, and at a file only when the sentence names that file. A backticked path resolves
  from the README's own directory or from the repo root; a bare basename from elsewhere is wrong.
- State status, not history: "legacy, fails to build (#1658)", "not compiled on PC", "generated
  by `build_pico.py`". No line numbers, counts, dates, change logs or bug lists; a defect gets a
  GitHub issue, as above.
- For vendored code give the upstream, the version if known, the license, whether it is modified
  locally and what consumes it. Do not add a README inside a vendored upstream tree, a submodule,
  or a directory that ships verbatim into a build artifact (`distfiles/`, the `data/` content
  folders).
- A new directory gets a README in the same PR. Re-read the README of each directory your change
  touches before committing, exactly as you re-read comments.

## Where to look

- Each directory's `README.md`; `lib/README.md` has the layer diagram and how one `BUILD_*`
  selects the bus, device set and media.
- `src/` holds only `main.cpp` (per-platform device assembly); nearly all code is in `lib/`.
- `lib/bus/<bus>/` protocol and `systemBus`; `lib/device/<bus>/` that bus's devices;
  `lib/media/<platform>/` disk-image formats; `lib/device/fujiDevice`, `NDevice`, `fujiClock`,
  `FujiDiskDrive` the shared bases; `lib/fuji/` host and media-slot model.
- Cross-cutting: `lib/config/` (`fnConfig`, one `fnc_<section>.cpp` per INI section),
  `lib/FileSystem/`, `lib/http/`, `lib/network-protocol/`, `lib/hardware/`.
- `include/pinmap/` one header per board, guarded by its `PINMAP_*` macro.
- `components/` and `components_pc/` are vendored; `pico/` is separate RP2040 firmware.
- `git log --oneline -20 -- <path>` is the quickest way to learn a directory's local convention.

## Authoritative sources

In-repo: `docs/cpp-style.md` (C++ and code structure, the companion to this file),
`build-sh.md` (canonical build-configuration guide, linked from `README.md`),
`build-platforms/README.md` (board INI format), `data/README.md` (flash image and web UI generation).
Off-repo: the GitHub wiki carries the contribution process, development guidelines, the
definition of done, and the versioning/release procedure; `README.md` links the wiki,
`https://fujinet.online/` and the project Discord. Where this file is silent or disagrees with
them, they win.
