#ifndef ADAM_TDISPLAY_H
#define ADAM_TDISPLAY_H

#include "pinmap.h"

#ifdef PIN_TFT_BACKLIGHT
namespace adam_tdisplay
{
void start();
void set_disk(unsigned slot, const char *filename);
void set_sd_status(bool mounted);
void set_bus_ready();
void note_bus_activity();
void note_disk_activity();
}
#endif

#endif
