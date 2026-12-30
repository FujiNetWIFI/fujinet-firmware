#ifndef SIO_DISKSTATUS_H
#define SIO_DISKSTATUS_H

#include <cstdint>

// The bits of the first two bytes an Atari drive answers STATUS with. The
// controller byte is sent inverted, as the FDC reports it.
constexpr uint8_t DISK_CTRL_STATUS_CLEAR = 0x00;
constexpr uint8_t DISK_CTRL_STATUS_BUSY = 0x01;
constexpr uint8_t DISK_CTRL_STATUS_DATA_PENDING = 0x02;
constexpr uint8_t DISK_CTRL_STATUS_DATA_LOST = 0x04;
constexpr uint8_t DISK_CTRL_STATUS_CRC_ERROR = 0x08;
constexpr uint8_t DISK_CTRL_STATUS_SECTOR_MISSING = 0x10;
constexpr uint8_t DISK_CTRL_STATUS_SECTOR_DELETED = 0x20;
constexpr uint8_t DISK_CTRL_STATUS_WRITE_PROTECT_ERROR = 0x40;

constexpr uint8_t DISK_DRIVE_STATUS_CLEAR = 0x00;
constexpr uint8_t DISK_DRIVE_STATUS_RCV_ERR_CMD_FRAME = 0x01;
constexpr uint8_t DISK_DRIVE_STATUS_RCV_ERR_DAT_FRAME = 0x02;
constexpr uint8_t DISK_DRIVE_STATUS_PUT_FAILED = 0x04;
constexpr uint8_t DISK_DRIVE_STATUS_WRITE_PROTECT_ERROR = 0x08;
constexpr uint8_t DISK_DRIVE_STATUS_MOTOR_RUNNING = 0x10;
constexpr uint8_t DISK_DRIVE_STATUS_DOUBLE_DENSITY = 0x20;
constexpr uint8_t DISK_DRIVE_STATUS_DOUBLE_SIDED = 0x40;
constexpr uint8_t DISK_DRIVE_STATUS_ENHANCED_DENSITY = 0x80;

#endif /* SIO_DISKSTATUS_H */
