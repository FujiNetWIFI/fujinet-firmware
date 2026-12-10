#ifndef COCOROMFORMATS_H
#define COCOROMFORMATS_H

#include "mediatype.h"
#include "MediaFormats.h"

#include "rom/CoCoCartROM.h"
#include "rom/PMD85ROM.h"

using CoCoROMFormats = MediaFormats<MEDIATYPE_UNKNOWN,
                                    MediaFormat<CoCoCartROM, MEDIATYPE_ROM>,
                                    MediaFormat<PMD85ROM, MEDIATYPE_MRM>>;

#endif /* COCOROMFORMATS_H */
