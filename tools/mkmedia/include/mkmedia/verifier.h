// mkmedia - read-back verifier.
#pragma once
#include <cstdint>
#include <string>
#include "mkmedia/types.h"

namespace mkmedia {
class IBlockDevice;
struct Config;

// Verify an image/device: MBR/partition, BPB, FSInfo, FAT mirror and the
// required OS loader files. If cfg.srcDir exists, recursively compare file
// sizes (and CRC32) against the source tree.
bool verifyImage(IBlockDevice& dev, const Config& cfg, std::string& err);

// List the FAT32 tree.
bool listImage(IBlockDevice& dev, std::string& err);

}  // namespace mkmedia
