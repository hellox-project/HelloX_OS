#include "mkmedia/boot.h"

#include <cstring>
#include <fstream>
#include <vector>

#include "mkmedia/block_device.h"
#include "mkmedia/log.h"

namespace mkmedia {

bool loadBootSector(const std::string& path, uint8_t out[kSectorSize], std::string& err) {
  std::ifstream f(path, std::ios::binary);
  if (!f) { err = "cannot open boot sector: " + path; return false; }
  f.read((char*)out, kSectorSize);
  if (f.gcount() < (std::streamsize)kSectorSize) {
    err = "boot sector is shorter than 512 bytes: " + path;
    return false;
  }
  if (out[510] != 0x55 || out[511] != 0xAA) {
    log_warn("boot sector %s has no 0x55AA signature (got %02X%02X)", path.c_str(),
             out[511], out[510]);
  }
  return true;
}

static void lbaToChs(uint32_t lba, uint8_t out[3]) {
  const uint32_t heads = 255, spt = 63;
  uint32_t cyl = lba / (heads * spt);
  uint32_t rem = lba % (heads * spt);
  uint32_t head = rem / spt;
  uint32_t sector = rem % spt + 1;
  if (cyl > 1023) { cyl = 1023; head = 254; sector = 63; }
  out[0] = (uint8_t)head;
  out[1] = (uint8_t)((sector & 0x3F) | ((cyl >> 2) & 0xC0));
  out[2] = (uint8_t)(cyl & 0xFF);
}

bool installBootSector(IBlockDevice& dev, const uint8_t bootSector[kSectorSize],
                       uint32_t partLba, uint32_t partSectors, std::string& err) {
  if (partSectors == 0) { err = "empty partition"; return false; }

  uint8_t sec[kSectorSize];
  memcpy(sec, bootSector, kSectorSize);

  // Clear the gap (LBA1 .. partLba-1) so stale partition tables cannot confuse a BIOS.
  {
    uint8_t zero[kSectorSize] = {0};
    for (uint32_t lba = 1; lba < partLba; lba++) {
      if (!dev.write((uint64_t)lba * kSectorSize, zero, kSectorSize)) {
        err = "failed to clear reserved gap";
        return false;
      }
    }
  }

  uint8_t* pe = sec + 0x1BE;
  memset(pe, 0, 16);
  pe[0] = 0x80;  // active
  lbaToChs(partLba, pe + 1);
  pe[4] = 0x0C;  // FAT32 LBA
  lbaToChs(partLba + partSectors - 1, pe + 5);
  wr32(pe + 8, partLba);
  wr32(pe + 12, partSectors);

  sec[510] = 0x55;
  sec[511] = 0xAA;

  if (!dev.write(0, sec, kSectorSize)) {
    err = "failed to write boot sector at LBA0";
    return false;
  }
  log_info("installed boot sector: partition LBA=%u sectors=%u", partLba, partSectors);
  return true;
}

}  // namespace mkmedia
