#include "MSXDiskImage.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <memory>
#include <new>
#include <span>

#include "../../include/debug.h"
#include "fnFS.h"
#include "fnSystem.h"
#include "fsFlash.h"

namespace
{

constexpr uint8_t SECTORS_PER_CLUSTER = 2;
constexpr uint16_t CLUSTER_SIZE = MSXDiskImage::SECTOR_SIZE * SECTORS_PER_CLUSTER;
constexpr uint8_t RESERVED_SECTORS = 1;
constexpr uint8_t FAT_COUNT = 2;
constexpr uint16_t ROOT_ENTRIES = 112;
constexpr uint8_t DIR_ENTRY_SIZE = 32;
constexpr uint16_t ROOT_SECTORS = ROOT_ENTRIES * DIR_ENTRY_SIZE / MSXDiskImage::SECTOR_SIZE;
constexpr uint8_t SECTORS_PER_TRACK = 9;
constexpr uint16_t FIRST_DATA_CLUSTER = 2;
constexpr uint16_t FAT_END_OF_CHAIN = 0xFFF;
constexpr uint8_t ATTR_ARCHIVE = 0x20;
constexpr uint8_t BOOT_JUMP_SHORT = 0xEB;
constexpr uint8_t BOOT_JUMP_NEAR = 0xE9;

// Where the volume ID and serial sit in the Nextor / MSX-DOS 2 boot sector.
constexpr size_t BOOT_VOLUME_ID_OFFSET = 0x20;
constexpr char BOOT_VOLUME_ID[6] = {'V', 'O', 'L', '_', 'I', 'D'};
constexpr size_t BOOT_SERIAL_OFFSET = 0x27;

// The BIOS parameter block from the start of the boot sector.
struct BootSectorBPB
{
    uint8_t jump[3];
    char oemName[8];
    u16le_t bytesPerSector;
    uint8_t sectorsPerCluster;
    u16le_t reservedSectors;
    uint8_t fatCount;
    u16le_t rootEntries;
    u16le_t totalSectors;
    uint8_t mediaDescriptor;
    u16le_t sectorsPerFAT;
    u16le_t sectorsPerTrack;
    u16le_t headCount;
    u16le_t hiddenSectors;
} __attribute__((packed));
static_assert(sizeof(BootSectorBPB) == 0x1E, "BootSectorBPB must end at 0x1E");

struct DirectoryEntry
{
    char name[11];
    uint8_t attributes;
    uint8_t reserved[10];
    u16le_t time;
    u16le_t date;
    u16le_t startCluster;
    u32le_t size;
} __attribute__((packed));
static_assert(sizeof(DirectoryEntry) == DIR_ENTRY_SIZE, "DirectoryEntry must be 32 bytes");

struct SystemFile
{
    const char *path; // Under the templates' /msx/ directory
    const char *name; // 11 characters, space padded
};

constexpr const char *BOOT_SECTOR_PATH = "/msx/bootsect.bin";
constexpr size_t MAX_SYSTEM_FILES = 4;

constexpr SystemFile MSXDOS1_FILES[] = {
    {"msxdos/MSXDOS.SYS", "MSXDOS  SYS"},
    {"msxdos/COMMAND.COM", "COMMAND COM"},
};

// Nextor falls back to MSX-DOS 1 mode without a memory mapper, and then boots MSXDOS.SYS.
constexpr SystemFile NEXTOR_FILES[] = {
    {"nextor/NEXTOR.SYS", "NEXTOR  SYS"},
    {"nextor/COMMAND3.COM", "COMMAND3COM"},
    {"msxdos/MSXDOS.SYS", "MSXDOS  SYS"},
    {"msxdos/COMMAND.COM", "COMMAND COM"},
};

struct DosFiles
{
    MSXDiskImage::DOS dos;
    std::span<const SystemFile> files;
};

constexpr DosFiles DOS_FILES[] = {
    {MSXDiskImage::DOS::NONE, {}},
    {MSXDiskImage::DOS::MSXDOS1, MSXDOS1_FILES},
    {MSXDiskImage::DOS::NEXTOR, NEXTOR_FILES},
};
static_assert(sizeof(NEXTOR_FILES) / sizeof(NEXTOR_FILES[0]) <= MAX_SYSTEM_FILES);

struct Geometry
{
    uint8_t media;
    uint8_t heads;
    uint8_t sectorsPerFAT;
};

success_is_true geometryFor(uint32_t numBlocks, Geometry &geometry)
{
    switch (numBlocks)
    {
    case MSXDiskImage::BLOCKS_360K:
        geometry = {0xF8, 1, 2};
        RETURN_SUCCESS_AS_TRUE();
    case MSXDiskImage::BLOCKS_720K:
        geometry = {0xF9, 2, 3};
        RETURN_SUCCESS_AS_TRUE();
    default:
        RETURN_ERROR_AS_FALSE();
    }
}

using FilePtr = std::unique_ptr<FILE, int (*)(FILE *)>;

FilePtr open_template(FileSystem &templates, const char *path)
{
    return FilePtr(templates.file_open(path, "rb"), fclose);
}

// FileSystem::filesize(const char *) ignores the flash base path, so it can't be used here.
success_is_true template_size(FileSystem &templates, const char *path, uint32_t &size)
{
    FilePtr file = open_template(templates, path);
    if (file == nullptr)
    {
        Debug_printf("Could not open %s\n", path);
        RETURN_ERROR_AS_FALSE();
    }
    return FileSystem::filesize(file.get()).to(&size);
}

success_is_true template_path(const char *name, char (&path)[48])
{
    RETURN_SUCCESS_IF(snprintf(path, sizeof(path), "/msx/%s", name) < static_cast<int>(sizeof(path)));
}

void set_fat_entry(uint8_t *fat, uint16_t cluster, uint16_t value)
{
    size_t offset = cluster * 3 / 2;
    if (cluster % 2 == 0)
    {
        fat[offset] = value & 0xFF;
        fat[offset + 1] = (fat[offset + 1] & 0xF0) | (value >> 8);
    }
    else
    {
        fat[offset] = (fat[offset] & 0x0F) | ((value & 0x0F) << 4);
        fat[offset + 1] = value >> 4;
    }
}

size_t clusters_for(size_t bytes)
{
    return (bytes + CLUSTER_SIZE - 1) / CLUSTER_SIZE;
}

success_is_true write_all(fnFile *fileh, const void *data, size_t length)
{
    RETURN_SUCCESS_IF(length == 0 || fnio::fwrite(data, 1, length, fileh) == length);
}

success_is_true write_zeros(fnFile *fileh, size_t length)
{
    const uint8_t zeros[MSXDiskImage::SECTOR_SIZE] = {0};
    while (length > 0)
    {
        size_t chunk = std::min(length, sizeof(zeros));
        if (write_all(fileh, zeros, chunk).is_error())
            RETURN_ERROR_AS_FALSE();
        length -= chunk;
    }
    RETURN_SUCCESS_AS_TRUE();
}

success_is_true bootSectorUsable(const uint8_t (&bootSector)[MSXDiskImage::SECTOR_SIZE])
{
    RETURN_SUCCESS_IF((bootSector[0] == BOOT_JUMP_SHORT || bootSector[0] == BOOT_JUMP_NEAR)
                      && memcmp(bootSector + BOOT_VOLUME_ID_OFFSET, BOOT_VOLUME_ID,
                                sizeof(BOOT_VOLUME_ID))
                             == 0);
}

success_is_true read_boot_sector(FileSystem &templates, uint8_t (&bootSector)[MSXDiskImage::SECTOR_SIZE])
{
    uint32_t size;
    if (template_size(templates, BOOT_SECTOR_PATH, size).is_error()
        || size != MSXDiskImage::SECTOR_SIZE)
    {
        Debug_print("Bad MSX boot sector\n");
        RETURN_ERROR_AS_FALSE();
    }

    FilePtr file = open_template(templates, BOOT_SECTOR_PATH);
    RETURN_SUCCESS_IF(file != nullptr
                      && fread(bootSector, 1, sizeof(bootSector), file.get()) == sizeof(bootSector));
}

success_is_true filesFor(MSXDiskImage::DOS dos, std::span<const SystemFile> &files)
{
    for (const DosFiles &entry : DOS_FILES)
    {
        if (entry.dos == dos)
        {
            files = entry.files;
            RETURN_SUCCESS_AS_TRUE();
        }
    }
    Debug_print("Unknown MSX DOS\n");
    RETURN_ERROR_AS_FALSE();
}

void set_boot_parameters(uint8_t (&boot)[MSXDiskImage::SECTOR_SIZE], const Geometry &geometry,
                         uint32_t numBlocks, uint32_t volumeSerial)
{
    BootSectorBPB bpb;
    memcpy(&bpb, boot, sizeof(bpb));
    bpb.bytesPerSector = MSXDiskImage::SECTOR_SIZE;
    bpb.sectorsPerCluster = SECTORS_PER_CLUSTER;
    bpb.reservedSectors = RESERVED_SECTORS;
    bpb.fatCount = FAT_COUNT;
    bpb.rootEntries = ROOT_ENTRIES;
    bpb.totalSectors = numBlocks;
    bpb.mediaDescriptor = geometry.media;
    bpb.sectorsPerFAT = geometry.sectorsPerFAT;
    bpb.sectorsPerTrack = SECTORS_PER_TRACK;
    bpb.headCount = geometry.heads;
    bpb.hiddenSectors = 0;
    memcpy(boot, &bpb, sizeof(bpb));
    u32le_t serial;
    serial = volumeSerial;
    memcpy(boot + BOOT_SERIAL_OFFSET, &serial, sizeof(serial));
}

// Writes the root directory entries for files laid out one after another from the first cluster.
success_is_true write_directory(fnFile *fileh, std::span<const SystemFile> files,
                                const uint32_t (&sizes)[MAX_SYSTEM_FILES], uint16_t dosDate,
                                uint16_t dosTime)
{
    uint16_t nextCluster = FIRST_DATA_CLUSTER;
    for (size_t idx = 0; idx < files.size(); idx++)
    {
        size_t used = clusters_for(sizes[idx]);
        DirectoryEntry entry = {};
        memcpy(entry.name, files[idx].name, sizeof(entry.name));
        entry.attributes = ATTR_ARCHIVE;
        entry.time = dosTime;
        entry.date = dosDate;
        entry.startCluster = used > 0 ? nextCluster : 0;
        entry.size = sizes[idx];
        if (write_all(fileh, &entry, sizeof(entry)).is_error())
            RETURN_ERROR_AS_FALSE();
        nextCluster += used;
    }
    return write_zeros(fileh, (ROOT_ENTRIES - files.size()) * DIR_ENTRY_SIZE);
}

// Copies a template through buffer, and fails if it isn't size bytes long.
success_is_true copy_file(FileSystem &templates, const char *path, uint32_t size, fnFile *fileh,
                          uint8_t (&buffer)[MSXDiskImage::SECTOR_SIZE])
{
    FilePtr file = open_template(templates, path);
    if (file == nullptr)
        RETURN_ERROR_AS_FALSE();

    uint32_t copied = 0;
    size_t got;
    while ((got = fread(buffer, 1, sizeof(buffer), file.get())) > 0)
    {
        if (copied + got > size || write_all(fileh, buffer, got).is_error())
            RETURN_ERROR_AS_FALSE();
        copied += got;
    }
    RETURN_SUCCESS_IF(copied == size);
}

// DOS date and time are 0 until the clock is set.
void dos_timestamp(uint16_t &date, uint16_t &time)
{
    date = 0;
    time = 0;

    time_t now = ::time(nullptr);
    const struct tm *local = localtime(&now);
    if (local == nullptr || local->tm_year + 1900 < 2000)
        return;
    date = ((local->tm_year + 1900 - 1980) << 9) | ((local->tm_mon + 1) << 5) | local->tm_mday;
    time = (local->tm_hour << 11) | (local->tm_min << 5) | (local->tm_sec / 2);
}

} // namespace

