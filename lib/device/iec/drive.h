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

#ifndef DRIVE_H
#define DRIVE_H

#include "FujiDiskDrive.h"
#include "display.h"
#include "../fuji/fujiHost.h"
#include "mediatype.h"

#include <string>
#include <cstring>
#include <unordered_map>
#ifdef ESP_PLATFORM
#include <esp_rom_crc.h>
#else
#include "compat_esp.h"
#endif

#include "../meatloaf/meatloaf.h"
#include "../meatloaf/meat_buffer.h"
#include "../meatloaf/wrappers/iec_buffer.h"
#include "../meatloaf/wrappers/directory_stream.h"
#include "utils.h"

#ifdef USE_VDRIVE
#include "../vdrive/VDriveClass.h"
#endif

//#include "dos/_dos.h"
//#include "dos/cbmdos.2.5.h"

#define PRODUCT_ID "MEATLOAF CBM"

class iecDrive;

class iecChannelHandler
{
 public:
  iecChannelHandler(iecDrive *drive);
  virtual ~iecChannelHandler();

  uint8_t read(uint8_t *data, uint8_t n);
  uint8_t write(uint8_t *data, uint8_t n);

  virtual uint8_t writeBufferData() = 0;
  virtual uint8_t readBufferData()  = 0;
  virtual MStream *getStream() { return nullptr; };

  // forget data read ahead, after the stream has moved
  void clearBuffer() { m_len = 0; m_ptr = 0; }

 protected:
  iecDrive *m_drive;
  uint8_t  *m_data;
  size_t    m_len, m_ptr;
};


class iecChannelHandlerFile : public iecChannelHandler
{
 public:
  iecChannelHandlerFile(iecDrive *drive, MStream *stream, int fixLoadAddress = -1);
  virtual ~iecChannelHandlerFile();

  uint8_t readBufferData() override;
  uint8_t writeBufferData() override;
  MStream *getStream() override { return m_stream; };

 private:
  MStream  *m_stream;
  int       m_fixLoadAddress;
  uint32_t  m_byteCount;
  uint64_t  m_timeStart, m_transportTimeUS;
};


class iecChannelHandlerDir : public iecChannelHandler
{
 public:
  iecChannelHandlerDir(iecDrive *drive, MFile *dir);
  virtual ~iecChannelHandlerDir();

  virtual uint8_t readBufferData();
  virtual uint8_t writeBufferData();

 private:
  void addExtraInfo(std::string title, std::string text);

  MFile   *m_dir;
  uint8_t  m_headerLine;
  std::vector<std::string> m_headers;
};


class driveMemory
{
 private:
  // TODO: Utilize ESP32 HighMemory API to access unused 4MB of PSRAM
  std::vector<uint8_t> ram;         // 0000-07FF  RAM
  // uint8_t via1[1024] = { 0x00 }; // 1800-1BFF  6522 VIA1
  // uint8_t via2[1024] = { 0x00 }; // 1C00-1FFF  6522 VIA2
  std::unique_ptr<MStream> rom;     // C000-FFFF  ROM 16KB

 public:
   driveMemory(size_t ramSize = 2048) : ram(ramSize, 0x00) {
    setROM("dos1541"); // Default to 1541 ROM
  }
  ~driveMemory() = default;

  uint16_t mw_hash = 0;

  bool setRAM(size_t ramSize) {
    ram.resize(ramSize, 0x00);
    return true;
  }

  bool setROM(std::string filename) {
    // Check for ROM file in SD Card then Flash
    auto rom_file = MFSOwner::File("/sd/.rom/" + filename);
    if (rom_file == nullptr) {
      rom_file = MFSOwner::File("/.rom/" + filename);
    }
    if (rom_file == nullptr) {
      return false;
    }

    rom.reset(rom_file->getSourceStream());
    if (!rom) {
      return false;
    }
    Debug_printv("Drive ROM Loaded file[%s] stream[%s] size[%lu]", rom_file->url.c_str(), rom->url.c_str(), rom->size());
    return true;
  }

  size_t read(uint16_t addr, uint8_t *data, size_t len)
  {
    // RAM
    if ( addr < 0x0FFF )
    {
      if ( addr >= 0x0800 )
        addr -= 0x0800; // RAM Mirror

      if (addr + len > ram.size()) {
        // Handle bounds error
        return 0;
      }

      memcpy(data, &ram[addr], len);
      Debug_printv("RAM read %04X:%s", addr, mstr::toHex(data, len).c_str());
      Debug_printf("%s",util_hexdump((const uint8_t *)ram.data(), ram.size()).c_str());
      return len;
    }

    // ROM
    if ( rom )
    {
      if ( addr >= 0x8000 )
      {
        if ( addr >= 0xC000 )
          addr -= 0xC000;
        else if ( addr >= 0x8000 )
          addr -= 0x8000; // ROM Mirror

        rom->seek(addr, SEEK_SET);
        return rom->read(data, len);
      }
    }

    return 0;
  }

