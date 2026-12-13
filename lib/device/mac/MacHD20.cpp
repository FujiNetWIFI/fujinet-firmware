#ifdef BUILD_MAC
#include "MacHD20.h"
#include "../../include/debug.h"
#include <cstring>

error_is_true MacHD20::mount(fnFile *fileh, const char *filename, uint32_t /*disksize*/,
                             disk_access_flags_t access_mode, fujiHost *host)
{
  if (_media != nullptr)
    unmount();

  // Opened before it is published: the bus task uses _media while an
  // archive is still being unpacked
  bool readOnly = !(access_mode & DISK_ACCESS_MODE_WRITE);
  std::unique_ptr<HD20Media> media =
      Formats::open<HD20Media>(filename, fileh, host, readOnly, _archiveEntry);
  if (media == nullptr)
  {
    Debug_printf("\nMount of '%s' in slot %c failed\n", filename, _diskNum + 1);
    RETURN_ERROR_AS_TRUE();
  }
  _media = std::move(media);
  device_active = true;
  SYSTEM_BUS.add_dcd_mount(id());
  RETURN_SUCCESS_AS_FALSE();
}

void MacHD20::unmount()
{
  if (_media != nullptr)
  {
    if (_media->close().is_error())
      Debug_printf("\nHD20 %c: close failed on unmount", _diskNum + 1);
    _media.reset();
    SYSTEM_BUS.rem_dcd_mount(id());
  }
  device_active = false;
}

int MacHD20::imageCount() const
{
  return _media != nullptr ? volume().imageCount() : 0;
}

std::optional<MacVolumeInfo> MacHD20::volumeInfo() const
{
  if (_media == nullptr)
    return std::nullopt;
  return volume().volumeInfo();
}

void MacHD20::dcdStatus(uint8_t* payload)
{
   const uint8_t icon[] = {0b11111111, 0b11111110, 0b11111111, 0b11111111,
                          0b11111111, 0b11111110, 0b11111111, 0b11111111,
                          0b11111111, 0b11111110, 0b11111111, 0b11111111,
                          0b11111111, 0b11111000, 0b00111111, 0b11111111,
                          0b11111111, 0b11110000, 0b00011111, 0b11111111,
                          0b11111110, 0b11100000, 0b00001110, 0b11111111,
                          0b11111110, 0b11100000, 0b00001110, 0b11111111,
                          0b11111000, 0b00000000, 0b00000000, 0b00011111,
                          0b11111110, 0b11100000, 0b00001110, 0b11111111,
                          0b11111110, 0b11100000, 0b00001110, 0b11111111,
                          0b11111110, 0b11110000, 0b00011110, 0b11111111,
                          0b11111000, 0b00111000, 0b00111000, 0b00111111,
                          0b11110000, 0b00010011, 0b10010000, 0b00011111,
                          0b11100000, 0b00000111, 0b11000000, 0b00001111,
                          0b11100000, 0b00001111, 0b11100000, 0b00001111,
                          0b00000000, 0b00001111, 0b11100000, 0b00000111,
                          0b11100000, 0b00001111, 0b11100000, 0b00001111,
                          0b11100000, 0b00000111, 0b11000000, 0b00001111,
                          0b11110000, 0b00010011, 0b10010000, 0b00011111,
                          0b11111000, 0b00111000, 0b00111000, 0b00111111,
                          0b11111110, 0b11111110, 0b11110000, 0b00011111,
                          0b11111110, 0b11111110, 0b11100000, 0b00001111,
                          0b11111110, 0b11111110, 0b11100000, 0b00001111,
                          0b11111110, 0b00000000, 0b00000000, 0b00000011,
                          0b11111111, 0b11111110, 0b11100000, 0b00001111,
                          0b11111111, 0b11111110, 0b11100000, 0b00001111,
                          0b11111111, 0b11111110, 0b11110000, 0b00011111,
                          0b11111111, 0b11111110, 0b11111000, 0b00111111,
                          0b11111111, 0b11111110, 0b11111110, 0b11111111,
                          0b11111111, 0b11111110, 0b11111110, 0b11111111,
                          0b11111111, 0b11111000, 0b00000000, 0b00000000,
                          0b11111111, 0b11111110, 0b11111110, 0b11111111};

   const uint8_t numset[4][6] = {
    {0b00011000,
     0b00111000,
     0b00011000,
     0b00011000,
     0b00011000,
     0b01111110},

    {0b00111100,
     0b01100110,
     0b00001100,
     0b00011000,
     0b00110000,
     0b01111110},

    {0b01111110,
     0b00001100,
     0b00011000,
     0b00001100,
     0b01100110,
     0b00111100},

    {0b00001100,
     0b00011100,
     0b00111100,
     0b01101100,
     0b01111110,
     0b00001100}
    };

  /*
    DCD Device:
    Offset      Value   Sample Value from HD20
    0   0x83
    1   0x00
    2-5 Status
    6-7 Device type     0x0001
    8-9 Device manufacturer     0x0001
    10  Device characteristics bit field (see below)    0xE6
    11-13       Number of blocks        0x009835
    14-15       Number of spare blocks  0x0045
    16-17       Number of bad blocks    0x0001
    18-69       Manufacturer reserved
    70-197      Icon (see below)
    198-325     Icon mask (see below)
    326 Device location string length
    327-341     Device location string
    342 Checksum

    The device characteristics bit field is defined as follows:
    Value       Meaning
    0x80        Mountable
    0x40        Readable
    0x20        Writable
    0x10        Ejectable (see below)
    0x08        Write protected
    0x04        Icon included
    0x02        Disk in place (see below)

    The "ejectable" and "disk in place" bits are ostensibly intended to support removable media, however no mechanism for ejecting disks is known to exist in the protocol.
*/
  payload[7] = 1;
  payload[9] = 1;
  payload[10] = 0x80 | 0x40 | 0x20 | 0x04 | 0x02; // real HD20 says 0xe6, which is same;
  if (isReadOnly()) {payload[10] |= 0x08;};
  // no way to eject DCD's, so 0x10 and 0x02 cannot change.

  u24be_t blocks;
  blocks = sizeInBlocks();
  memcpy(&payload[11], &blocks, sizeof(blocks));

  memcpy(&payload[70], icon, sizeof(icon));
  for (int i = 0 ; i < 6 ; i++)
  {
    payload[70+96+4*i]=~numset[(diskNumber()-'0') & 3][i];
  }
  memset(&payload[198], 0xff, 128);
  payload[326] = 10; // seems to be limited to 12 chars
  strcpy((char*)&payload[327],"FujiNet_D");
  payload[336] = diskNumber()+1;
}

