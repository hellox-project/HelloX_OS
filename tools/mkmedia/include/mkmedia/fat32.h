// mkmedia - FAT32 geometry, formatter and writer.
#pragma once
#include <cstdint>
#include <string>
#include <vector>
#include "mkmedia/types.h"

namespace mkmedia {
class IBlockDevice;
struct Config;

struct Fat32Geometry {
  uint32_t sectorSize = kSectorSize;
  uint8_t secPerClus = 1;
  uint16_t reserved = 32;
  uint8_t numFats = 2;
  uint32_t fatSz = 0;         // sectors per FAT
  uint32_t totalSectors = 0;  // volume size (partition), sectors
  uint32_t clusterCount = 0;  // number of data clusters
  uint32_t rootCluster = 2;
  uint32_t fsinfoSector = 1;
  uint32_t backupBootSector = 6;
  uint32_t backupFsinfoSector = 7;

  uint32_t clusterBytes() const { return (uint32_t)secPerClus * sectorSize; }
  uint64_t dataStartSector() const {
    return (uint64_t)reserved + (uint64_t)numFats * fatSz;
  }
};

// Compute a spec-compliant FAT32 geometry for a partition of volumeSectors.
// Chooses cluster size near a size-appropriate default while keeping the
// cluster count within FAT32 limits. On success g.totalSectors may be
// aligned down from volumeSectors.
bool computeGeometry(uint32_t sectorSize, uint64_t volumeSectors,
                     Fat32Geometry& g, std::string& err);

// Formats and populates a FAT32 partition. Layout:
//   partLba           : VBR/BPB
//   partLba+1         : FSInfo
//   partLba+6         : backup boot sector
//   partLba+7         : backup FSInfo
//   partLba+32 ...    : FAT1, FAT2
//   data ...          : clusters (root = cluster 2)
class Fat32Volume {
 public:
  Fat32Volume(IBlockDevice& dev, uint64_t partLba, const Fat32Geometry& g,
              const Config& cfg);
  ~Fat32Volume();

  bool format(std::string& err);
  bool importTree(const std::string& srcDir, std::string& err);
  bool finalize(std::string& err);

  const Fat32Geometry& geometry() const { return geo_; }

 private:
  struct Dir {
    uint32_t start = 0;
    uint32_t parent = 0;
    std::vector<uint8_t> entries;
    std::vector<std::string> shortNames;  // 11-byte names, uppercased
  };

  uint64_t clusterByteOffset(uint32_t clus) const;
  uint32_t allocCluster();
  bool allocClusters(uint32_t count, std::vector<uint32_t>& out);
  bool writeCluster(uint32_t clus, const uint8_t* data, uint32_t len);
  bool readCluster(uint32_t clus, std::vector<uint8_t>& out);
  void setFat(uint32_t clus, uint32_t value);

  bool writeBpb(std::string& err);
  bool writeFsinfo(std::string& err);
  bool flushFat(std::string& err);

  bool buildShortName(const std::string& name, bool isDir,
                      const std::string& forced, Dir& dir,
                      uint8_t outShort[11], bool& needLfn);
  void appendLfn(Dir& dir, const std::string& name, const uint8_t shortName[11]);
  void appendShortEntry(Dir& dir, const uint8_t shortName[11], uint8_t attr,
                        uint32_t firstCluster, uint32_t size);
  bool flushDir(Dir& dir, std::string& err);
  bool processDir(Dir& dir, const std::string& srcDir, bool isRoot,
                  std::string& err);
  bool writeFileData(const std::string& path, uint32_t& firstCluster,
                     uint32_t& size, std::string& err);

  IBlockDevice& dev_;
  uint64_t partLba_;
  Fat32Geometry geo_;
  Config& cfg_;
  std::vector<uint32_t> fat_;
  uint32_t freeCount_ = 0;
  uint32_t nextFree_ = 2;
  uint32_t volumeId_ = 0;
  bool formatted_ = false;
};

}  // namespace mkmedia