  void write(uint16_t addr, const uint8_t *data, size_t len)
  {
    // RAM
    if ( addr < 0x0FFF )
    {
      if ( addr >= 0x0800 )
        addr -= 0x0800; // RAM Mirror

      if (addr + len > ram.size()) {
        // Handle bounds error
        return;
      }
      memcpy(&ram[addr], data, len);
      Debug_printv("RAM write %04X:%s [%d]", addr, mstr::toHex(data, len).c_str(), len);
      Debug_printf("%s",util_hexdump((const uint8_t *)ram.data(), ram.size()).c_str());

      mw_hash = esp_rom_crc16_le(mw_hash, data, len);
    }
  }

  void execute(uint16_t addr)
  {
    // RAM
    if ( addr < 0x0FFF )
    {
      if ( addr >= 0x0800 )
        addr -= 0x0800; // RAM Mirror

      // ram + addr
      Debug_printv("RAM execute %04X", addr);
      mw_hash = 0;
    }

    // ROM
    if ( rom )
    {
      if ( addr >= 0x8000 )
      {
        if ( addr >= 0xC000 )
          addr -= 0xC000;
        else if ( addr >= 0x8000 )
          addr -= 0x8000; // ROM Mirror

        //rom->seek(addr, SEEK_SET);

        // Translate ROM functions to virtual drive functions
        Debug_printv("ROM execute %04X", addr);
      }
    }
  }

  void reset() {
    ram.assign(ram.size(), 0x00);
  }
};

class iecDrive : public FujiDiskDrive
{
 public:
  iecDrive(uint8_t devnum = 0xFF);
  ~iecDrive();

  error_is_true mount(fnFile *fileh, const char *filename, uint32_t disksize,
                      disk_access_flags_t access_mode, fujiHost *host = nullptr) override;
  void unmount() override;
  bool isMounted() const override { return m_image != nullptr; }
  mediatype_t mediatype() { return MEDIATYPE_UNKNOWN; }
  static mediatype_t entryType(const std::string &filename);

  struct NewDiskRequest {
    u16le_t numSectors;
    u16le_t sectorSize;
    uint8_t hostSlot;
    uint8_t deviceSlot;
    char filename[MAX_FILENAME_LEN];
  } __attribute__((packed));
  success_is_true write_blank(fnFile *f, const NewDiskRequest &req);

  int     id() { return m_devnr; };
  uint8_t getNumOpenChannels();
  uint8_t getStatusCode() { return m_statusCode; }
  void    setStatusCode(uint8_t code, uint8_t trk = 0);
  bool    hasError();

  // main.cpp sets this before the bus starts
  void     setDisplay(Display *display) { m_display = display; }
  Display *getDisplay() const { return m_display; }

  // overriding the IECDevice isActive() function because device_active
  // must be a global variable
  //bool device_active = true;
  //virtual bool isActive() { return device_active; }

 protected:
  // open file "name" on channel
  bool open(uint8_t channel, const char *name) override;

  // close file on channel
  void close(uint8_t channel) override;

  // write bufferSize bytes to file on channel, returning the number of bytes written
  // Returning less than bufferSize signals "cannot receive more data" for this file
  uint8_t write(uint8_t channel, uint8_t *buffer, uint8_t bufferSize, bool eoi) override;

  // read up to bufferSize bytes from file in channel, returning the number of bytes read
  // returning 0 will signal end-of-file to the receiver. Returning 0
  // for the FIRST call after open() signals an error condition
  // (e.g. C64 load command will show "file not found")
  uint8_t read(uint8_t channel, uint8_t *buffer, uint8_t bufferSize, bool *eoi) override;

  // called when the bus master reads from channel 15 and the status
  // buffer is currently empty. this should populate buffer with an appropriate
  // status message bufferSize is the maximum allowed length of the message
  void getStatus(char *buffer, uint8_t bufferSize) override;

  // called when the bus master sends data (i.e. a command) to channel 15
  // command is a 0-terminated string representing the command to execute
  // commandLen contains the full length of the received command (useful if
  // the command itself may contain zeros)
  void execute(const char *command, uint8_t cmdLen) override;

  // called on falling edge of RESET line
  void reset() override;

 private:
  void set_cwd(std::string path);
  MStream *getChannelStream(uint8_t channel);

  // name a mounted image's handle has in Meatloaf's fnfile:// file system
  std::string mountName() const { return "drive" + std::to_string(m_devnr); }
  fnFile *m_image;   // the mounted image's handle, closed on unmount

  std::unique_ptr<MFile> m_cwd;   // current working directory
  iecChannelHandler *m_channels[16];
  uint8_t m_statusCode, m_statusTrk, m_numOpenChannels;
#ifdef USE_VDRIVE
  VDrive   *m_vdrive;
#endif
  uint32_t  m_byteCount;
  uint64_t  m_timeStart;

  driveMemory m_memory;
  Display     m_noDisplay;
  Display    *m_display = &m_noDisplay;
};

#endif // DRIVE_H
