// mkmedia - boot sector / partition table installer.
#pragma once
#include <cstdint>
#include <string>
#include "mkmedia/types.h"

namespace mkmedia {
class IBlockDevice;
struct Fat32Geometry;

// Load the 512-byte boot sector (fat32bs) from disk.
bool loadBootSector(const std::string& path, uint8_t out[kSectorSize], std::string& err);

// Write LBA0 with the boot code plus an active FAT32-LBA partition entry.
bool installBootSector(IBlockDevice& dev, const uint8_t bootSector[kSectorSize],
                       uint32_t partLba, uint32_t partSectors, std::string& err);

}  // namespace mkmedia