void MacHD20::process(mac_cmd_t cmd)
{
  u24be_t block;
  ByteBuffer buffer;

  switch (cmd)
  {
  case 'R':
    SYSTEM_BUS.read_exact(&block, sizeof(block));
    Debug_printf("\nDCD sector request: %06lx", static_cast<unsigned long>(block));
    if (!isMounted())
    {
      Debug_printf("\nDCD read with no media mounted");
      buffer.assign(MAC_BLOCK_SIZE, 0);
    }
    else if (volume().readBlock(block, buffer).is_error())
    {
      Debug_printf("\nError Reading Sector %06lx", static_cast<unsigned long>(block));
      actErrors = actErrors + 1;
      buffer.assign(MAC_BLOCK_SIZE, 0);
    }
    else
      actReads = actReads + 1;
    SYSTEM_BUS.write(buffer.data(), MAC_BLOCK_SIZE);
    break;
  case 'T':
    actStatus = actStatus + 1;
    buffer.assign(MAC_BLOCK_SIZE, 0);
    dcdStatus(buffer.data());
    Debug_printf("\nSending STATUS block");
    SYSTEM_BUS.write(&buffer[6], 336); // status info block is 336 char's without header and checksum
    break;
  case 'W':
    buffer.resize(MAC_BLOCK_SIZE);
    SYSTEM_BUS.read_exact(&block, sizeof(block));
    SYSTEM_BUS.read_exact(buffer.data(), buffer.size());
    Debug_printf("\nDCD sector write: %06lx", static_cast<unsigned long>(block));
    if (!isMounted() || volume().writeBlock(block, buffer).is_error())
    {
      Debug_printf("\nError Writing Sector %06lx", static_cast<unsigned long>(block));
      actErrors = actErrors + 1;
      SYSTEM_BUS.write(static_cast<uint8_t>('e'));
    }
    else
    {
      actWrites = actWrites + 1;
      SYSTEM_BUS.write(static_cast<uint8_t>('w'));
    }
    break;
  default:
    break;
  }
}

#endif // BUILD_MAC