success_is_true MSXDiskImage::create(fnFile *fileh, uint32_t numBlocks, DOS dos)
{
    uint16_t dosDate, dosTime;
    dos_timestamp(dosDate, dosTime);
    return create(fileh, numBlocks, dos, fsFlash, fnSystem.random(), dosDate, dosTime);
}

success_is_true MSXDiskImage::create(fnFile *fileh, uint32_t numBlocks, DOS dos,
                                     FileSystem &templates, uint32_t volumeSerial,
                                     uint16_t dosDate, uint16_t dosTime)
{
    Geometry geometry{};
    std::span<const SystemFile> files;
    uint8_t sector[SECTOR_SIZE];
    if (geometryFor(numBlocks, geometry).is_error() || filesFor(dos, files).is_error()
        || read_boot_sector(templates, sector).is_error()
        || bootSectorUsable(sector).is_error())
        RETURN_ERROR_AS_FALSE();

    uint32_t dataStart = RESERVED_SECTORS + FAT_COUNT * geometry.sectorsPerFAT + ROOT_SECTORS;
    size_t clusterCount = (numBlocks - dataStart) / SECTORS_PER_CLUSTER;

    size_t fatBytes = geometry.sectorsPerFAT * SECTOR_SIZE;
    std::unique_ptr<uint8_t[]> fat(new (std::nothrow) uint8_t[fatBytes]());
    if (fat == nullptr)
        RETURN_ERROR_AS_FALSE();
    set_fat_entry(fat.get(), 0, 0xF00 | geometry.media);
    set_fat_entry(fat.get(), 1, FAT_END_OF_CHAIN);

    uint32_t sizes[MAX_SYSTEM_FILES] = {};
    char paths[MAX_SYSTEM_FILES][48];
    uint16_t nextCluster = FIRST_DATA_CLUSTER;
    for (size_t idx = 0; idx < files.size(); idx++)
    {
        if (template_path(files[idx].path, paths[idx]).is_error()
            || template_size(templates, paths[idx], sizes[idx]).is_error())
            RETURN_ERROR_AS_FALSE();

        size_t used = clusters_for(sizes[idx]);
        if (nextCluster - FIRST_DATA_CLUSTER + used > clusterCount)
            RETURN_ERROR_AS_FALSE();

        for (size_t link = 0; link < used; link++, nextCluster++)
            set_fat_entry(fat.get(), nextCluster,
                          link + 1 < used ? nextCluster + 1 : FAT_END_OF_CHAIN);
    }

    set_boot_parameters(sector, geometry, numBlocks, volumeSerial);
    if (write_all(fileh, sector, sizeof(sector)).is_error())
        RETURN_ERROR_AS_FALSE();
    for (uint8_t copy = 0; copy < FAT_COUNT; copy++)
        if (write_all(fileh, fat.get(), fatBytes).is_error())
            RETURN_ERROR_AS_FALSE();
    if (write_directory(fileh, files, sizes, dosDate, dosTime).is_error())
        RETURN_ERROR_AS_FALSE();

    uint64_t written = static_cast<uint64_t>(dataStart) * SECTOR_SIZE;
    for (size_t idx = 0; idx < files.size(); idx++)
    {
        size_t padding = clusters_for(sizes[idx]) * CLUSTER_SIZE - sizes[idx];
        if (copy_file(templates, paths[idx], sizes[idx], fileh, sector).is_error()
            || write_zeros(fileh, padding).is_error())
            RETURN_ERROR_AS_FALSE();
        written += sizes[idx] + padding;
    }

    return write_zeros(fileh, static_cast<uint64_t>(numBlocks) * SECTOR_SIZE - written);
}
