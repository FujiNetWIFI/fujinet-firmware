#ifdef BUILD_MAC
#include "MacHD20.h"
#include "../../media/mac/mediaTypeSIT.h"
#include "../../include/debug.h"
#include <cstring>

MediaType *MacHD20::createMedia(mediatype_t type)
{
  if (type == MEDIATYPE_SIT)
    return new MediaTypeSIT(false, _archiveEntry);
  return MediaType::create(type, false);
}

void MacHD20::mediaMounted()
{
  // the media decides how many blocks the Mac sees (drive images only
  // expose their HFS partition, DC42 images strip their header)
  _diskSizeInBlocks = _media->num_blocks;
  SYSTEM_BUS.add_dcd_mount(id());
}

void MacHD20::unmount()
{
  if (_media != nullptr)
  {
    _media->unmount();
    _media.reset();
    SYSTEM_BUS.rem_dcd_mount(id());
  }
  device_active = false;
}

void MacHD20::flushIfIdle()
{
  if (_media != nullptr)
    _media->flush_if_idle();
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

  payload[11] = (_diskSizeInBlocks >> 16) & 0xff;
  payload[12] = (_diskSizeInBlocks >> 8) & 0xff;
  payload[13] = _diskSizeInBlocks & 0xff;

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
  uint32_t sector_num;
  uint8_t buffer[512];
  uint8_t s[3];

  switch (cmd)
  {
  case 'R':
    SYSTEM_BUS.read_exact(s, 3);
    if (_media == nullptr)
    {
      Debug_printf("\nDCD read with no media mounted");
      memset(buffer, 0, sizeof(buffer));
      SYSTEM_BUS.write(buffer, sizeof(buffer));
      break;
    }
    sector_num = ((uint32_t)s[0] << 16) + ((uint32_t)s[1] << 8) + (uint32_t)s[2];
    Debug_printf("\nDCD sector request: %06lx", sector_num);
    if (_media->read(sector_num, buffer))
    {
      Debug_printf("\nError Reading Sector %06lx",sector_num);
      actErrors = actErrors + 1;
    }
    else
      actReads = actReads + 1;
    // todo: error handling
    SYSTEM_BUS.write(buffer, sizeof(buffer));
    break;
  case 'T':
    actStatus = actStatus + 1;
    // flush the write cache before the Mac looks at status
    if (_media != nullptr)
      _media->flush();
    memset(buffer,0,sizeof(buffer));
    dcdStatus(buffer);
    Debug_printf("\nSending STATUS block");
    SYSTEM_BUS.write(&buffer[6], 336); // status info block is 336 char's without header and checksum
    break;
  case 'W':
    // code on PICO:
    // uart_putc_raw(UART_ID, 'W');
    // uart_putc_raw(UART_ID, (sector >> 16) & 0xff);
    // uart_putc_raw(UART_ID, (sector >> 8) & 0xff);
    // uart_putc_raw(UART_ID, sector & 0xff);
    // sector++;
    // uart_write_blocking(UART_ID, &payload[26], 512);
    SYSTEM_BUS.read_exact(s, 3);
    SYSTEM_BUS.read_exact(buffer, sizeof(buffer));
    sector_num = ((uint32_t)s[0] << 16) + ((uint32_t)s[1] << 8) + (uint32_t)s[2];
    Debug_printf("\nDCD sector write: %06lx", sector_num);
    if (_media == nullptr || isReadOnly() || _media->write(sector_num, buffer))
    {
      Debug_printf("\nError Writing Sector %06lx", sector_num);
      actErrors = actErrors + 1;
      SYSTEM_BUS.write((uint8_t)'e');
    }
    else
    {
      actWrites = actWrites + 1;
      SYSTEM_BUS.write((uint8_t)'w');
    }
    break;
  default:
    break;
  }
}

#endif // BUILD_MAC
