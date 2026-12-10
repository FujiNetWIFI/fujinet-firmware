#ifndef _MEDIATYPE_DSK_
#define _MEDIATYPE_DSK_

#include <stdio.h>

#include "mediaTypeWOZ.h"

// #define MAX_TRACKS 160

// struct TRK_t
// {
//     uint16_t start_block;
//     uint16_t block_count;
//     uint32_t bit_count;
// };

class MediaTypeDSK  : public MediaTypeWOZ
{
private:
    size_t num_tracks = 0;

    void dsk2woz_info();
    void dsk2woz_tmap();
    error_is_true dsk2woz_tracks(uint8_t *dsk);
    error_is_true write_sector(int track, int sector, uint8_t *buffer);

public:

    mediatype_t mount(fnFile *f, uint32_t disksize) override;
    // void unmount() override;
    error_is_true writeNibbles(int quarterTrack, size_t trackBegin, const uint8_t *nibbles,
                               size_t count) override;

    // static bool create(FILE *f, uint32_t numBlock);
};


#endif // _MEDIATYPE_DSK_
