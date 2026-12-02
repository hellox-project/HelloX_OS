// mkmedia - media builder configuration.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace mkmedia {

enum class Target { Vhd, Raw, Usb, Verify, List, Ls };

struct Config {
  Target target = Target::Vhd;

  // Output for vhd/raw.
  std::string out;
  // Physical device spec (Windows: "2" or "\\\\.\\PhysicalDrive2";
  // Linux: "/dev/sdX").
  std::string device;

  // VHD/raw virtual disk size (default 256 MiB).
  uint64_t sizeBytes = 256ull * 1024 * 1024;

  // First FAT32 partition LBA (1 MiB aligned by default).
  uint32_t partOffset = 2048;

  // FAT32 volume label (11 chars max).
  std::string label = "HX_SYSTEM";

  // Volume serial; 0 => derived (or fixed when reproducible).
  uint32_t volumeId = 0;

  // Source tree imported verbatim into the FAT32 root.
  std::string srcDir = "bin/import";
  // Boot sector (fat32bs) image, copied to LBA0.
  std::string bootsectPath = "bin/bootsect";

  bool force = false;
  bool dryRun = false;
  bool verify = false;
  bool reproducible = false;
  bool rawLoader = false;  // also write raw osloadr at LBA2 (legacy)
  std::vector<std::string> excludes;

  // Parsed from command line.
  std::string cmdline;
};

}  // namespace mkmedia
