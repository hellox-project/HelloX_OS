#include "mkmedia/vhd.h"

#include <cstring>
#include <ctime>

#include "mkmedia/block_device.h"
#include "mkmedia/log.h"

namespace mkmedia {

static inline void wr32be(uint8_t* p, uint32_t v) {
  p[0] = (uint8_t)(v >> 24); p[1] = (uint8_t)(v >> 16);
  p[2] = (uint8_t)(v >> 8); p[3] = (uint8_t)v;
}
static inline void wr64be(uint8_t* p, uint64_t v) {
  wr32be(p, (uint32_t)(v >> 32));
  wr32be(p + 4, (uint32_t)v);
}

static uint32_t vhdGeometry(uint64_t bytes) {
  uint64_t totalSectors = bytes / 512;
  uint32_t cyl = 0, heads = 0, sectors = 0;
  if (totalSectors > (uint64_t)65535 * 16 * 255) {
    cyl = 65535; heads = 16; sectors = 255;
  } else if (totalSectors >= (uint64_t)65535 * 16 * 63) {
    sectors = 255; heads = 16; cyl = (uint32_t)(totalSectors / ((uint64_t)sectors * heads));
  } else {
    sectors = 17; heads = 4; cyl = (uint32_t)(totalSectors / ((uint64_t)sectors * heads));
    if (cyl > 1024) {
      sectors = 31; heads = 16; cyl = (uint32_t)(totalSectors / ((uint64_t)sectors * heads));
      if (cyl > 16384) {
        sectors = 63; heads = 16; cyl = (uint32_t)(totalSectors / ((uint64_t)sectors * heads));
      }
    }
  }
  if (cyl > 65535) cyl = 65535;
  return (cyl << 16) | (heads << 8) | sectors;
}

void buildVhdFooter(uint64_t diskBytes, bool reproducible, uint8_t out[512]) {
  memset(out, 0, 512);
  memcpy(out, "conectix", 8);
  wr32be(out + 8, 0x00000002);   // features: reserved
  wr32be(out + 12, 0x00010000);  // file format version 1.0
  wr64be(out + 16, 0xFFFFFFFFFFFFFFFFull);  // fixed disk has no data offset

  const uint64_t epoch2000 = 946684800ull;
  uint32_t timestamp = 0;
  if (!reproducible) {
    std::time_t now = std::time(nullptr);
    if ((uint64_t)now > epoch2000) timestamp = (uint32_t)((uint64_t)now - epoch2000);
  } else {
    timestamp = 0;
  }
  wr32be(out + 24, timestamp);

  memcpy(out + 28, "mkmm", 4);   // creator application
  wr32be(out + 32, 0x00010000);  // creator version
  memcpy(out + 36, "Wi2k", 4);   // creator host OS
  wr64be(out + 40, diskBytes);   // original size
  wr64be(out + 48, diskBytes);   // current size
  wr32be(out + 56, vhdGeometry(diskBytes));
  wr32be(out + 60, 0x00000002);  // disk type: fixed

  // Unique id.
  if (reproducible) {
    static const uint8_t fixedId[16] = {0x48, 0x65, 0x6c, 0x6c, 0x6f, 0x58, 0x20, 0x56,
                                        0x31, 0x2e, 0x39, 0x31, 0x20, 0x56, 0x48, 0x44};
    memcpy(out + 68, fixedId, 16);
  } else {
    uint64_t seed = (uint64_t)std::time(nullptr) ^ ((uint64_t)diskBytes << 13);
    for (int i = 0; i < 16; i++) {
      seed = seed * 6364136223846793005ull + 1442695040888963407ull;
      out[68 + i] = (uint8_t)(seed >> 33);
    }
  }
  out[84] = 0;  // saved state

  // Checksum: one's complement of the sum of all bytes with checksum = 0.
  uint32_t sum = 0;
  for (int i = 0; i < 512; i++) sum += out[i];
  wr32be(out + 64, ~sum);
}

bool writeVhdFooter(IBlockDevice& dev, uint64_t diskBytes, bool reproducible,
                    std::string& err) {
  uint8_t footer[512];
  buildVhdFooter(diskBytes, reproducible, footer);
  if (!dev.write(diskBytes, footer, sizeof(footer))) {
    err = "failed to write VHD footer";
    return false;
  }
  if (!dev.flush()) { err = "flush failed after VHD footer"; return false; }
  log_info("wrote fixed VHD footer (%llu-byte disk)", (unsigned long long)diskBytes);
  return true;
}

}  // namespace mkmedia
