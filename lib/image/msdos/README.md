# lib/image/msdos

The MS-DOS screens: CGA modes 4 and 6, and VGA mode 13h.

## How it fits
- The presets `cga` and `vga` in `image_formats.cpp` name `CGAFormat` and `VGAFormat`, which
  derive `IndexedFormat`; `cga` and `cga-640` are `CGAFormat`'s color and mono runners. All
  three are locked screens.
- CGA memory at B800:0000 is the even rows (8000 bytes), 192 unused bytes, then the odd rows, a
  `RowLayout` (`CGARows`) so the ditherer writes the banks as it goes. Mode 4 picks, per image,
  the value for port 3D9h that fits best out of 64: bits 0-3 the background, bit 4 intensity, bit 5
  palette 1. That byte is its palette, and pixel 0 is the background.
- VGA's palette is 256 entries of 6-bit DAC values as port 3C9h takes them, entries the picture
  does not use black. The colors come from median cut over a 5-5-5 histogram of the whole canvas
  and the dithering goes through a lazily filled inverse table, far cheaper than a 256-way search
  a pixel.

## Build
Compiled on every ESP and PC build.

## Notes
- The VGA palette buffers come from `image_alloc()`: the converter's task stack is too small for
  them.
