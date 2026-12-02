// mkmedia - fixed VHD footer.
#pragma once
#include <cstdint>
#include <string>
#include "mkmedia/types.h"

namespace mkmedia {
class IBlockDevice;

// Build the 512-byte fixed-VHD footer for a disk of diskBytes.
void buildVhdFooter(uint64_t diskBytes, bool reproducible, uint8_t out[512]);

// Write the footer at the end of the disk payload (diskBytes offset).
bool writeVhdFooter(IBlockDevice& dev, uint64_t diskBytes, bool reproducible,
                    std::string& err);

}  // namespace mkmedia
