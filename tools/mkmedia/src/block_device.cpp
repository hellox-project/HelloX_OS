#include "mkmedia/block_device.h"

#include <cstdio>
#include <cstring>
#include <filesystem>

#ifdef _WIN32
#include <io.h>
#else
#include <unistd.h>
#endif

namespace mkmedia {

static bool seek64(FILE* f, uint64_t off) {
#ifdef _WIN32
  return _fseeki64(f, (__int64)off, SEEK_SET) == 0;
#else
  return fseeko(f, (off_t)off, SEEK_SET) == 0;
#endif
}

FileBlockDevice::~FileBlockDevice() { close(); }

bool FileBlockDevice::open(const std::string& path, OpenMode mode,
                           uint64_t diskBytes, uint64_t containerBytes) {
  close();
  path_ = path;
  const char* m = "rb";
  if (mode == OpenMode::ReadWriteCreate) m = "wb+";
  else if (mode == OpenMode::ReadWriteExisting) m = "rb+";
  FILE* f = fopen(path.c_str(), m);
  if (!f) return false;
  fp_ = f;

  uint64_t size = containerBytes ? containerBytes : diskBytes;
  if (mode == OpenMode::ReadWriteCreate && size > 0) {
    // Allocate the file to the requested size (sparse where supported).
    if (!seek64(f, size - 1)) { close(); return false; }
    if (fputc(0, f) == EOF) { close(); return false; }
    if (!seek64(f, 0)) { close(); return false; }
    fflush(f);
  }
  if (diskBytes == 0) {
    // Infer from file size.
    if (!seek64(f, 0)) { close(); return false; }
    if (fseek(f, 0, SEEK_END) != 0) { close(); return false; }
#ifdef _WIN32
    __int64 sz = _ftelli64(f);
#else
    off_t sz = ftello(f);
#endif
    if (sz < 0) { close(); return false; }
    diskBytes = (uint64_t)sz;
    size = diskBytes;
  }
  diskBytes_ = diskBytes;
  containerBytes_ = size;
  return true;
}

void FileBlockDevice::close() {
  if (fp_) {
    fflush((FILE*)fp_);
    fclose((FILE*)fp_);
    fp_ = nullptr;
  }
}

bool FileBlockDevice::read(uint64_t off, void* buf, size_t len) {
  if (!fp_) return false;
  if (off + len > containerBytes_) return false;
  if (!seek64((FILE*)fp_, off)) return false;
  return fread(buf, 1, len, (FILE*)fp_) == len;
}

bool FileBlockDevice::write(uint64_t off, const void* buf, size_t len) {
  if (!fp_) return false;
  if (off + len > containerBytes_) return false;
  if (!seek64((FILE*)fp_, off)) return false;
  return fwrite(buf, 1, len, (FILE*)fp_) == len;
}

bool FileBlockDevice::flush() {
  if (!fp_) return false;
  fflush((FILE*)fp_);
#ifdef _WIN32
  return _commit(_fileno((FILE*)fp_)) == 0;
#else
  return fsync(fileno((FILE*)fp_)) == 0;
#endif
}

}  // namespace mkmedia
