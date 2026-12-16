# lib/image

Turns a JPEG, PNG or GIF byte stream into the packet a computer's screen loads, as an output
description string says, with no bus, network or config dependency so it links alone into a host
test.

## How it fits
- Input is an `ImageSource`: no seek, no length, 0 means end of stream. The caller adapts its
  stream (a `NetworkProtocol`, a file, memory) to one.
- The caller parses the description into an `ImageSpec` first, so a bad string fails before any
  conversion starts. The spec holds the `PictureFit` (size, fit mode, anchor and pixel shape) and
  the output settings, and makes the `ScreenFormat`.
- One job is an `ImageConversion`. It sniffs the magic bytes, picks the `ImageDecoder`, decodes in
  source-row order into a `Resampler` (a `RowSink`). Once the decoder reports the source size the
  resampler works out a `Placement` with `PictureFit`, allocates the `Canvas` at the output size and
  writes the picture into it. The `ScreenFormat` then turns the canvas into a packet. The canvas and
  the packet are the only whole-image buffers; the source image is never held.
- `IndexedFormat` is the only screen format: palette indices, packed or as bit planes. Another
  layout is another `ScreenFormat`.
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
| `format=<name>` | Preset: `atari-gr8`, `atari-gr9`, `atari-gr10`, `atari-gr15`, `atari-thumb`. At most one. A preset is a string of the items below, see `image_formats.cpp` |
| `size=[w][,h]` | Output size in output pixels, 1 to 2048 each, not both left out. A side left out follows the picture's aspect, counting `pixel`, and is `TOO_LARGE` past 2048. A written size replaces the preset's whole. Default `160,120` |
| `fit=<mode>[,<anchor>]` | How the picture is placed in the size; default `cover,c` |
| `pixel=<w>,<h>` | Shape of one output pixel, 1 to 255 each; `4,1` is four times as wide as high. Default `1,1` |
| `palette=<name>` or `<rrggbb>,...` | `mono`, `atari` (256 colors, the chooser offers the even registers) or `atari-gray`; or 2 to 16 hex colors. Default `mono` |
| `colors=<n>` | 2 to 16: choose this many colors from the palette. Without it every palette color is used as it stands |
| `planes=0\|1` | 1: one 1-bit bitmap per color, one after another, rows padded to whole bytes. Default 0 |
| `bg=<n>` | 0 to 255: the register of a color already on screen. With chosen colors it is pixel value 0 and is never chosen again; with `planes=1` it has no plane and no palette entry, and defaults to 0 |
| `dither=fs\|none` | Floyd-Steinberg or the nearest color. Default `fs` |
| `contrast=on\|off` | Stretch the levels first. Default `on` |
| `header` | Put the 8-byte header first |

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
  when there is no palette.
- The palette is there only when `colors` made the converter choose: one byte per color in pixel
  value order, the register (an index into a hex list). Chosen colors are darkest first; with `bg`
  and no planes entry 0 is the background.
- Pixels are packed at 1, 2 or 4 bits, the fewest that hold the number of values, each row
  starting on a byte boundary, leftmost pixel in the high bits. With planes, plane k is the pixels
  that have value k + 1, and a pixel of the background is in none.

## Build
ESP and PC both compile every `.cpp` here, `-ffp-contract=off` so the packets are the same on
both. JPEG and PNG use the ESP32 mask ROM's TJpgDec and miniz `tinfl` (`image_rom.h`), and the
vendored copies in [components_pc/](../../components_pc/) on PC. Tests: `image_tests`
(`tests/ImageTests.cpp`).

## Notes
- Limits are in `ImageLimits.h`. Past one, the result is `TOO_LARGE`, not an allocation failure.
- Whole-image buffers come from `image_alloc()` (PSRAM only on the ESP) and are owned by `ImageBuffer`.
- Packets must be byte-identical on ESP and PC; the converters use single precision floats
  because the ESP32 FPU has no double.
- The resampler reports the size of the whole picture, not of the canvas, so a JPEG that
  overflows the canvas is decoded at the resolution it needs.
