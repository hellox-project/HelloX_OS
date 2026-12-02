#include "mkmedia/block_device.h"
#include "mkmedia/log.h"

#if !defined(_WIN32)

#include <fcntl.h>
#include <sys/ioctl.h>
#include <unistd.h>
#include <linux/fs.h>

#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace fs = std::filesystem;

namespace mkmedia {

static std::string read_sys(const std::string& p) {
  std::ifstream f(p);
  std::string s;
  if (f) std::getline(f, s);
  while (!s.empty() && (s.back() == '\n' || s.back() == '\r' || s.back() == ' ')) s.pop_back();
  return s;
}

class LinuxDiskDevice : public IBlockDevice {
 public:
  ~LinuxDiskDevice() override { close(); }
  bool open(const std::string& path, OpenMode, uint64_t, uint64_t) override {
    path_ = path;
    fd_ = ::open(path.c_str(), O_RDWR | O_EXCL);
    if (fd_ < 0) return false;
    uint64_t sz = 0;
    int ss = 0;
    if (ioctl(fd_, BLKGETSIZE64, &sz) != 0 || sz == 0) { close(); return false; }
    if (ioctl(fd_, BLKSSZGET, &ss) != 0 || ss <= 0) ss = 512;
    if (ss != (int)kSectorSize) {
      log_error("device %s has %d-byte logical sectors (only 512 supported)", path.c_str(), ss);
      close();
      return false;
    }
    size_ = sz;
    return true;
  }
  void close() override {
    if (fd_ >= 0) {
      if (dirty_) {
        fsync(fd_);
        ioctl(fd_, BLKRRPART);
      }
      ::close(fd_);
      fd_ = -1;
    }
  }
  bool read(uint64_t off, void* buf, size_t len) override {
    if (fd_ < 0 || off + len > size_) return false;
    uint8_t* p = (uint8_t*)buf;
    while (len) {
      ssize_t n = pread(fd_, p, len, (off_t)off);
      if (n <= 0) return false;
      p += n; off += (uint64_t)n; len -= (size_t)n;
    }
    return true;
  }
  bool write(uint64_t off, const void* buf, size_t len) override {
    if (fd_ < 0 || off + len > size_) return false;
    const uint8_t* p = (const uint8_t*)buf;
    while (len) {
      ssize_t n = pwrite(fd_, p, len, (off_t)off);
      if (n <= 0) return false;
      p += n; off += (uint64_t)n; len -= (size_t)n;
      dirty_ = true;
    }
    return true;
  }
  bool flush() override {
    if (fd_ < 0) return false;
    return fsync(fd_) == 0;
  }
  uint64_t sizeBytes() const override { return size_; }
  std::string name() const override { return path_; }

 private:
  std::string path_;
  int fd_ = -1;
  uint64_t size_ = 0;
  bool dirty_ = false;
};

static bool is_removable(const std::string& devpath) {
  std::string base = fs::path(devpath).filename().string();
  return read_sys("/sys/block/" + base + "/removable") == "1";
}

static bool is_partition(const std::string& devpath) {
  std::string base = fs::path(devpath).filename().string();
  std::error_code ec;
  // /sys/class/block/<name>/partition exists only for partitions.
  return fs::exists("/sys/class/block/" + base + "/partition", ec);
}

static bool is_mounted(const std::string& devpath) {
  std::ifstream f("/proc/mounts");
  std::string line;
  while (std::getline(f, line)) {
    // match "<dev>" or "<dev>N" prefixes
    std::istringstream is(line);
    std::string dev;
    is >> dev;
    if (dev == devpath) return true;
    if (dev.rfind(devpath, 0) == 0 && dev.size() > devpath.size() &&
        (dev[devpath.size()] >= '0' && dev[devpath.size()] <= '9'))
      return true;
  }
  return false;
}

std::vector<DiskInfo> listDisks(std::string& err) {
  (void)err;
  std::vector<DiskInfo> out;
  std::error_code ec;
  for (auto& e : fs::directory_iterator("/sys/block", ec)) {
    std::string name = e.path().filename().string();
    if (name.rfind("sd", 0) != 0 && name.rfind("mmcblk", 0) != 0) continue;
    std::string sys = e.path().string();
    std::string rem = read_sys(sys + "/removable");
    std::string sectors = read_sys(sys + "/size");
    std::string model = read_sys(sys + "/device/model");
    DiskInfo di;
    di.id = "/dev/" + name;
    di.sizeBytes = (uint64_t)std::strtoull(sectors.c_str(), nullptr, 10) * kSectorSize;
    di.removable = (rem == "1");
    di.model = model;
    out.push_back(di);
  }
  return out;
}

std::unique_ptr<IBlockDevice> openDisk(const std::string& spec, bool force,
                                       std::string& err) {
  std::string path = spec;
  if (path.empty()) { err = "no device specified"; return nullptr; }
  if (path[0] != '/') path = "/dev/" + path;
  if (!fs::exists(path)) {
    err = "device not found: " + path +
          " (insert the USB drive and run 'mkmedia list', use the whole disk like /dev/sdb)";
    return nullptr;
  }
  if (is_partition(path)) {
    err = path + " is a partition; pass the WHOLE disk instead (e.g. /dev/sdb, not /dev/sdb1)";
    return nullptr;
  }
  if (!force && !is_removable(path)) {
    err = path + " is not a removable device (use --force to override)";
    return nullptr;
  }
  if (is_mounted(path)) {
    if (!force) {
      err = path + " (or a partition) is mounted; unmount it first (e.g. sudo umount " +
            path + "1)";
      return nullptr;
    }
    log_warn("%s is mounted; writing anyway because --force was given", path.c_str());
  }
  auto dev = std::make_unique<LinuxDiskDevice>();
  if (!dev->open(path, OpenMode::ReadWriteExisting, 0, 0)) {
    err = "cannot open " + path + " (need root and an unmounted device)";
    return nullptr;
  }
  return dev;
}

}  // namespace mkmedia

#endif  // !_WIN32
