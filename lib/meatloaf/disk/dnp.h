// Meatloaf - A Commodore 64/128 multi-device emulator
// https://github.com/idolpx/meatloaf
// Copyright(C) 2020 James Johnston
//
// Meatloaf is free software : you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation, either version 3 of the License, or
// (at your option) any later version.
//
// Meatloaf is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
// GNU General Public License for more details.
//
// You should have received a copy of the GNU General Public License
// along with Meatloaf. If not, see <http://www.gnu.org/licenses/>.

// .DNP - CMD hard Disk Native Partition
//
// https://ist.uwaterloo.ca/~schepers/formats/D2M-DNP.TXT
//

#ifndef MEATLOAF_MEDIA_DNP
#define MEATLOAF_MEDIA_DNP

#include "../meatloaf.h"
#include "d64.h"


/********************************************************
 * Streams
 ********************************************************/

class DNPMStream : public D64MStream {
    // override everything that requires overriding here

public:
    DNPMStream(std::shared_ptr<MStream> is) : D64MStream(is) 
    {
        // DNP Partition Info
        std::vector<BlockAllocationMap> b = { 
            {
                1,      // track
                2,      // sector
                0x20,   // offset
                1,      // start_track
                255,    // end_track (set below)
                32      // byte_count (a bit for each sector, without a count)
            } 
        };

        Partition p = {
            1,     // track
            1,     // sector
            0x04,  // header_offset
            1,     // directory_track
            34,    // directory_sector
            0x00,  // directory_offset
            b      // block_allocation_map
        };
        partitions.clear();
        partitions.push_back(p);
        sectorsPerTrack = { 256 };
        has_subdirs = true;

        // The header starts with a link to the directory
        uint8_t link[2] = { 0, 0 };
        if ( containerStream->seek(256) && containerStream->read(link, sizeof(link)) == sizeof(link) && link[0] != 0 )
        {
            partitions[0].directory_track = link[0];
            partitions[0].directory_sector = link[1];
        }

        // Tracks are 64K, and there are as many as the image has room for
        uint32_t tracks = (containerStream->size() + 65535) / 65536;
        if ( tracks > 0 && tracks < 255 )
            partitions[0].block_allocation_map[0].end_track = tracks;
    };

    virtual uint8_t speedZone(uint8_t track) override { return 0; };

protected:

private:
    friend class DNPMFile;
};


/********************************************************
 * File implementations
 ********************************************************/

class DNPMFile: public D64MFile {
public:
    DNPMFile(std::string path, bool is_dir = true) : D64MFile(path, is_dir) {};

    MStream* getDecodedStream(std::shared_ptr<MStream> containerIstream) override
    {
        Debug_printv("[%s]", url.c_str());

        return new DNPMStream(containerIstream);
    }
};



/********************************************************
 * FS
 ********************************************************/

class DNPMFileSystem: public MFileSystem
{
public:
    MFile* getFile(std::string path) override {
        return new DNPMFile(path);
    }

    bool handles(std::string fileName) override {
        return byExtension(".dnp", fileName);
    }

    DNPMFileSystem(): MFileSystem("dnp") {};
};


#endif /* MEATLOAF_MEDIA_DNP */
