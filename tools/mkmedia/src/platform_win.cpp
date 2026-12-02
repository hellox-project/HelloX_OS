#include "mkmedia/block_device.h"
#include "mkmedia/log.h"

#if defined(_WIN32)

#include <windows.h>
#include <winioctl.h>

#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

namespace mkmedia {

static std::string physicalPath(const std::string& spec) {
  if (spec.empty()) return spec;
  bool digits = true;
  for (char c : spec) if (c < '0' || c > '9') { digits = false; break; }
  if (digits) return std::string("\\\\.\\PhysicalDrive") + spec;
  return spec;
}

class WinDiskDevice : public IBlockDevice {
 public:
  ~WinDiskDevice() override { close(); }
  bool open(const std::string& path, OpenMode, uint64_t, uint64_t) override {
    path_ = path;
    h_ = CreateFileA(path.c_str(), GENERIC_READ | GENERIC_WRITE,
                     FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING,
                     FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h_ == INVALID_HANDLE_VALUE) {
      log_error("CreateFile(%s) failed: %lu", path.c_str(), GetLastError());
      return false;
    }
    GET_LENGTH_INFORMATION li{};
    DWORD ret = 0;
    if (!DeviceIoControl(h_, IOCTL_DISK_GET_LENGTH_INFO, nullptr, 0, &li,
                         sizeof(li), &ret, nullptr)) {
      log_error("IOCTL_DISK_GET_LENGTH_INFO failed: %lu", GetLastError());
      close();
      return false;
    }
    size_ = (uint64_t)li.Length.QuadPart;
    DWORD bps = 0;
    if (!querySectorSize(bps)) bps = 512;
    if (bps != kSectorSize) {
      log_error("%s has %lu-byte logical sectors (only 512 supported)",
                path.c_str(), (unsigned long)bps);
      close();
      return false;
    }
    // Try to lock and dismount the volume so our writes are not cached by the FS.
    DWORD junk = 0;
    locked_ = DeviceIoControl(h_, FSCTL_LOCK_VOLUME, nullptr, 0, nullptr, 0,
                              &junk, nullptr) != 0;
    DeviceIoControl(h_, FSCTL_DISMOUNT_VOLUME, nullptr, 0, nullptr, 0, &junk, nullptr);
    return true;
  }
  void close() override {
    if (h_ != INVALID_HANDLE_VALUE) {
      if (dirty_) FlushFileBuffers(h_);
      if (locked_) {
        DWORD junk = 0;
        DeviceIoControl(h_, FSCTL_UNLOCK_VOLUME, nullptr, 0, nullptr, 0, &junk, nullptr);
      }
      CloseHandle(h_);
      h_ = INVALID_HANDLE_VALUE;
    }
  }
  bool read(uint64_t off, void* buf, size_t len) override {
    if (h_ == INVALID_HANDLE_VALUE || off + len > size_) return false;
    LARGE_INTEGER li; li.QuadPart = (LONGLONG)off;
    if (!SetFilePointerEx(h_, li, nullptr, FILE_BEGIN)) return false;
    uint8_t* p = (uint8_t*)buf;
    while (len) {
      DWORD want = (DWORD)(len > 0x10000000 ? 0x10000000 : len);
      DWORD got = 0;
      if (!ReadFile(h_, p, want, &got, nullptr) || got == 0) return false;
      p += got; off += got; len -= got;
    }
    return true;
  }
  bool write(uint64_t off, const void* buf, size_t len) override {
    if (h_ == INVALID_HANDLE_VALUE || off + len > size_) return false;
    LARGE_INTEGER li; li.QuadPart = (LONGLONG)off;
    if (!SetFilePointerEx(h_, li, nullptr, FILE_BEGIN)) return false;
    const uint8_t* p = (const uint8_t*)buf;
    while (len) {
      DWORD want = (DWORD)(len > 0x10000000 ? 0x10000000 : len);
      DWORD put = 0;
      if (!WriteFile(h_, p, want, &put, nullptr) || put == 0) return false;
      p += put; off += put; len -= put;
      dirty_ = true;
    }
    return true;
  }
  bool flush() override {
    if (h_ == INVALID_HANDLE_VALUE) return false;
    return FlushFileBuffers(h_) != 0;
  }
  uint64_t sizeBytes() const override { return size_; }
  uint32_t sectorSize() const override { return 512; }
  std::string name() const override { return path_; }

