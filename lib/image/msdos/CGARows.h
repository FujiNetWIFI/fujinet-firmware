#ifndef CGA_ROWS_H
#define CGA_ROWS_H

#include "PackedRows.h"

// CGA memory at B800:0000 in the 320 x 200 and 640 x 200 modes: the even rows, 8000 bytes,
// 192 unused bytes, then the odd rows, so a frame is 16192 bytes.
const RowLayout &cga_rows();

#endif // CGA_ROWS_H
