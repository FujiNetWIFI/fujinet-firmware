# lib/image

Turns a JPEG, PNG or GIF byte stream into the packet a computer's screen loads, as an output
description string says, with no bus, network or config dependency so it links alone into a host
test.

## How it fits
- Input is an `ImageSource`: no seek, no length, 0 means end of stream. The caller adapts its
  stream (a `NetworkProtocol`, a file, memory) to one.
- The caller parses the description into an `ImageSpec` first, so a bad string fails before any
  conversion starts. The spec holds the `PictureFit` (size, fit mode, anchor and pixel shape) and
  the output settings, and lends out the `ScreenFormat` they describe.
- One job is an `ImageConversion`. It sniffs the magic bytes, picks the `ImageDecoder`, decodes in
  source-row order into a `Resampler` (a `RowSink`). Once the decoder reports the source size the
  resampler works out a `Placement` with `PictureFit`, allocates the `Canvas` at the output size and
  writes the picture into it. The `ScreenFormat` then turns the canvas into a packet. The canvas and
  the packet are the only whole-image buffers; the source image is never held.
- `IndexedFormat` is the screen format of most presets: palette indices, packed or as bit planes.
  A screen with a memory layout or a choice of colors of its own derives it and overrides the
  step that differs, and its preset names the function that runs it; those are in
  [apple/](apple/), [atari/](atari/), [msdos/](msdos/) and [v9938/](v9938/).
- `AdaptivePaletteFormat` is an `IndexedFormat` of up to 256 colors chosen per image, a byte a
  pixel; the screen derives it and says what its palette registers hold. The colors come from
  median cut over a 5-5-5 histogram of the whole canvas, and the dithering goes through a lazily
  filled inverse table, far cheaper than a 256-way search a pixel.
- `CellFormat` is the screen format of a bitmap plus two colors per cell; the screen supplies
  the cell size, colors and memory layout as a `CellScreen`, as [tms9918/](tms9918/),
  [zxspectrum/](zxspectrum/) and [c64/](c64/) do.
- A JPEG with an EXIF orientation comes out upright: the size, fit and anchor apply to the
  upright picture, and the resampler writes each pixel where it belongs. PNG and GIF are taken
  as stored.
- Errors are `IMAGE_ERROR`; only the caller maps them to its own status codes.

## The description string
Items are separated by `;` and arguments by `,`. Case, and spaces, tabs, CR, LF and 0x9B around
items, names and arguments, are ignored, and so are empty items. Integers are decimal digits. An
unknown name, a wrong argument count or a bad argument is `UNSUPPORTED`, as is a combination that
cannot be made (a palette of more than 16 colors with no `colors`, for example).

Items may stand in any order, and one written out beats the preset's. The last of two equal
items wins. With no format the output is 160 by 120, so the empty string is a 2400 byte mono
bitmap.