 private:
  bool querySectorSize(DWORD& bps) {
    DISK_GEOMETRY_EX geo{};
    DWORD ret = 0;
    if (!DeviceIoControl(h_, IOCTL_DISK_GET_DRIVE_GEOMETRY_EX, nullptr, 0, &geo,
                         sizeof(geo), &ret, nullptr))
      return false;
    bps = geo.Geometry.BytesPerSector;
    return true;
  }

  std::string path_;
  HANDLE h_ = INVALID_HANDLE_VALUE;
  uint64_t size_ = 0;
  bool dirty_ = false;
  bool locked_ = false;
};

std::vector<DiskInfo> listDisks(std::string&) {
  std::vector<DiskInfo> out;
  for (int i = 0; i < 32; i++) {
    std::string path = std::string("\\\\.\\PhysicalDrive") + std::to_string(i);
    HANDLE h = CreateFileA(path.c_str(), 0, FILE_SHARE_READ | FILE_SHARE_WRITE,
                           nullptr, OPEN_EXISTING, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE) continue;
    DiskInfo di;
    di.id = std::to_string(i);
    GET_LENGTH_INFORMATION li{};
    DWORD ret = 0;
    if (DeviceIoControl(h, IOCTL_DISK_GET_LENGTH_INFO, nullptr, 0, &li,
                        sizeof(li), &ret, nullptr))
      di.sizeBytes = (uint64_t)li.Length.QuadPart;
    DISK_GEOMETRY_EX geo{};
    if (DeviceIoControl(h, IOCTL_DISK_GET_DRIVE_GEOMETRY_EX, nullptr, 0, &geo,
                        sizeof(geo), &ret, nullptr))
      di.sectorSize = geo.Geometry.BytesPerSector;

    // Storage descriptor: removable flag, bus type, product id.
    STORAGE_PROPERTY_QUERY q{};
    q.PropertyId = StorageDeviceProperty;
    q.QueryType = PropertyStandardQuery;
    BYTE buf[1024] = {0};
    if (DeviceIoControl(h, IOCTL_STORAGE_QUERY_PROPERTY, &q, sizeof(q), buf,
                        sizeof(buf), &ret, nullptr)) {
      auto* d = (STORAGE_DEVICE_DESCRIPTOR*)buf;
      di.removable = d->RemovableMedia != 0;
      if (d->ProductIdOffset) di.model = (char*)buf + d->ProductIdOffset;
    }
    CloseHandle(h);
    if (di.sizeBytes) out.push_back(di);
  }
  return out;
}

std::unique_ptr<IBlockDevice> openDisk(const std::string& spec, bool force,
                                       std::string& err) {
  std::string path = physicalPath(spec);
  if (path.empty()) { err = "no device specified"; return nullptr; }
  // Check removable unless forced.
  {
    HANDLE h = CreateFileA(path.c_str(), 0, FILE_SHARE_READ | FILE_SHARE_WRITE,
                           nullptr, OPEN_EXISTING, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE) {
      err = "cannot open " + path + " (run as Administrator)";
      return nullptr;
    }
    bool removable = false;
    STORAGE_PROPERTY_QUERY q{};
    q.PropertyId = StorageDeviceProperty;
    q.QueryType = PropertyStandardQuery;
    BYTE buf[1024] = {0};
    DWORD ret = 0;
    if (DeviceIoControl(h, IOCTL_STORAGE_QUERY_PROPERTY, &q, sizeof(q), buf,
                        sizeof(buf), &ret, nullptr)) {
      removable = ((STORAGE_DEVICE_DESCRIPTOR*)buf)->RemovableMedia != 0;
    }
    CloseHandle(h);
    if (!force && !removable) {
      err = path + " is not removable (use --force to override)";
      return nullptr;
    }
  }
  auto dev = std::make_unique<WinDiskDevice>();
  if (!dev->open(path, OpenMode::ReadWriteExisting, 0, 0)) {
    err = "cannot open " + path + " for writing";
    return nullptr;
  }
  return dev;
}

}  // namespace mkmedia

#endif  // _WIN32
