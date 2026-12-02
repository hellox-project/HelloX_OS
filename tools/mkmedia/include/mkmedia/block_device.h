// mkmedia - block device abstraction.
#pragma once
#include <cstdint>
#include <memory>
#include <string>
#include <vector>
#include "mkmedia/types.h"

namespace mkmedia {

enum class OpenMode { ReadOnly, ReadWriteCreate, ReadWriteExisting };

class IBlockDevice {
 public:
  virtual ~IBlockDevice() = default;
  virtual bool open(const std::string& path, OpenMode mode,
                    uint64_t diskBytes = 0, uint64_t containerBytes = 0) = 0;
  virtual void close() = 0;
  virtual bool read(uint64_t off, void* buf, size_t len) = 0;
  virtual bool write(uint64_t off, const void* buf, size_t len) = 0;
  virtual bool flush() = 0;
  // Logical disk size in bytes (excludes VHD footer).
  virtual uint64_t sizeBytes() const = 0;
  virtual uint32_t sectorSize() const { return kSectorSize; }
  virtual std::string name() const = 0;
};

// File backed device (raw image or VHD payload + footer).
class FileBlockDevice : public IBlockDevice {
 public:
  FileBlockDevice() = default;
  ~FileBlockDevice() override;
  bool open(const std::string& path, OpenMode mode,
            uint64_t diskBytes = 0, uint64_t containerBytes = 0) override;
  void close() override;
  bool read(uint64_t off, void* buf, size_t len) override;
  bool write(uint64_t off, const void* buf, size_t len) override;
  bool flush() override;
  uint64_t sizeBytes() const override { return diskBytes_; }
  std::string name() const override { return path_; }

 private:
  std::string path_;
  void* fp_ = nullptr;
  uint64_t diskBytes_ = 0;
  uint64_t containerBytes_ = 0;
};

// Physical disk information.
struct DiskInfo {
  std::string id;      // platform spec to pass to openDisk()
  uint64_t sizeBytes = 0;
  uint32_t sectorSize = kSectorSize;
  bool removable = false;
  std::string model;
};

// Enumerate candidate physical disks.
std::vector<DiskInfo> listDisks(std::string& err);
// Open a physical disk for raw writing (requires privileges).
std::unique_ptr<IBlockDevice> openDisk(const std::string& spec, bool force,
                                       std::string& err);

}  // namespace mkmedia