| Item | Meaning |
|---|---|
| `format=<name>` | Preset, see the table below. At most one. A preset is a string of the items below, see `image_formats.cpp` |
| `size=[w][,h]` | Output size in output pixels, 1 to 2048 each, not both left out. A side left out follows the picture's aspect, counting `pixel`, and is `TOO_LARGE` past 2048. A written size replaces the preset's whole. Default `160,120` |
| `fit=<mode>[,<anchor>]` | How the picture is placed in the size; default `cover,c` |
| `pixel=<w>,<h>` | Shape of one output pixel, 1 to 255 each; `4,1` is four times as wide as high. Default `1,1` |
| `palette=<name>` or `<rrggbb>,...` | `mono`, `atari` (256 colors, the chooser offers the even registers), `atari-gray`, `apple2` (the 16 lo-res colors) or `gime` (the CoCo 3's 64 colors); or 2 to 16 hex colors. Default `mono` |
| `colors=<n>` | 2 to 16: choose this many colors from the palette. Without it every palette color is used as it stands |
| `planes=0\|1` | 1: one 1-bit bitmap per color, one after another, rows padded to whole bytes. Default 0 |
| `bg=<n>` | 0 to 255: the register of a color already on screen. With chosen colors it is pixel value 0 and is never chosen again; with `planes=1` it has no plane and no palette entry, and defaults to 0 |
| `dither=fs\|none` | Floyd-Steinberg or the nearest color. Default `fs` |
| `contrast=on\|off` | Stretch the levels first. Default `on` |
| `header` | Put the 8-byte header first |

Presets, each a settings string. A locked screen has a memory layout of its own, so `size`
must be the preset's or left out, and `palette`, `colors`, `planes`, `bg` and `header` are
`UNSUPPORTED`; fit, `pixel`, `dither` and `contrast` still apply. The others take any setting.

| Preset | Screen | Reply |
|---|---|---|
| `atari-gr8`, `atari-gr9`, `atari-gr10`, `atari-gr15`, `atari-thumb` | Atari ANTIC and GTIA modes | the indexed reply below |
| `atari-vbxe` (locked) | Atari VBXE SR overlay 320 x 192, 256 colors | 768 bytes of 7-bit R, G, B, then 61440 bytes, one a pixel |
| `apple2-hgr` (locked) | Apple II hi-res 280 x 192 | 8192 bytes, one page |
| `apple2-dhgr` (locked) | double hi-res 140 x 192, 16 lo-res colors | 16384 bytes, aux page then main |
| `apple2-dhgr-mono` (locked) | double hi-res 560 x 192, black and white | 16384 bytes |
| `coco-pmode4` | CoCo 256 x 192, 2 colors | 6144 bytes |
| `coco3-320` | CoCo 3 320 x 200, 16 of 64 colors | 16 palette registers, 32000 bytes |
| `adam-gr2`, `msx-sc2` (locked, the same) | TMS9918 Graphics II 256 x 192 | 12288 bytes, pattern table then color table |
| `msx-sc5` (locked) | MSX2 SCREEN 5 256 x 212, 16 of 512 colors | 16 palette registers of 2 bytes, 27136 bytes |
| `msx-sc8` (locked) | MSX2 SCREEN 8 256 x 212, 256 colors | 54272 bytes, one G R B 3-3-2 byte a pixel |
| `zx-scr` (locked) | ZX Spectrum 256 x 192, two colors per 8 x 8 cell | 6912 bytes, bitmap then attributes, as a `.SCR` |
| `c64-hires` (locked) | C64 hires bitmap 320 x 200, two colors per 8 x 8 cell | 9000 bytes, bitmap then screen RAM |
| `cga` (locked) | CGA mode 4 320 x 200, 4 colors | port 3D9h value, 16192 bytes |
| `cga-640` (locked) | CGA mode 6 640 x 200, black and white | 16192 bytes |
| `vga` (locked) | VGA mode 13h 320 x 200, 256 colors | 768 bytes of 6-bit DAC R, G, B, 64000 bytes |

Fit modes:

| Mode | Picture |
|---|---|
| `fill` | Stretched to the size, ignoring the aspect |
| `cover` | Fills the size keeping the aspect; the overflow is cut |
| `contain` | Whole inside the size, black around it |
| `none` | Not scaled: one source pixel per output row, and as many per column as the `pixel` shape is wide over high. The overflow is cut, black around a small picture |
| `shrink` | `contain`, but never enlarged |

The anchor is one of `nw n ne w c e sw s se`. It names the part of the picture that stays when
the overflow is cut, and where a picture smaller than the size sits. `fill` ignores it.

## The reply
`[header][palette] pixels`, nothing between them.
- The header is 8 bytes, only with `header`: width and height as `u16le`, bits per pixel (1 with
  planes), bytes per palette entry and the number of palette entries as `u16le`, the last two 0
  when there is no palette. A locked screen has no header.
- The palette is there only when `colors` made the converter choose: one byte per color in pixel
  value order, the register (an index into a hex list). Chosen colors are darkest first; with `bg`
  and no planes entry 0 is the background. `cga` always has one byte, its color-select value, and
  `vga` and `atari-vbxe` their 256 entries.
- Pixels are packed at 1, 2 or 4 bits, the fewest that hold the number of values, each row
  starting on a byte boundary, leftmost pixel in the high bits. With planes, plane k is the pixels
  that have value k + 1, and a pixel of the background is in none. The Apple, CGA, VBXE, VGA,
  TMS9918, V9938 and ZX Spectrum screens lay the pixels out as the memory of the machine does,
  see their directories.

## Build
ESP and PC both compile every `.cpp` here, `-ffp-contract=off` so the packets are the same on
both. JPEG and PNG use the ESP32 mask ROM's TJpgDec and miniz `tinfl` (`image_rom.h`), and the
vendored copies in [components_pc/](../../components_pc/) on PC. Tests: `image_tests`
(`tests/ImageTests.cpp`) and `image_format_tests` (`tests/ImageFormatTests.cpp`), the presets
of the platforms other than Atari, and `atari-vbxe`.

## Notes
- Limits are in `ImageLimits.h`. Past one, the result is `TOO_LARGE`, not an allocation failure.
- Whole-image buffers come from `image_alloc()` (PSRAM only on the ESP) and are owned by `ImageBuffer`.
  So does anything bigger than a few hundred bytes: the converter runs on a task with an 8 KB
  stack.
- Packets must be byte-identical on ESP and PC; the converters use single precision floats
  because the ESP32 FPU has no double.
- The resampler reports the size of the whole picture, not of the canvas, so a JPEG that
  overflows the canvas is decoded at the resolution it needs.
